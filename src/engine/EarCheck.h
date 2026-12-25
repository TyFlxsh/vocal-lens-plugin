#pragma once
// The ear check without threads or a host: what was recorded, which parts to use, the hidden slider, the blind rounds, the outcome.
// The rules are those of Core's pipeline/ear_check.py and the build brief.

#include "../Coach.h"
#include "Loudness.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <limits>
#include <memory>

namespace vl
{
struct Stretch { int first = 0, last = 0; };                    // hops of 50 ms
constexpr auto kNowhere = std::numeric_limits<juce::int64>::min();      // the host does not say where in the song it is

class Recording                                                 // the last 90 s of voice and beat, as they came in
{
public:
    Recording (double sampleRate, int channels);                // throws std::bad_alloc

    void write (const float* const* voice, const float* const* beat, int numSamples) noexcept;     // audio thread
    // Audio thread. What follows does not belong to what came before: it is from this place in the song (in samples). The cut may lie up to `unsure` samples back
    void markCut (juce::int64 songAt, int unsure) noexcept;

    void measure();                                             // everything else is called under the engine's lock
    std::vector<Stretch> parts (bool anyWillDo = false) const;
    std::shared_ptr<struct Part> cut (Stretch, double voiceGain) const;

    const double sampleRate;
    const int    channels;
    float sungSeconds = 0;                                      // voice and beat sounding together
    bool  canFinish = false, voiceHeard = false, beatHeard = false, sameSound = false;

private:
    static constexpr int kHops = 1800, kUsable = 1760;          // the oldest 2 s may be written over while they are read
    static constexpr int kCuts = 512;                           // more than 90 s can hold: a loop is longer than 0.2 s
    struct Cut { std::atomic<juce::int64> at { 0 }, songAt { kNowhere }; std::atomic<int> unsure { 0 }; };

    const int hop, size;
    juce::AudioBuffer<float> ring;                              // voice, then beat
    std::atomic<juce::int64> written { 0 };
    std::atomic<bool> full { false };
    std::array<Cut, kCuts> cuts;
    std::atomic<int> numCuts { 0 };

    PowerMeter meter;
    std::vector<Powers> hops;                                   // the last kUsable
    juce::int64 measured = 0;                                   // hops so far, so hops.back() is number measured - 1
};

struct Part                                                     // one piece of the song, played in a loop
{
    double sampleRate = 0;
    int    channels = 2, length = 0;
    juce::AudioBuffer<float> sound;                             // voice, then beat
    std::vector<Powers> power;                                  // per 400 ms
    double now = 0, lowest = 0, highest = 0;                    // levels in LU. The last two: how far a check may go
    double peakAt (double voiceGain) const;                     // the highest sample of the mix, or a little more, never less

    void prepare();                                             // fills in everything below `sound`
private:
    std::vector<double> gains, peaks;
};

struct Sound                                                    // what the audio thread plays
{
    std::shared_ptr<const Part> part;
    float voice = 0, beat = 0;                                  // gains
    char  side = 'A';
};

class EarCheck
{
public:
    EarCheck (std::vector<std::shared_ptr<const Part>>, juce::Random&);

    bool   comparing() const       { return duel >= 0; }
    int    round() const           { return comparing() ? duel + 1 : at + 1; }
    int    rounds() const          { return comparing() ? (int) duels.size() : (int) settings.size(); }
    float  slider() const          { return settings[(size_t) at].slider; }
    bool   moved() const           { return settings[(size_t) at].moved; }
    double sampleRate() const      { return parts.front()->sampleRate; }
    bool   loudEnough() const;                                  // false: a click far above the rest would press everything down

    void setSlider (float position);
    bool keep();                                                // true: the check is over, see result()
    bool answer (char side);                                    // the same
    void undo();
    Result result() const;
    std::shared_ptr<Sound> sound (char side) const;             // what to play now

private:
    struct Setting { int part; double middle; float start; float slider; bool moved; };
    struct Duel    { int part; char check; char answer; };

    double level (const Setting&) const;
    double change() const;

    juce::Random& random;
    std::vector<std::shared_ptr<const Part>> parts;
    std::vector<Setting> settings;
    std::vector<Duel> duels;
    int at = 0, duel = -1;
    double limit = 0, target = 0;                               // LUFS: where the loudest sample of any setting reaches -1 dBFS, and what is played, the same wherever the slider is
};
}
