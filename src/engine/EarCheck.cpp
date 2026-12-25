#include "EarCheck.h"
#include <numeric>

namespace vl
{
namespace
{
constexpr double kMiddle = -2.0, kMoved = 4.0, kSpan = 12.0;    // the slider reaches 12 dB to both sides of -2 LU, moved by up to 4 dB
constexpr int    kSteps = 48;
constexpr int    kShortest = 220, kLongest = 280, kApart = 300; // hops: parts of 11 to 14 s, 15 s apart
constexpr double kSinging = 0.6, kLeastSinging = 0.4, kPlaying = 0.9;      // shares of a part
constexpr double kPeak = 0.8900;                                // a hair under -1 dBFS
constexpr double kLoudest = -16.0, kFaintest = -32.0;           // LUFS: a check never plays louder, and is of no use when it is fainter
constexpr float  kNeeded = 10.0f, kSteady = 3.0f, kCompare = 1.5f;

float clean (float x) noexcept { return std::isfinite (x) ? juce::jlimit (-100.0f, 100.0f, x) : 0.0f; }
}

//==============================================================================
Recording::Recording (double rate, int numChannels)
    : sampleRate (rate), channels (numChannels), hop ((int) std::lround (rate * kHopSeconds)), size (hop * kHops), ring (2 * numChannels, size)
{
    for (int c = 0; c < ring.getNumChannels(); ++c)             // touches every page now, so that the audio thread does not have to
        std::fill_n (ring.getWritePointer (c), size, 0.0f);
    meter.prepare (rate);
}

void Recording::write (const float* const* voice, const float* const* beat, int numSamples) noexcept
{
    if (full) return;
    auto* const* to = ring.getArrayOfWritePointers();
    auto at = (int) (written.load() % size);
    for (int i = 0; i < numSamples; ++i)
    {
        if (channels == 2)
            for (int c = 0; c < 2; ++c) { to[c][at] = clean (voice[c][i]); to[c + 2][at] = clean (beat[c][i]); }
        else
        {
            to[0][at] = clean (voice[0][i]);
            to[1][at] = 0.5f * (clean (beat[0][i]) + clean (beat[1][i]));
        }
        if (++at == size) at = 0;
    }
    written += numSamples;
}

void Recording::markCut (juce::int64 songAt, int unsure) noexcept
{
    if (full) return;
    const auto n = numCuts.load();
    auto& cut  = cuts[(size_t) (n % kCuts)];
    cut.at     = written.load();
    cut.songAt = songAt;
    cut.unsure = unsure;
    numCuts = n + 1;
}

void Recording::measure()
{
    const auto* const* from = ring.getArrayOfReadPointers();
    const auto before = measured;
    for (const auto end = written.load(); (measured + 1) * hop <= end; ++measured)
    {
        const auto at = (int) (measured * hop % size);
        const float* voice[] { from[0] + at, from[channels - 1] + at };
        const float* beat[]  { from[channels] + at, from[2 * channels - 1] + at };
        meter.add (voice, beat, hop, [this] (const Powers& p, float) { hops.push_back (p); });
    }
    if (measured == before) return;
    if (hops.size() > kUsable) hops.erase (hops.begin(), hops.end() - kUsable);

    const auto voiceFloor = juce::jmax (fromLufs (-60.0), sungFloor (hops, [] (const Powers& p) { return p.vv; }));
    const auto beatFloor  = juce::jmax (fromLufs (-60.0), sungFloor (hops, [] (const Powers& p) { return p.bb; }));
    int together = 0;
    voiceHeard = beatHeard = false;
    for (auto& p : hops)
    {
        voiceHeard = voiceHeard || p.vv > voiceFloor;
        beatHeard  = beatHeard  || p.bb > beatFloor;
        together  += p.vv > voiceFloor && p.bb > beatFloor;
    }
    const auto all = average (hops);
    sameSound   = voiceHeard && beatHeard && std::abs (all.vb) > 0.9 * std::sqrt (all.vv * all.bb);
    sungSeconds = (float) (together * kHopSeconds);
    canFinish   = sungSeconds >= kNeeded && ! sameSound && ! parts (true).empty();
    full        = canFinish && written.load() >= (juce::int64) hop * kUsable;       // enough: keep what is there instead of writing over it
}

// Two parts of 11 to 14 seconds in the order of the song, or one if there is no second. Each has the beat in 90% and singing in 60%, or
// somewhat less in a song that never has that much. They begin and end in a pause of the voice if there are two such places 15 seconds apart.
// One is from the loudest quarter of what is left, the other from the quietest; in both quarters the place with the most singing wins.
// Port of find_parts in ear_check.py, plus: never across a stop or a jump, and 15 seconds apart in the song, not only in time. Somebody who
// loops 8 bars plays the same bars again and again, and comparing them with themselves says nothing.
std::vector<Stretch> Recording::parts (bool anyWillDo) const
{
    const auto n = (int) hops.size();
    if (n < kShortest) return {};
    const auto voiceFloor = juce::jmax (fromLufs (-60.0), sungFloor (hops, [] (const Powers& p) { return p.vv; }));

    using Sums = std::vector<double>;
    const auto sums = [n] (auto&& value) { Sums s ((size_t) n + 1, 0.0); for (int i = 0; i < n; ++i) s[(size_t) i + 1] = s[(size_t) i] + value (i); return s; };
    const auto between = [] (const Sums& s, int a, int z) { return s[(size_t) z] - s[(size_t) a]; };
    const auto at = [this] (int i) -> const Powers& { return hops[(size_t) i]; };

    const auto sung = sums ([&] (int i) { return at (i).vv > voiceFloor ? 1.0 : 0.0; });
    const auto vv   = sums ([&] (int i) { return at (i).vv; });
    const auto bb   = sums ([&] (int i) { return at (i).bb; });
    // The beat over a second, so that the space between two drums is not a missing beat
    std::vector<double> second ((size_t) n);
    for (int i = 0; i < n; ++i) second[(size_t) i] = between (bb, juce::jmax (0, i - 10), juce::jmin (n, i + 10)) / 20.0;
    const auto beatFloor = juce::jmax (fromLufs (-60.0), sungFloor (second, [] (double x) { return x; }));
    double beatMean = 0, voiceMean = 0;
    int beats = 0;
    for (auto x : second) if (x > beatFloor)       { beatMean += x; ++beats; }
    for (auto& p : hops)  if (p.vv > voiceFloor)   voiceMean += p.vv;
    if (beats == 0 || sung.back() == 0) return {};
    beatMean /= beats;
    voiceMean /= sung.back();
    const auto playing = sums ([&] (int i) { return second[(size_t) i] > beatMean / 16.0 ? 1.0 : 0.0; });      // 12 dB under its average is a fade-out or a break
    const auto beat    = sums ([&] (int i) { return second[(size_t) i]; });

    std::vector<bool> isCut ((size_t) n, false);
    std::vector<juce::int64> inSong ((size_t) n, kNowhere);     // where in the song each hop is, in hops
    const auto oldest = measured - n;
    const auto marks  = numCuts.load();
    for (int m = juce::jmax (0, marks - kCuts); m < marks; ++m)
    {
        const auto& cut = cuts[(size_t) (m % kCuts)];
        const auto start = cut.at.load(), songAt = cut.songAt.load();
        const auto offset = songAt == kNowhere ? 0 : (juce::int64) std::llround ((double) (songAt - start) / hop) + oldest;
        for (auto i = juce::jmax<juce::int64> (0, start / hop - oldest); i < n; ++i)
            inSong[(size_t) i] = songAt == kNowhere ? kNowhere : offset + i;
        if (start > 0)
            for (auto i = juce::jmax<juce::int64> (0, (start - cut.unsure) / hop - oldest); i <= juce::jmin<juce::int64> (n - 1, start / hop - oldest); ++i)
                isCut[(size_t) i] = true;
    }
    if (std::find (inSong.begin(), inSong.end(), kNowhere) != inSong.end())
        std::iota (inSong.begin(), inSong.end(), 0);            // not known: the order in which it was played has to do
    const auto broken = sums ([&] (int i) { return isCut[(size_t) i] ? 1.0 : 0.0; });

    // How far the voice at a cut is above "not singing", in the 200 ms around it: a "k" or "t" also stops the voice, but for less than 100 ms
    std::vector<double> above ((size_t) n + 1, 0.0);
    for (int i = 0; i <= n; ++i)
        for (int k = juce::jmax (0, i - 2); k < juce::jmin (n, i + 2); ++k)
            above[(size_t) i] = juce::jmax (above[(size_t) i], 20.0 + 10.0 * std::log10 (juce::jmax (0.01, at (k).vv / voiceMean)));

    struct Place { Stretch s; juce::int64 from, to; double singing, loud, cut; };      // from, to: in the song
    std::vector<Place> places;
    double most = 0;
    for (int first = 0; first + kShortest <= n; ++first)
        for (int last = first + kShortest; last <= juce::jmin (n, first + kLongest - 1); ++last)
        {
            const double length = last - first, singing = between (sung, first, last) / length;
            if (singing < kLeastSinging || between (playing, first, last) / length < kPlaying || between (broken, first, last) > 0) continue;
            if (anyWillDo) return { { first, last } };
            most = juce::jmax (most, singing);
            places.push_back ({ { first, last }, inSong[(size_t) first], inSong[(size_t) first] + last - first, singing, 10.0 * std::log10 (juce::jmax (1e-30, between (vv, first, last) * between (beat, first, last) / (length * length))),
                                juce::jmax (above[(size_t) first], above[(size_t) last]) });
        }
    const auto least = juce::jlimit (kLeastSinging, kSinging, most - 0.1);
    std::erase_if (places, [least] (const Place& p) { return p.singing < least; });
    if (places.empty()) return {};

    const auto best = [&places] (auto&& allowed, bool loudest) -> const Place*
    {
        std::vector<double> loud;
        for (auto& p : places) if (allowed (p)) loud.push_back (p.loud);
        if (loud.empty()) return nullptr;
        const auto last    = (double) (loud.size() - 1);
        const auto quarter = loud.begin() + (std::ptrdiff_t) (loudest ? std::ceil (0.75 * last) : 0.25 * last);
        std::nth_element (loud.begin(), quarter, loud.end());
        const auto score = [] (const Place& p) { return p.singing - 0.05 * p.cut; };
        const Place* top = nullptr;
        for (auto& p : places)
            if (allowed (p) && (loudest ? p.loud >= *quarter : p.loud <= *quarter) && (top == nullptr || score (p) > score (*top))) top = &p;
        return top;
    };
    double cleanest = 1e9;
    for (auto& p : places) cleanest = juce::jmin (cleanest, p.cut);
    for (const auto limit : { 0.0, 1e9 })
    {
        const auto allowed = [limit] (const Place& p) { return p.cut <= limit; };
        auto firstEnd = std::numeric_limits<juce::int64>::max() / 2, lastStart = -firstEnd;
        for (auto& p : places) if (allowed (p)) { firstEnd = juce::jmin (firstEnd, p.to); lastStart = juce::jmax (lastStart, p.from); }
        const auto* one = best ([&] (const Place& p) { return allowed (p) && (p.from - firstEnd >= kApart || lastStart - p.to >= kApart); }, true);
        if (one == nullptr) continue;
        const auto* two = best ([&] (const Place& p) { return allowed (p) && (p.from - one->to >= kApart || one->from - p.to >= kApart); }, false);
        return one->from < two->from ? std::vector { one->s, two->s } : std::vector { two->s, one->s };
    }
    return { best ([cleanest] (const Place& p) { return p.cut <= juce::jmax (0.0, cleanest); }, true)->s };      // room for one part only
}

std::shared_ptr<Part> Recording::cut (Stretch s, double voiceGain) const
{
    auto part = std::make_shared<Part>();
    part->sampleRate = sampleRate;
    part->channels = channels;
    part->length = (s.last - s.first) * hop;
    part->sound.setSize (2 * channels, part->length);
    const auto start = (int) ((measured - (juce::int64) hops.size() + s.first) * hop % size);
    const auto fade  = (int) (sampleRate / 100);
    for (int c = 0; c < 2 * channels; ++c)
    {
        const auto once = juce::jmin (part->length, size - start);
        part->sound.copyFrom (c, 0, ring, c, start, once);
        if (once < part->length) part->sound.copyFrom (c, once, ring, c, 0, part->length - once);
        if (c < channels) part->sound.applyGain (c, 0, part->length, (float) voiceGain);
        part->sound.applyGainRamp (c, 0, fade, 0.0f, 1.0f);
        part->sound.applyGainRamp (c, part->length - fade, fade, 1.0f, 0.0f);
    }
    std::vector<Powers> own (hops.begin() + s.first, hops.begin() + s.last);
    own.insert (own.end(), hops.begin() + s.first, hops.begin() + s.first + kHopsPerBlock - 2);     // it plays in a loop, so its loudness counts across the seam
    for (auto& p : own) { p.vv *= voiceGain * voiceGain; p.vb *= voiceGain; }
    part->power = blocks (own);
    part->prepare();
    return part;
}

//==============================================================================
void Part::prepare()
{
    now     = voiceLoudness (power) - beatLoudness (power);
    lowest  = juce::jmin (now, kMiddle - kMoved - kSpan);
    highest = juce::jmax (now, kMiddle + kMoved + kSpan);

    std::array<float, 1024> mix;
    for (double level = lowest;; level = juce::jmin (highest, level + 2.0))
    {
        const auto g = (float) toGain (level - now);
        float peak = 1e-6f;
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < length; i += (int) mix.size())
            {
                const auto n = juce::jmin ((int) mix.size(), length - i);
                juce::FloatVectorOperations::copyWithMultiply (mix.data(), sound.getReadPointer (c, i), g, n);
                juce::FloatVectorOperations::add (mix.data(), sound.getReadPointer (c + channels, i), n);
                const auto range = juce::FloatVectorOperations::findMinAndMax (mix.data(), n);
                peak = juce::jmax (peak, -range.getStart(), range.getEnd());
            }
        gains.push_back (g);
        peaks.push_back (peak);
        if (level >= highest) break;
    }
}

double Part::peakAt (double g) const                            // the peak is convex in the gain, so a straight line between two gains is never too low
{
    const auto i = (size_t) juce::jlimit<std::ptrdiff_t> (1, (std::ptrdiff_t) gains.size() - 1, std::lower_bound (gains.begin(), gains.end(), g) - gains.begin());
    const auto t = juce::jlimit (0.0, 1.0, (g - gains[i - 1]) / (gains[i] - gains[i - 1]));
    return peaks[i - 1] + t * (peaks[i] - peaks[i - 1]);
}

//==============================================================================
EarCheck::EarCheck (std::vector<std::shared_ptr<const Part>> p, juce::Random& r) : random (r), parts (std::move (p))
{
    const bool lowFirst = random.nextBool();
    for (int i = 0; i < 4; ++i)                                 // each part once from far too quiet and once from far too loud, the first chosen at random
    {
        const auto start = (lowFirst != (i == 1 || i == 2)) ? 0.0f : 1.0f;
        settings.push_back ({ i % (int) parts.size(), kMiddle + kMoved * (2.0 * random.nextDouble() - 1.0), start, start, false });
    }

    double mixNow = 0;
    for (auto& part : parts)
    {
        mixNow = juce::jmin (mixNow, mixLoudness (part->power, 1.0));
        for (double level = part->lowest; level < part->highest + 0.25; level += 0.25)
        {
            const auto g = toGain (juce::jmin (level, part->highest) - part->now);
            limit = juce::jmin (limit, mixLoudness (part->power, g) + 20.0 * std::log10 (kPeak / part->peakAt (g)));
        }
    }
    target = juce::jmin (kLoudest, limit, juce::jmax (kFaintest, mixNow));      // nor louder than the mix is now: the check starts in the room where the song just played
}

bool EarCheck::loudEnough() const { return limit >= kFaintest; }

double EarCheck::level (const Setting& s) const                 // 48 steps of 0.5 dB
{
    return s.middle + 0.5 * (std::round (s.slider * kSteps) - kSteps / 2);
}

void EarCheck::setSlider (float position)
{
    if (comparing() || ! std::isfinite (position)) return;
    auto& s = settings[(size_t) at];
    s.slider = juce::jlimit (0.0f, 1.0f, position);
    s.moved  = true;
}

double EarCheck::change() const
{
    double sum = 0;
    for (auto& s : settings) sum += (level (s) - parts[(size_t) s.part]->now) / (double) settings.size();   // every part has as many settings
    return sum;
}

bool EarCheck::keep()
{
    if (comparing() || ! moved()) return false;
    if (at + 1 < (int) settings.size())
    {
        auto& next = settings[(size_t) ++at];
        next.slider = next.start;
        next.moved  = false;
        return false;
    }
    if (std::abs (change()) < kCompare) return true;
    const bool aFirst = random.nextBool();                      // once A and once B, so that somebody who always says A comes out 1 to 1
    duels = { { 0, aFirst ? 'A' : 'B', 0 }, { (int) parts.size() - 1, aFirst ? 'B' : 'A', 0 } };
    duel = 0;
    return false;
}

bool EarCheck::answer (char side)
{
    if (! comparing() || (side != 'A' && side != 'B' && side != '=')) return false;
    duels[(size_t) duel].answer = side;
    if (duel + 1 == (int) duels.size()) return true;
    ++duel;
    return false;
}

void EarCheck::undo()
{
    if (duel > 0)       --duel;
    else if (duel == 0) { duel = -1; duels.clear(); }           // back to the last setting, where the slider was left
    else if (at > 0)    --at;
}

Result EarCheck::result() const
{
    Result r;
    r.changeDb = (float) change();
    const auto set = [this] (int i) { auto& s = settings[(size_t) i]; return (float) (level (s) - parts[(size_t) s.part]->now); };
    if (parts.size() == 2)
    {
        r.parts    = { { set (0), set (2) }, { set (1), set (3) } };
        r.spreadDb = 0.5f * (std::abs (set (0) - set (2)) + std::abs (set (1) - set (3)));
    }
    else                                                        // one part, set twice from each side: the two averages, by side
    {
        r.parts    = { { 0.5f * (set (0) + set (3)), 0.5f * (set (1) + set (2)) } };
        r.spreadDb = 0.5f * (std::abs (set (0) - set (1)) + std::abs (set (2) - set (3)));
    }
    r.steady = r.spreadDb <= kSteady;
    for (auto& d : duels)
        if (d.answer != 0)
            ++(d.answer == '=' ? r.same : d.answer == d.check ? r.forCheck : r.forNow);
    return r;
}

std::shared_ptr<Sound> EarCheck::sound (char side) const
{
    const auto number = comparing() ? duels[(size_t) duel].part : settings[(size_t) at].part;
    const auto& part  = parts[(size_t) number];
    // A comparison plays the one change that "use this" makes, not what was set in this part
    auto wanted = comparing() ? part->now + (side == duels[(size_t) duel].check ? 0.5 * std::round (2.0 * change()) : 0.0) : level (settings[(size_t) at]);
    wanted = juce::jlimit (part->lowest, part->highest, wanted);
    const auto g   = toGain (wanted - part->now);
    const auto out = juce::jmin (toGain (target - mixLoudness (part->power, g)), kPeak / part->peakAt (g));
    return std::make_shared<Sound> (Sound { part, (float) (out * g), (float) out, side });
}
}
