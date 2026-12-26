#include "Look.h"
#include "Glyphs.h"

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

namespace
{
    Skin world (std::array<juce::uint32, 9> c)
    {
        Skin s;
        for (size_t i = 0; i < 7; ++i) s.stripe[i] = Colour (0xff000000 | c[i]);
        s.ink = Colour (0xff000000 | c[7]); s.change = Colour (0xff000000 | c[8]);
        return s;
    }
}

const Skin& skinOf (int i)
{
    static const std::array<Skin, kWorlds> all {
        world ({ 0xffffff, 0xd4f6f3, 0x93e4e6, 0x4fc7e4, 0x38aedd, 0x7fd6ec, 0xc4f0ee, 0x06263f, 0xe8310f }),       // Clean
        world ({ 0xfff4e3, 0xffd6bc, 0xffae9c, 0xfb90a4, 0xec86bc, 0xf6abc4, 0xffdcd0, 0x3b0a2e, 0x0b49d8 }),       // Smooth
        world ({ 0xffffe6, 0xfaf27a, 0xe9e31f, 0xbbd72e, 0x86c94f, 0xc9e052, 0xf5f19a, 0x1b2a08, 0xd41174 }),       // De-ess
        world ({ 0xfff1d2, 0xffcb66, 0xff9e4f, 0xf47f62, 0x9db6ee, 0x7fa0e8, 0xb9cdf7, 0x0d1a4c, 0xc41e1e }),       // Ride
        world ({ 0xffeadf, 0xffc2a6, 0xff9b7c, 0xff7a60, 0xf7706c, 0xff8a6a, 0xff785c, 0x1c0406, 0x2a2bd8 }),       // Press
        world ({ 0xfffadc, 0xffe784, 0xffcb2e, 0xffa92b, 0xff8a5b, 0xffb23a, 0xffd23f, 0x15134a, 0xd0200c }),       // Tone
        world ({ 0xffeccb, 0xf9c08a, 0xee9a57, 0xe0834a, 0xe9a03c, 0xf2b65b, 0xf7cb84, 0x32100a, 0x1546b8 }),       // Warm
        world ({ 0xf0ffe8, 0xb2edbe, 0x62d3a6, 0xf9b0ce, 0xf586ba, 0xf8a8cb, 0xfcd0e0, 0x0f3029, 0xb8124f }),       // Uncover
        world ({ 0xfff2fb, 0xffcdee, 0xff9fdc, 0xf47fd0, 0xdd86ea, 0xf7a6de, 0xffd3f0, 0x33062f, 0x0a55c8 }),       // Wide
        world ({ 0xfbf4ff, 0xe0ccff, 0xc0a6ff, 0xa590fa, 0x92a8ff, 0xb0bcff, 0xd3ceff, 0x170b48, 0xc4175f }),       // Space
        world ({ 0xffffff, 0xffe27a, 0xffb84d, 0x8ed6c2, 0x5dbeb4, 0x9fddcb, 0xd8f1df, 0x0a2b33, 0xc22a10 }) };     // the beat
    return all[(size_t) juce::jlimit (0, kWorlds - 1, i)];
}

// Bahnschrift comes with Windows and its weight slides. Where it is missing, the two weights of IBM Plex Sans that travel with the plug-in stand in.
struct Fonts : juce::DeletedAtShutdown                      // not plain statics: they would outlive JUCE when the host unloads the plug-in
{
    ~Fonts() override { clearSingletonInstance(); }
    Fonts()
    {
        const auto plain = juce::Font (juce::FontOptions().withName ("Bahnschrift").withStyle ("Regular")).getTypefacePtr();
        const bool slides = plain != nullptr && plain->getName().startsWithIgnoreCase ("Bahnschrift");
        for (size_t i = 0; i < faces.size(); ++i)
        {
            if (const juce::FontVariableSetting weight { juce::FontFeatureTag ("wght"), (float) (300 + 50 * (int) i) }; slides) faces[i] = plain->cloneWithVariableSettings ({ &weight, 1 });
           #if VL_HAS_FONT
            if (faces[i] == nullptr) faces[i] = i < 5 ? juce::Typeface::createSystemTypefaceFor (BinaryData::IBMPlexSansRegular_ttf,  (size_t) BinaryData::IBMPlexSansRegular_ttfSize)
                                                      : juce::Typeface::createSystemTypefaceFor (BinaryData::IBMPlexSansSemiBold_ttf, (size_t) BinaryData::IBMPlexSansSemiBold_ttfSize);
           #endif
            if (faces[i] == nullptr) faces[i] = plain;
        }
    }
    std::array<juce::Typeface::Ptr, 9> faces;               // 300 to 700 in steps of 50
    JUCE_DECLARE_SINGLETON_INLINE (Fonts, false)
};

juce::Font font (float size, int weight)
{
    return juce::Font (juce::FontOptions (Fonts::getInstance()->faces[(size_t) juce::jlimit (0, 8, juce::roundToInt ((float) (weight - 300) / 50.0f))]).withPointHeight (size));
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

//==============================================================================
Text::Text (float s, int w, juce::Justification j) : design (s), weight (w), place (j)
{
    setInterceptsMouseClicks (false, false);
}

bool Text::set (const juce::String& w)
{
    if (w == shown)
        return false;

    shown = w;
    setTitle (w);
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
    repaint();
    return true;
}

juce::TextLayout Text::layoutFor (int width) const
{
    juce::AttributedString s;
    s.append (shown, font (size (design), weight), words());
    s.setJustification (place.getOnlyHorizontalFlags());
    s.setLineSpacing (size (design) * (design > 20 ? 0.0f : 0.14f));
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

int Text::heightFor (int width) const   { return shown.isEmpty() ? 0 : juce::roundToInt (std::ceil (layoutFor (width).getHeight())); }
int Text::widthOf() const               { return juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (font (size (design), weight), shown))) + 1; }

bool Text::fits() const
{
    if (shown.isEmpty())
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

void Ring::paint (juce::Graphics& g, const juce::Component& c, Colour colour) const
{
    if (! on || ! c.hasKeyboardFocus (true))
        return;

    g.setColour (colour);
    g.drawRect (c.getLocalBounds().toFloat(), 2.5f);
}

//==============================================================================
Button::Button (const juce::String& text, Kind k) : juce::Button (text), kind (k)     { setButtonText (text); setTitle (text); setPaintingIsUnclipped (true); }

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

int Button::widthFor() const
{
    if (getButtonText().isEmpty()) return roundToInt (34.0f * u);           // an icon alone
    const auto wide = juce::GlyphArrangement::getStringWidth (font (size (design), 700), getButtonText());
    return roundToInt (std::ceil (wide + (kind == Kind::quiet ? 4.0f : 40.0f) * u + (icon == Icon::none ? 0.0f : 20.0f * u)));
}

bool Button::fits() const
{
    if (shortens) return getWidth() - 2 * kRing >= roundToInt (60.0f * u);
    return kind == Kind::side ? getWidth() >= 150 && getHeight() >= 90 : getWidth() - 2 * kRing >= widthFor();
}

bool Button::tick (float seconds)
{
    const auto before = heat + lit + press + grow;
    const auto go = [seconds] (float& x, bool on, float in, float out)
    {
        const float target = on ? 1.0f : 0.0f;
        x += (target - x) * ease (on ? in : out, seconds);
        if (std::abs (target - x) < 0.004f) x = target;
    };
    go (heat,  isEnabled() && (isOver() || (ring.on && hasKeyboardFocus (true))), 16, 9);
    go (lit,   getToggleState(), 14, 14);
    go (press, isEnabled() && isDown(), 40, 14);
    if (kind == Kind::side)
    {
        const auto target = getToggleState() ? 1.0f : 0.0f;
        if (calm()) { grow = target; speed = 0; }
        else
        {
            speed += ((target - grow) * 170.0f - speed * 19.0f) * seconds * 0.5f; grow += speed * seconds * 0.5f;
            speed += ((target - grow) * 170.0f - speed * 19.0f) * seconds * 0.5f; grow += speed * seconds * 0.5f;
            if (std::abs (target - grow) < 0.002f && std::abs (speed) < 0.02f) { grow = target; speed = 0; }
        }
    }
    return ! juce::exactlyEqual (before, heat + lit + press + grow);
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

// The words, and the sign before them
void Button::paintFace (juce::Graphics& g, juce::Rectangle<float> area, Colour ink, int weight) const
{
    const auto f = font (size (design), weight);
    auto box = area;
    g.setColour (ink);
    if (icon != Icon::none)
    {
        const auto wide = juce::GlyphArrangement::getStringWidth (font (size (design), 700), getButtonText()) + 20.0f * u;
        box = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), wide + 1.0f), area.getHeight());
        const auto sign = (getButtonText().isEmpty() ? area : box.removeFromLeft (20.0f * u).translated (-3.0f * u, 0)).withSizeKeepingCentre (12.0f * u, 12.0f * u);
        const auto at = [&sign] (float x, float y) { return sign.getRelativePoint (x, y); };
        juce::Path p;
        if (icon == Icon::play)      p.addTriangle (sign.getTopLeft(), sign.getBottomLeft(), { sign.getRight(), sign.getCentreY() });
        else if (icon == Icon::stop) p.addRectangle (sign.reduced (0.5f * u));
        else if (icon == Icon::warn) { p.addTriangle (at (0.5f, 0), at (1, 1), at (0, 1)); g.setColour (skin->change); }
        else
        {
            const bool left = icon == Icon::before;
            juce::Path line;
            if (icon == Icon::up) { line.startNewSubPath (at (0.02f, 0.68f)); line.lineTo (at (0.5f, 0.22f)); line.lineTo (at (0.98f, 0.68f)); }
            else { line.startNewSubPath (at (left ? 0.68f : 0.32f, 0.02f)); line.lineTo (at (left ? 0.22f : 0.78f, 0.5f)); line.lineTo (at (left ? 0.68f : 0.32f, 0.98f)); }
            juce::PathStrokeType ((2.0f + 1.6f * heat) * u).createStrokedPath (p, line);
        }
        g.fillPath (p);
        g.setColour (ink);
    }
    g.setFont (f);
    g.drawText (getButtonText(), box, icon != Icon::none ? juce::Justification::centredLeft : lies, shortens);
}

void Button::paintButton (juce::Graphics& g, bool, bool)
{
    const auto area = getLocalBounds().toFloat().reduced ((float) kRing);
    const bool live = isEnabled();
    const auto ink = words();

    if (kind == Kind::side)
    {
        // Both letters are drawn from nothing but which one plays, so neither gives anything away.
        const auto foot = 34.0f * u, h = (area.getHeight() - foot) * mix (0.52f, 0.96f, grow), w = juce::jmin (area.getWidth() * mix (0.5f, 0.86f, grow), 520.0f * u);
        const auto stem = juce::jmin (w * 0.42f, 300.0f * u * mix (0.16f, 0.42f, grow)), bar = h * mix (0.12f, 0.19f, grow) * (1.0f - 0.1f * press);
        juce::Path letter;
        letter.setUsingNonZeroWinding (false);
        for (const auto& c : glyph (getButtonText()[0], w, h, stem, bar))
        {
            for (size_t i = 0; i < c.size(); ++i) i == 0 ? letter.startNewSubPath (c[i]) : letter.lineTo (c[i]);
            letter.closeSubPath();
        }
        letter.applyTransform (juce::AffineTransform::translation (area.getCentreX() - w * 0.5f, area.getBottom() - foot - h + 4.0f * u * press));
        g.setColour (live ? ink : ink.withAlpha (0.4f));
        if (heat > 0.01f && grow < 0.98f) { g.setColour (skin->change.withAlpha (heat * (1.0f - clamp (grow)))); g.fillPath (letter, juce::AffineTransform::translation (-6.0f * u * heat, -5.0f * u * heat)); g.setColour (ink); }
        g.fillPath (letter);
        g.setFont (font (size (16), 400 + roundToInt (300.0f * lit)));
        g.drawText (note, area.withTop (area.getBottom() - foot + 4.0f * u), juce::Justification::centred, false);
        return ring.paint (g, *this, ink);
    }

    if (kind == Kind::quiet)
    {
        paintFace (g, area, live ? ink : ink.withAlpha (0.55f), 400 + roundToInt (juce::jmax (160.0f * heat, 300.0f * lit)));
        if (lit > 0.01f)
        {
            const auto wide = juce::jmin (area.getWidth(), juce::GlyphArrangement::getStringWidth (font (size (design), 700), getButtonText()));
            const auto x = lies.testFlags (juce::Justification::left) ? area.getX() : lies.testFlags (juce::Justification::right) ? area.getRight() - wide : area.getCentreX() - wide * 0.5f;
            g.fillRect (juce::Rectangle<float> (x, area.getBottom() - 4.0f * u, wide * lit, 3.0f * u));
        }
        return ring.paint (g, *this, ink);
    }

    // main: a full block. plain: an open one. Under the mouse a stripe rises through it, and the words change colour exactly at its edge.
    const auto box = area.reduced (2.0f * u * press);
    const auto rising = box.withTop (box.getBottom() - box.getHeight() * heat);
    const auto stripe = skin->stripe[2];
    const auto faded = live ? 1.0f : 0.45f;
    if (kind == Kind::main) { g.setColour (ink.withMultipliedAlpha (faded)); g.fillRect (box); }
    else                    { g.setColour (ink.withMultipliedAlpha (faded)); g.drawRect (box, 2.0f * u); }
    if (heat > 0.004f) { g.setColour (stripe); g.fillRect (rising); if (kind == Kind::plain) { g.setColour (ink); g.drawRect (box, 2.0f * u); } }
    const auto part = [&] (juce::Rectangle<float> where, Colour colour)
    {
        juce::Graphics::ScopedSaveState state (g);
        if (g.reduceClipRegion (where.toNearestIntEdges())) paintFace (g, box, colour, 700);
    };
    if (heat < 0.996f) part (box.withBottom (rising.getY()), kind == Kind::main ? under() : ink.withMultipliedAlpha (live ? 1.0f : 0.6f));
    if (heat > 0.004f) part (rising, skin->ink);
    ring.paint (g, *this, ink);
}

//==============================================================================
int Fader::Look::getSliderThumbRadius (juce::Slider& s)
{
    auto& f = static_cast<Fader&> (s);
    return kRing + roundToInt ((f.big ? 62.0f : 8.0f) * f.u);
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
    const auto disc = [&] (float r, float dx = 0) { return juce::Rectangle<float> (2 * r, 2 * r).withCentre ({ x + dx, centre }); };

    if (big)
    {
        // The same everywhere along its length on purpose: nothing here may tell where the voice is. The stripes only follow the hand,
        // and the outermost one ends inside the control, so the page around it stands still.
        {
            juce::Graphics::ScopedSaveState state (g);
            g.setColour (skin->stripe[6]);
            g.fillAll();
            for (int k = 5; k >= 0; --k)
            {
                const auto r = (72.0f + 25.0f * (float) k) * u;
                for (const auto [more, alpha] : { std::pair (11.0f, 0.03f), { 6.0f, 0.05f }, { 2.5f, 0.07f } }) { g.setColour (juce::Colours::black.withAlpha (alpha)); g.fillEllipse (disc (r + more * u)); }
                g.setColour (skin->stripe[(size_t) k]);
                g.fillEllipse (disc (r));
            }
        }
        const auto track = area.reduced (62.0f * u, 0);
        g.setColour (skin->ink);
        g.fillRect (track.withSizeKeepingCentre (track.getWidth(), 2.0f * u));
        for (const auto end : { track.getX(), track.getRight() }) g.fillRect (juce::Rectangle<float> (2.0f * u, 22.0f * u).withCentre ({ end, centre }));
        const auto r = (held ? 60.0f : over ? 57.0f : 54.0f) * u;
        g.setColour (skin->paper());
        g.fillEllipse (disc (r));
        juce::Path ringShape;
        ringShape.setUsingNonZeroWinding (false);
        ringShape.addEllipse (disc (r));
        ringShape.addEllipse (disc (r * (held ? 0.5f : 0.62f)));
        g.setColour (skin->ink.withAlpha (live ? 1.0f : 0.45f));
        g.fillPath (ringShape);
        return ring.paint (g, *this, skin->ink);
    }

    const auto r = (over || held ? 8.0f : 6.0f) * u;
    const auto zero = getPositionOfValue (0.0);
    g.setColour (words());
    g.fillRect (juce::Rectangle<float> (area.getX() + 8.0f * u, centre - 1.0f, area.getWidth() - 16.0f * u, 2.0f));
    g.fillRect (juce::Rectangle<float> (2.0f, 12.0f * u).withCentre ({ zero, centre }));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (zero, x), centre - 2.5f * u, juce::jmax (zero, x), centre + 2.5f * u));
    g.fillEllipse (disc (r));
    ring.paint (g, *this, words());
}
}
