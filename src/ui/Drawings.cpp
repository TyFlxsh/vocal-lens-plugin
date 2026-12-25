#include "Drawings.h"
#include "Say.h"

namespace vl::ui
{
Progress::Progress()
{
    setInterceptsMouseClicks (false, false);
    setTitle ("Seconds of singing heard");
}

void Progress::set (float s, float n)
{
    s = juce::jmin (s, n);
    if (std::abs (s - seconds) < 0.05f && juce::approximatelyEqual (n, needed))
        return;
    seconds = s;
    needed = n;
    repaint();
}

int Progress::widthFor() const          { return juce::roundToInt ((float) juce::jlimit (1, 40, juce::roundToInt (needed)) * 16.0f * u); }

void Progress::paint (juce::Graphics& g)
{
    const int n = juce::jlimit (1, 40, juce::roundToInt (needed));
    const auto each = needed / (float) n;
    for (int i = 0; i < n; ++i)
    {
        const auto lit = juce::jlimit (0.0f, 1.0f, seconds / each - (float) i);
        const juce::Point<float> centre (((float) i + 0.5f) * 16.0f * u, (float) getHeight() * 0.5f);
        const auto r = (4.0f + (1.0f - lit) * 1.0f) * u;
        const auto spot = juce::Rectangle<float> (2 * r, 2 * r).withCentre (centre);
        g.setColour (colour::edge.withAlpha (1.0f - lit));
        g.drawEllipse (spot, 1.2f * u);
        g.setColour (colour::ink.withAlpha (lit));
        g.fillEllipse (spot);
    }
}

//==============================================================================
SettingsLine::SettingsLine()
{
    setInterceptsMouseClicks (false, false);
    setTitle ("Your settings against your mix now");
}

void SettingsLine::set (const Result& r)
{
    if (r.parts == result.parts && r.steady == result.steady && juce::approximatelyEqual (r.changeDb, result.changeDb))
        return;
    result = r;
    repaint();
}

void SettingsLine::paint (juce::Graphics& g)
{
    float low = 0, high = 0;
    for (const auto& p : result.parts)
    {
        low  = juce::jmin (low, p[0], p[1]);
        high = juce::jmax (high, p[0], p[1]);
    }
    // Usually the mix now is in the middle. A raw voice can be 19 dB away from its setting: then the side with nothing on it gives its room away.
    const auto air = juce::jmax (2.0f, (high - low) * 0.1f);
    const auto from = juce::jmin (low - air,  high > 6.0f ? -3.0f : -6.0f), to = juce::jmax (high + air, low < -6.0f ? 3.0f : 6.0f);

    const auto w = (float) getWidth(), mid = (float) getHeight() * 0.5f;
    const auto side = result.parts.size() > 1 ? 104.0f * u : 0.0f;                  // room for "First part"
    const auto x = [&] (float db) { return side + (w - side) * (db - from) / (to - from); };
    const auto lane = 22.0f * u;

    g.setColour (colour::edge);
    g.drawLine (side, mid, w, mid, 1.0f);
    g.setColour (colour::ink3);
    g.setFont (font (12.0f * u));
    const juce::Rectangle<float> ends (side, mid + 4.0f * u, w - side, 16.0f * u);
    g.drawText ("quieter", ends, juce::Justification::centredLeft, false);
    g.drawText ("louder", ends, juce::Justification::centredRight, false);

    // The mix now.
    g.setColour (colour::ink2);
    const float dots[] { 2.0f * u, 4.0f * u };
    g.drawDashedLine ({ x (0), mid - 46.0f * u, x (0), mid + 46.0f * u }, dots, 2, 1.5f * u);

    // Each pair: a band from one setting to the other, sharp ends, so a wide band reads as unsure.
    for (size_t i = 0; i < result.parts.size(); ++i)
    {
        const auto y = result.parts.size() == 1 ? mid : mid + (i == 0 ? -lane : lane);
        const auto a = x (juce::jmin (result.parts[i][0], result.parts[i][1])), b = x (juce::jmax (result.parts[i][0], result.parts[i][1]));
        const auto r = 5.0f * u;
        g.setColour (colour::blue500.withAlpha (0.45f));
        g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (a - r, y - r, b + r, y + r), r);
        g.setColour (colour::ink);
        for (const auto v : result.parts[i])
            g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre ({ x (v), y }));
        if (side > 0)
        {
            g.setColour (colour::ink2);
            g.setFont (font (13.0f * u));
            g.drawText (i == 0 ? "First part" : "Second part", juce::Rectangle<float> (0, y - 10.0f * u, side - 12.0f * u, 20.0f * u), juce::Justification::centredLeft, false);
        }
    }

    g.setFont (font (13.0f * u, true));
    const auto label = [&] (const juce::String& s, float at, float y)
    {
        const auto wide = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), s) + 4.0f;
        g.drawText (s, juce::Rectangle<float> (juce::jlimit (0.0f, w - wide, at - wide * 0.5f), y, wide, 18.0f * u), juce::Justification::centred, false);
    };
    g.setColour (colour::ink2);
    label ("Your mix now", x (0), mid - 66.0f * u);
    if (std::abs (result.changeDb) >= 0.5f)
    {
        g.setColour (colour::blue400);
        g.drawLine (x (result.changeDb), mid - 46.0f * u, x (result.changeDb), mid + 46.0f * u, 2.0f * u);
        label ((oneSetting (result) ? "Your setting, " : "Middle of your settings, ") + signedDecibels (result.changeDb), x (result.changeDb), mid + 49.0f * u);
    }
}
}
