#pragma once
// The plug-ins that stand in for VocalLens's own sound. VocalLens's controls keep their meaning: each guest is learned once (Bench),
// its controls follow VocalLens's, and what it cannot reach VocalLens adds itself.

#include "../Picker.h"
#include "Bench.h"
#include "Chain.h"
#include "Lend.h"
#include "PlugInList.h"

namespace vl
{
class Cast : public Picker, private juce::Timer, private juce::AsyncUpdater, private juce::Thread
{
public:
    explicit Cast (juce::AudioProcessor& owner);
    ~Cast() override;

    void prepare (double sampleRate);                           // not while sound runs
    juce::var toVar();
    void fromVar (const juce::var&);                            // loads at once on the message thread: an export may start right after it

    // Audio thread, in this order for each piece of at most kMost samples. No waiting, no memory
    static constexpr int kMost = 512;
    void before (float* const* voice, int channels, int numSamples, Settings&, Chain::Help&) noexcept;      // Settings: takes out what the guests do
    void rest (int numSamples) noexcept;                        // instead of the other two, when bypassed
    void after (float* const* voice, int channels, int numSamples, Chain&) noexcept;
    void wait (float* const* sounds, int count, int numSamples) noexcept;          // as late as the guests make the voice. Up to 8 sounds, always the same ones
    int  late() const noexcept                                  { return rig != nullptr ? rig->late : 0; }
    bool runs() const noexcept                                  { return rig != nullptr && ! fresh; }
    void fade (float* const* out, int channels, int numSamples) noexcept;          // to nothing and back, while guests are changed

    void look (bool again) override                             { list->look (again); }
    Looking looking() override                                  { return list->looking(); }
    std::vector<PlugIn> found (Role r) override                 { return list->found (r); }
    Place place (int seat) override;
    void choose (int seat, const juce::String& id) override;
    void openWindow (int seat) override;

    // Set by the processor: where one of VocalLens's controls stands, and how to turn it, as one step to undo
    std::function<float (Control)> dial;
    std::function<void (Control, float)> turn;

    void keepUp();                                              // message thread, now and then: the EQ follows a place or a steepness that was changed
    bool settled();                                             // nothing is being loaded, learned or changed: for the tests
    void put (int seat, std::unique_ptr<juce::AudioPluginInstance>);        // for the tests

private:
    struct Guest;
    struct Rig { std::array<std::shared_ptr<Guest>, kSeats> seat; int late = 0; };
    struct GuestWindow;
    struct Chair                                                // message thread
    {
        Place::State state = Place::State::own;
        juce::PluginDescription what;
        juce::MemoryBlock base;                                 // the plug-in's settings as the user left them
        std::shared_ptr<Guest> guest;
        juce::var learned;                                      // from the project
        juce::String problem;
        std::vector<float> atOpen;
        std::unique_ptr<GuestWindow> window;
    };

    void timerCallback() override;
    void handleAsyncUpdate() override;
    void run() override;                                        // learns
    void load (int seat);
    void seated (int seat, std::unique_ptr<juce::AudioPluginInstance>);
    void windowShut (int seat);
    void change();                                              // hands the audio thread the guests that are ready
    std::shared_ptr<Rig> wanted() const;
    void stopLearning();
    void take (Guest&) noexcept;
    void play (Guest&, float* const* x, int channels, int n, float in, float out, bool wants, float shows, const float* const* wetOnly) noexcept;
    void hold (Guest&, const Mapping&, size_t part, float at) noexcept;
    void ringOut (Guest&, int n) noexcept;
    Settings dials() const;

    juce::AudioProcessor& owner;
    juce::SharedResourcePointer<PlugInList> list;
    juce::VST3PluginFormat vst3;
    std::array<Chair, kSeats> chairs;
    Lend<Rig> rigs;
    double rate = 0;
    std::vector<int> job;                                       // seats whose guests the learning thread has to itself
    std::atomic<bool> stop { false }, jobDone { false };
    std::atomic<float> progress { 0 };
    std::atomic<bool> hush { false }, hushed { false };
    std::atomic<juce::uint32> lastPiece { 0 };
    juce::uint32 hushSince = 0, stillSince = 0;
    Settings seen {}, shape = neutral();                        // shape: what the learning thread learns for
    juce::CriticalSection saved; juce::var lastSaved, pending;  // for threads that are not the message thread

    // audio thread
    Rig* rig = nullptr;
    std::array<float, kControls> now {}, given {};              // given: how much of an EQ control the guest does. 0 while its place or steepness is not the one that was learned
    bool fresh = true;
    float hushGain = 1, voiceAt = -20, reverbEnv = 0, spaceLoud = 0, rideNow = 0, essNow = 0;
    juce::AudioBuffer<float> line, sent; int lineAt = 0;        // waiting sounds
    Chain::Sides opening;                                       // of the voice in front of the plug-in that opens it
    struct Loud { std::array<KWeight, 2> ear; double power = 0; };
    std::array<Loud, 4> loud;                                   // the voice as it came, after the guests, after the chain, after the reverb
    bool sings = false; float weight = 0;
    void measure (Loud&, const float* const*, int channels, int n) noexcept;
    Settings asked = neutral();

    JUCE_DECLARE_WEAK_REFERENCEABLE (Cast)
};
}
