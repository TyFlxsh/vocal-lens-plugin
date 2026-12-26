#pragma once
// The plug-ins on this computer, found once and remembered. Shared by all copies of VocalLens.

#include "../Picker.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace vl
{
class PlugInList : private juce::Thread
{
public:
    PlugInList();
    ~PlugInList() override;
    void look (bool again = false);
    Picker::Looking looking() const;
    std::vector<PlugIn> found (Role) const;
    bool find (const juce::String& id, juce::PluginDescription&) const;
    static bool fits (const juce::PluginDescription&, Role);
    static juce::String nameOf (const juce::PluginDescription&);        // as people say it: "1176 FET" and not "UADx 1176 FET Compressor". The maker stands beside it
    static inline juce::File fileForTests, scannerForTests;

private:
    struct Item { juce::String file; juce::int64 changed = 0; std::vector<juce::PluginDescription> holds; bool failed = false; };
    void run() override;
    void load();
    void save() const;                                          // under the lock
    static juce::File store();
    static juce::File scanner();
    juce::CriticalSection lock;
    std::vector<Item> items;
    std::atomic<int> done { 0 }, all { 0 };
    std::atomic<bool> retry { false };
};
}
