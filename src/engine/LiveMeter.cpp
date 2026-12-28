#include "LiveMeter.h"

namespace vl
{
namespace
{
constexpr float  kFloorUnderTop = 80.0f;                // dB. An empty band must not drag the average of a tone picture down
constexpr double kMemorySeconds = 120.0;                // how long the tone "so far" remembers
constexpr size_t kMinute = 600, kThreeSeconds = 30, kTwoSecondsOfHops = 40, kSungBlocks = 300, kSungNeeded = 30;
}

void ToneMeter::prepare (double sampleRate, bool forget)
{
    *this = {};
    const auto order = juce::jlimit (10, 17, 13 + (int) std::lround (std::log2 (sampleRate / 48000.0)));   // about 6 Hz per line at any rate
    const auto size  = (size_t) 1 << order;
    fft = std::make_unique<juce::dsp::FFT> (order);
    ring[0].assign (size, {});
    ring[1] = in = out = ring[0];
    total.assign (size / 2 + 1, {});
    window.resize (size);
    double energy = 0;
    for (size_t i = 0; i < size; ++i)
    {
        window[i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
        energy += window[i] * window[i];
    }
    scale = 2.0 / ((double) size * energy);             // a sine at full scale on both sides reads 0 dB
    for (int b = 0; b < kBands; ++b)
    {
        const auto hz   = kLowHz * std::pow (kHighHz / kLowHz, (double) b / (kBands - 1));
        const auto line = [&] (double f) { return juce::jmin (f / sampleRate * (double) size + 0.5, (double) size / 2 - 1); };   // line k reaches from k - 0.5 to k + 0.5
        edges[(size_t) b] = { line (hz * std::pow (2.0, -1.0 / 6)), line (hz * std::pow (2.0, 1.0 / 6)) };
    }
    hopSeconds = (double) (size / 2) / sampleRate;
    untilNext  = (int) size / 2;
    forgetting = forget ? 1.0 - std::exp (-hopSeconds / kMemorySeconds) : 0.0;
}

void ToneMeter::add (const float* const* voice, const float* const* beat, int numSamples)
{
    for (int i = 0; i < numSamples; ++i)
    {
        for (size_t c = 0; c < 2; ++c) ring[c][position] = { voice[c][i], beat[c][i] };
        const auto loudest = juce::jmax (std::abs (voice[0][i]), std::abs (voice[1][i]), std::abs (beat[0][i]), std::abs (beat[1][i]));
        silentFor = loudest > 1e-6f ? 0 : juce::jmin (silentFor + 1, (int) in.size());
        position = (position + 1) & (in.size() - 1);
        if (--untilNext == 0)
        {
            frame();
            untilNext = (int) in.size() / 2;
        }
    }
}

void ToneMeter::frame()
{
    const auto size = in.size(), mask = size - 1;
    std::fill (total.begin(), total.end(), Powers {});
    if (silentFor < (int) size)                         // a project stands still most of the time: silence costs nothing
    for (auto& side : ring)
    {
        for (size_t i = 0; i < size; ++i)
            in[i] = side[(position + i) & mask] * window[i];
        fft->perform (in.data(), out.data(), false);    // two real signals in one transform: the voice in the real part, the beat in the imaginary part
        for (size_t k = 0; k < size / 2; ++k)
        {
            const std::complex<double> z { out[k].real(), out[k].imag() }, m { out[(size - k) & mask].real(), -out[(size - k) & mask].imag() };
            const auto v = (z + m) * 0.5, b = (z - m) * std::complex<double> (0, -0.5);
            total[k + 1].vv += std::norm (v) * scale;
            total[k + 1].vb += (v * std::conj (b)).real() * scale;
            total[k + 1].bb += std::norm (b) * scale;
        }
    }
    // The running total over the lines makes any band, with parts of a line at its ends, two look-ups
    for (size_t k = 0; k < size / 2; ++k)
    {
        total[k + 1].vv += total[k].vv;
        total[k + 1].vb += total[k].vb;
        total[k + 1].bb += total[k].bb;
    }
    const auto upTo = [this] (double line)
    {
        const auto k = (size_t) line;
        const auto part = line - (double) k;
        const auto &p = total[k], &q = total[k + 1];
        return Powers { p.vv + part * (q.vv - p.vv), p.vb + part * (q.vb - p.vb), p.bb + part * (q.bb - p.bb) };
    };

    std::array<Powers, kBands> bands;
    double loudest = 0;
    for (size_t b = 0; b < kBands; ++b)
    {
        const auto low = upTo (edges[b].first), high = upTo (edges[b].second);
        bands[b] = { high.vv - low.vv, high.vb - low.vb, high.bb - low.bb };
        loudest = juce::jmax (loudest, bands[b].vv, bands[b].bb);
    }

    const auto quick = 1.0 - std::exp (-hopSeconds / 0.25);
    for (size_t b = 0; b < kBands; ++b)
    {
        now[b].vv += quick * (bands[b].vv - now[b].vv);
        now[b].bb += quick * (bands[b].bb - now[b].bb);
    }
    if (loudest < 1e-8) return;                         // a pause says nothing about the tone
    for (size_t b = 0; b < kBands; ++b)
    {
        soFar[b].vv += bands[b].vv - forgetting * soFar[b].vv;
        soFar[b].vb += bands[b].vb - forgetting * soFar[b].vb;
        soFar[b].bb += bands[b].bb - forgetting * soFar[b].bb;
    }
    seconds += hopSeconds;
}

Curve ToneMeter::toDb (const std::array<Powers, kBands>& p, double g, bool withVoice, bool withBeat)
{
    Curve c;
    for (size_t b = 0; b < kBands; ++b)
    {
        const auto x = (withVoice ? g * g * p[b].vv : 0) + (withVoice && withBeat ? 2 * g * p[b].vb : 0) + (withBeat ? p[b].bb : 0);
        c[b] = x > 1e-10 ? (float) (10.0 * std::log10 (x)) : kSilent;
    }
    return c;
}

Curve ToneMeter::levelled (Curve c)
{
    const auto floor = *std::max_element (c.begin(), c.end()) - kFloorUnderTop;
    float mean = 0;
    for (auto& x : c) { x = juce::jmax (x, floor); mean += x / kBands; }
    for (auto& x : c) x -= mean;
    return c;
}

void LiveMeter::prepare (double sampleRate)
{
    *this = {};
    power.prepare (sampleRate);
    above.prepare (sampleRate, true);
    tone.prepare (sampleRate, true);
    untouched.prepare (sampleRate, true);
}

void LiveMeter::add (const float* const* voice, const float* const* beat, int numSamples, const float* const* before)
{
    const auto push = [] (auto& list, const auto& x, size_t most) { list.push_back (x); if (list.size() > most) list.pop_front(); };
    const auto pushBlock = [&push] (std::deque<Powers>& hopList, bool& even, const Powers& hop, std::deque<Powers>& blockList, size_t most)
    {
        push (hopList, hop, kHopsPerBlock);
        even = ! even;
        if (! even || hopList.size() < kHopsPerBlock) return false;
        const std::vector<Powers> last (hopList.begin(), hopList.end());
        push (blockList, average (last), most);
        return true;
    };

    tone.add (voice, beat, numSamples);
    if (before != nullptr) untouched.add (before, beat, numSamples);
    power.add (voice, beat, numSamples, [&] (const Powers& p, float peak)
    {
        push (peaks, peak, kTwoSecondsOfHops);
        pushBlock (hops, evenHop, p, recent, kThreeSeconds);
    });
    above.add (voice, beat, numSamples, [&] (const Powers& p, float)
    {
        if (! pushBlock (hopsAbove, evenHopAbove, p, recentAbove, kMinute)) return;
        singing = recentAbove.back().vv > juce::jmax (fromLufs (-60.0), sungFloor (recentAbove, [] (const Powers& b) { return b.vv; }));
        if (singing) push (sung, recentAbove.back(), kSungBlocks);
    });
}

void LiveMeter::read (Live& live, float gainDb) const
{
    const auto g = toGain (gainDb);
    Powers last;
    for (const auto& p : recent)
    {
        last.vv += p.vv / (double) recent.size();
        last.bb += p.bb / (double) recent.size();
        live.voiceHeard  = live.voiceHeard  || toLufs (p.vv) > -60.0;
        live.beatArrived = live.beatArrived || toLufs (p.bb) > -60.0;
    }
    live.singing     = singing;
    live.voiceLufs   = (float) toLufs (last.vv * g * g);
    live.beatLufs    = (float) toLufs (last.bb);
    const auto peak  = peaks.empty() ? 0.0f : *std::max_element (peaks.begin(), peaks.end());
    live.voicePeakDb = juce::Decibels::gainToDecibels (peak * (float) g, kSilent);

    const std::vector<Powers> list (sung.begin(), sung.end());
    const auto v = voiceLoudness (list), b = beatLoudness (list);
    live.overKnown = list.size() >= kSungNeeded && v > -70.0 && b > -70.0;
    live.voiceOverBeatDb = live.overKnown ? (float) (v - b) + gainDb : 0.0f;
    live.sungBeatLufs = live.overKnown ? (float) b : kSilent;

    live.voice = ToneMeter::toDb (tone.now, g, true, false);
    live.beat  = ToneMeter::toDb (tone.now, g, false, true);
    live.before = ToneMeter::toDb (untouched.now, 1.0, true, false);
}

bool LiveMeter::yourTone (Curve& c, float gainDb) const
{
    if (tone.seconds < 10.0) return false;
    c = ToneMeter::levelled (ToneMeter::toDb (tone.soFar, toGain (gainDb), true, true));
    return true;
}
}
