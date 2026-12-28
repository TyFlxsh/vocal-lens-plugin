#include "StudioView.h"

namespace vl
{
using juce::Colour;
using juce::Justification;
using juce::roundToInt;
using namespace ui;

namespace
{
    constexpr std::array<const char*, kModules> kNames { "Clean", "Smooth", "De-ess", "Ride", "Press", "Tone", "Warm", "Uncover", "Wide", "Space" };
    constexpr float kGap = 26;                              // between two names in the line
    constexpr std::array<Control, kModules> kMain { cLowCut, cSmooth, cEss, cRide, cPress, cPresence, cWarm, cRoom, cWidth, cReverb };

    // Each tool sits at its own point of one typeface: weight, bar, corners, teeth
    struct Face { float weight, bar, soft, jag; };
    constexpr std::array<Face, kModules> kFace {{ { 0.17f, 0.07f, 0, 0 }, { 0.34f, 0.13f, 30, 0 }, { 0.27f, 0.11f, 0, 1 }, { 0.27f, 0.135f, 0, 0 }, { 0.40f, 0.17f, 0, 0 },
                                                  { 0.31f, 0.12f, 0, 0 }, { 0.37f, 0.15f, 15, 0 }, { 0.30f, 0.12f, 0, 0 }, { 0.26f, 0.10f, 0, 0 }, { 0.21f, 0.085f, 20, 0 } }};

    // The dial says the module's name to a screen reader, except where the module is wider than the control.
    juce::String titleOf (Control c)     { return c == cEssHz ? "De-ess from" : c == cEchoTime ? "Echo time" : c == cEchoRepeat ? "Echo repeats" : c == cReverbSize ? "Reverb size" : c == cSmoothFocus ? "Smooth focus" : c == cPressSpeed ? "Press speed" : c == cPressMix ? "Press blend" : kControlInfo[(size_t) c].name; }

    // Under a small knob there is no room for whose frequency it is: the point on the graph wears a ring
    juce::String labelOf (Control c)     { return c == cAirHz ? "Air from" : c == cBodyHz ? "Body at" : c == cPresenceHz ? "Presence at" : c == cCutSlope || shapeOf (bandOf (c)).steep == c ? "Steepness" : kControlInfo[(size_t) c].name; }

    juce::String minus (const juce::String& s)   { return s.replaceCharacter ('-', (juce::juce_wchar) 0x2212); }
    juce::String hertz (float hz)                { return hz >= 1000 ? juce::String (hz / 1000, 1) + " kHz" : juce::String (roundToInt (hz)) + " Hz"; }
    juce::String signedDb (float db)             { return (db >= 0 ? "+" : utf8 ("\xe2\x88\x92")) + juce::String (std::abs (db), 1) + " dB"; }
}

namespace ui
{
//============================================================================== knobs
Knob::Knob (Control c, bool isBig) : which (c), big (isBig), rest (kControlInfo[(size_t) c].usual)
{
    const auto& i = kControlInfo[(size_t) c];
    begin (i.low, i.high, i.middle);
    textFromValueFunction = [c] (double v) { return minus (controlText (c, (float) v)); };
    setTitle (titleOf (c));
    setDescription (juce::String (i.name) + ": " + juce::String (i.says).substring (0, 1).toLowerCase() + juce::String (i.says).substring (1));
}

Knob::Knob (const juce::String& name, float low, float high, float usual) : which (kControls), big (true), rest (usual)
{
    begin (low, high, usual);
    textFromValueFunction = [] (double v) { return minus (controlText (cBody, (float) v)); };
    setTitle (name);
    setDescription ("Level: how loud the voice leaves this plug-in.");
}

void Knob::begin (float low, float high, float middle)
{
    setLookAndFeel (&look);
    setSliderStyle (which == kControls ? RotaryHorizontalDrag : RotaryHorizontalVerticalDrag);
    setTextBoxStyle (NoTextBox, false, 0, 0);
    juce::NormalisableRange<double> range (low, high);
    if (middle > low && middle < high) range.setSkewForCentre (middle);
    if (which == cEchoTime || which == cCutSlope) range.interval = 1;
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
    const auto by = [this] (double part)
    {
        const auto step = getNormalisableRange().interval > 0 ? (part > 0 ? 1.0 : -1.0) : 0.0;
        setValue (juce::approximatelyEqual (step, 0.0) ? proportionOfLengthToValue (juce::jlimit (0.0, 1.0, valueToProportionOfLength (getValue()) + part)) : getValue() + step, juce::sendNotificationSync);
        return true;
    };
    if (key == juce::KeyPress::upKey   || key == juce::KeyPress::rightKey) return by (0.01);
    if (key == juce::KeyPress::downKey || key == juce::KeyPress::leftKey)  return by (-0.01);
    if (key == juce::KeyPress::pageUpKey)                                  return by (0.1);
    if (key == juce::KeyPress::pageDownKey)                                return by (-0.1);
    if (key == juce::KeyPress::homeKey || key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) { setValue (rest, juce::sendNotificationSync); return true; }
    if (key == juce::KeyPress::returnKey && type)                          { type(); return true; }
    return false;
}

void Knob::mouseDown (const juce::MouseEvent& e)    { Ring::keyboard = false; ring.on = false; juce::Slider::mouseDown (e); }
void Knob::focusGained (FocusChangeType cause)      { ring.gained (cause); repaint(); }
void Knob::focusLost (FocusChangeType)              { repaint(); }

bool Knob::fits() const
{
    auto* me = const_cast<Knob*> (this);
    const auto wide = juce::jmax (juce::GlyphArrangement::getStringWidth (font (size (15), 700), me->shown()), which == kControls ? 0.0f : juce::GlyphArrangement::getStringWidth (font (size (15)), labelOf (which)));
    return (float) getWidth() >= wide;
}

void Knob::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const bool live = isEnabled(), held = isMouseButtonDown(), over = isMouseOver();
    const auto ink = skin->ink.withAlpha (live ? 1.0f : 0.5f);
    const auto n = share();
    const auto centred = [&g] (const juce::String& t, float cx, float cy, float h) { g.drawText (t, juce::Rectangle<float> (220, h).withCentre ({ cx, cy }), Justification::centred, false); };

    if (which == kControls)
    {
        const auto left = area.getX() + 12.0f * u, right = area.getRight() - 12.0f * u, y = area.getBottom() - 9.0f * u;
        g.setColour (ink);
        g.setFont (font (size (15), hot || held || over ? 700 : 400));
        g.drawText (hot ? "Level: clipping" : "Level " + shown(), area.withTrimmedRight (10.0f * u).withHeight (22.0f * u), Justification::centredRight, false);
        const auto x = left + (right - left) * n, home = left + (right - left) * 0.5f, r = (held ? 9.0f : over ? 8.0f : 6.0f) * u;
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (left, y - 1, right, y + 1));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (home, x), y - 2.5f * u, juce::jmax (home, x), y + 2.5f * u));
        g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre ({ x, y }));
        return ring.paint (g, *this, skin->ink);
    }
    if (orb == nullptr || orb->r < 3) return;

    // The heavy side of the ring points at the value, and the ring grows heavier the further the value is from rest.
    const auto push = juce::jmin (8.0f, orb->push * 0.5f) + (over || held ? 2.0f : 0.0f);
    const auto r = (orb->r + push) * u;
    const auto angle = (-135.0f + 270.0f * n) * juce::MathConstants<float>::pi / 180.0f;
    const bool middle = kControlInfo[(size_t) which].low < 0 && kControlInfo[(size_t) which].high > 0;
    const auto heavy = mix (0.13f, 0.34f, middle ? std::abs (n - 0.5f) * 2.0f : n);
    const auto hole = r * (1 - heavy - 0.05f), off = r * heavy * 0.9f;
    const auto lean = juce::jlimit (-0.12f, 0.12f, orb->turn * 0.03f);
    const auto c = juce::Point<float> (area.getCentreX(), (big ? area.getCentreY() : area.getY() + (12.0f + 37.0f) * u));
    const juce::Point<float> way (std::sin (angle), -std::cos (angle));
    const auto disc = [] (juce::Point<float> at_, float radius) { return juce::Rectangle<float> (2 * radius, 2 * radius).withCentre (at_); };
    {
        juce::Graphics::ScopedSaveState state (g);
        g.addTransform (juce::AffineTransform::scale (1 + lean, 1 - lean, c.x, c.y));
        juce::Path o;
        o.setUsingNonZeroWinding (false);
        o.addEllipse (disc (c, r));
        o.addEllipse (disc (c - way * off, hole));
        g.setColour (ink);
        g.fillPath (o);
        g.setColour (skin->paper());
        g.fillEllipse (disc (c + way * (r * 0.98f - 9.0f * u), (big ? 5.5f : 3.4f) * u));
        g.setColour (ink);
        for (const auto part : { 0.0f, 0.5f, 1.0f })
        {
            const auto a = (-135.0f + 270.0f * part) * juce::MathConstants<float>::pi / 180.0f;
            const juce::Point<float> to (std::sin (a), -std::cos (a));
            g.drawLine ({ c + to * (r + 5 * u), c + to * (r + (juce::exactlyEqual (part, 0.5f) ? 9.0f : 12.0f) * u) }, 2.0f * u);
        }
        if (big && doing > 0.02f)                           // how hard it works at this moment
        {
            juce::Path arc;
            const auto from = juce::MathConstants<float>::pi * 1.25f, inside = juce::jmax (3.0f, hole - 10.0f * u);
            arc.addCentredArc (c.x - way.x * off, c.y - way.y * off, inside, inside, 0, from, from + juce::MathConstants<float>::pi * 1.5f * clamp (doing), true);
            g.setColour (skin->change);
            g.strokePath (arc, juce::PathStrokeType (7.0f * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    const auto grown = clamp ((orb->r - 0.6f * orb->tr) / juce::jmax (1.0f, 0.4f * orb->tr));        // the words wait until the knob is there
    if (grown <= 0) return;
    g.setColour (skin->ink.withAlpha (grown * (live ? 1.0f : 0.6f)));
    const auto line = size (15) * 1.18f;
    const auto x = big ? c.x - way.x * off : c.x, y = big ? c.y - way.y * off : c.y + (37.0f + 21.0f) * u;
    g.setFont (font (size (15)));
    centred (labelOf (which), x, y - (big ? line * 0.5f : 0), line);
    g.setFont (font (size (15), 700));
    centred (shown(), x, y + (big ? line * 0.5f : line), line);
    ring.paint (g, *this, skin->ink);
}

//============================================================================== the line of names
Name::Name (const juce::String& title, bool sw) : juce::Button (title), isSwitch (sw)      { setTitle (title); setPaintingIsUnclipped (true); }

bool Name::keyPressed (const juce::KeyPress& key)
{
    Ring::keyboard = true;
    if (key != juce::KeyPress::returnKey && key != juce::KeyPress::spaceKey) return false;
    if (isEnabled() && onClick) onClick();
    return true;
}
void Name::mouseDown (const juce::MouseEvent& e)        { Ring::keyboard = false; juce::Button::mouseDown (e); }
void Name::focusGained (FocusChangeType cause)          { ring.gained (cause); juce::Button::focusGained (cause); }

void Name::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto area = getLocalBounds().toFloat();
    if (isSwitch)
    {
        g.setColour (skin->pale().withAlpha (isEnabled() ? 1.0f : 0.5f));
        g.setFont (font (size (14), over ? 700 : 400));
        g.drawText (getButtonText(), area.withTrimmedLeft (4.0f * u), Justification::centredLeft, false);
    }
    else if (over && isEnabled())
    {
        g.setColour (skin->pale());
        g.fillRect (area.reduced (8.0f * u, 0).removeFromBottom (3.0f * u));
    }
    ring.paint (g, *this, skin->pale());
}

//============================================================================== the points of the graph
ToneLine::ToneLine()                { setTitle ("Tone line"); setAccessible (false); setRepaintsOnMouseActivity (false); }

juce::Point<float> ToneLine::placeOf (int p) const
{
    juce::Point<float> page;
    if (p == 0)      page = { juce::jmax (kLeft + 14, xOf (now[cLowCut])), yOf (now[cLowCut] > kNoCut + 0.5f ? -3.0f : 0.0f) };
    else if (p == 4) page = { xOf (now[cEssHz]), 346 };
    else             page = { xOf (now[shapeOf (points[(size_t) p]).hz]), yOf (now[(size_t) points[(size_t) p]]) };
    return page.transformedBy (place.onto) - getPosition().toFloat();
}

int ToneLine::pointAt (juce::Point<float> at) const
{
    int best = -1;
    auto near_ = 20.0f * place.u;
    for (int p = 0; p < (int) points.size(); ++p) if (const auto d = placeOf (p).getDistanceFrom (at); shows (p) && d < near_) { best = p; near_ = d; }
    return best;
}

bool ToneLine::set (const Settings& s, int m)
{
    const bool changed = m != module || s != now;
    now = s;
    if (m != module) held = over = -1;
    module = m;
    return changed;
}

void ToneLine::mouseMove (const juce::MouseEvent& e)        { if (const auto p = pointAt (e.position); p != over) { over = p; if (p >= 0) touched = points[(size_t) p]; notches = 0; setMouseCursor (p >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); repaint(); } }
void ToneLine::mouseDown (const juce::MouseEvent& e)        
{
    held = pointAt (e.position);
    if (held < 0) return;
    touched = points[(size_t) held];
    aim = place.back (placeOf (held) + getPosition().toFloat());
    if (held > 0 && held < 4) aim.y = yOf (now[(size_t) touched]);
    last = place.back (e.position + getPosition().toFloat());
    pending = {};
    wakeX = wakeY = false;
    begin (touched);
}
void ToneLine::mouseUp (const juce::MouseEvent&)            { if (held >= 0) end (points[(size_t) held]); held = -1; repaint(); }
void ToneLine::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto p = pointAt (e.position);
    if (p < 0) return;
    const auto c = points[(size_t) p];
    const auto shape = shapeOf (c);
    begin (c);
    for (const auto k : { shape.steep, shape.hz, c }) if (k != kControls) turnTo (k, kControlInfo[(size_t) k].usual);
    end (c);
}

void ToneLine::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto p = held >= 0 ? held : pointAt (e.position);
    if (p < 0 || shapeOf (points[(size_t) p]).steep == kControls) return;
    const auto c = shapeOf (points[(size_t) p]).steep;
    const auto& info = kControlInfo[(size_t) c];
    const auto by = (std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY) * (w.isReversed ? -1.0f : 1.0f);
    if (held < 0) { over = p; wheel (c); }
    if (c != cCutSlope) return turnTo (c, juce::jlimit (info.low, info.high, now[(size_t) c] * std::exp (by * (e.mods.isShiftDown() ? 0.2f : 1.0f))));
    notches += by;                                          // a touch pad sends many small ones
    if (std::abs (notches) < 0.2f) return;
    turnTo (c, juce::jlimit (info.low, info.high, std::round (now[(size_t) c]) + (notches > 0 ? 1.0f : -1.0f)));
    notches = 0;
}

void ToneLine::mouseDrag (const juce::MouseEvent& e)
{
    if (held < 0 || ! e.mouseWasDraggedSinceMouseDown()) return;
    const auto c = points[(size_t) held];
    const bool both = held > 0 && held < 4;
    const auto page = place.back (e.position + getPosition().toFloat());
    pending += (page - last) * (e.mods.isShiftDown() ? 0.2f : 1.0f);
    last = page;
    // Each direction wakes up on its own, so that a straight move changes one thing only
    if (both) { wakeX = wakeX || std::abs (pending.x) > (wakeY ? 14.0f : 4.0f); wakeY = wakeY || std::abs (pending.y) > (wakeX ? 14.0f : 4.0f); }
    if (wakeX || ! both)
    {
        aim.x += std::exchange (pending.x, 0.0f);
        const auto hz = kLowHz * std::pow (kHighHz / kLowHz, (aim.x - kLeft) / kWide);
        const auto k = c == cEssHz ? cEssHz : shapeOf (c).hz;
        const auto& info = kControlInfo[(size_t) k];
        turnTo (k, c == cLowCut && hz < kLowHz * 1.04f ? kNoCut : juce::jlimit (info.low, info.high, hz));
    }
    if (wakeY && ! juce::exactlyEqual (pending.y, 0.0f))
    {
        aim.y += std::exchange (pending.y, 0.0f);
        turnTo (c, juce::jlimit (-12.0f, 12.0f, (kZero - aim.y) / kPerDb));
    }
}

void ToneLine::paint (juce::Graphics& g)
{
    std::array<int, points.size()> order;
    std::iota (order.begin(), order.end(), 0);
    const auto front = held >= 0 ? held : over;
    std::stable_partition (order.begin(), order.end(), [front] (int p) { return p != front; });      // the one in the hand lies on top
    std::vector<juce::Rectangle<float>> tags;
    for (const auto p : order)
    {
        if (! shows (p)) continue;
        const auto at_ = placeOf (p);
        const auto c = points[(size_t) p];
        const auto r = (p == held ? 17.0f : p == over ? 15.0f : 12.0f) * u;
        g.setColour (skin->ink);
        if (c == cEssHz) g.fillRect (juce::Rectangle<float>::leftTopRightBottom (at_.x - 1.5f * u, at_.y, at_.x + 1.5f * u, (float) getHeight()));
        if (p > 0 && p < 4)                                  // a thread to the line, where the others pull it elsewhere
        {
            const auto on = place.box (0, yOf (toneDb (now, now[shapeOf (c).hz])), 1, 1).toFloat().getY() - (float) getY();
            if (std::abs (on - at_.y) > r) g.drawLine (at_.x, at_.y, at_.x, on, 1.5f * u);
            if (c == band)
            {
                const auto ring = juce::Rectangle<float> (2 * r, 2 * r).withCentre (at_).expanded (5.0f * u);
                g.setColour (skin->paper()); g.fillEllipse (ring.expanded (2.5f * u));
                g.setColour (skin->ink);     g.drawEllipse (ring, 2.5f * u);
            }
        }
        g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (at_));
        g.setColour (skin->paper());
        g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (at_).reduced (r * 0.48f));

        auto text = juce::String (kControlInfo[(size_t) c].name) + " " + minus (controlText (c, now[(size_t) c]));
        if (const auto shape = shapeOf (c); p == front && shape.steep != kControls)
            for (const auto k : { shape.hz, shape.steep }) if (k != c) text << utf8 ("  \xc2\xb7  ") << controlText (k, now[(size_t) k]);
        const auto f = font (size (15), 700);
        const auto wide = juce::GlyphArrangement::getStringWidth (f, text) + 14.0f * u;
        const auto up = at_.y > 52.0f * u ? -1.0f : 1.0f;      // under the point where the knobs are close
        auto tag = juce::Rectangle<float> (wide, 21.0f * u).withCentre ({ juce::jlimit (wide * 0.5f, juce::jmax (wide * 0.5f, (float) getWidth() - wide * 0.5f), at_.x), at_.y + up * 31.0f * u });
        for (int tries = 0; tries < 3 && std::any_of (tags.begin(), tags.end(), [&tag] (auto& t) { return t.intersects (tag); }); ++tries) tag.translate (0, (up < 0 && tag.getY() > 24.0f * u ? -24.0f : 24.0f) * u);
        tags.push_back (tag);
        g.fillRect (tag);
        g.setColour (skin->ink);
        g.setFont (f);
        g.drawText (text, tag, Justification::centred, false);
    }
}

}

//============================================================================== the page
struct StudioView::Readout : juce::Component                // hands every movement on to the knob it shows
{
    explicit Readout (StudioView& v) : view (v)     { setAccessible (false); setMouseCursor (juce::MouseCursor::UpDownResizeCursor); setRepaintsOnMouseActivity (false); }
    Knob* knob() const                              { return view.dialFor (held != kControls ? held : view.focus); }
    void mouseDown (const juce::MouseEvent& e) override     { held = view.focus; if (auto* k = knob(); k != nullptr && k->isEnabled()) k->mouseDown (e.getEventRelativeTo (k)); else held = kControls; }
    void mouseDrag (const juce::MouseEvent& e) override     { if (held != kControls) knob()->mouseDrag (e.getEventRelativeTo (knob())); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (held == kControls) return;
        auto* k = knob();
        k->mouseUp (e.getEventRelativeTo (k));
        if (! e.mouseWasDraggedSinceMouseDown() && e.getNumberOfClicks() == 1) view.typeValue (true);       // a plain press: type the number
        held = kControls;
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { if (auto* k = knob()) k->mouseWheelMove (e.getEventRelativeTo (k), w); }
    StudioView& view;
    Control held = kControls;
};

StudioView::StudioView (Coach& c, Studio& st, Picker& p)
    : coach (c), studio (st),
      preset ("Untouched", Button::Kind::quiet), before ("", Button::Kind::quiet), after ("", Button::Kind::quiet), undo ("Undo", Button::Kind::quiet), redo ("Redo", Button::Kind::quiet),
      sideA ("A", Button::Kind::quiet), sideB ("B", Button::Kind::quiet), copy ("Copy to B", Button::Kind::quiet), learn ("Learn my levels", Button::Kind::main), warning ("", Button::Kind::quiet),
      hearResult ("Result", Button::Kind::quiet), hearBefore ("Before", Button::Kind::quiet), hearChange ("Change only", Button::Kind::quiet), hearOne ("One speaker", Button::Kind::quiet),
      sitsVoice ("On the voice", Button::Kind::quiet), sitsBeat ("On the beat", Button::Kind::quiet), power ("On", Button::Kind::quiet), says (14, 400, Justification::centred),
      guests (p, st), runs ("Runs on VocalLens", Button::Kind::quiet)
{
    setTitle ("VocalLens Studio");
    float all = 0;
    for (const auto* n : kNames) all += setLine (juce::String (n).toUpperCase(), 0, 0, 0.3f, 0.1f, 1).end;
    const auto unit = (kWide - kGap * (kModules - 1)) / all;
    auto x = kLeft;
    for (size_t m = 0; m < kModules; ++m)
    {
        const auto text = juce::String (kNames[m]).toUpperCase();
        small[m] = setLine (text, x, 0, 0.3f, 0.1f, unit);
        large[m] = setLine (text, kLeft + 90, kWide - 150, kFace[m].weight, 0.085f);
        flights[m].resize ((size_t) text.length());
        x = small[m].end + kGap;
    }

    addAndMakeVisible (line);
    line.begin = [this] (Control k)
    {
        close(); take (k); open (k);
        for (const auto other : { shapeOf (k).hz, shapeOf (k).steep }) if (other != kControls && other != k) { beside.push_back (other); studio.beginMove (other); }
    };
    line.wheel = [this] (Control k) { take (k); open (k); closeAt = juce::Time::getMillisecondCounter() + 500; };
    line.move  = [this] (Control k, float v) { studio.setValue (k, v); now(); };
    line.end   = [this] (Control) { close(); };
    readout = std::make_unique<Readout> (*this);
    addAndMakeVisible (*readout);

    for (auto* b : { &preset, &before, &after, &undo, &redo, &sideA, &sideB, &copy, &learn, &hearResult, &hearBefore, &hearChange, &hearOne, &sitsVoice, &sitsBeat, &power }) addAndMakeVisible (*b);
    addChildComponent (warning);
    addAndMakeVisible (says);
    for (auto* b : { &learn, &hearResult, &hearBefore, &hearChange, &hearOne, &sitsVoice, &sitsBeat }) b->onFloor = true;
    says.onFloor = true;
    before.setIcon (Button::Icon::before); before.setTitle ("Previous preset");
    after.setIcon (Button::Icon::after);   after.setTitle ("Next preset");
    warning.setIcon (Button::Icon::warn);
    preset.design = 19;
    for (auto* b : { &hearResult, &hearBefore, &hearChange, &hearOne, &power }) b->lies = Justification::centredLeft;
    for (auto* b : { &copy, &sitsBeat }) b->lies = Justification::centredRight;
    sideA.setTitle ("Settings A"); sideB.setTitle ("Settings B");
    hearResult.setTitle ("Hear the result"); hearBefore.setTitle ("Hear the voice before"); hearChange.setTitle ("Hear only the change"); hearOne.setTitle ("Hear it on one speaker");
    preset.mayShorten();

    preset.onClick = [this] { listPresets (! presets.isVisible()); };
    before.onClick = [this] { loadPreset (presetAt - 1); };
    after.onClick  = [this] { loadPreset (presetAt + 1); };
    undo.onClick   = [this] { close(); studio.undoMove(); };
    redo.onClick   = [this] { close(); studio.redoMove(); };
    sideA.onClick  = [this] { close(); studio.chooseSide ('A'); };
    sideB.onClick  = [this] { close(); studio.chooseSide ('B'); };
    copy.onClick   = [this] { close(); studio.copySide(); };
    learn.onClick  = [this] { studio.learn (live.learning < 0); };
    warning.onClick = [this] { if (toCheck) toCheck(); };
    power.onClick  = [this] { flip (tool()); };
    hearResult.onClick = [this] { studio.hearAs (Hearing::result); };
    hearBefore.onClick = [this] { studio.hearAs (live.hearing == Hearing::before ? Hearing::result : Hearing::before); };
    hearChange.onClick = [this] { studio.hearAs (live.hearing == Hearing::change ? Hearing::result : Hearing::change); };
    hearOne.onClick    = [this] { studio.hearAs (live.hearing == Hearing::oneSpeaker ? Hearing::result : Hearing::oneSpeaker); };
    sitsVoice.onClick = [this] { set (cRole, 0); };
    sitsBeat.onClick  = [this] { set (cRole, 1); };

    for (int m = 0; m < kModules; ++m)
    {
        auto& n = *names.emplace_back (std::make_unique<Name> ("Open " + juce::String (kNames[(size_t) m]), false));
        n.onClick = [this, m] { choose (m); };
        addAndMakeVisible (n);
        auto& sw = *switches.emplace_back (std::make_unique<Name> (kControlInfo[(size_t) switchOf ((Module) m)].name, true));
        sw.onClick = [this, m] { flip (m); };
        sw.setTooltip (juce::String (kNames[(size_t) m]) + " on or off");
        addAndMakeVisible (sw);
    }
    for (int k = cVoiceAt; k < kControls; ++k)
        if (! isSwitch (k)) dials.push_back (std::make_unique<Knob> ((Control) k, std::find (kMain.begin(), kMain.end(), (Control) k) != kMain.end()));
    dials.push_back (std::make_unique<Knob> ("Level", -24.0f, 24.0f, 0.0f));
    for (auto& d : dials)
    {
        auto* k = d.get();
        addChildComponent (*k);
        k->onDragStart   = [this, k] { if (k->which != kControls) { close(); take (k->which); open (k->which); } closeAt = 0; };
        k->onDragEnd     = [this, k] { if (k->which != kControls) closeAt = juce::Time::getMillisecondCounter() + 500; };     // a wheel sends one of these for every notch
        k->onValueChange = [this, k] { moved (*k); };
        if (k->which != kControls) k->type = [this, k] { focus = k->which; typeValue (true); };
    }
    dials.back()->setVisible (true);

    for (auto* t : { &name, &entry })
    {
        t->setFont (font (18, 700));
        t->setJustification (Justification::centred);
        t->setBorder ({});
        t->setInputRestrictions (60);
        t->onEscapeKey = t->onFocusLost = [this] { nameSettings (false); typeValue (false); };
        addChildComponent (*t);
    }
    name.setTitle ("Name for these settings");
    name.onReturnKey = [this]
    {
        const auto wanted = name.getText().trim();
        if (! studio.savePreset (wanted, wanted == replaces)) { replaces = wanted; return; }        // the sentence below asks, and Enter answers
        nameSettings (false);
        list = studio.presets();
        for (int i = 0; i < (int) list.size(); ++i) if (list[(size_t) i].name == studio.studio().preset) presetAt = i;
    };
    entry.onReturnKey = [this] { takeValue(); };
    presets.pick = [this] (int i) { listPresets (false); if (i < 0) nameSettings (true); else { loadPreset (i); preset.grabKeyboardFocus(); } };
    presets.leave = [this] { listPresets (false); preset.grabKeyboardFocus(); };
    runs.setTitle ("Runs on VocalLens: choose a plug-in");
    runs.setIcon (Button::Icon::up);
    runs.mayShorten();
    runs.lies = Justification::centredLeft;
    runs.onClick = [this] { close(); if (guests.isUp()) guests.shut(); else guests.show (ui::PickerView::roleFor (tool())); };
    guests.left = [this] { if (runs.isShowing()) runs.grabKeyboardFocus(); };
    addChildComponent (runs);
    addChildComponent (guests);
    addChildComponent (presets);
    addMouseListener (this, true);                          // a press anywhere else closes the list

    list = studio.presets();
    stripes.wear (chosen);
    for (auto& f : flights[(size_t) chosen]) f.q = 1;
    onness.fill (1);
    seat();
    for (auto& o : stripes.orbs) o.sit();
    setSize (1280, 800);
    now();
}

StudioView::~StudioView()   { removeMouseListener (this); close(); }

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
    for (const auto k : std::exchange (beside, {})) studio.endMove (k);
    closeAt = 0;
}
void StudioView::take (Control c)
{
    const auto b = bandOf (c);
    if (b == line.band || (b != cBody && b != cPresence && b != cAir)) return;
    const auto was = shapeOf (std::exchange (line.band, b)), is = shapeOf (b);
    for (const auto [from, to] : { std::pair { dialFor (was.hz), dialFor (is.hz) }, std::pair { dialFor (was.steep), dialFor (is.steep) } })
    {
        if (from->orb == nullptr) continue;                 // Tone is not on the page
        to->orb = std::exchange (from->orb, nullptr);
        to->setBounds (from->getBounds());
        from->setVisible (false); to->setVisible (true);
        if (! calm()) const_cast<Orb*> (to->orb)->push = 8;
    }
}
void StudioView::set (Control c, float v)       { close(); studio.beginMove (c); studio.setValue (c, v); studio.endMove (c); }
void StudioView::flip (int m)                   { const auto k = switchOf ((Module) m); set (k, studio.value (k) > 0.5f ? 0.0f : 1.0f); }

void StudioView::moved (Knob& k)
{
    if (k.which == kControls) return coach.setGain ((float) k.getValue());
    const bool held = k.isMouseButtonDown() || readout->held == k.which;
    take (k.which);
    open (k.which);
    closeAt = held ? 0 : juce::Time::getMillisecondCounter() + 500;
    focus = k.which;
    studio.setValue (k.which, (float) k.getValue());
    now();
}

std::vector<Control> StudioView::controls() const
{
    if (onBeat) return { cRoom, cVoiceAt, cBeatAt };
    std::vector<Control> c { kMain[(size_t) chosen] };
    for (const auto k : { cLowCut, cCutSlope, cQuiet, cVoiceAt, cBeatAt, cSmoothFocus, cEssHz, cRideBeat, cPressSpeed, cPressMix, cBody, cAir, cWideLow, cReverbSize, cEcho, cEchoTime, cEchoRepeat, cDuck })
        if (k != c[0] && (int) kControlInfo[(size_t) k].module == chosen) c.push_back (k);
    if (chosen == (int) Module::tone) { const auto shape = shapeOf (line.band); c.push_back (shape.hz); c.push_back (shape.steep); }
    return c;
}

Knob* StudioView::dialFor (Control c) const
{
    for (auto& d : dials) if (d->which == c) return d.get();
    return nullptr;
}

void StudioView::seat()
{
    const auto all = controls();
    for (auto& d : dials) if (d->which != kControls) { d->orb = nullptr; d->setVisible (false); }
    for (size_t i = 0; i < stripes.orbs.size(); ++i)
    {
        auto& o = stripes.orbs[i];
        const bool used = i < all.size();
        const auto j = (float) i - 1;
        o.tx = i == 0 || ! used ? 1085.0f : all.size() < 4 ? 912 - j * 150 : 930 - j * 112;
        o.ty = i == 0 || ! used ? 214.0f  : all.size() < 4 ? 186.0f : 132.0f + (float) ((i - 1) & 1) * 82;
        o.tr = ! used ? 0.0f : i == 0 ? 88.0f : 37.0f;
        if (used) { auto* d = dialFor (all[i]); d->orb = &o; d->setVisible (true); }
    }
    focus = all[0];
    figureIn = 0;
    resized();
}

void StudioView::choose (int m)
{
    if (m == chosen || onBeat) return;
    close();
    for (const auto k : { chosen, m })
        for (size_t j = 0; j < flights[(size_t) k].size(); ++j) flights[(size_t) k][j].wait = (k == m ? 0.05f : 0.0f) + (float) j * 0.035f;
    chosen = m;
    if (guests.isUp()) { if (const auto role = ui::PickerView::roleFor (m); role >= 0) guests.show (role); else guests.shut(); }
    seat();
    stripes.turnTo (m, { (small[(size_t) m].letters[0].x + small[(size_t) m].end) * 0.5f, 668 });
    dress();
    now();
}

void StudioView::loadPreset (int i)
{
    close();
    list = studio.presets();
    presetAt = (i + (int) list.size()) % juce::jmax (1, (int) list.size());
    studio.loadPreset (presetAt);
    if (! calm()) for (size_t k = 0; k < controls().size(); ++k) stripes.orbs[k].push = 14;
}

void StudioView::listPresets (bool show)
{
    if (show == presets.isVisible()) return;
    preset.setToggleState (show, juce::dontSendNotification);
    if (show)
    {
        list = studio.presets();
        int at_ = -1;
        for (int i = 0; i < (int) list.size(); ++i) if (live.preset.upToLastOccurrenceOf (" *", false, false) == list[(size_t) i].name || live.preset == list[(size_t) i].name) at_ = i;
        presets.show (list, at_);
        unfold = calm() ? 1.0f : 0.0f;
        presets.setVisible (true);
        presets.toFront (false);
        presets.grabKeyboardFocus();
        resized();
    }
    else presets.setVisible (false);
}

void StudioView::mouseDown (const juce::MouseEvent& e)
{
    if (presets.isVisible() && e.eventComponent != &preset && e.eventComponent != &presets && ! presets.isParentOf (e.eventComponent)) listPresets (false);
}

void StudioView::nameSettings (bool start)
{
    if (start == name.isVisible()) return;
    replaces.clear();
    name.setVisible (start);
    preset.setVisible (! start);
    if (! start) return;
    name.setTextToShowWhenEmpty ("Name, then Enter", skin().pale());
    name.clear();
    name.grabKeyboardFocus();
}

void StudioView::typeValue (bool start)
{
    if (start == entry.isVisible()) return;
    if (start && ! dialFor (focus)->isEnabled()) return;
    entry.setVisible (start);
    if (! start) return;
    entry.setTitle ("Type a value for " + dialFor (focus)->getTitle());
    entry.setText (dialFor (focus)->shown(), false);
    entry.selectAll();
    entry.grabKeyboardFocus();
}

void StudioView::takeValue()
{
    const auto text = entry.getText().trim().replaceCharacter ((juce::juce_wchar) 0x2212, '-').replaceCharacter (',', '.');
    const auto c = focus;
    const auto& info = kControlInfo[(size_t) c];
    auto v = (juce::String (info.unit) == "Q" ? text.retainCharacters ("0123456789.") : text).getFloatValue();
    bool known = text.containsAnyOf ("0123456789");
    if (c == cEchoTime)
    {
        known = false;
        for (size_t i = 0; i < kEchoTimes.size(); ++i) if (text.equalsIgnoreCase (kEchoTimes[i])) { v = (float) i; known = true; }
    }
    else if (c == cCutSlope)                                                 v = std::round (v / 12) - 1;
    else if (text.equalsIgnoreCase ("off"))                                  { v = info.usual; known = true; }
    else if (juce::String (info.unit) == "Hz" && text.containsIgnoreCase ("k")) v *= 1000.0f;
    typeValue (false);
    if (known) set (c, juce::jlimit (info.low, info.high, v));
    if (auto* d = dialFor (c)) d->grabKeyboardFocus();
}

bool StudioView::keyPressed (const juce::KeyPress& key)
{
    const auto n = key.getTextCharacter();
    if (key.getModifiers().isAnyModifierKeyDown() || n < '0' || n > '9' || onBeat) return false;
    choose (n == '0' ? 9 : (int) (n - '1'));               // as they lie on the keyboard
    return true;
}

//==============================================================================
juce::String StudioView::words (const Live& heard, const StudioLive& st) const
{
    if (replaces.isNotEmpty()) return "You already have a preset called " + utf8 ("\xe2\x80\x9c") + replaces + utf8 ("\xe2\x80\x9d") + ". Press Enter again to replace it, or type another name.";
    if (st.problem.isNotEmpty()) return st.problem;
    if (st.learning >= 1) return heard.hostPlaying ? "That is enough to work with. Let it play on into your loudest part and it gets better. It ends when the song stops." : "Learned. Stop listening, or play on.";
    if (st.learning >= 0) return heard.hostPlaying ? "Listening to you sing: " + juce::String (roundToInt (100 * st.learning)) + "%. The loudest part tells most." : "Play the loudest part of your song.";
    if (const auto p = line.lit(); p != kControls && p != cEssHz)
        return juce::String (bandOf (p) == cLowCut || p == cCutSlope ? "Drag sideways: where the cut begins." : "Drag sideways: where it works. Up and down: how much.") + " Wheel: how steep. Shift: fine. Double-click: back to rest.";
    for (auto& d : dials)
        if (d->isVisible() && (d->isMouseOverOrDragging() || (Ring::keyboard && d->hasKeyboardFocus (false)))) return d->getDescription();
    if (! onBeat && heard.voiceHeard)
        for (size_t m = 0; m < kModules; ++m)
            if (names[m]->isOver() || (Ring::keyboard && names[m]->hasKeyboardFocus (false)))
            {
                const auto share = roundToInt (100 * juce::square (st.wide[m]));
                return "After " + juce::String (kNames[m]) + (share < 1 ? " the voice stands in one point: both speakers play the same." : ", " + juce::String (share) + "% of the voice's power is in the sides. One speaker does not play that part.");
            }
    if (st.hearing == Hearing::before) return st.matchKnown ? "You hear the voice before all this, set to the same loudness (" + signedDecibels (st.matchDb) + ") so louder cannot win." : "You hear the voice before all this. Its loudness is matched after a few seconds of singing.";
    if (st.hearing == Hearing::change) return "You hear only what is added or taken away.";
    if (st.hearing == Hearing::oneSpeaker) return "You hear both sides played by one speaker, as on a phone. The Result line shows what is left. The beat stays as it is.";
    if (! onBeat && chosen == (int) Module::wide && st.oneChannel) return "This track has one channel, so nothing can be opened here. Put VocalLens on a stereo track.";
    if (onBeat) return heard.beatByCopy ? "This copy lets the one on your voice hear the beat. Uncover makes room for the words here." : "This copy sits on the beat. Put another VocalLens on your voice: the two find each other.";
    if (! st.learned) return "Let VocalLens hear how loud you sing first. Every dial measures from there.";
    if (const auto more = st.arrivesAt - s[cVoiceAt]; heard.voiceHeard && more > kMuchLouder)      // learned on a quiet verse, now comes the hook
        return "Your voice now comes in " + juce::String (roundToInt (more)) + " dB louder than what VocalLens learned, so the dials work harder. Learn again on this part.";
    if (! heard.beatArrived && heard.voiceHeard) return "No beat arrives. Put a second VocalLens on the beat's mixer track and choose " + utf8 ("\xe2\x80\x9c") + "On the beat" + utf8 ("\xe2\x80\x9d") + " there.";
    return dialFor (kMain[(size_t) chosen])->getDescription();
}

juce::String StudioView::work() const
{
    const auto m = tool();
    if (! voiceHeard || s[(size_t) switchOf ((Module) m)] < 0.5f) return {};
    const auto doing = live.doing[(size_t) m];
    const auto peak = [this] (bool up)
    {
        size_t best = 0;
        for (size_t i = 0; i < live.shape.size(); ++i) if (up ? live.shape[i] > live.shape[best] : live.shape[i] < live.shape[best]) best = i;
        return std::pair { shapeHz ((int) best), live.shape[best] };
    };
    switch ((Module) m)
    {
        case Module::smooth: { const auto [hz, db] = peak (false); return db < -0.5f ? "Holding back " + hertz (hz) : juce::String(); }
        case Module::room:   { const auto [hz, db] = peak (true);  return db > 0.5f ? signedDb (db) + " at " + hertz (hz) : juce::String(); }
        case Module::clean:  return doing < -1 ? "Between the lines " + signedDb (doing) : juce::String();
        case Module::ess: case Module::ride: case Module::press: return std::abs (doing) > 0.05f ? "Now " + signedDb (doing) : juce::String();
        case Module::warm:   return doing < -0.5f && doing > -60 ? "Harmonics " + juce::String (roundToInt (-doing)) + " dB under the voice" : juce::String();
        case Module::space:  return doing < -0.5f && doing > -60 ? "Rings " + juce::String (roundToInt (-doing)) + " dB under the voice" : juce::String();
        case Module::wide:   return juce::exactlyEqual (doing, 0.0f) ? juce::String() : doing < -45 ? juce::String ("Folded into one point") : "Sides " + juce::String (std::abs (roundToInt (doing))) + (doing < 0 ? " dB under the middle" : " dB over the middle");
        case Module::tone:   break;
    }
    return {};
}

bool StudioView::frame (float seconds)
{
    if (closeAt != 0 && juce::Time::getMillisecondCounter() > closeAt) close();
    const auto heard = coach.live();
    const auto was = live;
    const auto wasSet = s;
    live = studio.studio();
    for (int k = 0; k < kControls; ++k) s[(size_t) k] = studio.value ((Control) k);
    voiceHeard = heard.voiceHeard;
    bool moved = s != wasSet || live.hearing != was.hearing || ! juce::exactlyEqual (live.learning, was.learning);

    if (const bool sits = s[cRole] > 0.5f; sits != onBeat)          // the copy on the beat has one tool
    {
        close();
        onBeat = sits;
        for (size_t m = 0; m < kModules; ++m)
            for (size_t j = 0; j < flights[m].size(); ++j) flights[m][j].wait = (float) j * 0.035f;
        seat();
        stripes.turnTo (sits ? kBeatWorld : chosen, { sits ? 1200.0f : 1100.0f, 766 });
        dress();
        moved = true;
    }
    const auto t = (size_t) tool();

    // Whose value stands in the big figure
    auto wanted = focus;
    if (const auto p = line.lit(); p != kControls) wanted = p;
    else if (readout->held == kControls && ! entry.isVisible())
        for (auto& d : dials) if (d->isVisible() && d->which != kControls && (d->isMouseOverOrDragging() || (Ring::keyboard && d->hasKeyboardFocus (false)))) wanted = d->which;
    if (wanted != focus) { focus = wanted; figureIn = calm() ? 1.0f : 0.0f; moved = true; }
    lively = figureIn < 1;
    if (figureIn < 1) { figureIn += (1 - figureIn) * ease (9, seconds); if (figureIn > 0.995f) figureIn = 1; moved = true; }

    moved = heights.advance (heard, seconds, onBeat) || moved;
    if (onBeat) std::swap (heights.crest, heights.drum);        // there the beat stretches the letters

    const auto follow = [&] (float& x, float target, float up, float down)
    {
        if (juce::exactlyEqual (x, target)) return;
        x += (target - x) * ease (target > x ? up : down, seconds);
        if (std::abs (target - x) < 0.003f) x = target;
        moved = true;
    };
    for (size_t m = 0; m < kModules; ++m)
    {
        const auto d = live.doing[m];
        const bool on = s[(size_t) switchOf ((Module) m)] > 0.5f && (! onBeat || (Module) m == Module::room);
        const auto force = ! on || juce::exactlyEqual (d, 0.0f) ? 0.0f
                         : (Module) m == Module::wide ? std::abs (s[cWidth]) / 100
                         : (Module) m == Module::warm || (Module) m == Module::space ? clamp (1 + d / 48)
                         : clamp (std::abs (d) / ((Module) m == Module::ess || (Module) m == Module::press ? 11.0f : 6.0f));
        const auto still = (Module) m == Module::tone && on ? clamp ((std::abs (s[cBody]) + std::abs (s[cPresence]) + std::abs (s[cAir])) / 14) : 0.0f;
        follow (acts[m], juce::jmax (force, still), 22, 6);
        follow (glow[m], acts[m], 10, 3);
        follow (onness[m], on ? 1.0f : 0.0f, 9, 9);
        follow (wides[m], live.hearing == Hearing::oneSpeaker ? 0.0f : live.wide[m], 9, 9);
    }
    const auto doing = [this] (Module m) { return onBeat || s[(size_t) switchOf (m)] < 0.5f ? 0.0f : live.doing[(size_t) m]; };
    follow (essBody,  clamp (-doing (Module::ess) / 9), 4, 1.5f);
    follow (pressing, clamp (-doing (Module::press) / 9), 14, 5);
    follow (lift,     juce::jlimit (-34.0f, 34.0f, doing (Module::ride) * 5.8f), 7, 7);
    follow (tail,     juce::exactlyEqual (doing (Module::space), 0.0f) ? 0.0f : clamp (1 + doing (Module::space) / 48), 3, 1.1f);
    follow (lineIn,   t == (size_t) Module::clean || t == (size_t) Module::tone || t == (size_t) Module::smooth || (t == (size_t) Module::room && ! onBeat) ? 1.0f : 0.0f, 10, 14);
    for (size_t b = 0; b < kBands; ++b)
    {
        follow (under[b], heights.beat[b], 1.8f, 0.8f);
        const auto difference = heard.voice[b] > -90 && heard.before[b] > -90 ? juce::jlimit (-14.0f, 14.0f, heard.voice[b] - heard.before[b]) : 0.0f;
        follow (changed[b], difference, 9, 9);
    }

    for (size_t m = 0; m < kModules; ++m)
        for (auto& f : flights[m])
        {
            const auto target = m == t ? 1.0f : 0.0f;
            if (juce::exactlyEqual (f.q, target) && juce::exactlyEqual (f.v, 0.0f)) continue;
            moved = lively = true;
            if (calm()) { f.q = target; f.v = f.wait = 0; continue; }
            if ((f.wait -= seconds) > 0) continue;
            const int steps = 1 + (int) (seconds / 0.008f);
            const auto dt = seconds / (float) steps;
            for (int i = 0; i < steps; ++i) { f.v += ((target - f.q) * 170 - f.v * 19) * dt; f.q += f.v * dt; }
            if (std::abs (target - f.q) < 0.0015f && std::abs (f.v) < 0.02f) { f.q = target; f.v = 0; }
        }

    // Knobs
    float leaning = 0;
    for (auto& d : dials)
    {
        const bool level = d->which == kControls;
        const auto m = level ? 0 : (size_t) kControlInfo[(size_t) d->which].module;
        const bool arrives = d->which == cVoiceAt || d->which == cBeatAt;
        d->setEnabled (level || arrives || ((! onBeat || (Module) m == Module::room) && s[(size_t) switchOf ((Module) m)] > 0.5f));
        const auto before_ = d->share();
        const auto value = level ? heard.gainDb : s[(size_t) d->which];
        if (d->orb != nullptr && wasSet[(size_t) d->which] != value)    // how far it has moved since the last picture, whoever moved it
        {
            const auto change = (float) (d->valueToProportionOfLength (juce::jlimit ((float) d->getMinimum(), (float) d->getMaximum(), value)) - d->valueToProportionOfLength (juce::jlimit ((float) d->getMinimum(), (float) d->getMaximum(), wasSet[(size_t) d->which])));
            const_cast<Orb*> (d->orb)->was = change;
            if (d->which == focus) leaning = juce::jlimit (-0.28f, 0.28f, change / juce::jmax (0.004f, seconds) * 0.12f);
        }
        if (! d->isMouseButtonDown() && ! (readout->held == d->which && ! level)) d->setValue (value, juce::dontSendNotification);
        if (! juce::exactlyEqual (before_, d->share())) moved = true;
        if (d->big && ! level) d->doing = d->which == kMain[t] || (onBeat && d->which == cRoom) ? acts[t] : 0;
        if (level) { const bool hot = heard.voicePeakDb > -0.1f; if (hot != d->hot) { d->hot = hot; moved = true; } }
    }
    if (std::abs (lean - leaning) > 0.002f) { lean += (leaning - lean) * ease (9, seconds); if (std::abs (lean) < 0.003f && leaning == 0) lean = 0; moved = true; }

    moved = stripes.advance (seconds, heights.crest, heights.hit * (onBeat ? 0.5f : 1.0f)) || moved;
    lively = lively || stripes.swinging || ! juce::exactlyEqual (lean, 0.0f);
    if (onBeat) std::swap (heights.crest, heights.drum);
    for (auto& d : dials)
        if (d->orb != nullptr)
            d->big ? put (*d, d->orb->x - 104, d->orb->y - 104, 208, 208) : put (*d, d->orb->x - 54, d->orb->y - 49, 108, 134);
    moved = line.set (s, onBeat ? -1 : chosen) || moved;
    line.setVisible (! guests.isVisible());                 // its tags would stick out over the curtain

    if ((workWait += seconds) > 0.12f)
    {
        workWait = 0;
        if (const auto text = work(); text != workText) { workText = text; moved = true; }
        const auto role = onBeat ? -1 : ui::PickerView::roleFor (chosen);
        if (role < 0) guests.shut();
        else if (const auto text = "Runs on " + guests.runsOn (role); text != runs.getButtonText()) { runs.setButtonText (text); runs.setTitle (text + ": choose a plug-in"); layOut(); moved = true; }
        if (runs.isVisible() != (role >= 0)) { runs.setVisible (role >= 0); moved = true; }
    }

    // Words on the controls
    const auto text = [&] (juce::Button& b, const juce::String& w) { if (b.getButtonText() != w) { b.setButtonText (w); moved = true; } };
    const auto lit = [] (Button& b, bool on) { b.setToggleState (on, juce::dontSendNotification); };
    for (size_t m = 0; m < kModules; ++m)
    {
        names[m]->setEnabled (! onBeat || (Module) m == Module::room);
        switches[m]->setEnabled (! onBeat || (Module) m == Module::room);
        const bool on = s[(size_t) switchOf ((Module) m)] > 0.5f;
        text (*switches[m], ! on ? juce::String ("Off") : minus (controlText (kMain[m], s[(size_t) kMain[m]])).replace ("Off", "On"));
        switches[m]->setDescription (on ? "On. Press to switch off." : "Off. Press to switch on.");
    }
    const bool powered = s[(size_t) switchOf ((Module) (int) t)] > 0.5f;
    text (power, powered ? "On" : "Off");
    power.setTitle (juce::String (kNames[t]) + (powered ? ": switch off" : ": switch on"));
    lit (power, powered);
    text (preset, live.preset.isEmpty() ? "Places to start" : live.preset);
    preset.setTitle ("Preset: " + preset.getButtonText());
    undo.setEnabled (live.canUndo); redo.setEnabled (live.canRedo);
    lit (sideA, live.side == 'A'); lit (sideB, live.side == 'B');
    text (copy, live.side == 'A' ? "Copy to B" : "Copy to A"); copy.setTitle (copy.getButtonText());
    copy.setEnabled (live.sidesDiffer);
    text (learn, live.learning >= 0 ? "Stop listening" : live.learned ? "Learn again" : "Learn my levels"); learn.setTitle (learn.getButtonText());
    learn.setKind (live.learned && live.learning < 0 ? Button::Kind::quiet : Button::Kind::main);
    lit (hearResult, live.hearing == Hearing::result); lit (hearBefore, live.hearing == Hearing::before); lit (hearChange, live.hearing == Hearing::change); lit (hearOne, live.hearing == Hearing::oneSpeaker);
    lit (sitsVoice, ! onBeat); lit (sitsBeat, onBeat);
    const auto faults = heard.warnings.size();
    text (warning, faults == 1 ? "1 warning" : juce::String (faults) + " warnings");
    warning.setTitle (faults > 0 ? "See: " + sayWarning (heard.warnings[0]).headline : juce::String());
    if (warning.isVisible() != (faults > 0)) { warning.setVisible (faults > 0); moved = true; }
    moved = says.set (words (heard, live)) || moved;

    if (presets.isVisible() && unfold < 1)
    {
        unfold += (1 - unfold) * ease (13, seconds);
        if (unfold > 0.995f) unfold = 1;
        lively = true;
        const auto rows = juce::jmin (10, (int) list.size() + 1);
        presets.setBounds (place.box (440, 58, 400, 46.0f * (float) rows * unfold));
        moved = true;
    }
    return moved;
}

//============================================================================== pictures
juce::Path StudioView::wordPath (int module) const
{
    const auto m = (size_t) module;
    const auto& face = kFace[m];
    const auto& crest = onBeat ? heights.drum : heights.crest;
    const auto on = onness[m];
    juce::Path p;
    p.setUsingNonZeroWinding (false);
    p.preallocateSpace (4000);
    for (size_t j = 0; j < flights[m].size(); ++j)
    {
        const auto& a = small[m].letters[j];
        auto b = large[m].letters[j];
        if (m == (size_t) Module::wide)                         // the letters stand as far apart as the voice does
        {
            const auto open_ = clamp (wides[m] / 0.72f), middle = (large[m].letters[0].x + large[m].end) * 0.5f;
            b.x = middle + (b.x - middle) * mix (0.52f, 1.06f, open_);
            b.w *= mix (0.52f, 0.72f, open_);
        }
        const auto q = flights[m][j].q, e = clamp (q);
        const auto w = mix (a.w, b.w, q), x = mix (a.x, b.x, q);
        const auto high = kTall * (at (crest, b.x + b.w * 0.15f) + at (crest, b.x + b.w * 0.5f) + at (crest, b.x + b.w * 0.85f)) / 3.0f;
        const auto h = mix (42, high, q), base = mix (692, kBase - 7, q) - std::sin (e * juce::MathConstants<float>::pi) * 26 - (m == (size_t) Module::ride ? lift * e : 0.0f);
        const bool press = m == (size_t) Module::press;
        auto lw = w, lx = x;
        const auto slim = m == (size_t) Module::wide ? mix (0.7f, 1.0f, clamp (wides[m] / 0.72f)) : 1.0f;       // or the W closes up when it is narrow
        const auto weight = mix (0.10f, face.weight * mix (1.0f, slim, e), on) + (press ? 0.10f * pressing * e : 0.05f * glow[m] * on * (1 - 0.4f * e)) + (1 - e) * 0.10f * glow[m] * on;
        const auto unit = mix (small[m].unit, large[m].unit, q), stem = juce::jmin (unit * weight, w * 0.46f);
        const auto bar = juce::jmin (stem * 0.85f, h * face.bar * mix (1.5f, 1, e) * mix (0.6f, 1, on) * (1 + (press ? 0.5f * pressing : 0.0f)));
        if (a.c == 'I') { lw = juce::jmin (w, unit * weight); lx = x + (w - lw) * 0.5f; }        // it is nothing but a stem
        const Corners corners { face.jag * e * (1 - 0.75f * essBody), face.soft * mix (0.25f, 1, e) * (m == (size_t) Module::smooth ? 0.5f + s[cSmooth] / 100 : 1.0f) };
        std::function<float (float)> stretch;
        if (e > 0.01f) stretch = [&crest, high, e] (float X) { return mix (1, kTall * at (crest, X) / high, e); };
        addLetter (p, glyph (a.c, lw, h, a.c == 'I' ? lw : stem, bar, corners), lx, base, h, stretch);
    }
    return p;
}

void StudioView::paintWords (juce::Graphics& g)
{
    const auto& k = skin();
    const auto t = tool();
    const auto stage = juce::Rectangle<float> (place.seen).withBottom (kFloor);
    const auto window = [&g] (juce::Rectangle<float> r) { g.reduceClipRegion (r.toNearestInt()); };
    std::array<juce::Path, kModules> paths;
    for (int m = 0; m < kModules; ++m) paths[(size_t) m] = wordPath (m);
    const auto& big = paths[(size_t) t];

    // Space sings the word again behind itself, Warm gives it a second, coloured edge
    const auto warm = t == (int) Module::warm ? s[cWarm] / 100 * onness[(size_t) t] : 0.0f, echoes = t == (int) Module::space ? clamp (tail * 1.5f) : 0.0f;
    if (warm > 0.03f || echoes > 0.03f)
    {
        juce::Graphics::ScopedSaveState state (g);
        window (stage);
        if (warm > 0.03f) { g.setColour (k.change.withAlpha (0.85f)); g.fillPath (big, juce::AffineTransform::translation (-7 * warm, -5 * warm)); }
        else for (int e = 3; e > 0; --e) { g.setColour (k.stripe[std::array<size_t, 4> { 0, 4, 3, 2 }[(size_t) e]].withAlpha (juce::jmin (1.0f, echoes * 2))); g.fillPath (big, juce::AffineTransform::translation (0, (float) -e * 22 * echoes)); }
    }

    // Letters are ink on the stripes and pale on the floor. Each is drawn through two windows, so a flying one changes colour exactly at the edge.
    for (const bool floor : { false, true })
    {
        juce::Graphics::ScopedSaveState state (g);
        window (floor ? place.seen.withTop (kFloor) : stage);
        for (int m = 0; m < kModules; ++m)
        {
            const auto& f = flights[(size_t) m];
            const bool flies = std::any_of (f.begin(), f.end(), [] (const Flight& l) { return l.q > 0.02f; }), landed = std::all_of (f.begin(), f.end(), [] (const Flight& l) { return l.q > 0.98f; });
            if (floor ? landed : ! flies) continue;
            const auto& p = paths[(size_t) m];
            g.setColour (floor ? k.pale().withAlpha (onBeat && m != t ? 0.34f : 1.0f) : k.ink);
            if (! floor && m == t && live.hearing == Hearing::change) { g.setColour (k.ink.withAlpha (0.55f)); g.strokePath (p, juce::PathStrokeType (1.5f)); }
            else if (! floor && m == 0 && t == 0 && landed && s[cCleanOn] > 0.5f && s[cLowCut] > kNoCut + 0.5f)       // what the low cut takes away is only an outline
            {
                g.strokePath (p, juce::PathStrokeType (1.5f));
                juce::Graphics::ScopedSaveState cut (g);
                window (stage.withLeft (xOf (s[cLowCut])));
                g.fillPath (p);
            }
            else g.fillPath (p);
        }
    }
    g.setColour (k.pale());
    const auto& l = small[(size_t) t];
    g.fillRect (juce::Rectangle<float> (l.letters[0].x, 690, l.end - l.letters[0].x, 3));

    // Under each name: how wide the voice is after it, from one point to the whole name. The ends are hollow: that much of its power one speaker does not play
    if (! onBeat)
        for (size_t m = 0; m < kModules; ++m)
        {
            const auto middle = (small[m].letters[0].x + small[m].end) * 0.5f, w = clamp (wides[m]);
            const auto all = juce::jmax (2.5f, w * (small[m].end - small[m].letters[0].x) * 0.5f), solid = juce::jmax (2.5f, all * (1 - w * w));
            const auto bar = juce::Rectangle<float> (2 * all, 6).withCentre ({ middle, 704 });
            g.setColour (k.pale().withAlpha (0.45f));           // where nothing but sides would reach
            for (const auto x : { small[m].letters[0].x, small[m].end - 1 }) g.fillRect (juce::Rectangle<float> (x, 701, 1, 6));
            g.setColour (k.pale());
            g.fillRect (bar.withSizeKeepingCentre (2 * solid, 6));
            if (all - solid > 1.5f) g.drawRect (bar, 1.0f);
        }

    // Inside the letters: what was added or taken away. Uncover also shows the beat it makes its way through.
    if (onBeat || live.hearing == Hearing::change) return;
    juce::Graphics::ScopedSaveState state (g);
    window (stage);
    g.reduceClipRegion (big);
    if (t == (int) Module::room)
    {
        auto area = trace ([this] (int b) { return kBase - kTall * under[(size_t) b]; });
        area.lineTo (kLeft + kWide, kBase); area.lineTo (kLeft, kBase); area.closeSubPath();
        g.setColour (k.stripe[3].withAlpha (0.5f));
        g.fillPath (area);
    }
    if (live.hearing == Hearing::before) return;
    juce::Path between;
    between.startNewSubPath (kLeft, kBase - kTall * heights.before[0]);
    const auto px = [] (int b) { return kLeft + kWide * (float) b / (float) (kBands - 1); };
    for (int b = 1; b < kBands; ++b) between.lineTo (px (b), kBase - kTall * heights.before[(size_t) b]);
    for (int b = kBands; --b >= 0;)  between.lineTo (px (b), kBase - kTall * heights.after[(size_t) b]);
    between.closeSubPath();
    g.setColour (k.change.withAlpha (0.40f));
    g.fillPath (between);
}

void StudioView::paintGraph (juce::Graphics& g)
{
    const auto& k = skin();
    const juce::PathStrokeType round (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    const auto curve = [] (const Curve& c) { return trace ([&c] (int b) { return kBase - kTall * c[(size_t) b]; }); };
    const auto halo = [&g] (const juce::Path& p, Colour c, float width) { g.setColour (c); g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved)); };

    if (live.hearing == Hearing::change && ! onBeat)        // only the difference, on a scale of its own
    {
        constexpr float zero = 430, perDb = 8;
        auto shape = trace ([this] (int b) { return zero - perDb * changed[(size_t) b]; });
        const auto edge = shape;
        shape.lineTo (kLeft + kWide, zero); shape.lineTo (kLeft, zero); shape.closeSubPath();
        shape.setUsingNonZeroWinding (false);
        g.setColour (k.change.withAlpha (0.8f)); g.fillPath (shape);
        g.setColour (k.ink); g.fillRect (juce::Rectangle<float> (kLeft, zero - 1, kWide, 2));
        g.strokePath (edge, juce::PathStrokeType (2.0f));
        g.setFont (font (13));
        for (const auto db : { 10, 5, 0, -5, -10 })
            g.drawText (db == 0 ? juce::String ("0 dB") : signedDb ((float) db).replace (".0", ""), juce::Rectangle<float> (1210, zero - perDb * (float) db - 9, 62, 18), Justification::centredRight, false);
        Heights none;
        return paintScale (g, none, k, kTall);
    }

    if (onBeat)
    {
        const auto beat = curve (heights.beat);
        halo (beat, k.paper().withAlpha (0.4f), 5); g.setColour (k.change); g.strokePath (beat, round);
    }
    else
    {
        const auto before_ = curve (heights.before);
        g.setColour (k.ink);
        g.fillPath (dashed (curve (heights.beat), 1.8f, 1.8f, 5.6f));
        halo (before_, k.paper().withAlpha (0.35f), 3);
        g.setColour (k.ink);
        g.fillPath (dashed (before_, 1.6f, 6, 5));
        if (live.hearing != Hearing::before) { const auto after_ = curve (heights.after); halo (after_, k.paper().withAlpha (0.4f), 5); g.setColour (k.change); g.strokePath (after_, round); }
    }

    // The filter itself: at rest where the tone controls put it, or moving where Smooth and Uncover work
    if (lineIn > 0.02f)
    {
        const auto t = tool();
        const bool moves = t == (int) Module::smooth || t == (int) Module::room;
        juce::Path eq;
        for (int i = 0; i <= 240; ++i)
        {
            const auto hz = kLowHz * std::pow (kHighHz / kLowHz, (float) i / 240.0f);
            auto db = 0.0f;
            if (moves)
            {
                const auto x = 6 * std::log2 (hz / 80.0f);
                const auto n = (int) std::floor (x);
                const auto v = [this] (int b) { return b < 0 || b >= kShapeBands ? 0.0f : live.shape[(size_t) b]; };
                db = mix (v (n), v (n + 1), x - (float) n);
            }
            else db = toneDb (s, hz);
            const juce::Point<float> p (kLeft + kWide * (float) i / 240.0f, ToneLine::yOf (db));
            i == 0 ? eq.startNewSubPath (p) : eq.lineTo (p);
        }
        halo (eq, k.paper().withAlpha (lineIn), 8);
        halo (eq, k.ink.withAlpha (lineIn), 4);
    }
    paintScale (g, heights, k, kTall);

    // What is what
    auto x = 42.0f;
    g.setFont (font (13));
    const auto entryFor = [&] (const juce::String& text, int style)
    {
        juce::Path sample;
        sample.startNewSubPath (x, 311); sample.lineTo (x + 26, 311);
        g.setColour (style == 0 ? k.change : k.ink);
        if (style == 0) g.strokePath (sample, round); else g.fillPath (style == 1 ? dashed (sample, 1.6f, 6, 5) : dashed (sample, 1.8f, 1.8f, 5.6f));
        const auto wide = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 2;
        g.setColour (k.ink);
        g.drawText (text, juce::Rectangle<float> (x + 32, 302, wide, 18), Justification::centredLeft, false);
        x += wide + 50;
    };
    if (onBeat) return entryFor ("Beat", 0);
    if (live.hearing != Hearing::before) entryFor ("Result", 0);
    entryFor ("Before", 1);
    entryFor ("Beat", 2);
}

void StudioView::paintFigure (juce::Graphics& g)
{
    const auto& k = skin();
    auto* d = dialFor (focus);
    g.setColour (k.ink);
    g.setFont (font (20, 700));
    g.drawText (d->getTitle(), juce::Rectangle<float> (42, 72, 380, 26), Justification::centredLeft, false);
    if (workText.isNotEmpty())
    {
        g.setFont (font (17, 600));
        g.drawText (workText, juce::Rectangle<float> (42, 238, 420, 24), Justification::centredLeft, false);
    }
    if (entry.isVisible()) return;

    ui::paintFigure (g, d->shown(), 40, 226, 118 * mix (0.08f, 1, figureIn), 360, d->share(), lean);
}

void StudioView::paintPage (juce::Graphics& g)
{
    paintWords (g);
    paintGraph (g);
    if (live.learning >= 0)                                 // a line that grows along the floor while it listens
    {
        g.setColour (skin().pale());
        g.fillRect (juce::Rectangle<float> (kLeft, 736, kWide * clamp (live.learning), 4));
    }
    g.setColour (skin().ink);
    for (size_t i = controls().size(); i < stripes.orbs.size(); ++i)          // a knob that is leaving
        if (const auto& o = stripes.orbs[i]; o.r > 3) g.fillEllipse (juce::Rectangle<float> (2 * o.r, 2 * o.r).withCentre ({ o.x, o.y }));
    paintFigure (g);
}

void StudioView::layOut()
{
    if (dials.empty()) return;
    put (warning, 290, 20, 128, 30);
    put (before, 440, 20, 34, 30); put (preset, 478, 20, 324, 30); put (after, 806, 20, 34, 30);
    put (undo, 966, 20, 44, 30); put (redo, 1018, 20, 44, 30); put (sideA, 1078, 20, 20, 30); put (sideB, 1110, 20, 20, 30); put (copy, 1146, 20, 94, 30);
    put (*dials.back(), 1073, 54, 177, 38);
    put (power, 42, 266, 34, 30);
    put (*readout, 40, 100, 400, 132);
    put (runs, 96, 266, juce::jmin (330.0f, (float) runs.widthFor() / place.u + 2), 30);
    guests.sit (place);
    put (hearResult, 40, 752, 50, 32); put (hearBefore, 104, 752, 52, 32); put (hearChange, 170, 752, 94, 32);
    put (sitsBeat, 1150, 752, 90, 32); put (sitsVoice, 1044, 752, 92, 32); put (learn, 860, 750, 164, 36);
    put (hearOne, 278, 752, 92, 32);
    put (says, 384, 744, 462, 48);
    for (size_t m = 0; m < kModules; ++m)
    {
        const auto left = small[m].letters[0].x, wide = small[m].end - left;
        put (*names[m], left - 8, 642, wide + 16, 54);
        put (*switches[m], left - 4, 706, juce::jmax (wide + 8, 64.0f), 28);
    }
    line.place = place;
    line.setBounds (place.box (0, 290, 1280, kBase - 290));
    for (auto* t : { &name, &entry })
    {
        t->setColour (juce::TextEditor::backgroundColourId, skin().ink); t->setColour (juce::TextEditor::textColourId, skin().pale());
        t->setColour (juce::TextEditor::outlineColourId, skin().ink); t->setColour (juce::TextEditor::focusedOutlineColourId, skin().ink);
        t->setColour (juce::TextEditor::highlightColourId, skin().pale()); t->setColour (juce::TextEditor::highlightedTextColourId, skin().ink); t->setColour (juce::CaretComponent::caretColourId, skin().pale());
        t->applyFontToAllText (font (juce::jmax (12.5f, (t == &entry ? 40.0f : 18.0f) * place.u), 700));
        t->applyColourToAllText (skin().pale());
    }
    name.setBounds (place.box (478, 18, 324, 34));
    entry.setBounds (place.box (40, 132, 240, 64));
    if (presets.isVisible()) unfold = juce::jmin (unfold, 0.99f);
}
}
