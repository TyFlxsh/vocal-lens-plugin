#pragma once
#if VL_WITH_WINDOW
#include "PluginProcessor.h"
#include "ui/Window.h"

class VocalLensEditor : public juce::AudioProcessorEditor,      // holds the window and remembers its size
                        private juce::Timer
{
public:
    explicit VocalLensEditor (VocalLensProcessor&);
    ~VocalLensEditor() override;
    void resized() override;

private:
    void timerCallback() override;

    VocalLensProcessor& owner;
    vl::Window view;
    bool ready = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalLensEditor)
};
#endif
