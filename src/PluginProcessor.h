#pragma once
// The plug-in: passes the voice on, listens, and plays the ear check. Implements the contract in Coach.h.

#include "Coach.h"
#include "engine/Board.h"
#include "engine/Cast.h"
#include "engine/EarCheck.h"
#include "engine/Faults.h"
#include "engine/Lend.h"
#include "engine/LiveMeter.h"
#include "engine/Wire.h"
#include <juce_audio_processors/juce_audio_processors.h>

struct Helper : juce::TimeSliceThread                           // one background thread for all copies of the plug-in in a project
{
    Helper() : TimeSliceThread ("VocalLens") { startThread(); }      // not a low priority: the window waits for `lock`, which this thread holds
    ~Helper() override                       { stopThread (-1); }

    std::atomic<const void*> plays { nullptr };                 // the copy whose check was started last
    vl::Wires wires;                                            // what every copy hears, for the others
};

class VocalLensProcessor : public juce::AudioProcessor,
                           public vl::Coach,
                           private juce::TimeSliceClient
{
public:
    VocalLensProcessor();
    ~VocalLensProcessor() override;

    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                             { return true; }
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    const juce::String getName() const override                 { return "VocalLens"; }
    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override                           { return false; }
    bool producesMidi() const override                          { return false; }
    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override                       {}
    const juce::String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const juce::String&) override  {}

    vl::Live      live() override;
    vl::Check     check() override;
    vl::Reference reference() override;
    void startListening() override;
    void finishListening() override;
    void cancel() override;
    void setSlider (float) override;
    void setPlaying (bool) override;
    void keep() override;
    void hear (char) override;
    void answer (char) override;
    void undo() override;
    void useResult (bool) override;
    void setGain (float) override;
    void want (float) override;
    void match (bool) override;
    void setFaders (std::optional<float> voice, std::optional<float> beat) override;
    void loadReference (const juce::File&) override;
    void clearReference() override;

    vl::Studio& studio()                                        { return board; }
    void keepUp()                                               { cast.keepUp(); }        // the window calls it a few times a second
    vl::Cast&   picker()                                        { return cast; }
    void windowClosed();                                        // the check pauses, because nobody could stop it any more
    std::atomic<int> windowWidth { 1120 }, windowHeight { 700 };
    juce::Random random;                                        // the tests give it a seed
    int waiting() const                                         { return fifo.getNumReady() + faults.judging(); }      // what the background threads still have to do: the tests run faster than a DAW and wait for them

private:
    struct Loader;

    // Audio thread
    void process (juce::AudioBuffer<float>&, bool bypassed) noexcept;
    void piece (float* const* out, int outs, const float* const* beat, int numSamples, bool bypassed) noexcept;
    void hearTransport (const juce::AudioBuffer<float>&, int channels) noexcept;
    void toMeters (const float* const* voice, const float* const* beat, const float* const* raw, int numSamples) noexcept;
    void listenAs (float* const* out, int outs, const float* const* raw, int numSamples) noexcept;
    bool sideIsBeat (const float* const* voice, const float* const* side, int numSamples) noexcept;     // false: the second input is silent, or carries this very voice

    vl::Chain chain;
    vl::Settings settings = vl::neutral();
    double bpm = 0;
    bool wasBypassed = false;
    juce::SmoothedValue<float> asBefore, asChange, asOne;              // how much of each is heard instead of the result
    juce::SmoothedValue<float> voiceGain, gate, loopVoice, loopBeat;   // gate: the voice as it comes in, 0 while the check plays
    const vl::Sound* playing = nullptr;
    int  position = 0, silentFor = 0;
    juce::int64 songAt = vl::kNowhere;                          // where in the song the next sample is
    int  lastLength = 0;                                        // of the block before
    bool transportKnown = false, wasRecording = false, pass = false, jumped = false;

    vl::Wire* wire = nullptr;                                   // ours. None: there are too many copies
    vl::WireListener others;
    juce::AudioBuffer<float> late;                              // voice and raw voice for the meters, as late as the other copies are heard
    int  lateAt = 0, sideSounds = 0;                            // sideSounds: for so many samples more the second input counts as a beat
    double sumVoice = 0, sumSide = 0, sumBoth = 0;

    // Between the threads, without locks
    std::atomic<double> rate { 0 };
    std::atomic<bool> songRuns { false }, bypassSeen { false }, bypassing { false }, checking { false }, byCopy { false };      // byCopy: the other side is heard through its own copy, not through the second input
    std::atomic<juce::uint32> lastBlock { 0 };
    std::array<std::atomic<int>, 2> heard {};                   // samples of A and B that really sounded
    juce::AbstractFifo fifo { 1 };
    juce::AudioBuffer<float> queue;                             // voice after the chain, beat, and the voice as it came in
    vl::Lend<vl::Recording> recording;
    vl::Lend<const vl::Sound> sound;

    // Everything below belongs to `lock`, which the audio thread never takes
    int  useTimeSlice() override;
    int  sinceLastBlock() const;                                // ms
    bool alive() const;                                         // the host is sending us blocks
    void publish();                                             // hands the audio thread what it should play now
    void backToLive (const juce::String& why);
    void setStep (vl::Step);
    float gainNow() const                                       { return level->get(); }

    mutable juce::CriticalSection lock;
    juce::AudioParameterFloat* level;
    vl::Cast  cast { *this };                                   // before the board: it hands out what the plug-ins do
    vl::Board board { *this, chain };                           // after `level` in time as well: a host lists parameters in the order they were added
    vl::LiveMeter meter;
    vl::FaultWatch faults;
    juce::uint32 lastSlice = 0, playSince = 0;
    vl::Step step = vl::Step::live;
    std::unique_ptr<vl::EarCheck> ear;
    juce::String problem;
    bool  wantsPlay = false, used = false;
    char  hearing = 'A';
    float gainBefore = 0, gainListened = 0;                     // before "use", and the one that the mix "now" was measured with
    std::optional<float> wanted, voiceFader, beatFader, beforeMatch;     // see Live. beforeMatch: the gain that Undo goes back to
    float matchedAt = 0;
    vl::Result result;
    vl::Reference song;
    int loadNumber = 0, stateNumber = 0;
    float stateGain = 0;                                        // the level that came with the project
    std::unique_ptr<Loader> loader;                             // message thread only

    juce::SharedResourcePointer<Helper> helper;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalLensProcessor)
};
