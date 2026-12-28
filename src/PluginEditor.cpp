#include "PluginEditor.h"
#include "PluginProcessor.h"

#if VL_WITH_WINDOW
#if JUCE_WINDOWS
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
#endif

VocalLensEditor::VocalLensEditor (VocalLensProcessor& p) : AudioProcessorEditor (p), owner (p), view (p, p.studio(), p.picker())
{
    addAndMakeVisible (view);
    setResizable (true, true);
    setResizeLimits (1040, 650, 2000, 1250);
    getConstrainer()->setFixedAspectRatio (1.6);                // the page is one picture, 1280 by 800
    ready = true;                                               // the sizes set up to here are not the user's
    const auto wide = juce::jlimit (1040, 2000, owner.windowWidth.load());
    setSize (wide, juce::roundToInt ((float) wide / 1.6f));
    startTimerHz (4);
}

void VocalLensEditor::timerCallback()                           // a host may hide its window instead of closing it, and then nobody could stop the check
{
    owner.keepUp();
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
