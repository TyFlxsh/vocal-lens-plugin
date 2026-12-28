#pragma once
// The voice chain. Audio thread: no locks, no memory, no added latency. A module at zero leaves every bit as it was.
// Works in steps of 32 samples counted from its own start, not from the host's blocks, so the block size cannot change the sound.

#include "../Studio.h"
#include "Loudness.h"
#include <juce_dsp/juce_dsp.h>
#include <atomic>

namespace vl
{
struct Svf                                                      // state-variable filter (Simper): may be moved while it runs
{
    float a1 = 1, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0;
    std::array<float, 2> s1 {}, s2 {};

    void set (float g, float k, float n0, float n1, float n2) noexcept
    {
        a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2; m0 = n0; m1 = n1; m2 = n2;
    }
    float next (float x, size_t c) noexcept
    {
        const auto v3 = x - s2[c], v1 = a1 * s1[c] + a2 * v3, v2 = s2[c] + a2 * s1[c] + a3 * v3;
        s1[c] = 2 * v1 - s1[c];
        s2[c] = 2 * v2 - s2[c];
        return m0 * x + m1 * v1 + m2 * v2;
    }
    void clear() noexcept { s1 = s2 = {}; }

    void bell (float g, float q, float db) noexcept     { const auto a = std::pow (10.0f, db / 40.0f), k = 1 / (q * a); set (g, k, 1, k * (a * a - 1), 0); }
    void highShelf (float g, float q, float db) noexcept { const auto a = std::pow (10.0f, db / 40.0f), k = 1 / q; set (g * std::sqrt (a), k, a * a, k * (1 - a) * a, 1 - a * a); }
    void highPass (float g, float q) noexcept           { const auto k = 1 / q; set (g, k, 1, -k, -1); }
};

class Chain
{
public:
    static constexpr int kStep = 32;

    void prepare (double sampleRate);                           // not on the audio thread
    void reset() noexcept;
    // voice: 1 or 2 channels, changed in place. side: the other input, 2 channels. bpm 0: unknown.
    void process (float* const* voice, int channels, const float* const* side, int numSamples, const Settings&, double bpm) noexcept;
    float matchGain() const noexcept;                           // makes the untouched voice as loud as the result
    static double tailSeconds (const Settings&);

    struct Sides                                                // middle and sides over the last 0.3 s of sound
    {
        double middle = 0, side = 0;
        void add (const float* const* x, int n, double share) noexcept
        {
            float m = 0, s = 0;
            for (int i = 0; i < n; ++i) { const auto a = x[0][i] + x[1][i], b = x[0][i] - x[1][i]; m += a * a; s += b * b; }
            if (! (m + s > 4e-7f * (float) n) || ! std::isfinite (m + s)) return;             // silence has no width: the last one stands
            middle += share * (m / n - middle); side += share * (s / n - side);
        }
        float width() const noexcept                            { return middle + side > 0 ? (float) std::sqrt (side / (middle + side)) : 0.0f; }
    };

    // Audio thread, before process(): what plug-ins that stand in for some of this leave to do
    struct Help
    {
        std::array<float, kShapeBands> fill {};                 // dB the moving filter adds, because their curve misses them
        bool  fills = false, rides = false;                     // rides: compressors do Ride, and only following the beat and rideMisses of the rest is left
        float rideMisses = 0;
        float widthBefore = -1;                                 // of the voice in front of the plug-in that opens it, if there is one
    } help;
    float extraDb = 0;                                          // how much louder they made the voice

    // For the window
    std::array<std::atomic<float>, kModules> doing {}, wide {};
    std::atomic<bool>  oneChannel { false };
    std::array<std::atomic<float>, kShapeBands> shapeNow {};
    std::atomic<float> matchDb { 0 };
    std::atomic<bool>  matchKnown { false };

private:
    struct Line                                                 // a delay line whose length is a power of two
    {
        std::vector<float> data; int mask = 0, at = 0, filled = 0;       // filled: how much of it was pushed since forget()
        void prepare (int most) { const auto n = juce::nextPowerOfTwo (most + 4); data.assign ((size_t) n, 0.0f); mask = n - 1; at = filled = 0; }
        void forget() noexcept              { filled = 0; }                                         // as good as wiped, and it takes no time on the audio thread
        void push (float x) noexcept        { data[(size_t) at] = x; at = (at + 1) & mask; filled += filled <= mask; }
        float back (int n) const noexcept   { return n <= filled ? data[(size_t) ((at - n) & mask)] : 0.0f; }            // 1: the last one pushed
        float back (float n) const noexcept { const auto i = (int) n; const auto f = n - (float) i; return back (i) + f * (back (i + 1) - back (i)); }
    };
    struct Glide { float now = 0, before = 0; };                // a value that moves once a step, and is drawn as a straight line within it

    void step (float* const* x, int channels, const float* const* side, int n, bool whole) noexcept;
    void analyse() noexcept;
    void shapeTargets() noexcept;
    void solveBank() ;
    float warmShape (double u, size_t c) noexcept;
    void widen (float* const* x, int channels, int n) noexcept;
    void space (float* const* x, int channels, int n) noexcept;
    void emptySpace() noexcept;

    double rate = 0;
    Settings want = neutral();
    double tempo = 0;
    float voiceAt = -20;                                        // the learned level: everything measures from there
    int phase = 0;
    std::array<Glide, kControls> to {};                         // the amounts, smoothed. A module that is off has amount 0
    float glide = 0;                                            // share of the way per step
    bool atRest = true;                                         // nothing is turned up and nothing rings on
    bool fresh = true;                                          // the first step takes the settings at once

    // Clean
    std::array<Svf, 4> cut; std::array<float, 4> cutPart {}, cutQ {};       // one for every 12 dB per octave. cutPart: how much of it is heard
    float cutMix = 0, cutHz = 80, openEnv = 0, quietGain = 1; int openFor = 0;
    // The moving filter: Smooth and Uncover
    std::unique_ptr<juce::dsp::FFT> fft;
    int size = 0, hop = 0, ringAt = 0, untilHop = 0;
    std::vector<juce::dsp::Complex<float>> ring, in, out;
    std::vector<float> window;
    std::array<int, kShapeBands> lineLow {}, lineHigh {};
    std::array<float, kShapeBands> voiceDb {}, sideDb {}, standSlow {}, voiceSlow {}, sideSlow {}, target {}, bandDb {}, bandG {};
    std::array<float, kShapeBands * kShapeBands> solve {};
    std::array<Svf, kShapeBands> bank;
    int bands = 0;
    bool bankRuns = false;
    float roomTrim = 0, roomAim = 0, roomTrimNow = 0;
    std::array<float, kShapeBands> aim {};                      // target, worked out for each bell
    std::array<std::array<float, 25>, kShapeBands> around {};   // how much each neighbour counts for "the power around it"
    float aroundFocus = -1;
    // De-ess
    Svf essShelf; std::array<Svf, 1> essHear; float essHigh = 0, essLow = 0, essDb = 0; bool essRuns = false;
    // Ride
    std::array<KWeight, 2> kDry, kSide, kWet;
    double loudVoice = 0, loudSide = 0; float rideDb = 0, rideFrom = 1, rideTo = 1, rideCatch = 1; int sungLately = 0;
    float voiceLufs = -100, sideLufs = -100; bool sings = false, presses = false;      // decided once a step, never by the host's blocks
    // Press
    float makeUpNow = 0, bodyWants = 0;
    std::array<float, 2> hearLow {}; float peakHold = 0, peakSmooth = 0, rms = 0, bodyFast = 0, bodySlow = 0, bodySmooth = 0;
    // Tone and Warm
    std::array<Svf, 3> tone; std::array<bool, 3> toneRuns {};
    std::array<double, 2> warmLast {};
    // Wide
    std::array<Line, 3> haze; std::array<int, 3> hazeLength {};
    Svf hazeCut, sideCut; float sideCutMix = 0, sideCutHz = 150; bool hazeRuns = false; int hazeAge = 0;
    std::array<Sides, kModules> sides;
    // Space
    std::array<int, 4> smearLength {}; std::array<Line, 4> smear; std::array<Line, 8> tail; Line ahead; std::array<Line, 2> echo;
    std::array<float, 8> damp {}; std::array<int, 8> tailLength {};
    std::array<float, 2> echoDamp {}, echoCut {}; float wetCut = 0, wetDamp = 0, spaceEnv = 0; double wobble = 0;
    int echoNow = 0, echoNext = 0, echoFade = 0; float spaceLevel = 0; bool spaceRuns = false;
    // Match
    double dryPower = 0, wetPower = 0, matchWeight = 0;
};
}
