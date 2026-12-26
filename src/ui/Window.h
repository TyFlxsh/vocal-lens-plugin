#pragma once
// Holds the two pages: Studio, where the voice is worked on, and Check, where it is judged. While an ear check runs there is no way past it but its own.

#include "CoachView.h"
#include "StudioView.h"

namespace vl
{
class Window : public juce::Component, private juce::Timer
{
public:
    enum class Page { studio, check };

    Window (Coach&, Studio&, Picker&);
    void show (Page);
    juce::Component& shown()                { return page == Page::studio ? static_cast<juce::Component&> (studioView) : coachView; }
    void resized() override;

private:
    void timerCallback() override;

    Coach& coach;
    Page page = Page::studio;
    CoachView coachView;
    StudioView studioView;
    ui::Button toStudio { "Studio", ui::Button::Kind::quiet }, toCheck { "Check", ui::Button::Kind::quiet };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Window)
};
}
