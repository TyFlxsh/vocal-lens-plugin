#include "PluginEditor.h"
#include "PluginProcessor.h"

#if VL_WITH_WINDOW
#if JUCE_WINDOWS
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
#endif

VocalLensEditor::VocalLensEditor (VocalLensProcessor& p) : AudioProcessorEditor (p), owner (p), view (p, p.studio())
{
    addAndMakeVisible (view);
    setResizable (true, true);
    setResizeLimits (900, 560, 2000, 1280);
    ready = true;                                               // the sizes set up to here are not the user's
    setSize (juce::jmax (900, owner.windowWidth.load()), juce::jmax (560, owner.windowHeight.load()));
    startTimerHz (4);
}

void VocalLensEditor::timerCallback()                           // a host may hide its window instead of closing it, and then nobody could stop the check
{
   #if JUCE_WINDOWS
    if (auto* window = (HWND) getWindowHandle(); window != nullptr && ! IsWindowVisible (window)) owner.windowClosed();
   #endif
}

VocalLensEditor::~VocalLensEditor() { owner.windowClosed(); }

void VocalLensEditor::resized()
{
    view.setBounds (getLocalBounds());
    if (! ready) return;
    owner.windowWidth  = getWidth();
    owner.windowHeight = getHeight();
}

juce::AudioProcessorEditor* VocalLensProcessor::createEditor() { return new VocalLensEditor (*this); }
#else
juce::AudioProcessorEditor* VocalLensProcessor::createEditor() { return new juce::GenericAudioProcessorEditor (*this); }
#endif
