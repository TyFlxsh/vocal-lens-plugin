#pragma once
// The Studio page. The chosen tool's name is sung: the voice stretches its letters, its knobs swing in, and its colours run over the page.
// Under the floor all ten names stand in one line; the one that is pressed grows into the big one.

#include "../Studio.h"
#include "Page.h"
#include "PickerView.h"
#include "Say.h"

namespace vl
{
namespace ui
{
// A knob is a letter O whose hole sits off centre: the heavy side points at the value. Drag up and down, wheel, arrows, Enter to type, double-click for the resting place.
class Knob : public juce::Slider, public Scaled
{
public:
    Knob (Control, bool big);
    Knob (const juce::String& name, float low, float high, float usual);        // for the level, which is a line and no part of the chain
    ~Knob() override;
    bool fits() const override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;
    void paint (juce::Graphics&) override;
    juce::String shown()                        { return getTextFromValue (getValue()); }
    float share()                               { return (float) valueToProportionOfLength (getValue()); }

    const Control which;                                    // kControls: the level
    const bool big;
    float rest;
    const Orb* orb = nullptr;                               // its seat
    float doing = 0;                                        // how hard the tool works, drawn inside the main knob
    bool hot = false;                                       // the level is about to clip
    std::function<void()> type;

private:
    void begin (float low, float high, float middle);
    struct Look : juce::LookAndFeel_V4 { int getSliderThumbRadius (juce::Slider&) override { return 1; } };
    Look look;
    Ring ring;
};

// A name in the line, or the switch under it. The page draws the name itself, because it flies.
class Name : public juce::Button, public Scaled
{
public:
    Name (const juce::String& title, bool isSwitch);
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusGained (FocusChangeType) override;
    void paintButton (juce::Graphics&, bool over, bool down) override;
    const bool isSwitch;
private:
    Ring ring;
};

// The points of the graph: low cut, the three tone controls, and where the S sounds begin. The knobs do the same by key.
// Sideways: where it works. Up and down: how much. Wheel: how steep. Shift: fine. Double-click: all of it back to rest.
class ToneLine : public juce::Component, public Scaled
{
public:
    ToneLine();
    bool set (const Settings&, int module);                 // true if something moved
    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override                    { return held >= 0 || pointAt ({ (float) x, (float) y }) >= 0; }
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override       { over = -1; repaint(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::Point<float> placeOf (int point) const;           // in this component
    Control lit() const                                     { return held >= 0 || over >= 0 ? touched : kControls; }     // what was moved last at the point under the mouse

    static constexpr std::array<Control, 5> points { cLowCut, cBody, cPresence, cAir, cEssHz };
    static float yOf (float db)                             { return juce::jmin (kBase - 14, kZero - kPerDb * db); }   // on the page
    static constexpr float kZero = 406, kPerDb = 6.5f;      // so that +12 dB stays under the knobs
    Place place;
    Control band = cPresence;                               // whose place and steepness the knobs show
    std::function<void (Control)> begin, end, wheel;        // wheel: a steepness is about to change, without a hand on the point
    std::function<void (Control, float)> move;

private:
    int pointAt (juce::Point<float>) const;
    bool shows (int point) const                            { return now[cRole] < 0.5f && (int) kControlInfo[(size_t) points[(size_t) point]].module == module; }
    Settings now = neutral();
    void turnTo (Control c, float v)                        { touched = c; move (c, v); }
    int over = -1, held = -1, module = 0;
    Control touched = kControls;
    juce::Point<float> aim, last, pending;                  // on the page: where the point is wanted, where the mouse was, and what it moved before an axis woke up
    bool wakeX = false, wakeY = false;
    float notches = 0;
};
}

class StudioView : public ui::Page
{
public:
    StudioView (Coach&, Studio&, Picker&);
    ~StudioView() override;
    void loadPreset (int index);
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::function<void()> toCheck;

private:
    struct Flight { float q = 0, v = 0, wait = 0; };        // a letter between the line and the stage

    bool frame (float seconds) override;
    void paintPage (juce::Graphics&) override;
    void layOut() override;
    void moved (ui::Knob&);
    void open (Control);                                    // one undo step at a time
    void take (Control);                                    // the two knobs beside the tone controls belong to this one now
    void close();
    void choose (int module);
    void seat();                                            // gives the chosen tool's knobs their places
    void listPresets (bool);
    void nameSettings (bool start);
    void typeValue (bool start);
    void takeValue();
    void flip (int module);
    void set (Control, float);                              // in one step
    int  tool() const                                       { return onBeat ? (int) Module::room : chosen; }
    std::vector<Control> controls() const;                  // of the chosen tool, the main one first
    ui::Knob* dialFor (Control) const;
    juce::Path wordPath (int module) const;
    juce::String words (const Live&, const StudioLive&) const;
    juce::String work() const;                              // what the tool does at this moment, in numbers
    void paintGraph (juce::Graphics&);
    void paintWords (juce::Graphics&);
    void paintFigure (juce::Graphics&);

    Coach& coach;
    Studio& studio;
    StudioLive live;
    Settings s = neutral();
    int chosen = (int) Module::press;
    bool onBeat = false, voiceHeard = false;
    Control moving = kControls, focus = cPress;             // moving: whose move is open. focus: whose value stands in the big figure
    std::vector<Control> beside;                            // open together with `moving`: a point carries its place and its steepness
    juce::uint32 closeAt = 0;                               // wheel and keys have no end of their own. 0: the mouse holds it
    int presetAt = 0;
    std::vector<PresetInfo> list;

    std::array<std::vector<Flight>, kModules> flights;
    std::array<ui::Line, kModules> small, large;
    std::array<float, kModules> acts {}, glow {}, onness {};         // how hard each tool works, 0 to 1, quick and slow. onness: 1 on, 0 off, and between
    std::array<float, kModules> wides {};                   // how wide the voice is after each tool, as it is drawn
    std::array<float, kBands> under {}, changed {};
    float essBody = 0, tail = 0, pressing = 0, lift = 0, lean = 0, figureIn = 1, unfold = 0, lineIn = 0;
    float workWait = 0;
    juce::String workText;

    ui::ToneLine line;
    ui::Button preset, before, after, undo, redo, sideA, sideB, copy, learn, warning, hearResult, hearBefore, hearChange, hearOne, sitsVoice, sitsBeat, power;
    ui::Text says;
    std::vector<std::unique_ptr<ui::Name>> names, switches;
    std::vector<std::unique_ptr<ui::Knob>> dials;           // the last one is the level
    struct Readout;
    std::unique_ptr<Readout> readout;                       // the big figure can be dragged, too
    ui::PickerView guests;                                  // the plug-ins behind the tools
    ui::Button runs;                                        // says who does the work, and opens them
    ui::PresetList presets;
    juce::TextEditor name, entry;
    juce::String replaces;                                      // the preset that the next Enter replaces

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StudioView)
};
}
