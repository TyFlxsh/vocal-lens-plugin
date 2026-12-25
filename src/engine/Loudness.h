#pragma once
// Loudness after ITU BS.1770, and the loudness of "voice at any gain plus beat" without measuring again.
// The same rules and numbers as Core's pipeline/ear_check.py; tests/golden_ear_check.json holds both to 0.05 dB.

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace vl
{
struct Powers { double vv = 0, vb = 0, bb = 0; };       // mean of voice*voice, voice*beat, beat*beat, K-weighted, summed over left and right

constexpr double kHopSeconds = 0.05;                    // a loudness block is 8 hops, a new one starts every 2
constexpr int    kHopsPerBlock = 8;

inline double toLufs (double power)       { return power > 1e-12 ? -0.691 + 10.0 * std::log10 (power) : -100.0; }
inline double fromLufs (double lufs)      { return std::pow (10.0, (lufs + 0.691) / 10.0); }
inline double toGain (double db)          { return std::pow (10.0, db / 20.0); }

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
    double next (double x) noexcept
    {
        const auto y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }

    static Biquad highPass (double sampleRate, double hz, double q)
    {
        const auto k = std::tan (3.14159265358979323846 * hz / sampleRate), a0 = 1 + k / q + k * k;
        return { 1 / a0, -2 / a0, 1 / a0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0 };
    }
};

class KWeight                                           // one channel, at any sample rate (De Man 2014)
{
public:
    // withoutDeepBass: a 4th-order Butterworth high-pass at 100 Hz comes first. Only for comparing songs, where a long 808 would decide the number
    void prepare (double sampleRate, bool withoutDeepBass)
    {
        const double pi = 3.14159265358979323846;
        auto k = std::tan (pi * 1681.974450955533 / sampleRate);
        auto q = 0.7071752369554196;
        const auto high = std::pow (10.0, 3.999843853973347 / 20.0), band = std::pow (high, 0.4996667741545416);
        auto a0 = 1 + k / q + k * k;
        stages[0] = { (high + band * k / q + k * k) / a0, 2 * (k * k - high) / a0, (high - band * k / q + k * k) / a0,
                      2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0 };
        k  = std::tan (pi * 38.13547087602444 / sampleRate);
        q  = 0.5003270373238773;
        a0 = 1 + k / q + k * k;
        stages[1] = { 1, -2, 1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0 };
        used = withoutDeepBass ? 4 : 2;
        for (int i = 0; i < 2; ++i) stages[(size_t) i + 2] = Biquad::highPass (sampleRate, 100.0, 0.5 / std::cos (pi * (2 * i + 1) / 8));
    }

    double next (double x) noexcept
    {
        for (int i = 0; i < used; ++i) x = stages[(size_t) i].next (x);
        return x;
    }

private:
    std::array<Biquad, 4> stages;
    int used = 2;
};

class PowerMeter                                        // cuts a running sound into hops
{
public:
    void prepare (double sampleRate, bool withoutDeepBass = false)
    {
        *this = {};
        hopLength = std::max (1, (int) std::lround (sampleRate * kHopSeconds));
        for (auto& f : filters) f.prepare (sampleRate, withoutDeepBass);
    }

    int hopSize() const noexcept { return hopLength; }

    // hopDone (Powers, highest voice sample) is called at the end of every hop
    template <typename Done>
    void add (const float* const* voice, const float* const* beat, int numSamples, Done&& hopDone)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                peak = std::max (peak, std::abs (voice[c][i]));
                const auto v = filters[(size_t) c].next (voice[c][i]), b = filters[(size_t) c + 2].next (beat[c][i]);
                sum.vv += v * v;
                sum.vb += v * b;
                sum.bb += b * b;
            }
            if (++count == hopLength)
            {
                hopDone (Powers { sum.vv / count, sum.vb / count, sum.bb / count }, peak);
                sum = {}; peak = 0; count = 0;
            }
        }
    }

private:
    std::array<KWeight, 4> filters;
    Powers sum;
    float peak = 0;
    int count = 0, hopLength = 2400;
};

inline Powers average (std::span<const Powers> hops)
{
    Powers p;
    for (auto& h : hops) { p.vv += h.vv; p.vb += h.vb; p.bb += h.bb; }
    const auto n = (double) std::max<size_t> (1, hops.size());
    return { p.vv / n, p.vb / n, p.bb / n };
}

inline std::vector<Powers> blocks (std::span<const Powers> hops)       // 400 ms, a new one every 100 ms
{
    std::vector<Powers> out;
    for (size_t i = 0; i + kHopsPerBlock <= hops.size(); i += 2)
        out.push_back (average (hops.subspan (i, kHopsPerBlock)));
    return out;
}

// LUFS after both gates (-70 LUFS, then 10 LU under the average), or -100 when nothing is loud enough
template <typename Power>
double loudness (std::span<const Powers> list, Power&& power)
{
    double floor = fromLufs (-70.0), mean = 0;
    for (int pass = 0; pass < 2; ++pass)
    {
        double sum = 0;
        int n = 0;
        for (auto& p : list)
            if (const double x = power (p); x > floor) { sum += x; ++n; }
        if (n == 0) return -100.0;
        mean = sum / n;
        floor = std::max (floor, mean / 10.0);
    }
    return toLufs (mean);
}

inline double voiceLoudness (std::span<const Powers> list)  { return loudness (list, [] (const Powers& p) { return p.vv; }); }
inline double beatLoudness  (std::span<const Powers> list)  { return loudness (list, [] (const Powers& p) { return p.bb; }); }
inline double mixLoudness   (std::span<const Powers> list, double voiceGain)
{
    return loudness (list, [g = voiceGain] (const Powers& p) { return g * g * p.vv + 2 * g * p.vb + p.bb; });
}

// The quietest power that still counts as singing: within 20 dB of the average once silence is left out (Core's sung_frames)
template <typename Range, typename Power>
double sungFloor (const Range& list, Power&& power)
{
    double top = 0, sum = 0;
    int n = 0;
    for (auto& p : list) top = std::max (top, (double) power (p));
    const auto silence = std::max (top * 1e-5, 1e-12);
    for (auto& p : list)
        if (const double x = power (p); x > silence) { sum += x; ++n; }
    return n > 0 ? std::max (silence, sum / n * 0.01) : 1e30;
}
}
