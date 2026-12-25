#pragma once
// Clear faults in a raw vocal: clipping, hiss, mains hum, and the same vocal already inside the beat.
// The rules and limits are those of Core's pipeline/faults.py, where they are explained; tests/golden_faults.json holds both together.
// Not `measured` means that the sound cannot answer the question. It is not "fine", and it is never a warning.

#include "../Coach.h"

namespace vl
{
struct Faults
{
    struct { bool measured = false, found = false; int flatTops = 0; } clipping;
    struct { bool measured = false, found = false; double dbfs = 0, underVoiceDb = 0; } noise;
    struct { bool measured = false, found = false; int mainsHz = 0, lines = 0; double underVoiceDb = 0; } hum;
    struct { bool measured = false, found = false; double match = 0, offsetMs = 0; bool bleed = false, separatorLeftover = false; } voiceInBeat;
};

Faults findFaults (const float* left, const float* right, const float* beat, int numSamples, double sampleRate);

// Keeps the last 30 seconds since the song was started, judges them again and again, and decides which warnings stand.
// Judging takes a good part of a second, so it has a thread of its own, one for all copies of the plug-in: the meters must not wait for it.
class FaultWatch : private juce::TimeSliceClient
{
public:
    FaultWatch()                                        { judges->addTimeSliceClient (this); }
    ~FaultWatch() override                              { judges->removeTimeSliceClient (this); }

    // Helper thread. Memory: 12 bytes per sample, so 17 MB at 48 kHz, taken when the song first plays, and about three times that while judging
    void add (const float* const* voice, const float* const* beat, int numSamples, double sampleRate);
    void tick (bool songPlays);                         // after every add: judges each 10 seconds of song, and once more when it stops

    bool judging() const                                { return waits; }
    std::vector<Warning> warnings() const               { const juce::ScopedLock sl (lock); return standing; }

private:
    struct Judges : juce::TimeSliceThread
    {
        Judges() : TimeSliceThread ("VocalLens faults") { startThread (Priority::low); }
        ~Judges() override                              { stopThread (-1); }
    };
    struct Window
    {
        std::array<std::vector<float>, 3> sound;        // voice left, voice right, beat
        double rate = 0;
        int    run = 0;                                 // counts the starts of the song
        size_t fresh = 0;                               // samples that no judgement has seen yet
    };
    struct Shown { Warning warning; int missed = 0, run = 0; };

    int  useTimeSlice() override;
    void judge (const Window&);

    // Helper thread
    Window last;                                        // a ring
    size_t position = 0, held = 0;
    bool   played = false;

    std::atomic<bool> waits { false };                  // true: `toJudge` belongs to the judging thread
    Window toJudge;
    std::vector<Shown> shown;                           // judging thread

    juce::CriticalSection lock;                         // only for this:
    std::vector<Warning> standing;
    juce::SharedResourcePointer<Judges> judges;
};
}
