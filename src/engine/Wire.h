#pragma once
// What one copy of VocalLens hears, for the copies on the other side of the same project: the beat needs no cable then.
// The host decides in which order it runs the copies, so a listener always stays a fixed time behind. Audio threads only touch atomics here.

#include "EarCheck.h"

namespace vl
{
class Wire
{
public:
    static constexpr int kSize = 1 << 17;                       // 2.7 s at 48 kHz

    // Not on the audio thread. The memory stays until the last copy is gone, so nobody can read what was freed
    void open (double sampleRate)
    {
        if (sound[0].empty()) for (auto& s : sound) s = std::vector<std::atomic<float>> ((size_t) kSize);
        rate = sampleRate;
        ahead = kNowhere;
        begins = written.load();
    }
    void close()                                                { side = -1; taken = false; }

    // Audio thread of the copy that owns it. place: of the first sample in the song, or kNowhere while it stands still. sitsOn: 0 the voice, 1 the beat
    void write (const float* const* x, int n, juce::int64 place, int sitsOn) noexcept
    {
        const auto at = written.load(), was = ahead.load();
        if (place == kNowhere) ahead = kNowhere;
        else if (was == kNowhere) { ahead = place - at; begins = at; }                      // in this order: who sees the new start sees the new place as well
        else if (jumps (place - at - was, rate)) ahead = place - at;
        for (size_t c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) sound[c][(size_t) ((at + i) & (kSize - 1))].store (std::isfinite (x[c][i]) ? x[c][i] : 0.0f, std::memory_order_relaxed);
        written = at + n;
        side = sitsOn;
    }

    static bool jumps (juce::int64 by, double sampleRate) noexcept  { return std::abs ((double) by) > 0.05 * sampleRate; }       // less is a host that rounds, or that names one place for several short blocks

    std::atomic<bool>   taken { false };
    std::atomic<int>    side { -1 };
    std::atomic<double> rate { 0 };
    std::atomic<juce::int64> written { 0 }, begins { 0 };       // samples so far, and how many there were when the song last started
    std::atomic<juce::int64> ahead { kNowhere };                // the place in the song minus the samples so far: changes only when the song jumps
    std::array<std::vector<std::atomic<float>>, 2> sound;
};

constexpr size_t kWires = 24;                                   // copies in one project. More than that need the side-chain
using Wires = std::array<Wire, kWires>;

class WireListener                                              // audio thread of the copy that listens
{
public:
    int lag = 4096;                                             // samples. At least the host's largest block

    void reset() noexcept                                       { to = {}; count = 0; mine = kNowhere; }

    // Adds up what all copies on `side` hear, `lag` samples late. false: there is none
    bool read (const Wires& wires, const Wire* own, int side, double rate, juce::int64 place, float* const* out, int n) noexcept
    {
        if (place == kNowhere) mine = kNowhere;
        else if (mine == kNowhere || Wire::jumps (place - count - mine, rate)) mine = place - count;

        bool any = false;
        for (int c = 0; c < 2; ++c) std::fill_n (out[c], n, 0.0f);
        for (size_t i = 0; i < wires.size(); ++i)
        {
            const auto& w = wires[i];
            auto& t = to[i];
            if (&w == own || w.side != side || ! juce::exactlyEqual (w.rate.load(), rate)) { t.found = false; continue; }
            const auto begins = w.begins.load(), ahead = w.ahead.load(), written = w.written.load();
            t.idle = t.found && written == t.seen ? juce::jmin (t.idle + n, 1 << 28) : 0;
            t.seen = written;
            const bool known = mine != kNowhere && ahead != kNowhere;
            const auto should = known ? mine - ahead : t.found ? t.from : written - count;  // its samples minus ours, for the same moment
            // A song that starts and jumps at once: one copy names the new place, the other still the old one. Then the two never lay that far apart
            const bool fits = std::abs (written - count - should) <= lag;
            if (! t.found || t.begins != begins) t = { fits ? should : t.found ? t.from : written - count, begins, written, 0, t.idle, true };
            const auto start = count + t.from - lag;
            const bool there = start + n <= written && start > written - Wire::kSize + 8192;
            // While the song jumps, one copy is there before the other. Only what lasts means that the two have come apart
            t.wrong = should == t.from && there ? 0 : t.wrong + n;
            if (t.wrong > lag) { t.from = known ? should : written - count; t.wrong = 0; }
            if (t.idle > (int) (0.5 * rate)) continue;          // switched off in its slot
            any = true;
            if (there)
                for (size_t c = 0; c < 2; ++c)
                    for (int k = (int) juce::jlimit ((juce::int64) 0, (juce::int64) n, t.begins - start); k < n; ++k)
                        out[c][k] += w.sound[c][(size_t) ((start + k) & (Wire::kSize - 1))].load (std::memory_order_relaxed);
        }
        count += n;
        return any;
    }

private:
    struct To { juce::int64 from = 0, begins = 0, seen = 0; int wrong = 0, idle = 0; bool found = false; };
    std::array<To, kWires> to {};
    juce::int64 count = 0, mine = kNowhere;                     // samples read so far, and the place in the song minus those
};
}
