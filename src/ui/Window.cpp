#include "Window.h"

namespace vl
{
Window::Window (Coach& c, Studio& s, Picker& p) : coach (c), coachView (c), studioView (c, s, p)
{
    addChildComponent (coachView);
    addChildComponent (studioView);
    addAndMakeVisible (toStudio);
    addAndMakeVisible (toCheck);
    toStudio.onClick = [this] { show (Page::studio); };
    toCheck.onClick  = [this] { show (Page::check); };
    studioView.toCheck = toCheck.onClick;
    coachView.tabs = studioView.tabs = { &toStudio, &toCheck };
    setSize (1120, 700);
    show (coach.check().step == Step::live ? Page::studio : Page::check);
    startTimerHz (15);
}

void Window::show (Page p)
{
    page = p;
    toStudio.setToggleState (p == Page::studio, juce::dontSendNotification);
    toCheck.setToggleState (p == Page::check, juce::dontSendNotification);
    studioView.setVisible (p == Page::studio);
    coachView.setVisible (p == Page::check);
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
    const ui::Place place (getLocalBounds());
    toStudio.place (place.box (160, 20, 52, 30));
    toCheck.place (place.box (226, 20, 48, 30));
}
}
