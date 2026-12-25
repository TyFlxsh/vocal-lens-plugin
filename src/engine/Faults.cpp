#include "Faults.h"
#include "Loudness.h"
#include <juce_dsp/juce_dsp.h>
#include <complex>
#include <deque>
#include <numeric>
#include <optional>

namespace vl
{
namespace
{
constexpr double kSilentPower = 1e-9;                   // -90 dBFS: digital silence or bare dither, not a recording
constexpr double kPi = juce::MathConstants<double>::pi;
constexpr double kSeconds = 30.0, kEvery = 10.0;
constexpr double kNew = 5.0;                            // seconds of new sound that a judgement needs to count against a warning
constexpr int    kGone = 9;                             // a warning goes at 9: "not found" counts 3, "cannot be judged" 1

double db (double power) { return 10.0 * std::log10 (power + 1e-20); }

double percentile (std::vector<double> x, double share) // in between two values it lies in between, as in numpy
{
    const auto at = share * (double) (x.size() - 1);
    const auto low = x.begin() + (std::ptrdiff_t) at;
    std::nth_element (x.begin(), low, x.end());
    return low + 1 == x.end() ? *low : *low + (at - std::floor (at)) * (*std::min_element (low + 1, x.end()) - *low);
}

double median (std::vector<double> x) { return percentile (std::move (x), 0.5); }

class Spectrum                                          // of two sounds at once, through a Hann window
{
public:
    explicit Spectrum (int order) : size (1 << order), window ((size_t) size), fft (order), in ((size_t) size), out ((size_t) size)
    {
        for (int i = 0; i < size; ++i) window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / size));
    }

    void of (const float* a, const float* b)            // b may be nullptr
    {
        for (int i = 0; i < size; ++i) in[(size_t) i] = { a[i] * window[(size_t) i], b != nullptr ? b[i] * window[(size_t) i] : 0.0f };
        fft.perform (in.data(), out.data(), false);
    }

    std::complex<double> first (int line) const         { return 0.5 * (at (line) + std::conj (at (size - line))); }
    std::complex<double> second (int line) const        { return std::complex<double> (0, -0.5) * (at (line) - std::conj (at (size - line))); }

    const int size;
    std::vector<float> window;

private:
    std::complex<double> at (int line) const            { return out[(size_t) (line & (size - 1))]; }

    juce::dsp::FFT fft;
    std::vector<juce::dsp::Complex<float>> in, out;
};

struct Levels                                           // the voice in frames of 50 ms, above 200 Hz
{
    std::vector<float>  high;
    std::vector<double> power;
    std::vector<int>    quiet;                          // the quietest 4%, digital silence left out, the quietest first
    int    frame = 0;
    double voiceDb = 0;
    bool   sings = false;                               // a second or more stands 15 dB over those
};

std::optional<Levels> levelsOf (const std::vector<float>& voice, double rate)
{
    Levels l;
    l.frame = (int) (kHopSeconds * rate);
    auto cut = Biquad::highPass (rate, 200.0, std::sqrt (0.5));
    l.high.resize (voice.size());
    for (size_t i = 0; i < voice.size(); ++i) l.high[i] = (float) cut.next (voice[i]);

    double liveSum = 0;
    for (size_t f = 0; (f + 1) * (size_t) l.frame <= voice.size(); ++f)
    {
        double sum = 0;
        for (size_t i = f * (size_t) l.frame; i < (f + 1) * (size_t) l.frame; ++i) sum += (double) l.high[i] * l.high[i];
        l.power.push_back (sum / l.frame);
        if (l.power.back() > kSilentPower) { l.quiet.push_back ((int) f); liveSum += l.power.back(); }
    }
    const auto live = l.quiet.size();
    if (live < 10) return {};

    double sungSum = 0;
    int sung = 0;
    for (auto f : l.quiet)
        if (const auto p = l.power[(size_t) f]; p > liveSum / (double) live * 0.01) { sungSum += p; ++sung; }
    l.voiceDb = db (sungSum / sung);

    std::stable_sort (l.quiet.begin(), l.quiet.end(), [&l] (int a, int b) { return l.power[(size_t) a] < l.power[(size_t) b]; });
    l.quiet.resize (std::max<size_t> (10, (size_t) ((double) live * 0.04)));
    const auto over = l.power[(size_t) l.quiet.back()] * std::pow (10.0, 1.5);
    l.sings = std::count_if (l.power.begin(), l.power.end(), [over] (double p) { return p >= over; }) >= 20;
    return l;
}

// The levels of the flat tops in one channel: 4 or more samples stuck at one level, with a hard edge at both ends
void flatTops (const float* x, int n, double rate, std::vector<double>& levels)
{
    float peak = 0;
    for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (x[i]));
    const auto stuck = [=] (int i) { const auto a = std::abs (x[i]); return i + 1 < n && std::abs (x[i + 1] - x[i]) <= 0.002f * a && a >= 0.25f * peak; };

    const auto reach = (int) (0.1 * rate);
    std::deque<int> highest;                            // falling, so the first is the highest sample within reach
    int seen = 0;
    std::vector<double> run;
    for (int i = 0; i < n; ++i)
    {
        if (! stuck (i)) continue;
        const auto first = i;
        while (stuck (i)) ++i;                          // the run is first..i, both included
        const auto length = i - first + 1, step = 2 + length / 2;
        if (length < 4 || first < step || i + step >= n) continue;

        run.assign (x + first, x + i + 1);
        for (auto& s : run) s = std::abs (s);
        const auto [low, high] = std::minmax_element (run.begin(), run.end());
        const auto range = *high - *low, level = median (run);
        for (; seen < std::min (n, first + reach + 1); ++seen)
        {
            while (! highest.empty() && std::abs (x[highest.back()]) <= std::abs (x[seen])) highest.pop_back();
            highest.push_back (seen);
        }
        while (highest.front() < first - reach) highest.pop_front();
        if (range > 0.004 * level || level < 0.9 * std::abs (x[highest.front()])) continue;

        const auto sign = x[first] < 0 ? -1.0 : 1.0;
        if (std::max (x[first - step] * sign, x[i + step] * sign) < level * 0.96) levels.push_back (level);
    }
}

void judgeClipping (Faults& f, const float* left, const float* right, int n, double rate)
{
    std::vector<double> levels;
    flatTops (left, n, rate, levels);
    if (! std::equal (left, left + n, right)) flatTops (right, n, rate, levels);
    std::sort (levels.begin(), levels.end());
    for (auto x : levels)                               // one overload has one ceiling
        f.clipping.flatTops += std::upper_bound (levels.begin(), levels.end(), x * 1.005) - std::lower_bound (levels.begin(), levels.end(), x * 0.995) >= 4;
    f.clipping.measured = true;
    f.clipping.found = f.clipping.flatTops > 0;
}

void judgeNoise (Faults& f, const Levels& l, double rate)
{
    const auto quiet = [&l] (size_t i) { return db (l.power[(size_t) l.quiet[i]]); };
    if (! l.sings || l.frame < 2048 || quiet (l.quiet.size() - 1) - quiet (l.quiet.size() / 10) >= 3.0) return;     // no pause with only the room in it

    Spectrum s (11);
    std::vector<double> power (1025, 0.0);
    for (auto frame : l.quiet)
    {
        s.of (l.high.data() + frame * l.frame, nullptr);
        for (int k = 0; k <= 1024; ++k) power[(size_t) k] += std::norm (s.first (k));
    }
    double squares = 0, sum = 0;
    for (auto w : s.window) squares += (double) w * w;
    for (int k = (int) std::ceil (200.0 * 2048 / rate); k <= 1024; ++k)
    {
        std::vector<double> near;                       // the median over 11 lines leaves out hum or a held note
        for (int j = k - 5; j <= k + 5; ++j) near.push_back (power[(size_t) (j < 0 ? -1 - j : j > 1024 ? 2049 - j : j)]);
        sum += median (near);
    }
    f.noise.measured = true;
    f.noise.dbfs = db (sum / (double) l.quiet.size() * 2.0 / (2048.0 * squares));
    f.noise.underVoiceDb = f.noise.dbfs - l.voiceDb;
    f.noise.found = f.noise.underVoiceDb >= -35.0;
}

void judgeHum (Faults& f, const std::vector<float>& voice, const Levels& l, double rate)
{
    if (! l.sings) return;
    Spectrum s (rate > 50000 ? 18 : 17);
    std::vector<int> starts;
    for (int start = 0; start + s.size <= (int) voice.size(); start += s.size / 2)
    {
        const auto from = l.power.begin() + start / l.frame, to = l.power.begin() + std::min ((std::ptrdiff_t) l.power.size(), (std::ptrdiff_t) ((start + s.size) / l.frame));
        if ((double) std::count_if (from, to, [] (double p) { return p > kSilentPower; }) >= 0.9 * (double) (to - from)) starts.push_back (start);
    }
    if (starts.size() < 4) return;

    double total = 0;
    for (auto w : s.window) total += w;
    const auto width = rate / s.size;                   // Hz from line to line
    std::vector<std::vector<double>> spectra;
    for (size_t i = 0; i < starts.size(); i += 2)
    {
        const bool two = i + 1 < starts.size();
        s.of (voice.data() + starts[i], two ? voice.data() + starts[i + 1] : nullptr);
        for (int which = 0; which < 1 + two; ++which)
        {
            auto& p = spectra.emplace_back();
            for (int k = 0; k * width < 370.0; ++k) p.push_back (std::norm (which == 0 ? s.first (k) : s.second (k)) * 2.0 / (total * total));
        }
    }

    double best = 0;
    f.hum.measured = true;
    for (const int mains : { 50, 60 })
    {
        int lines = 0;
        double sum = 0;
        for (int h = 1; h <= 6; ++h)
        {
            std::vector<double> stands;                 // the level of the line in every window where there is one
            for (auto& p : spectra)
            {
                double top = -1, where = 0;
                std::vector<double> beside;
                for (int k = 0; k < (int) p.size(); ++k)
                    if (const auto away = std::abs (k * width - h * mains); away > 8) continue;
                    else if (away > 2)              beside.push_back (p[(size_t) k]);
                    else if (p[(size_t) k] > top)   { top = p[(size_t) k]; where = away; }
                if (where <= 0.2 + 0.1 * h && top >= 10.0 * median (beside)) stands.push_back (top);
            }
            if ((double) stands.size() >= std::max (4.0, (double) spectra.size() / 2) && db (percentile (stands, 0.9)) - db (percentile (stands, 0.1)) <= 6.0)
            {
                ++lines;
                sum += median (stands);
            }
        }
        if (sum > best) { best = sum; f.hum.lines = lines; f.hum.mainsHz = mains; }
    }
    if (f.hum.lines == 0) return;
    f.hum.underVoiceDb = db (best) - l.voiceDb;
    f.hum.found = f.hum.underVoiceDb >= -40.0;
}

void judgeVoiceInBeat (Faults& f, const std::vector<float>& voice, const float* beat, double rate)
{
    const int order = rate > 100000 ? 16 : 15;          // half of it must hold the 150 ms searched below
    Spectrum s (order);
    const auto low = (int) std::ceil (200.0 * s.size / rate), high = std::min (s.size / 2, (int) std::floor (8000.0 * s.size / rate));
    const auto lines = (size_t) (high - low + 1);
    using Lines = std::vector<std::complex<float>>;
    std::vector<Lines> v, b;                            // per window
    const auto sounds = [&s] (const float* x) { double sum = 0; for (int i = 0; i < s.size; ++i) sum += (double) x[i] * x[i]; return sum / s.size > kSilentPower; };
    for (int start = 0; start + s.size <= (int) voice.size(); start += s.size / 2)
        if (sounds (voice.data() + start) && sounds (beat + start))
        {
            s.of (voice.data() + start, beat + start);
            auto &vs = v.emplace_back (lines), &bs = b.emplace_back (lines);
            for (size_t k = 0; k < lines; ++k) { vs[k] = std::complex<float> (s.first (low + (int) k)); bs[k] = std::complex<float> (s.second (low + (int) k)); }
        }
    if (v.size() < 5) return;

    // How alike the two are at every line. Turned back into time, that has a peak where the voice sits in the beat
    std::vector<double> vPower (lines, 1e-20), bPower (lines, 1e-20);
    std::vector<std::complex<double>> cross (lines);
    for (size_t w = 0; w < v.size(); ++w)
        for (size_t k = 0; k < lines; ++k)
        {
            vPower[k] += std::norm (v[w][k]);
            bPower[k] += std::norm (b[w][k]);
            cross[k]  += b[w][k] * std::conj (v[w][k]);
        }
    std::vector<juce::dsp::Complex<float>> in ((size_t) s.size), out ((size_t) s.size);
    for (size_t k = 0; k < lines; ++k)
    {
        cross[k] /= std::sqrt (vPower[k] * bPower[k]);
        in[(size_t) low + k] = std::complex<float> (cross[k]);
        in[(size_t) (s.size - low) - k] = std::conj (std::complex<float> (cross[k]));
    }
    juce::dsp::FFT (order).perform (in.data(), out.data(), true);

    const auto most = (int) (0.15 * rate), apart = (int) (0.02 * rate);
    const auto curve = [&] (int lag) { return std::abs (out[(size_t) (lag & (s.size - 1))].real()); };
    int lag = -most;
    for (int i = -most; i <= most; ++i) if (curve (i) > curve (lag)) lag = i;
    double elsewhere = 1e-20;
    for (int i = -most; i <= most; ++i) if (i < lag - apart || i >= lag + apart) elsewhere = std::max (elsewhere, (double) curve (i));

    // Does the part that matches grow with the voice, or with the beat? The second is headphone bleed
    std::vector<std::complex<double>> turn (lines);
    std::complex<double> all;
    for (size_t k = 0; k < lines; ++k)
    {
        turn[k] = std::polar (1.0, 2.0 * kPi * (low + (double) k) * lag / s.size);
        all += cross[k] * turn[k];
    }
    double xx = 0, yy = 0, xa = 0, ya = 0, xMean = 0, yMean = 0;
    for (size_t w = 0; w < v.size(); ++w)
    {
        double together = 0, vs = 1e-20, bs = 1e-20;
        for (size_t k = 0; k < lines; ++k)
        {
            together += (std::complex<double> (b[w][k] * std::conj (v[w][k])) * turn[k]).real() / vPower[k];
            vs += std::norm (v[w][k]) / vPower[k];
            bs += std::norm (b[w][k]) / vPower[k];
        }
        const auto alike = (all.real() < 0 ? -together : together) / std::sqrt (vs * bs), x = std::sqrt (vs / bs), y = 1 / x;
        xx += x * x;  yy += y * y;  xa += x * alike;  ya += y * alike;
        xMean += x / (double) v.size();
        yMean += y / (double) v.size();
    }
    const auto xy = (double) v.size(), split = xx * yy * (1 + 1e-12) - xy * xy;        // least squares; x * y is 1 in every window
    const auto ofVoice = (xa * yy - ya * xy) / split, ofBeat = (ya * xx - xa * xy) / split;

    auto& r = f.voiceInBeat;
    r.measured = true;
    r.match    = curve (lag) / elsewhere;
    r.offsetMs = lag / rate * 1000;
    const bool same = r.match >= 2.0, fromVoice = ofVoice * xMean > ofBeat * yMean;
    r.bleed = same && ! fromVoice;
    r.separatorLeftover = same && fromVoice && std::abs (lag) <= 1 && ofVoice < std::pow (10.0, -15.0 / 20);
    r.found = same && fromVoice && ! r.separatorLeftover;
}
}

Faults findFaults (const float* left, const float* right, const float* beat, int n, double rate)
{
    Faults f;
    std::vector<float> voice ((size_t) n);
    for (int i = 0; i < n; ++i) voice[(size_t) i] = 0.5f * (left[i] + right[i]);
    const auto levels = levelsOf (voice, rate);
    if (! levels) return f;                             // too little singing to say anything
    judgeClipping (f, left, right, n, rate);
    judgeNoise (f, *levels, rate);
    judgeHum (f, voice, *levels, rate);
    if (beat != nullptr) judgeVoiceInBeat (f, voice, beat, rate);
    return f;
}

//==============================================================================
void FaultWatch::add (const float* const* voice, const float* const* beat, int numSamples, double sampleRate)
{
    if (! played)                                       // the song starts, perhaps with another recording: nothing of the old one stays in
    {
        played = true;                                  // until tick says otherwise
        ++last.run;
        position = held = last.fresh = 0;
    }
    if (! juce::exactlyEqual (last.rate, sampleRate))
    {
        position = held = last.fresh = 0;
        last.rate = 0;
        try { for (auto& x : last.sound) x.assign ((size_t) (kSeconds * sampleRate), 0.0f); }
        catch (const std::bad_alloc&) { return; }       // no memory, no warnings
        last.rate = sampleRate;
    }
    const auto size = last.sound[0].size();
    for (int i = 0; i < numSamples; ++i)
    {
        last.sound[0][position] = voice[0][i];
        last.sound[1][position] = voice[1][i];
        last.sound[2][position] = 0.5f * (beat[0][i] + beat[1][i]);
        if (++position == size) position = 0;
    }
    held = std::min (size, held + (size_t) numSamples);
    last.fresh += (size_t) numSamples;
}

void FaultWatch::tick (bool songPlays)
{
    played = played && songPlays;                       // only add sets it: the song may play before its first sound is here
    if (waits || last.fresh == 0 || (double) held < kEvery * last.rate || (songPlays && (double) last.fresh < kEvery * last.rate)) return;

    toJudge.fresh = std::exchange (last.fresh, 0);
    try
    {
        for (size_t c = 0; c < 3; ++c)
        {
            const auto& x = last.sound[c];
            const auto oldest = x.begin() + (std::ptrdiff_t) (held == x.size() ? position : 0);
            toJudge.sound[c].resize (held);
            std::copy (x.begin(), oldest, std::copy (oldest, x.begin() + (std::ptrdiff_t) held, toJudge.sound[c].begin()));
        }
    }
    catch (const std::bad_alloc&) { return; }
    toJudge.rate = last.rate;
    toJudge.run  = last.run;
    waits = true;
}

int FaultWatch::useTimeSlice()
{
    if (! waits) return 100;
    try { judge (toJudge); }
    catch (const std::bad_alloc&) {}
    toJudge = {};
    waits = false;
    return 100;
}

// A warning comes with the first judgement that finds it, and goes after three in a row that do not. While the song goes on, those are 10 s
// apart; one with less than 5 s of new sound, as after a stop, does not count. "Cannot be judged" counts a third while the song goes on: a chorus
// without a pause does not take the hiss away, but 90 s after a gate made every pause silent it is gone. After a new start it counts in full,
// because the recording may be another one. Within one run of the song the number of a warning only gets worse, so it does not flicker.
void FaultWatch::judge (const Window& w)
{
    const juce::ScopedNoDenormals noDenormals;
    const auto f = findFaults (w.sound[0].data(), w.sound[1].data(), w.sound[2].data(), (int) w.sound[0].size(), w.rate);

    const auto say = [&] (Fault fault, bool measured, bool found, double amount, double hz)
    {
        const auto old = std::find_if (shown.begin(), shown.end(), [fault] (const Shown& s) { return s.warning.fault == fault; });
        if (found)
        {
            Shown now { { fault, (float) amount, (float) hz }, 0, w.run };
            if (old == shown.end()) { shown.push_back (now); return; }
            const bool less = fault == Fault::noise || fault == Fault::hum;     // dB under the voice: less is worse
            if (old->run == w.run && juce::exactlyEqual (old->warning.hz, now.warning.hz))
                now.warning.amount = less ? std::min (old->warning.amount, now.warning.amount) : std::max (old->warning.amount, now.warning.amount);
            *old = now;
        }
        else if (old != shown.end() && (double) w.fresh >= kNew * w.rate && (old->missed += measured || old->run != w.run ? 3 : 1) >= kGone)
            shown.erase (old);
    };
    say (Fault::clipping,    f.clipping.measured,    f.clipping.found,    f.clipping.flatTops,   0);
    say (Fault::noise,       f.noise.measured,       f.noise.found,       -f.noise.underVoiceDb, 0);
    say (Fault::hum,         f.hum.measured,         f.hum.found,         -f.hum.underVoiceDb,   f.hum.mainsHz);
    say (Fault::voiceInBeat, f.voiceInBeat.measured, f.voiceInBeat.found, f.voiceInBeat.match,   0);

    std::sort (shown.begin(), shown.end(), [] (const Shown& a, const Shown& b) { return a.warning.fault < b.warning.fault; });
    std::vector<Warning> now;
    for (auto& s : shown) now.push_back (s.warning);
    const juce::ScopedLock sl (lock);
    standing = std::move (now);
}
}
