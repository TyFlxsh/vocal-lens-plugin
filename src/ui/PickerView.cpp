#include "PickerView.h"

namespace vl::ui
{
using juce::Justification;
using juce::roundToInt;

PresetList::PresetList()
{
    setModel (this);
    setTitle ("Presets");
    setMouseMoveSelectsRows (false);
    setWantsKeyboardFocus (true);
}

void PresetList::show (std::vector<PresetInfo> l, int chosen)
{
    list = std::move (l);
    now = chosen;
    setRowHeight (roundToInt (46.0f * u));
    setColour (backgroundColourId, skin->ink);
    updateContent();
    selectRow (juce::jlimit (0, juce::jmax (0, getNumRows() - 1), chosen));
    getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, skin->stripe[3]);
    repaint();
}

bool PresetList::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey) { if (leave) leave(); return true; }
    return (typed && typed (key)) || juce::ListBox::keyPressed (key);
}

void PresetList::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool chosen)
{
    const bool save = row >= (int) list.size();
    const auto area = juce::Rectangle<int> (w, h).toFloat().reduced (18.0f * u, 4.0f * u);
    if (chosen) { g.setColour (skin->pale()); g.fillRect (0, 0, w, h); }
    g.setColour (chosen ? skin->ink : skin->pale());
    if (row == now && ! save) g.fillRect (juce::Rectangle<float> (0, 0, 5.0f * u, (float) h));
    g.setFont (font (size (18), chosen || row == now ? 700 : 400));
    if (save) return g.drawText (last, area, Justification::centredLeft, false);
    const auto& p = list[(size_t) row];
    g.drawText (p.name, p.yours ? area : area.withHeight (area.getHeight() * 0.56f), Justification::centredLeft, true);
    if (p.yours) return;
    g.setFont (font (size (13)));
    g.drawText (p.says, area.withTop (area.getY() + area.getHeight() * 0.56f), Justification::centredLeft, true);
}

//============================================================================== the plug-ins
namespace
{
struct Part { const char *title, *kind, *mapped; std::vector<Control> moves; };
const Part& partOf (int role)
{
    static const std::array<Part, 6> parts {{ { "Choose the EQ for Clean and Tone", "EQs",         "Clean and Tone are", { cLowCut, cBody, cPresence, cAir } },
                                              { "Choose the de-esser",              "de-essers",   "De-ess is", { cEss } },
                                              { "Choose the compressors for Ride",  "compressors", "Ride is",   { cRide } },
                                              { "Choose the saturator for Warm",    "saturators",  "Warm is",   { cWarm } },
                                              { "Choose the reverb for Space",      "reverbs",     "Space is",  { cReverbSize, cReverb } },
                                              { "Choose the widener for Wide",      "wideners",    "Wide is",   { cWidth } } }};
    return parts[(size_t) role];
}
}

int PickerView::roleFor (int module)
{
    switch ((Module) module)
    {
        case Module::clean: case Module::tone: return (int) Role::eq;
        case Module::ess:   return (int) Role::ess;
        case Module::ride:  return (int) Role::comp;
        case Module::warm:  return (int) Role::warm;
        case Module::space: return (int) Role::reverb;
        case Module::wide:  return (int) Role::wide;
        default:            return -1;
    }
}

PickerView::PickerView (Picker& p, Studio& s) : picker (p), studio (s)
{
    setTitle ("Plug-ins behind the tools");
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);         // what lies under the curtain is not reached by Tab
    onFloor = true;
    for (auto* b : { &first, &second }) addAndMakeVisible (*b);
    for (auto* b : { &window, &again, &close })
    {
        addAndMakeVisible (*b);
        b->onFloor = true;
        b->lies = b == &close || b == &again ? Justification::centredRight : Justification::centredLeft;
    }
    for (auto* t : { &words, &looks }) { addAndMakeVisible (*t); t->onFloor = true; }
    close.setTitle ("Close the plug-ins");
    first.onClick  = [this] { slot = 0; search.setText ({}, false); refresh(); fill(); };
    second.onClick = [this] { slot = 1; search.setText ({}, false); refresh(); fill(); };
    window.onClick = [this] { picker.openWindow (seat()); };
    again.onClick  = [this] { picker.look (true); refresh(); };
    close.onClick  = [this] { shut(); };

    rows.setTitle ("Your plug-ins");
    rows.last = {};
    rows.pick  = [this] (int row) { pick (row); };
    rows.leave = [this] { shut(); };
    rows.typed = [this] (const juce::KeyPress& k)                                // letters go to the search
    {
        if (k.getTextCharacter() <= ' ' || k.getModifiers().isCtrlDown() || k.getModifiers().isAltDown()) return false;
        search.grabKeyboardFocus();
        search.insertTextAtCaret (juce::String::charToString (k.getTextCharacter()));
        return true;
    };
    addAndMakeVisible (rows);
    search.rows = &rows;
    search.setTitle ("Search your plug-ins");
    search.setSelectAllWhenFocused (false);
    search.setInputRestrictions (60);
    search.setBorder ({});
    search.setIndents (0, 0);
    search.setJustification (Justification::centredLeft);
    search.onTextChange = [this] { fill(); };
    search.onReturnKey  = [this] { pick (rows.getSelectedRow()); };
    search.onEscapeKey  = [this] { if (search.isEmpty()) shut(); else { search.clear(); fill(); } };
    addAndMakeVisible (search);
}

void PickerView::Slot::paintButton (juce::Graphics& g, bool, bool)
{
    const auto area = getLocalBounds().toFloat().reduced ((float) kRing).withTrimmedBottom (9 * u);
    juce::String text;
    for (const auto c : getButtonText().toUpperCase()) if (c == ' ' || ! glyph (c, 10, 10, 2, 2).empty()) text << juce::String::charToString (c);
    const auto stem = mix (0.13f, 0.33f, juce::jmax (lit, 0.35f * heat)), natural = setLine (text, 0, 0, stem, 0.1f, 1).end;
    const auto h = juce::jmin (area.getHeight(), area.getWidth() / juce::jmax (0.01f, natural) / 0.27f) * (1 - 0.04f * press), unit = h * 0.62f, wide = natural * unit;      // a long name gets narrow, then small
    juce::Path word;
    word.setUsingNonZeroWinding (false);
    addWord (word, text, area.getX(), area.getBottom(), area.getWidth(), h, stem, mix (0.08f, 0.17f, lit), wide > area.getWidth() ? 0.0f : unit);
    g.setColour (words());
    g.fillPath (word);
    if (lit > 0.01f) g.fillRect (juce::Rectangle<float> (area.getX(), area.getBottom() + 5 * u, juce::jmin (wide, area.getWidth()) * lit, 3 * u));
    ring.paint (g, *this, words());
}

bool PickerView::Search::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::upKey || k == juce::KeyPress::downKey) return rows->keyPressed (k);
    return juce::TextEditor::keyPressed (k);
}

bool PickerView::keyPressed (const juce::KeyPress& k)
{
    if (k != juce::KeyPress::escapeKey) return false;
    shut();
    return true;
}

juce::String PickerView::runsOn (int role)
{
    juce::StringArray names;
    for (int s = 0; s < kSeats; ++s)
        if ((int) roleOf (s) == role)
            if (const auto p = picker.place (s); p.state != vl::Place::State::own)
                names.add (p.name + (p.state == vl::Place::State::missing ? " (missing)" : p.state == vl::Place::State::failed ? " (not used)" : p.state == vl::Place::State::ready ? "" : " (learning)"));
    return names.isEmpty() ? juce::String ("VocalLens") : names.joinIntoString (" + ");
}

void PickerView::show (int role)
{
    if (! up || role != shown) { slot = 0; search.setText ({}, false); }
    shown = role;
    if (! up) { picker.look (false); rows.grabKeyboardFocus(); }
    up = true;
    setVisible (true);
    ties.clear();
    refresh();
    fill();
    sit (page);
    if (isShowing()) rows.grabKeyboardFocus();
}

void PickerView::shut()
{
    if (! up) return;
    up = false;
    if (left) left();
}

void PickerView::pick (int row)
{
    if (row < 0 || row >= (int) ids.size()) return;
    picker.choose (seat(), ids[(size_t) row]);
    search.selectAll();                                     // the next letters start a new search
    refresh();
    fill();
}

void PickerView::fill()
{
    std::vector<PresetInfo> list { { slot == 1 ? "No second one" : "VocalLens itself", slot == 1 ? "One compressor does it all" : "Its own sound, no plug-in", false } };
    ids = { {} };
    const auto plain = [] (const juce::String& t) { juce::String s; for (auto c : t.toLowerCase()) if (juce::CharacterFunctions::isLetterOrDigit (c)) s << c; return s; };        // la2a finds LA-2A
    const auto wanted = juce::StringArray::fromTokens (search.getText(), true);
    int now = 0;
    for (auto& p : picker.found ((Role) shown))
    {
        const auto all = plain (p.name + p.maker);
        if (std::any_of (wanted.begin(), wanted.end(), [&] (auto& w) { return ! all.contains (plain (w)); })) continue;
        if (p.id == places[(size_t) seat()].id) now = (int) ids.size();
        list.push_back ({ p.name, p.maker, false });
        ids.push_back (p.id);
    }
    if (! wanted.isEmpty()) { list.erase (list.begin()); ids.erase (ids.begin()); now = places[(size_t) seat()].id.isEmpty() ? -1 : now - 1; }
    rows.show (std::move (list), now);
    wait = 1;                                               // the line under the list follows at once
}

juce::String PickerView::says() const
{
    using State = vl::Place::State;
    const auto& p = places[(size_t) seat()];
    switch (p.state)
    {
        case State::own:      return slot == 1 ? "Two in a row share the work, half each." : "VocalLens does it itself. Choose one of your plug-ins on the right, and your settings stay as they are.";
        case State::loading:  return "Opening " + p.name + ".";
        case State::learning: return "Learning how " + p.name + " moves: " + juce::String (roundToInt (100 * p.progress)) + "%. Until then you hear VocalLens itself.";
        case State::ready:
            if (shown == (int) Role::wide && studio.value (cWidth) < 0) return "Left of the middle VocalLens folds the voice together itself. Turn Width to the right to hear " + p.name + ".";
            if (const auto c = std::array { cReverb, cEss, cRide, cWarm, cReverb, cWidth }[(size_t) shown]; shown != (int) Role::eq && (studio.value (c) <= 0 || studio.value (switchOf (kControlInfo[(size_t) c].module)) < 0.5f))
                return juce::String (kControlInfo[(size_t) c].name) + " is at 0%, so you " + (p.open ? "only hear " + p.name + " once you change something in it." : juce::String ("don't hear ") + p.name + " yet. Turn it up.");
            if (p.open) return "Its own window leads now: what you hear is what stays. Close it, and " + juce::String (shown == (int) Role::reverb ? "Size" : shown == (int) Role::eq ? "your dials" : kControlInfo[(size_t) std::array { cEss, cEss, cRide, cWarm, cReverb, cWidth }[(size_t) shown]].name) + (shown == (int) Role::eq ? " go" : " goes") + " where it stands.";
            return juce::String (partOf (shown).mapped) + " mapped to " + runs + ". Your settings stay as they are." + (p.helped ? " What " + p.name + " cannot reach, VocalLens adds." : "");
        case State::missing: case State::failed: break;
    }
    return p.problem;
}

void PickerView::refresh()
{
    using State = vl::Place::State;
    for (int s = 0; s < kSeats; ++s) places[(size_t) s] = picker.place (s);
    const bool two = shown == (int) Role::comp;
    const auto name = [this] (int s, const char* none) { const auto& p = places[(size_t) s]; return p.state == State::own ? juce::String (none) : p.name; };
    const auto say = [] (Button& b, const juce::String& t, const juce::String& what) { if (b.getButtonText() != t) b.setButtonText (t); b.setTitle (what + ": " + t); };
    say (first, name (seat() - slot, "VocalLens itself"), two ? "First compressor" : "Chosen");
    say (second, name (seatComp2, "No second one"), "Second compressor");
    second.setVisible (two);
    first.setToggleState (slot == 0, juce::dontSendNotification);
    second.setToggleState (slot == 1, juce::dontSendNotification);
    window.setEnabled (places[(size_t) seat()].state == State::ready);
    runs = runsOn (shown);
    words.set (says());

    // The ties
    std::vector<Tie> next;
    for (int s = 0; s < kSeats; ++s)
    {
        const auto& p = places[(size_t) s];
        if ((int) roleOf (s) != shown || (s == seatComp2 && p.state == State::own) || (s == seatComp1 && p.state == State::own && places[seatComp2].state != State::own)) continue;
        for (auto c : partOf (shown).moves)
        {
            Tie t { kControlInfo[(size_t) c].name, "stays with VocalLens", {}, c };
            if (p.state == State::own) t.to = "VocalLens itself";
            else if (p.state == State::learning || p.state == State::loading) { t.to = p.name; t.learns = true; }
            else for (auto& [ours, theirs] : p.holds) if (ours == t.from) { t.to = theirs.upToFirstOccurrenceOf (", ", false, false); t.by = p.name; }
            next.push_back (t);
        }
    }
    for (size_t i = 0; i < next.size() && i < ties.size(); ++i) { next[i].shown = ties[i].shown; next[i].was = ties[i].was; }
    ties = std::move (next);

    const auto l = picker.looking();
    const auto count = (int) picker.found ((Role) shown).size();
    looks.set (l.now && l.all > 0 ? "Looking: " + juce::String (l.done) + " of " + juce::String (l.all)
             : l.now ? juce::String ("Looking for new ones") : ids.empty() ? juce::String ("Nothing with this name") : count == 0 ? juce::String ("No " + juce::String (partOf (shown).kind) + " found here") : juce::String (count) + " " + partOf (shown).kind);
    again.setEnabled (! l.now);
    if (l.now || wasLooking) { if (const auto row = rows.getSelectedRow(); true) { const auto id = row >= 0 && row < (int) ids.size() ? ids[(size_t) row] : juce::String(); const auto before = ids; const auto y = rows.getVerticalPosition(); fill(); if (ids != before) { rows.setVerticalPosition (y); for (size_t i = 0; i < ids.size(); ++i) if (ids[i] == id) rows.selectRow ((int) i, true); } } }
    wasLooking = l.now;
    repaint();
}

bool PickerView::tick (float seconds)
{
    bool moved = false;
    for (auto* c : getChildren()) if (auto* s = dynamic_cast<Scaled*> (c); s != nullptr && c->isVisible()) moved = s->tick (seconds) || moved;
    if (const auto goal = up ? 1.0f : 0.0f; ! juce::exactlyEqual (rise, goal))
    {
        rise += (goal - rise) * ease (13, seconds);
        if (std::abs (goal - rise) < 0.004f) rise = goal;
        moved = true;
        sit (page);
        if (rise <= 0) setVisible (false);
    }
    if (worn != skin) sit (page);
    if ((wait += seconds) > 0.15f && up) { wait = 0; refresh(); }
    for (auto& t : ties)                                    // the beads follow the dials
    {
        const auto& info = kControlInfo[(size_t) t.control];
        const auto v = studio.value (t.control);
        const auto goal = t.learns ? places[(size_t) seat()].progress : juce::NormalisableRange<float> (info.low, info.high, 0, 1).convertTo0to1 (juce::jlimit (info.low, info.high, v));
        if (juce::exactlyEqual (t.shown, goal)) continue;
        t.shown += (goal - t.shown) * ease (18, seconds);
        if (std::abs (goal - t.shown) < 0.002f) t.shown = goal;
        moved = true;
    }
    return moved;
}

void PickerView::sit (const Place& p)
{
    page = p;
    worn = skin;
    const auto top = page.box (0, mix (kFoot, kTop, rise), 1280, 1).getY(), foot = page.box (0, kFoot, 1280, 1).getY();
    setBounds (0, top, getParentWidth(), juce::jmax (0, foot - top));
    for (auto* c : getChildren()) if (auto* s = dynamic_cast<Scaled*> (c)) { s->u = u; s->skin = skin; }
    const auto box = [this, top] (float x, float y, float w, float h) { return page.box (x, y, w, h).translated (0, -top); };
    const auto two = shown == (int) Role::comp;
    first.place (box (40, 378, 372, two ? 54.0f : 82.0f));
    second.place (box (40, 446, 372, 54));
    words.setBounds (box (40, two ? 516.0f : 478.0f, 372, 76));
    window.place (box (40, 596, 160, 30));
    close.place (box (1184, 336, 56, 30));
    search.setBounds (box (836, 338, 300, 26));
    rows.setBounds (box (836, 376, 404, 216));
    looks.setBounds (box (836, 601, 240, 22));
    again.place (box (1090, 596, 150, 30));
    const auto pale = skin->pale();
    search.setColour (juce::TextEditor::backgroundColourId, skin->ink); search.setColour (juce::TextEditor::textColourId, pale);
    search.setColour (juce::TextEditor::outlineColourId, skin->ink); search.setColour (juce::TextEditor::focusedOutlineColourId, skin->ink);
    search.setColour (juce::TextEditor::highlightColourId, pale); search.setColour (juce::TextEditor::highlightedTextColourId, skin->ink); search.setColour (juce::CaretComponent::caretColourId, pale);
    search.applyFontToAllText (font (size (17))); search.applyColourToAllText (pale);
    search.setTextToShowWhenEmpty ("Type to search", pale.withAlpha (0.75f));
    rows.setColour (juce::ListBox::backgroundColourId, skin->ink);
    rows.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, skin->stripe[3]);
    rows.setRowHeight (roundToInt (46.0f * u));
}

void PickerView::paint (juce::Graphics& g)
{
    g.fillAll (skin->ink);
    g.addTransform (page.onto.translated (0, (float) -getY()));
    const auto edge = mix (kFoot, kTop, rise);
    for (size_t i = 0; i < 3; ++i) { g.setColour (skin->stripe[4 - i]); g.fillRect (juce::Rectangle<float> (page.seen.getX(), edge + 3.0f * (float) i, page.seen.getWidth(), 3)); }
    const auto pale = skin->pale();
    g.setColour (pale);
    g.setFont (font (17, 700));
    const auto& part = partOf (shown);
    g.drawText (part.title, juce::Rectangle<float> (40, 338, 380, 26), Justification::centredLeft, false);
    g.fillRect (juce::Rectangle<float> (836, 366, 404, 2));

    const auto left = 456.0f, from = 548.0f, to = 654.0f;
    g.drawText ("Your dial", juce::Rectangle<float> (left, 338, 90, 26), Justification::centredLeft, false);
    g.drawText ("moves", juce::Rectangle<float> (to + 14, 338, 150, 26), Justification::centredLeft, false);
    auto y = 400.0f;
    for (auto& t : ties)
    {
        const auto x = mix (from, to, t.shown);
        g.setColour (pale);
        g.setFont (font (16, 700));
        g.drawText (t.from, juce::Rectangle<float> (left, y - 14, from - left - 8, 28), Justification::centredLeft, true);
        juce::Path rest; rest.startNewSubPath (from, y); rest.lineTo (to, y);
        g.fillPath (t.learns ? dashed (rest, 2, 5, 5) : dashed (rest, 1.5f, 200, 1));
        g.fillRect (juce::Rectangle<float> (from, y - 2, x - from, 4));
        g.fillEllipse (juce::Rectangle<float> (16, 16).withCentre ({ x, y }));
        g.setColour (skin->ink);                                                // the hole sits off centre, as in every knob here
        g.fillEllipse (juce::Rectangle<float> (7, 7).withCentre (juce::Point<float> (x, y).getPointOnCircumference (2.6f, mix (-2.4f, 2.4f, t.shown) + juce::MathConstants<float>::pi)));
        g.setColour (pale);
        g.setFont (font (16, 400 + roundToInt (300 * t.shown)));                // and the name gets heavier as it is turned up
        g.drawText (t.to, juce::Rectangle<float> (to + 14, y - 14, 156, 28), Justification::centredLeft, true);
        if (t.by.isNotEmpty() && ties.size() < 4)
        {
            g.setFont (font (13));
            g.drawText (t.by, juce::Rectangle<float> (to + 14, y + 12, 156, 18), Justification::centredLeft, true);
        }
        y += 52;
    }
}
}
