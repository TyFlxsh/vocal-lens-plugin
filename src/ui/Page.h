#pragma once
// What the two pages share: the stage they stand on, one clock, and the dressing of every control in the colours of the moment.

#include "Stage.h"

namespace vl::ui
{
class Page : public juce::Component, private juce::Timer
{
public:
    Page();
    std::vector<Button*> tabs;                              // the window's own, dressed and moved along with the rest
    void paint (juce::Graphics&) final;
    void resized() override;
    void visibilityChanged() override                       { if (isVisible()) { dress(); now(); } }
    const Skin& skin() const                                { return stripes.skin(); }

protected:
    virtual bool frame (float seconds) = 0;                 // moves everything on. True if there is something new to draw
    virtual void paintPage (juce::Graphics&) = 0;           // in design pixels
    virtual void layOut() = 0;
    void now();                                             // a hand is on a control: the next picture does not wait
    void dress();
    void put (juce::Component& c, float x, float y, float w, float h)       { c.setBounds (place.box (x, y, w, h)); }
    void put (Button& b, float x, float y, float w, float h)                { b.place (place.box (x, y, w, h)); }

    bool lively = false;                                    // frame() says so: this movement was started by a hand, and deserves every picture the screen can show
    Place place;
    Stripes stripes;
    Heights heights;

private:
    void timerCallback() override;                          // where the screen gives no beat of its own, and as long as the window is hidden
    void step (bool atOnce);
    juce::VBlankAttachment screen;
    double last = 0, cost = 0;                              // cost: seconds of this thread for one picture, on average. The DAW shares it
};
}
