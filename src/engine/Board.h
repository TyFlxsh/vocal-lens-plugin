#pragma once
// Everything about the voice chain that is not sound: its parameters, undo, A and B, presets, and learning how loud things arrive.

#include "../Studio.h"
#include "Chain.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <deque>

namespace vl
{
class Board : public Studio
{
public:
    Board (juce::AudioProcessor&, const Chain&);

    Settings read() const noexcept;                             // any thread
    Hearing hearing() const noexcept                            { return heard; }

    void prepare (double sampleRate);                           // these three: under the processor's lock
    void add (const float* const* voice, const float* const* beat, int numSamples);
    juce::var toVar();
    void fromVar (const juce::var&);                            // message thread, without the lock. Anything missing goes to neutral

    StudioLive studio() override;
    float value (Control) const override;
    void  beginMove (Control) override;
    void  setValue (Control, float) override;
    void  endMove (Control) override;
    void  hearAs (Hearing) override;
    void  learn (bool start) override;
    void  undoMove() override;
    void  redoMove() override;
    void  chooseSide (char) override;
    void  copySide() override;
    std::vector<PresetInfo> presets() override;
    void  loadPreset (int) override;
    void  savePreset (const juce::String&) override;

    // Set by the processor: the plug-ins behind the tools, with their settings and what was learned. A preset of yours carries them
    std::function<juce::var()> guests;
    std::function<void (const juce::var&)> bring;

    static juce::File presetFolder();
    static inline juce::File presetFolderForTests;

private:
    struct Step { Settings set; juce::var guests; };            // guests: only where they were changed as well
    struct History { std::vector<Step> before, after; };
    Step stepBack (const Step&);                                // goes there, and says how to come back
    static bool equal (const Settings&, const Settings&);
    void remember (const Settings&, const juce::var& guestsBefore = {});
    void apply (const Settings&);                               // only what is part of the sound
    Settings fromObject (const juce::var&) const;
    static juce::var toObject (const Settings&, bool all);

    const Chain& chain;
    std::array<juce::RangedAudioParameter*, kControls> knobs {};    // the processor owns them
    std::atomic<Hearing> heard { Hearing::result };

    // message thread
    std::array<History, 2> history;
    Settings other = neutral(), atStart {}, chosen {};
    char side = 'A';
    juce::String presetName, problem;
    std::vector<juce::File> files;
    juce::CriticalSection own;                                  // for what the host's threads may read while saving: other, side, presetName

    // helper thread writes, message thread reads
    juce::CriticalSection ears;
    PowerMeter meter;
    std::deque<Powers> hops, recent, sung;
    bool even = false;
    std::atomic<bool> learning { false }, learned { false };
    double rate = 0;
};
}
