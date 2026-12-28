#include "Page.h"

namespace vl::ui
{
Page::Page() : screen (this, [this] { step (false); })
{
    setOpaque (true);
    startTimerHz (30);
}

void Page::timerCallback()      { if (juce::Time::getMillisecondCounterHiRes() * 0.001 - last > 0.028) step (false); }
void Page::now()                { step (true); }

void Page::step (bool atOnce)
{
    if (! isShowing()) return;
    const auto time = juce::Time::getMillisecondCounterHiRes() * 0.001;
    // The song alone gets 30 pictures a second, a hand 60. Reduced motion, or a busy PC: fewer. The DAW needs this thread, too.
    const auto apart = calm() ? 0.09 : lively ? juce::jlimit (0.0125, 0.09, 2.0 * cost) : juce::jlimit (0.03, 0.09, 4.0 * cost);
    if (! atOnce && time - last < apart) return;
    const auto seconds = (float) juce::jlimit (0.0, 0.1, time - last);
    last = time;
    bool moved = frame (seconds), handled = false;
    for (auto* c : getChildren()) if (auto* s = dynamic_cast<Scaled*> (c); s != nullptr && c->isVisible()) handled = s->tick (seconds) || handled;
    for (auto* t : tabs) handled = t->tick (seconds) || handled;
    lively = lively || handled || atOnce;
    if (moved || handled) repaint();
}

void Page::dress()
{
    const auto each = [this] (Scaled& s) { s.u = place.u; s.skin = &stripes.skin(); };
    for (auto* c : getChildren()) if (auto* s = dynamic_cast<Scaled*> (c)) each (*s);
    if (isVisible()) for (auto* t : tabs) each (*t);        // they belong to both pages
}

void Page::resized()
{
    place = Place (getLocalBounds());
    dress();
    layOut();
}

void Page::paint (juce::Graphics& g)
{
    const auto started = juce::Time::getMillisecondCounterHiRes();
    {
        juce::Graphics::ScopedSaveState state (g);
        g.addTransform (place.onto);
        stripes.paint (g, place.seen);
        g.setColour (skin().ink);
        g.fillRect (place.seen.withTop (kFloor));
        g.setFont (font (19, 700));
        g.drawText ("VocalLens", juce::Rectangle<float> (40, 20, 110, 30), juce::Justification::centredLeft, false);
        g.setFont (font (13));
        g.drawText ("In development", juce::Rectangle<float> (40, 46, 110, 16), juce::Justification::centredLeft, false);
        paintPage (g);
    }
    cost += (0.001 * (juce::Time::getMillisecondCounterHiRes() - started) - cost) * 0.1;
}
}
