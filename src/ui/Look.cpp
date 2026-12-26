#include "Look.h"

#if __has_include ("BinaryData.h")
 #include "BinaryData.h"
 #define VL_HAS_FONT 1
#endif

#if JUCE_WINDOWS
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
#endif

namespace vl::ui
{
using juce::Colour;
using juce::roundToInt;

#if VL_HAS_FONT
struct Fonts : juce::DeletedAtShutdown                      // not plain statics: they would outlive JUCE when the host unloads the plug-in
{
    ~Fonts() override { clearSingletonInstance(); }
    const juce::Typeface::Ptr regular  = juce::Typeface::createSystemTypefaceFor (BinaryData::IBMPlexSansRegular_ttf,  (size_t) BinaryData::IBMPlexSansRegular_ttfSize);
    const juce::Typeface::Ptr semiBold = juce::Typeface::createSystemTypefaceFor (BinaryData::IBMPlexSansSemiBold_ttf, (size_t) BinaryData::IBMPlexSansSemiBold_ttfSize);
    JUCE_DECLARE_SINGLETON_INLINE (Fonts, false)
};
#endif

juce::Font font (float size, bool bold)
{
   #if VL_HAS_FONT
    auto* fonts = Fonts::getInstance();
    return juce::Font (juce::FontOptions (bold ? fonts->semiBold : fonts->regular).withPointHeight (size));
   #else
    return juce::Font (juce::FontOptions().withName ("Segoe UI").withStyle (bold ? "Semibold" : "Regular").withPointHeight (size));
   #endif
}

juce::String utf8 (const char* s)     { return juce::String (juce::CharPointer_UTF8 (s)); }

bool calm()
{
   #if JUCE_WINDOWS
    BOOL animations = TRUE;
    return pretendCalm || (SystemParametersInfoW (SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) && ! animations);
   #else
    return pretendCalm;
   #endif
}

// The mark: the split image of an old camera's focusing screen.
void paintName (juce::Graphics& g, float u)
{
    const juce::Point<float> c (43.0f * u, 26.0f * u);
    const auto r = 10.0f * u;
    g.setColour (colour::blue400);
    g.drawEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (c), 1.5f * u);
    g.setColour (colour::ink);
    g.fillRect (juce::Rectangle<float> (c.x - r * 0.82f, c.y + 1.5f * u, r * 0.82f, 2.2f * u));
    g.setColour (colour::blue300);
    g.fillRect (juce::Rectangle<float> (c.x, c.y - 3.0f * u, r * 0.82f, 2.2f * u));

    g.setColour (colour::ink);
    g.setFont (font (15.0f * u, true));
    g.drawText ("VocalLens", juce::Rectangle<float> (62.0f * u, 14.0f * u, 100.0f * u, 24.0f * u), juce::Justification::centredLeft, false);
}

//==============================================================================
Text::Text (float s, bool b, Colour c, juce::Justification j) : size (s), bold (b), colour (c), place (j)
{
    setInterceptsMouseClicks (false, false);
}

bool Text::set (const juce::String& w)
{
    if (w == words)
        return false;

    words = w;
    setTitle (w);
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
    repaint();
    return true;
}

juce::TextLayout Text::layoutFor (int width) const
{
    juce::AttributedString s;
    s.append (words, font (size * u, bold), colour);
    s.setJustification (place.getOnlyHorizontalFlags());
    s.setLineSpacing (size * u * (bold ? 0.0f : 0.12f));
    juce::TextLayout layout;
    layout.createLayout (s, (float) width);

    // Even lines: the narrowest width that needs no extra line. (JUCE's own balancing keeps the least even split when none is nearly even.)
    if (const auto lines = layout.getNumLines(); lines > 1 && place.testFlags (juce::Justification::left))
    {
        auto tooNarrow = (float) width * 0.4f, enough = (float) width;
        while (enough - tooNarrow > 4.0f)
        {
            const auto middle = (enough + tooNarrow) * 0.5f;
            juce::TextLayout attempt;
            attempt.createLayout (s, middle);
            if (attempt.getNumLines() > lines) { tooNarrow = middle; continue; }
            enough = middle;
            layout = std::move (attempt);
        }
    }
    return layout;
}

int Text::heightFor (int width) const   { return words.isEmpty() ? 0 : juce::roundToInt (std::ceil (layoutFor (width).getHeight())); }
int Text::widthOf() const               { return juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (font (size * u, bold), words))) + 1; }

bool Text::fits() const
{
    if (words.isEmpty())
        return true;

    const auto layout = layoutFor (getWidth());
    for (const auto& line : layout)
        if (line.getLineBoundsX().getEnd() > (float) getWidth() + 1.0f)
            return false;

    return heightFor (getWidth()) <= getHeight();
}

void Text::paint (juce::Graphics& g)
{
    const auto layout = layoutFor (getWidth());
    const auto area = getLocalBounds().toFloat();
    const auto y = place.testFlags (juce::Justification::verticallyCentred) ? (area.getHeight() - layout.getHeight()) * 0.5f : 0.0f;
    layout.draw (g, area.withTop (y));
}

std::unique_ptr<juce::AccessibilityHandler> Text::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
}

//==============================================================================
void Ring::gained (juce::Component::FocusChangeType cause)
{
    on = cause == juce::Component::focusChangedByTabKey || (cause == juce::Component::focusChangedDirectly && keyboard);
}

void Ring::paint (juce::Graphics& g, juce::Component& c, float corner) const
{
    if (! on || ! c.hasKeyboardFocus (true))
        return;

    g.setColour (colour::ink);
    g.drawRoundedRectangle (c.getLocalBounds().toFloat().reduced (1.0f), corner + 3.0f, 2.0f);
}

//==============================================================================
Button::Button (const juce::String& text, Kind k) : juce::Button (text), kind (k)     { setButtonText (text); setTitle (text); }

void Button::setKind (Kind k)       { if (k != kind) { kind = k; repaint(); } }
void Button::setIcon (Icon i)       { if (i != icon) { icon = i; repaint(); } }
bool Button::setNote (const juce::String& n)
{
    if (n == note)
        return false;
    note = n;
    setDescription (n);
    repaint();
    return true;
}

float Button::textSize() const      { return (kind == Kind::main ? 15.0f : 14.0f) * u; }

int Button::widthFor() const
{
    if (getButtonText().isEmpty()) return roundToInt (34.0f * u);           // an icon alone
    const auto words = juce::GlyphArrangement::getStringWidth (font (textSize(), true), getButtonText());
    return roundToInt (std::ceil (words + (kind == Kind::quiet ? 20.0f : 36.0f) * u + (icon == Icon::none ? 0.0f : 20.0f * u)));
}

bool Button::fits() const
{
    if (shortens) return getWidth() - 2 * kRing >= roundToInt (60.0f * u);
    return kind == Kind::side ? getWidth() >= 150 && getHeight() >= 90 : getWidth() - 2 * kRing >= widthFor();
}

bool Button::keyPressed (const juce::KeyPress& key)
{
    Ring::keyboard = true;
    if (key != juce::KeyPress::returnKey && key != juce::KeyPress::spaceKey)
        return false;
    if (isEnabled() && onClick)
        onClick();
    return true;
}

void Button::mouseDown (const juce::MouseEvent& e)      { Ring::keyboard = false; juce::Button::mouseDown (e); }
void Button::focusGained (FocusChangeType cause)        { ring.gained (cause); juce::Button::focusGained (cause); }

void Button::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto area = getLocalBounds().toFloat().reduced ((float) kRing);
    const auto corner = 6.0f * u;
    const bool chosen = getToggleState(), live = isEnabled();
    auto ink = colour::ink;

    if (kind == Kind::main)
    {
        g.setColour (! live ? colour::raised : down ? Colour (0xff2450d6) : over ? Colour (0xff3f6cf5) : colour::blue500);
        g.fillRoundedRectangle (area, corner);
        ink = live ? juce::Colours::white : colour::ink3;
    }
    else if (kind == Kind::quiet)
    {
        if (live && (over || down || chosen))
        {
            g.setColour (chosen ? colour::blue900 : colour::raised);
            g.fillRoundedRectangle (area, corner);
        }
        ink = ! live ? colour::edge : over || chosen ? colour::ink : colour::ink2;
    }
    else
    {
        g.setColour (chosen ? colour::blue900 : over && live ? colour::raised : colour::surface.withAlpha (0.86f));
        g.fillRoundedRectangle (area, corner);
        g.setColour (chosen ? colour::blue400 : live ? colour::edge : colour::line);
        g.drawRoundedRectangle (area.reduced (chosen ? 1.0f : 0.5f), corner, chosen ? 2.0f : 1.0f);
        ink = live ? colour::ink : colour::ink3;
    }

    g.setColour (ink);
    if (kind == Kind::side)
    {
        const auto letter = juce::jmin (72.0f * u, area.getHeight() * 0.45f);
        auto words = area.withSizeKeepingCentre (area.getWidth(), letter * 1.25f + 24.0f * u);
        g.setFont (font (letter, true));
        g.drawText (getButtonText(), words.removeFromTop (letter * 1.25f), juce::Justification::centred, false);
        g.setFont (font (14.0f * u, chosen));
        g.setColour (chosen ? colour::blue300 : colour::ink2);
        g.drawText (note, words, juce::Justification::centred, false);
    }
    else
    {
        auto words = area;
        const auto f = font (textSize(), true);
        if (icon != Icon::none)
        {
            const bool alone = getButtonText().isEmpty();
            const auto wide = juce::GlyphArrangement::getStringWidth (f, getButtonText()) + 20.0f * u;
            words = area.withSizeKeepingCentre (wide + 1.0f, area.getHeight());
            const auto box = (alone ? area : words.removeFromLeft (20.0f * u).translated (-4.0f * u, 0)).withSizeKeepingCentre (12.0f * u, 12.0f * u);
            const auto at = [&box] (float x, float y) { return box.getRelativePoint (x, y); };
            juce::Path p;
            if (icon == Icon::play)      p.addTriangle (box.getTopLeft(), box.getBottomLeft(), { box.getRight(), box.getCentreY() });
            else if (icon == Icon::stop) p.addRoundedRectangle (box.reduced (0.5f * u), 1.5f * u);
            else if (icon == Icon::warn)
            {
                p.addTriangle (at (0.5f, 0), at (1, 1), at (0, 1));
                g.setColour (colour::warn);
            }
            else
            {
                juce::Path line;
                if (icon == Icon::before || icon == Icon::after) { line.startNewSubPath (at (0.65f, 0.08f)); line.lineTo (at (0.25f, 0.5f)); line.lineTo (at (0.65f, 0.92f)); }
                else                                                // an arrow that bends back
                {
                    line.startNewSubPath (at (0.32f, 0.0f)); line.lineTo (at (0.0f, 0.32f)); line.lineTo (at (0.32f, 0.64f));
                    line.startNewSubPath (at (0.0f, 0.32f)); line.lineTo (at (0.66f, 0.32f)); line.cubicTo (at (1.1f, 0.32f), at (1.1f, 0.98f), at (0.66f, 0.98f)); line.lineTo (at (0.4f, 0.98f));
                }
                if (icon == Icon::redo || icon == Icon::after) line.applyTransform (juce::AffineTransform::scale (-1, 1, box.getCentreX(), 0));
                juce::PathStrokeType (1.8f * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, line);
            }
            g.fillPath (p);
            g.setColour (ink);
        }
        g.setFont (f);
        g.drawText (getButtonText(), shortens ? words.reduced (8.0f * u, 0) : words, juce::Justification::centred, shortens);
    }

    ring.paint (g, *this, corner);
}

//==============================================================================
int Fader::Look::getSliderThumbRadius (juce::Slider& s)
{
    auto& f = static_cast<Fader&> (s);
    return kRing + roundToInt ((f.big ? 36.0f : 8.0f) * f.u);
}

Fader::Fader (bool isBig) : juce::Slider (LinearHorizontal, NoTextBox), big (isBig)
{
    setLookAndFeel (&look);
    setWantsKeyboardFocus (true);
}

Fader::~Fader()                                     { setLookAndFeel (nullptr); }

bool Fader::keyPressed (const juce::KeyPress& key)
{
    Ring::keyboard = true;
    ring.on = true;
    repaint();

    const auto page = getInterval() * (big ? 6 : 10);
    if (key == juce::KeyPress::pageUpKey)   { setValue (getValue() + page, juce::sendNotificationSync); return true; }
    if (key == juce::KeyPress::pageDownKey) { setValue (getValue() - page, juce::sendNotificationSync); return true; }
    return juce::Slider::keyPressed (key);
}

void Fader::mouseDown (const juce::MouseEvent& e)   { Ring::keyboard = false; ring.on = false; juce::Slider::mouseDown (e); }
void Fader::focusGained (FocusChangeType cause)     { ring.gained (cause); repaint(); }
void Fader::focusLost (FocusChangeType)             { repaint(); }

void Fader::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced ((float) kRing);
    const auto x = getPositionOfValue (getValue());
    const auto centre = area.getCentreY();
    const bool live = isEnabled(), held = isMouseButtonDown(), over = isMouseOver();

    if (big)
    {
        // The same everywhere along its length on purpose: nothing here may tell where the voice is.
        const auto corner = area.getHeight() * 0.5f;
        g.setColour (colour::surface);
        g.fillRoundedRectangle (area, corner);
        const auto r = 32.0f * u;
        if (live)                                           // the handle is a light: it shines on the track around it, wherever it is
        {
            juce::Graphics::ScopedSaveState state (g);
            juce::Path track;
            track.addRoundedRectangle (area, corner);
            g.reduceClipRegion (track);
            juce::ColourGradient shine (colour::blue500.withAlpha (held ? 0.62f : 0.48f), x, centre, colour::blue500.withAlpha (0.0f), x + 4.2f * r, centre, true);
            shine.addColour (0.5, colour::blue500.withAlpha (held ? 0.20f : 0.14f));
            g.setGradientFill (shine);
            g.fillRect (area);
        }
        g.setColour (live ? colour::edge : colour::line);
        g.drawRoundedRectangle (area.reduced (0.5f), corner, 1.0f);

        const auto disc = juce::Rectangle<float> (2 * r, 2 * r).withCentre ({ x, centre });
        if (live)
        {
            juce::ColourGradient face (over || held ? colour::ink : Colour (0xffd5e2ff), x, centre, juce::Colours::white, x + r, centre, true);
            face.addColour (0.62, over || held ? colour::ink : Colour (0xffdfe9ff));
            g.setGradientFill (face);
        }
        else
            g.setColour (colour::raised);
        g.fillEllipse (disc);
        ring.paint (g, *this, corner);
        return;
    }

    const auto r = 7.0f * u;
    const auto track = juce::Rectangle<float> (area.getX() + 8.0f * u, centre - 1.5f, area.getWidth() - 16.0f * u, 3.0f);
    const auto zero = getPositionOfValue (0.0);
    g.setColour (colour::edge);
    g.fillRoundedRectangle (track, 1.5f);
    g.fillRect (juce::Rectangle<float> (1.5f, 12.0f * u).withCentre ({ zero, centre }));
    g.setColour (colour::blue400);
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (zero, x), centre - 1.5f, juce::jmax (zero, x), centre + 1.5f));
    g.setColour (over || held ? colour::ink : Colour (0xffe4eeff));
    g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre ({ x, centre }));
    ring.paint (g, *this, 6.0f);
}
}
