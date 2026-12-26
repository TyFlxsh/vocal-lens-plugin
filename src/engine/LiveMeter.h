#pragma once
// What the plug-in hears now. Fed on the background thread, never on the audio thread.

#include "../Coach.h"
#include "Loudness.h"
#include <juce_dsp/juce_dsp.h>
#include <deque>

namespace vl
{
class ToneMeter                                         // level per third octave around each of the kBands points, of voice and beat, as in Core's reference_profile.py
{
public:
    void prepare (double sampleRate, bool forget);      // forget: in soFar, what is older counts less
    void add (const float* const* voice, const float* const* beat, int numSamples);

    std::array<Powers, kBands> now {};                  // the last quarter of a second or so
    std::array<Powers, kBands> soFar {};                // everything with sound in it
    double seconds = 0;                                 // of sound in soFar

    static Curve toDb (const std::array<Powers, kBands>&, double voiceGain, bool withVoice, bool withBeat);
    static Curve levelled (Curve);                      // average 0 dB

private:
    void frame();

    std::unique_ptr<juce::dsp::FFT> fft;
    std::array<std::vector<juce::dsp::Complex<float>>, 2> ring;    // left and right
    std::vector<juce::dsp::Complex<float>> in, out;
    std::vector<float> window;
    std::vector<Powers> total;
    std::array<std::pair<double, double>, kBands> edges;   // in FFT lines
    size_t position = 0;
    int untilNext = 0, silentFor = 0;
    double hopSeconds = 0, scale = 0, forgetting = 0;
};

class LiveMeter
{
public:
    void prepare (double sampleRate);
    // Two channels each. The voice comes as it is before the plug-in's gain, so that a new gain shows at once.
    void add (const float* const* voice, const float* const* beat, int numSamples, const float* const* before = nullptr);

    void read (Live&, float gainDb) const;
    bool yourTone (Curve&, float gainDb) const;

private:
    PowerMeter power, above;                            // above: without the deep bass, for the voice over the beat, which is compared between songs
    ToneMeter tone, untouched;
    std::deque<Powers> hops, hopsAbove;                 // the last 400 ms
    std::deque<float> peaks;                            // one per hop, the last 2 s
    std::deque<Powers> recent, recentAbove;             // blocks: the last 3 s, the last minute
    std::deque<Powers> sung;                            // the last 10 s of singing, wherever it was
    bool evenHop = false, evenHopAbove = false, singing = false;
};
}
