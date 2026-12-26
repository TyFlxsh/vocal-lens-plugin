#include "Window.h"

namespace vl
{
Window::Window (Coach& c, Studio& s) : coach (c), coachView (c), studioView (c, s)
{
    coachView.headerRoom = studioView.headerRoom = 325;
    addChildComponent (coachView);
    addChildComponent (studioView);
    addAndMakeVisible (toStudio);
    addAndMakeVisible (toCheck);
    toStudio.onClick = [this] { show (Page::studio); };
    toCheck.onClick  = [this] { show (Page::check); };
    studioView.toCheck = toCheck.onClick;
    setSize (1000, 640);
    show (coach.check().step == Step::live ? Page::studio : Page::check);
    startTimerHz (15);
}

void Window::show (Page p)
{
    page = p;
    studioView.setVisible (p == Page::studio);
    coachView.setVisible (p == Page::check);
    toStudio.setToggleState (p == Page::studio, juce::dontSendNotification);
    toCheck.setToggleState (p == Page::check, juce::dontSendNotification);
}

void Window::timerCallback()
{
    if (! isShowing()) return;
    const bool free = coach.check().step == Step::live;
    if (free == toStudio.isVisible()) return;
    toStudio.setVisible (free);
    toCheck.setVisible (free);
}

void Window::resized()
{
    coachView.setBounds (getLocalBounds());
    studioView.setBounds (getLocalBounds());
    const auto fit = juce::jmin ((float) getWidth() / 1000.0f, (float) getHeight() / 640.0f);
    const auto u = fit > 1.0f ? 1.0f + 0.6f * (fit - 1.0f) : 1.0f;
    auto row = juce::Rectangle<int> (juce::roundToInt (165 * u), 0, juce::roundToInt (160 * u), juce::roundToInt (52 * u));
    for (auto* b : { &toStudio, &toCheck })
    {
        b->u = u;
        b->place (row.removeFromLeft (b->widthFor()).withSizeKeepingCentre (b->widthFor(), juce::roundToInt (32 * u)));
        row.removeFromLeft (juce::roundToInt (4 * u));
    }
}
}
