#include "StudioView.h"

namespace vl
{
using juce::Colour;
using juce::Justification;
using juce::roundToInt;

namespace
{
    constexpr std::array<const char*, kModules + 1> kNames { "Clean", "Smooth", "De-ess", "Ride", "Press", "Tone", "Warm", "Uncover", "Space", "Level" };
    constexpr std::array<Control, kModules> kMain { cLowCut, cSmooth, cEss, cRide, cPress, cPresence, cWarm, cRoom, cReverb };

    // The dial on a card says the module's name to a screen reader, except where the card is wider than the control.
    juce::String titleOf (Control c)     { return c == cEssHz ? "De-ess from" : c == cEchoTime ? "Echo time" : c == cEchoRepeat ? "Echo repeats" : c == cReverbSize ? "Reverb size" : c == cSmoothFocus ? "Smooth focus" : c == cPressSpeed ? "Press speed" : c == cPressMix ? "Press blend" : kControlInfo[(size_t) c].name; }
}

namespace ui
{
//============================================================================== dials
Knob::Knob (Control c, bool isBig) : which (c), big (isBig), rest (kControlInfo[(size_t) c].usual)
{
    const auto& i = kControlInfo[(size_t) c];
    begin (i.low, i.high, i.middle);
    textFromValueFunction = [c] (double v) { return controlText (c, (float) v); };
    setTitle (titleOf (c));
    setDescription (juce::String (i.name) + ": " + juce::String (i.says).substring (0, 1).toLowerCase() + juce::String (i.says).substring (1));
}

Knob::Knob (const juce::String& name, float low, float high, float usual) : which (kControls), big (true), rest (usual)
{
    begin (low, high, usual);
    textFromValueFunction = [] (double v) { return controlText (cBody, (float) v); };
    setTitle (name);
    setDescription ("Level: how loud the voice leaves this plug-in.");
}

void Knob::begin (float low, float high, float middle)
{
    setLookAndFeel (&look);
    setSliderStyle (RotaryHorizontalVerticalDrag);
    setTextBoxStyle (NoTextBox, false, 0, 0);
    setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    juce::NormalisableRange<double> range (low, high);
    if (middle > low && middle < high) range.setSkewForCentre (middle);
    if (which == cEchoTime) range.interval = 1;
    setNormalisableRange (range);
    setMouseDragSensitivity (220);
    setVelocityModeParameters (1.0, 1, 0.0, true, juce::ModifierKeys::shiftModifier);        // Shift: fine
    setDoubleClickReturnValue (true, rest);
    setWantsKeyboardFocus (true);
    setPaintingIsUnclipped (true);
}

Knob::~Knob()                                       { setLookAndFeel (nullptr); }

bool Knob::keyPressed (const juce::KeyPress& key)
{
    Ring::keyboard = true;
    ring.on = true;
    repaint();
    const auto by = [this] (double share)
    {
        const auto s = getNormalisableRange().interval > 0 ? (share > 0 ? 1.0 : -1.0) : 0.0;
        setValue (juce::approximatelyEqual (s, 0.0) ? proportionOfLengthToValue (juce::jlimit (0.0, 1.0, valueToProportionOfLength (getValue()) + share)) : getValue() + s, juce::sendNotificationSync);
        return true;
    };
    if (key == juce::KeyPress::upKey   || key == juce::KeyPress::rightKey) return by (0.01);
    if (key == juce::KeyPress::downKey || key == juce::KeyPress::leftKey)  return by (-0.01);
    if (key == juce::KeyPress::pageUpKey)                                  return by (0.1);
    if (key == juce::KeyPress::pageDownKey)                                return by (-0.1);
    if (key == juce::KeyPress::homeKey || key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) { setValue (rest, juce::sendNotificationSync); return true; }
    return false;
}

void Knob::mouseDown (const juce::MouseEvent& e)    { Ring::keyboard = false; ring.on = false; juce::Slider::mouseDown (e); }
void Knob::focusGained (FocusChangeType cause)      { ring.gained (cause); repaint(); }
void Knob::focusLost (FocusChangeType)              { repaint(); }

bool Knob::fits() const
{
    const auto wide = juce::GlyphArrangement::getStringWidth (font ((big ? 13.0f : 12.0f) * u, true), const_cast<Knob*> (this)->shown());
    return big ? getWidth() >= wide : getWidth() - 2 * kRing >= 46.0f * u + juce::jmax (wide, juce::GlyphArrangement::getStringWidth (font (12.0f * u), kControlInfo[(size_t) which].name));
}

void Knob::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced ((float) kRing);
    const bool live = isEnabled(), held = isMouseButtonDown(), over = isMouseOver();
    const auto words = big ? area.removeFromBottom (18.0f * u) : area.withTrimmedLeft (46.0f * u);
    const auto d = big ? juce::jmin (area.getWidth(), area.getHeight()) : 38.0f * u;
    const auto face = big ? area.withSizeKeepingCentre (d, d) : juce::Rectangle<float> (area.getX(), area.getCentreY() - d * 0.5f, d, d);
    const auto c = face.getCentre();
    const auto r = d * 0.5f - 2.5f * u;
    const auto [from, to, stops] = getRotaryParameters();
    juce::ignoreUnused (stops);
    const auto angle = [&, a = from, b = to] (double v) { return a + (b - a) * (float) const_cast<Knob*> (this)->valueToProportionOfLength (v); };
    const juce::PathStrokeType stroke ((big ? 4.0f : 3.0f) * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path track;
    track.addCentredArc (c.x, c.y, r, r, 0, from, to, true);
    g.setColour (live ? colour::edge.withAlpha (0.55f) : colour::line);
    g.strokePath (track, stroke);

    const auto at = angle (getValue()), home = angle (rest);
    if (live && std::abs (at - home) > 0.01f)
    {
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, r, r, 0, juce::jmin (at, home), juce::jmax (at, home), true);
        g.setColour (held || over ? colour::blue300 : colour::blue400);
        g.strokePath (arc, stroke);
    }
    const auto disc = r - (big ? 6.5f : 5.0f) * u;
    g.setGradientFill (juce::ColourGradient (live ? Colour (0xff24375f) : colour::surface, c.x, c.y - disc, live ? Colour (0xff101a30) : colour::surface, c.x, c.y + disc, false));
    g.fillEllipse (juce::Rectangle<float> (2 * disc, 2 * disc).withCentre (c));
    g.setColour (live ? (held || over ? colour::ink : Colour (0xffd5e2ff)) : colour::edge);
    g.drawLine ({ c.getPointOnCircumference (disc * 0.45f, at), c.getPointOnCircumference (disc * 0.92f, at) }, (big ? 3.0f : 2.4f) * u);

    if (big)
    {
        if (which == cLowCut || which == cPresence || which == cReverb)         // here the dial is one control of several, so it says which
        {
            g.setColour (live ? colour::ink2 : colour::ink3);
            g.setFont (font (11.0f * u));
            g.drawText (kControlInfo[(size_t) which].name, area.withTrimmedTop (area.getHeight() - 13.0f * u), Justification::centred, false);
        }
        g.setColour (live ? colour::ink : colour::ink3);
        g.setFont (font (13.0f * u, true));
        g.drawText (shown(), words, Justification::centred, false);
    }
    else
    {
        const auto two = words.withSizeKeepingCentre (words.getWidth(), 34.0f * u);
        g.setColour (live ? colour::ink2 : colour::ink3);
        g.setFont (font (12.0f * u));
        g.drawText (kControlInfo[(size_t) which].name, two.withHeight (17.0f * u), Justification::centredLeft, false);
        g.setColour (live ? colour::ink : colour::ink3);
        g.setFont (font (12.0f * u, true));
        g.drawText (shown(), two.withTrimmedTop (17.0f * u), Justification::centredLeft, false);
    }
    ring.paint (g, *this, 6.0f * u);
}

//============================================================================== cards
ModuleCard::ModuleCard (const juce::String& n, int m) : juce::Button (n), module (m)    { setTitle ("Open " + n); setButtonText (n); }

void ModuleCard::setDoing (float s)
{
    if (std::abs (s - shown) < 0.01f) return;
    shown = s;
    repaint (getLocalBounds().removeFromBottom (roundToInt (14.0f * u) + kRing));
}

static bool pressKey (juce::Button& b, const juce::KeyPress& key)
{
    Ring::keyboard = true;
    if (key != juce::KeyPress::returnKey && key != juce::KeyPress::spaceKey) return false;
    if (b.isEnabled() && b.onClick) b.onClick();
    return true;
}

bool ModuleCard::keyPressed (const juce::KeyPress& k)         { return pressKey (*this, k); }
void ModuleCard::mouseDown (const juce::MouseEvent& e)        { Ring::keyboard = false; juce::Button::mouseDown (e); }
void ModuleCard::focusGained (FocusChangeType cause)          { ring.gained (cause); juce::Button::focusGained (cause); }
bool ModuleCard::fits() const                                 { return getWidth() - 2 * kRing >= juce::GlyphArrangement::getStringWidth (font (13.0f * u, true), getButtonText()) + (module < kModules ? 24.0f : 14.0f) * u; }

void ModuleCard::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto area = getLocalBounds().toFloat().reduced ((float) kRing);
    const bool open = getToggleState();
    g.setColour (open ? colour::blue900 : over ? colour::raised : colour::surface);
    g.fillRoundedRectangle (area, 6.0f * u);
    if (open)
    {
        g.setColour (colour::blue400);
        g.drawRoundedRectangle (area.reduced (0.75f), 6.0f * u, 1.5f);
    }
    g.setColour (off || ! isEnabled() ? colour::ink3 : idle ? colour::ink2 : colour::ink);
    g.setFont (font (13.0f * u, true));
    g.drawText (getButtonText(), area.withTrimmedLeft (7.0f * u).withHeight (28.0f * u), Justification::centredLeft, false);

    // The meter: from the middle, left is turned down and right is turned up.
    const auto bar = juce::Rectangle<float> (area.getX() + 10.0f * u, area.getBottom() - 9.0f * u, area.getWidth() - 20.0f * u, 3.0f * u);
    const bool middle = module != (int) Module::warm && module != (int) Module::space && module != kModules;
    g.setColour (colour::line);
    g.fillRoundedRectangle (bar, 1.5f * u);
    const auto zero = middle ? bar.getCentreX() : bar.getX(), end = zero + shown * (middle ? bar.getWidth() * 0.5f : bar.getWidth());
    g.setColour (hot ? colour::warn : colour::blue300);
    g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (zero, end), bar.getY(), juce::jmax (zero, end), bar.getBottom()), 1.5f * u);
    if (middle) { g.setColour (colour::edge); g.fillRect (juce::Rectangle<float> (1.0f, 7.0f * u).withCentre ({ zero, bar.getCentreY() })); }
    ring.paint (g, *this, 6.0f * u);
}

Power::Power (Module m) : juce::Button (kNames[(size_t) m]), module (m)     { setTitle (kControlInfo[(size_t) switchOf (m)].name); setClickingTogglesState (false); }
bool Power::keyPressed (const juce::KeyPress& k)        { return pressKey (*this, k); }
void Power::mouseDown (const juce::MouseEvent& e)       { Ring::keyboard = false; juce::Button::mouseDown (e); }
void Power::focusGained (FocusChangeType cause)         { ring.gained (cause); juce::Button::focusGained (cause); }

void Power::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const auto r = 5.5f * u;
    const bool on = getToggleState();
    g.setColour (! isEnabled() ? colour::line : over ? colour::ink : on ? colour::blue300 : colour::edge);
    juce::Path p;
    p.addCentredArc (c.x, c.y, r, r, 0, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
    p.startNewSubPath (c.x, c.y - r - 1.0f * u); p.lineTo (c.x, c.y - 0.5f * u);
    g.strokePath (p, juce::PathStrokeType (1.8f * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    ring.paint (g, *this, 6.0f * u);
}

//============================================================================== the line
ToneLine::ToneLine()                { setTitle ("Tone line"); setAccessible (false); setRepaintsOnMouseActivity (false); }
float ToneLine::xOf (float hz) const { return bandOf (juce::jmax (kLowHz, hz)) / (float) (kBands - 1) * (float) getWidth(); }
float ToneLine::yOf (float db) const { return bottom * (0.46f - 0.38f * juce::jlimit (-15.0f, 15.0f, db) / 15.0f); }

juce::Point<float> ToneLine::placeOf (int p) const
{
    static constexpr float hz[] { 0, 220, 3500, 11000 };
    if (p == 0) return { juce::jmax (14.0f * u, xOf (now[cLowCut])), yOf (now[cLowCut] > kNoCut + 0.5f ? -3.0f : 0.0f) };
    return { xOf (hz[p]), yOf (now[(size_t) points[(size_t) p]]) };
}

int ToneLine::pointAt (juce::Point<float> at) const
{
    if (now[cRole] > 0.5f) return -1;
    for (int p = 0; p < 4; ++p) if (placeOf (p).getDistanceFrom (at) < 15.0f * u) return p;
    return -1;
}

bool ToneLine::set (const Settings& s, const StudioLive& l)
{
    float most = 0;
    for (size_t i = 0; i < s.size(); ++i) most = juce::jmax (most, std::abs (s[i] - now[i]));
    for (size_t i = 0; i < shape.size(); ++i) most = juce::jmax (most, std::abs (l.shape[i] - shape[i]));
    if (most < 0.03f) return false;
    now = s;
    shape = l.shape;
    repaint();
    return true;
}

void ToneLine::mouseMove (const juce::MouseEvent& e)        { if (const auto p = pointAt (e.position); p != over) { over = p; setMouseCursor (p >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); repaint(); } }
void ToneLine::mouseDown (const juce::MouseEvent& e)        { held = pointAt (e.position); if (held >= 0) begin (points[(size_t) held]); }
void ToneLine::mouseUp (const juce::MouseEvent&)            { if (held >= 0) end (points[(size_t) held]); held = -1; repaint(); }
void ToneLine::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto p = pointAt (e.position);
    if (p < 0) return;
    const auto c = points[(size_t) p];
    begin (c); move (c, kControlInfo[(size_t) c].usual); end (c);
}

void ToneLine::mouseDrag (const juce::MouseEvent& e)
{
    if (held < 0 || ! e.mouseWasDraggedSinceMouseDown()) return;
    const auto c = points[(size_t) held];
    if (held == 0)
    {
        const auto hz = hzOf (0) * std::pow (kHighHz / kLowHz, e.position.x / (float) juce::jmax (1, getWidth()));
        move (c, hz < kLowHz * 1.04f ? kNoCut : juce::jlimit (kNoCut, 300.0f, hz));
    }
    else move (c, juce::jlimit (-12.0f, 12.0f, (0.46f - e.position.y / bottom) * 15.0f / 0.38f));
}

void ToneLine::paint (juce::Graphics& g)
{
    if (bottom < 10) return;
    const auto w = getWidth();
    const auto filter = [this] (float hz)
    {
        const auto t = 6.0f * std::log2 (hz / 80.0f);
        if (t < -1 || t > (float) kShapeBands) return 0.0f;
        const auto i = (int) std::floor (t); const auto f = t - (float) i;
        const auto v = [this] (int k) { return k < 0 || k >= kShapeBands ? 0.0f : shape[(size_t) k]; };
        return v (i) + (v (i + 1) - v (i)) * f;
    };
    juce::Path line, both;
    float work = 0;
    std::vector<juce::Point<float>> back;
    for (int x = 0; x <= w; x += 3)
    {
        const auto hz = kLowHz * std::pow (kHighHz / kLowHz, (float) x / (float) juce::jmax (1, w));
        const auto tone = toneDb (now, hz), extra = filter (hz);
        work = juce::jmax (work, std::abs (extra));
        const juce::Point<float> a ((float) x, yOf (tone)), b ((float) x, yOf (tone + extra));
        x == 0 ? line.startNewSubPath (a) : line.lineTo (a);
        x == 0 ? both.startNewSubPath (b) : both.lineTo (b);
        back.push_back (a);
    }
    if (work > 0.05f)                                       // the moving filter: the space between the line at rest and where it is now
    {
        auto area = both;
        for (auto p = back.rbegin(); p != back.rend(); ++p) area.lineTo (*p);
        area.closeSubPath();
        g.setColour (colour::blue300.withAlpha (0.42f));
        g.fillPath (area);
        g.setColour (colour::ink.withAlpha (0.75f));
        g.strokePath (both, juce::PathStrokeType (1.2f * u));
    }
    g.setColour (colour::dark.withAlpha (0.55f));
    g.strokePath (line, juce::PathStrokeType (4.5f * u, juce::PathStrokeType::curved));
    g.setColour (colour::blue300);
    g.strokePath (line, juce::PathStrokeType (1.8f * u, juce::PathStrokeType::curved));

    auto x = 32.0f * u;                                     // what is what, always in the same place
    for (const auto& [text, ink] : { std::pair<const char*, Colour> { "Your voice", colour::ink }, { "Tone", colour::blue300 }, { "Smooth and Uncover at work", colour::blue300.withAlpha (0.55f) } })
    {
        const auto y = 16.0f * u;
        g.setColour (ink);
        g.fillRoundedRectangle (juce::Rectangle<float> (16.0f * u, ink.getFloatAlpha() < 0.9f ? 8.0f * u : 2.5f * u).withCentre ({ x + 8.0f * u, y }), 1.0f * u);
        const auto f = font (12.0f * u);
        const auto wide = juce::GlyphArrangement::getStringWidth (f, text) + 2.0f;
        g.setColour (colour::ink2);
        g.setFont (f);
        g.drawText (text, juce::Rectangle<float> (x + 22.0f * u, y - 9.0f * u, wide, 18.0f * u), Justification::centredLeft, false);
        x += wide + 42.0f * u;
    }

    if (now[cRole] > 0.5f) return;
    for (int p = 0; p < 4; ++p)
    {
        const auto at = placeOf (p);
        const bool lit = p == held || (held < 0 && p == over);
        const auto r = (lit ? 8.0f : 6.0f) * u;
        g.setColour (colour::dark);
        g.fillEllipse (juce::Rectangle<float> (2 * r + 3 * u, 2 * r + 3 * u).withCentre (at));
        g.setColour (lit ? colour::ink : colour::blue300);
        g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (at));
        if (! lit) continue;
        const auto c = points[(size_t) p];
        const auto text = juce::String (kControlInfo[(size_t) c].name) + "  " + controlText (c, now[(size_t) c]);
        const auto f = font (13.0f * u, true);
        const auto wide = juce::GlyphArrangement::getStringWidth (f, text) + 18.0f * u;
        const auto above = at.y > 52.0f * u;
        const auto box = juce::Rectangle<float> (wide, 24.0f * u).withCentre ({ juce::jlimit (wide * 0.5f + 4, (float) w - wide * 0.5f - 4, at.x), at.y + (above ? -26.0f : 26.0f) * u });
        g.setColour (colour::dark.withAlpha (0.92f));
        g.fillRoundedRectangle (box, 5.0f * u);
        g.setColour (colour::ink);
        g.setFont (f);
        g.drawText (text, box, Justification::centred, false);
    }
}

}

//============================================================================== the page
using namespace ui;

StudioView::StudioView (Coach& c, Studio& s)
    : coach (c), studio (s),
      preset ("Untouched", Button::Kind::plain), before ("", Button::Kind::quiet), after ("", Button::Kind::quiet), undo ("", Button::Kind::quiet), redo ("", Button::Kind::quiet),
      sideA ("A", Button::Kind::quiet), sideB ("B", Button::Kind::quiet), copy ("Copy to B", Button::Kind::quiet), learn ("Learn my levels", Button::Kind::main), warning ("", Button::Kind::quiet),
      hearResult ("Result", Button::Kind::quiet), hearBefore ("Before", Button::Kind::quiet), hearChange ("Change only", Button::Kind::quiet),
      sitsVoice ("On the voice", Button::Kind::quiet), sitsBeat ("On the beat", Button::Kind::quiet), says (13, false, colour::ink2, Justification::centredLeft)
{
    setOpaque (true);
    setTitle ("VocalLens Studio");
    picture.named = false;                                  // the line's own legend says it, where nothing crosses it
    addAndMakeVisible (picture);
    addAndMakeVisible (line);
    line.begin = [this] (Control k) { close(); open (k); closeAt = 0; };
    line.move  = [this] (Control k, float v) { studio.setValue (k, v); update(); };
    line.end   = [this] (Control) { close(); };

    for (auto* b : { &preset, &before, &after, &undo, &redo, &sideA, &sideB, &copy, &learn, &hearResult, &hearBefore, &hearChange }) addAndMakeVisible (*b);
    for (auto* b : { &warning, &sitsVoice, &sitsBeat }) addChildComponent (*b);
    addAndMakeVisible (says);
    const auto icon = [] (Button& b, Button::Icon i, const char* title) { b.setIcon (i); b.setTitle (title); };
    icon (before, Button::Icon::before, "Previous preset"); icon (after, Button::Icon::after, "Next preset");
    icon (undo, Button::Icon::undo, "Undo"); icon (redo, Button::Icon::redo, "Redo"); warning.setIcon (Button::Icon::warn);
    sideA.setTitle ("Settings A"); sideB.setTitle ("Settings B");
    hearResult.setTitle ("Hear the result"); hearBefore.setTitle ("Hear the voice before"); hearChange.setTitle ("Hear only the change");
    preset.mayShorten();

    preset.onClick = [this] { choosePreset(); };
    before.onClick = [this] { loadPreset (presetAt - 1); };
    after.onClick  = [this] { loadPreset (presetAt + 1); };
    undo.onClick   = [this] { close(); studio.undoMove(); };
    redo.onClick   = [this] { close(); studio.redoMove(); };
    sideA.onClick  = [this] { close(); studio.chooseSide ('A'); };
    sideB.onClick  = [this] { close(); studio.chooseSide ('B'); };
    copy.onClick   = [this] { close(); studio.copySide(); };
    learn.onClick  = [this] { studio.learn (now.learning < 0); };
    warning.onClick = [this] { if (toCheck) toCheck(); };
    hearResult.onClick = [this] { studio.hearAs (Hearing::result); };
    hearBefore.onClick = [this] { studio.hearAs (now.hearing == Hearing::before ? Hearing::result : Hearing::before); };
    hearChange.onClick = [this] { studio.hearAs (now.hearing == Hearing::change ? Hearing::result : Hearing::change); };
    const auto sit = [this] (float v) { close(); studio.beginMove (cRole); studio.setValue (cRole, v); studio.endMove (cRole); };
    sitsVoice.onClick = [sit] { sit (0); };
    sitsBeat.onClick  = [sit] { sit (1); };

    for (int m = 0; m <= kModules; ++m)
    {
        auto& card = *cards.emplace_back (std::make_unique<ModuleCard> (kNames[(size_t) m], m));
        card.onClick = [this, m] { choose (m); };
        addAndMakeVisible (card);
        dials.push_back (m < kModules ? std::make_unique<Knob> (kMain[(size_t) m], true) : std::make_unique<Knob> ("Level", -24.0f, 24.0f, 0.0f));
        addAndMakeVisible (*dials.back());
        if (m == kModules) continue;
        auto& power = *powers.emplace_back (std::make_unique<Power> ((Module) m));
        power.onClick = [this, m]
        {
            const auto k = switchOf ((Module) m);
            close(); studio.beginMove (k); studio.setValue (k, studio.value (k) > 0.5f ? 0.0f : 1.0f); studio.endMove (k);
        };
        addAndMakeVisible (power);
    }
    for (int k = cVoiceAt; k < kControls; ++k)
        if (! isSwitch (k) && std::find (kMain.begin(), kMain.end(), (Control) k) == kMain.end())
        {
            dials.push_back (std::make_unique<Knob> ((Control) k, false));
            addChildComponent (*dials.back());
        }
    for (auto& d : dials)
    {
        auto* k = d.get();
        k->onDragStart   = [this, k] { if (k->which != kControls) { close(); open (k->which); } closeAt = 0; };
        k->onDragEnd     = [this, k] { if (k->which != kControls) closeAt = juce::Time::getMillisecondCounter() + 500; };     // a wheel sends one of these for every notch
        k->onValueChange = [this, k] { moved (*k); };
    }

    name.setTitle ("Name for these settings");
    name.setFont (font (14));
    name.setInputRestrictions (60);
    name.setColour (juce::TextEditor::backgroundColourId, colour::raised); name.setColour (juce::TextEditor::textColourId, colour::ink);
    name.setColour (juce::TextEditor::outlineColourId, colour::blue400);   name.setColour (juce::TextEditor::focusedOutlineColourId, colour::blue400);
    name.setTextToShowWhenEmpty ("Name, then Enter", colour::ink3);
    name.onReturnKey = [this] { studio.savePreset (name.getText()); nameSettings (false); list = studio.presets(); for (int i = 0; i < (int) list.size(); ++i) if (list[(size_t) i].name == studio.studio().preset) presetAt = i; };
    name.onEscapeKey = name.onFocusLost = [this] { nameSettings (false); };
    addChildComponent (name);

    list = studio.presets();
    choose ((int) Module::press);
    setSize (1000, 640);
    update();
    startTimerHz (30);
}

StudioView::~StudioView()   { close(); }

void StudioView::open (Control c)
{
    if (moving == c) return;
    close();
    moving = c;
    studio.beginMove (c);
}
void StudioView::close()
{
    if (moving != kControls) studio.endMove (std::exchange (moving, kControls));
    closeAt = 0;
}

void StudioView::moved (Knob& k)
{
    if (k.which == kControls) return coach.setGain ((float) k.getValue());
    const bool held = k.isMouseButtonDown();
    open (k.which);
    closeAt = held ? 0 : juce::Time::getMillisecondCounter() + 500;
    studio.setValue (k.which, (float) k.getValue());
}

void StudioView::choose (int m)
{
    chosen = m;
    for (auto& card : cards) card->setToggleState (card->module == m, juce::dontSendNotification);
    for (size_t i = kModules + 1; i < dials.size(); ++i) dials[i]->setVisible (m < kModules && kControlInfo[(size_t) dials[i]->which].module == (Module) m);
    sitsVoice.setVisible (m == 0); sitsBeat.setVisible (m == 0);
    resized();
}

void StudioView::loadPreset (int i)
{
    close();
    list = studio.presets();
    presetAt = (i + (int) list.size()) % juce::jmax (1, (int) list.size());
    studio.loadPreset (presetAt);
}

void StudioView::choosePreset()
{
    list = studio.presets();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Places to start");
    bool yours = false;
    for (int i = 0; i < (int) list.size(); ++i)
    {
        if (list[(size_t) i].yours && ! yours) { menu.addSectionHeader ("Yours"); yours = true; }
        menu.addItem (i + 1, list[(size_t) i].yours ? list[(size_t) i].name : list[(size_t) i].name + utf8 ("  \xe2\x80\x93  ") + list[(size_t) i].says, true, now.preset.upToLastOccurrenceOf (" *", false, false) == list[(size_t) i].name);
    }
    menu.addSeparator();
    menu.addItem (-1, "Save these settings");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (preset), [safe = juce::Component::SafePointer<StudioView> (this)] (int id)
    {
        if (safe == nullptr || id == 0) return;
        if (id < 0) safe->nameSettings (true); else safe->loadPreset (id - 1);
    });
}

void StudioView::nameSettings (bool start)
{
    name.setVisible (start);
    preset.setVisible (! start);
    if (start) { name.clear(); name.grabKeyboardFocus(); }
}

//==============================================================================
void StudioView::timerCallback()    { if (isShowing()) update(); }

juce::String StudioView::words (const Live& live, const StudioLive& s) const
{
    if (s.problem.isNotEmpty()) return s.problem;
    if (s.learning >= 0) return live.hostPlaying ? "Listening to you sing: " + juce::String (roundToInt (100 * s.learning)) + "%. The loudest part tells most." : "Play the loudest part of your song.";
    for (auto& d : dials)
        if (d->isVisible() && (d->isMouseOverOrDragging() || (Ring::keyboard && d->hasKeyboardFocus (false)))) return d->getDescription();
    if (s.hearing == Hearing::before) return s.matchKnown ? "You hear the voice before all this, set to the same loudness (" + signedDecibels (s.matchDb) + ") so louder cannot win." : "You hear the voice before all this. Its loudness is matched after a few seconds of singing.";
    if (s.hearing == Hearing::change) return "You hear only what is added or taken away.";
    if (studio.value (cRole) > 0.5f) return live.beatByCopy ? "This copy lets the one on your voice hear the beat. Uncover makes room for the words here." : "This copy sits on the beat. Put another VocalLens on your voice: the two find each other.";
    if (! s.learned) return "Let VocalLens hear how loud you sing first. Every dial measures from there.";
    if (const auto more = s.arrivesAt - studio.value (cVoiceAt); live.voiceHeard && more > kMuchLouder)      // learned on a quiet verse, now comes the hook
        return "Your voice now comes in " + juce::String (roundToInt (more)) + " dB louder than what VocalLens learned, so the dials work harder. Learn again on this part.";
    if (! live.beatArrived && live.voiceHeard) return "No beat arrives. Put a second VocalLens on the beat's mixer track, open Clean there and choose " + utf8 ("\xe2\x80\x9c") + "On the beat" + utf8 ("\xe2\x80\x9d") + ".";
    return chosen < kModules ? dials[(size_t) chosen]->getDescription() : dials[kModules]->getDescription();
}

void StudioView::update()
{
    const auto time = juce::Time::getMillisecondCounterHiRes();
    const auto seconds = (float) juce::jlimit (0.0, 0.2, (time - lastTime) * 0.001);
    const auto lastPicture = (float) (picture.lightMs + picture.stretchMs + picture.lineMs) * 0.001f;
    if (moving == kControls && seconds < (calm() ? 0.09f : juce::jmin (0.09f, 3.0f * lastPicture))) return;
    lastTime = time;
    if (closeAt != 0 && juce::Time::getMillisecondCounter() > closeAt) close();

    const auto live = coach.live();
    now = studio.studio();
    Settings s;
    for (int k = 0; k < kControls; ++k) s[(size_t) k] = studio.value ((Control) k);
    const bool onBeat = s[cRole] > 0.5f;

    picture.advance (live, {}, Picture::Show::live, seconds);
    line.set (s, now);

    bool changed = false;
    const auto show = [&] (juce::Component& c, bool v)       { if (c.isVisible() != v) { c.setVisible (v); changed = true; } };
    const auto text = [&] (Button& b, const juce::String& t) { if (b.getButtonText() != t) { b.setButtonText (t); changed = true; } };
    for (auto& d : dials)
    {
        const auto m = d->which == kControls ? kModules : (int) kControlInfo[(size_t) d->which].module;
        const bool arrives = d->which == cVoiceAt || d->which == cBeatAt;
        d->setEnabled (arrives || m == kModules || ((! onBeat || m == (int) Module::room) && s[(size_t) switchOf ((Module) m)] > 0.5f));
        if (! d->isMouseButtonDown()) d->setValue (m == kModules ? live.gainDb : s[(size_t) d->which], juce::dontSendNotification);
    }
    for (auto& p : powers) { p->setEnabled (! onBeat || p->module == Module::room); p->setToggleState (s[(size_t) switchOf (p->module)] > 0.5f, juce::dontSendNotification); }
    for (auto& card : cards)
    {
        const auto m = (size_t) card->module;
        const auto doing = m < kModules ? now.doing[m] : 0;
        const auto target = m == kModules ? juce::jlimit (0.0f, 1.0f, 1 + live.voicePeakDb / 48)
                          : m == (size_t) Module::warm || m == (size_t) Module::space ? (juce::exactlyEqual (doing, 0.0f) ? 0.0f : juce::jlimit (0.0f, 1.0f, 1 + doing / 48))
                          : m == (size_t) Module::tone ? 0.0f : juce::jlimit (-1.0f, 1.0f, doing / 12);
        auto& at = smoothed[m];
        at += (target - at) * (calm() ? 1.0f : 1 - std::exp (-seconds / (std::abs (target) > std::abs (at) ? 0.04f : 0.18f)));
        if (std::abs (at - target) < 0.004f) at = target;
        bool idle = m < kModules, off = m < kModules && s[(size_t) switchOf ((Module) m)] < 0.5f;
        for (auto& d : dials) if (d->which != kControls && (size_t) kControlInfo[(size_t) d->which].module == m && partOfSound (d->which) && std::abs (s[(size_t) d->which] - d->rest) > 0.01f) idle = false;
        const bool hot = m == kModules && live.voicePeakDb > -0.1f;
        if (idle != card->idle || off != card->off || hot != card->hot) { card->idle = idle; card->off = off; card->hot = hot; card->repaint(); }
        card->setDoing (at);
    }

    text (preset, now.preset.isEmpty() ? "Places to start" : now.preset);
    preset.setTitle ("Preset: " + preset.getButtonText());
    undo.setEnabled (now.canUndo); redo.setEnabled (now.canRedo);
    sideA.setToggleState (now.side == 'A', juce::dontSendNotification); sideB.setToggleState (now.side == 'B', juce::dontSendNotification);
    text (copy, now.side == 'A' ? "Copy to B" : "Copy to A"); copy.setTitle (copy.getButtonText());
    copy.setEnabled (now.sidesDiffer);
    text (learn, now.learning >= 0 ? "Stop listening" : now.learned ? "Learn again" : "Learn my levels"); learn.setTitle (learn.getButtonText());
    learn.setKind (now.learned && now.learning < 0 ? Button::Kind::plain : Button::Kind::main);
    hearResult.setToggleState (now.hearing == Hearing::result, juce::dontSendNotification);
    hearBefore.setToggleState (now.hearing == Hearing::before, juce::dontSendNotification);
    hearChange.setToggleState (now.hearing == Hearing::change, juce::dontSendNotification);
    sitsVoice.setToggleState (! onBeat, juce::dontSendNotification); sitsBeat.setToggleState (onBeat, juce::dontSendNotification);
    const auto faults = live.warnings.size();
    show (warning, faults > 0);
    text (warning, faults == 1 ? "1 warning" : juce::String (faults) + " warnings");
    warning.setTitle (faults > 0 ? "See: " + sayWarning (live.warnings[0]).headline : juce::String());
    says.set (words (live, now));
    if (changed) resized();
}

void StudioView::paint (juce::Graphics& g)
{
    g.fillAll (colour::dark);
    paintName (g, u);
}

void StudioView::resized()
{
    const auto fit = juce::jmin ((float) getWidth() / 1000.0f, (float) getHeight() / 640.0f);
    u = fit > 1.0f ? 1.0f + 0.6f * (fit - 1.0f) : 1.0f;
    for (auto* child : getChildren()) if (auto* s = dynamic_cast<Scaled*> (child)) s->u = u;
    const auto px = [this] (float v) { return roundToInt (v * u); };
    const int margin = px (32), gap = px (8);
    auto area = getLocalBounds();

    auto header = area.removeFromTop (px (52)).withTrimmedLeft (px (headerRoom)).withTrimmedRight (margin - px (10));
    const auto right = [&] (Button& b, juce::Rectangle<int>& row, int space)
    {
        b.place (row.removeFromRight (b.widthFor()).withSizeKeepingCentre (b.widthFor(), px (32)));
        row.removeFromRight (space);
    };
    right (copy, header, px (4)); right (sideB, header, px (2)); right (sideA, header, gap); right (redo, header, 0); right (undo, header, gap);
    const bool arrows = header.getWidth() > px (250);
    before.setVisible (arrows); after.setVisible (arrows);
    if (arrows) { header.setLeft (juce::jmax (header.getX(), header.getRight() - px (330))); right (after, header, px (2)); before.place (header.removeFromLeft (before.widthFor()).withSizeKeepingCentre (before.widthFor(), px (32))); header.removeFromLeft (px (2)); }
    preset.place (header.withSizeKeepingCentre (header.getWidth(), px (32)));
    name.setBounds (preset.getBounds().reduced (kRing));

    area.removeFromBottom (px (14));
    auto more = area.removeFromBottom (px (56)).withTrimmedLeft (margin).withTrimmedRight (margin);
    area.removeFromBottom (px (6));
    auto rail = area.removeFromBottom (px (132)).withTrimmedLeft (margin - px (4)).withTrimmedRight (margin - px (4));
    area.removeFromBottom (px (4));
    auto strip = area.removeFromBottom (px (48)).withTrimmedLeft (margin).withTrimmedRight (margin - px (10));

    right (hearChange, strip, px (2)); right (hearBefore, strip, px (2)); right (hearResult, strip, gap); right (learn, strip, gap);
    if (warning.isVisible()) right (warning, strip, gap);
    says.setBounds (strip.withTrimmedRight (px (6)));

    picture.setBounds (area);
    line.bottom = picture.getHeight() > 60 ? (float) picture.getHeight() - 46.0f * u : 0.0f;
    line.setBounds (area.withHeight (roundToInt (line.bottom)));

    for (int m = 0; m <= kModules; ++m)
    {
        auto box = rail.removeFromLeft (rail.getWidth() / (kModules + 1 - m));
        cards[(size_t) m]->setBounds (box);
        if (m < kModules) powers[(size_t) m]->setBounds (box.withTrimmedTop (px (2)).removeFromTop (px (30)).removeFromRight (px (24)).translated (-px (3), 0));
        dials[(size_t) m]->place (box.withTrimmedTop (px (34)).withTrimmedBottom (px (18)).reduced (px (8), 0));
    }

    if (sitsVoice.isVisible())
        for (auto* b : { &sitsBeat, &sitsVoice }) { b->place (more.removeFromRight (b->widthFor()).withSizeKeepingCentre (b->widthFor(), px (32))); more.removeFromRight (px (2)); }
    int count = 0;
    for (size_t i = kModules + 1; i < dials.size(); ++i) count += dials[i]->isVisible();
    if (count == 0) return;
    const auto wide = juce::jmin (px (170), more.getWidth() / count);
    for (size_t i = kModules + 1; i < dials.size(); ++i) if (dials[i]->isVisible()) dials[i]->place (more.removeFromLeft (wide).withSizeKeepingCentre (wide - px (6), px (46)));
}
}
