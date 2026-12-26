#pragma once
// The Studio page: the picture with the tone line on it, one card per module, and under them what else the chosen module can do.

#include "../Coach.h"
#include "../Studio.h"
#include "Picture.h"
#include "Say.h"

namespace vl
{
namespace ui
{
// A dial. Drag up and down, wheel, arrows, double-click for the resting place.
class Knob : public juce::Slider, public Scaled
{
public:
    Knob (Control, bool big);
    Knob (const juce::String& name, float low, float high, float usual);        // for the level, which is no part of the chain
    ~Knob() override;
    void place (juce::Rectangle<int> visible)   { setBounds (visible.expanded (kRing)); }
    bool fits() const override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;
    void paint (juce::Graphics&) override;
    juce::String shown()                        { return getTextFromValue (getValue()); }

    const Control which;                                    // kControls: the level
    const bool big;
    float rest;

private:
    void begin (float low, float high, float middle);
    struct Look : juce::LookAndFeel_V4 { int getSliderThumbRadius (juce::Slider&) override { return 1; } };
    Look look;
    Ring ring;
};

// Name, dial and a meter that shows the module at work. Pressing it anywhere else than on the dial opens it.
class ModuleCard : public juce::Button, public Scaled
{
public:
    ModuleCard (const juce::String& name, int module);
    void setDoing (float shown);                            // -1 to 1 of the meter's half
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusGained (FocusChangeType) override;
    void paintButton (juce::Graphics&, bool over, bool down) override;
    bool fits() const override;
    const int module;
    bool off = false, idle = true, hot = false;             // idle: at rest. hot: the level is about to clip

private:
    float shown = 0;
    Ring ring;
};

class Power : public juce::Button, public Scaled            // a module's switch
{
public:
    explicit Power (Module);
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusGained (FocusChangeType) override;
    void paintButton (juce::Graphics&, bool over, bool down) override;
    const Module module;
private:
    Ring ring;
};

// What the tone controls and the moving filter do, drawn over the picture. The four points can be dragged; the dials do the same by key.
class ToneLine : public juce::Component, public Scaled
{
public:
    ToneLine();
    bool set (const Settings&, const StudioLive&);          // true if something moved
    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override                    { return held >= 0 || pointAt ({ (float) x, (float) y }) >= 0; }
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override       { over = -1; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::Point<float> placeOf (int point) const;

    static constexpr std::array<Control, 4> points { cLowCut, cBody, cPresence, cAir };
    std::function<void (Control)> begin, end;
    std::function<void (Control, float)> move;
    float bottom = 0;                                       // where the picture's floor is

private:
    int pointAt (juce::Point<float>) const;
    float xOf (float hz) const;
    float yOf (float db) const;
    Settings now = neutral();
    std::array<float, kShapeBands> shape {};
    int over = -1, held = -1;
};

}

class StudioView : public juce::Component, private juce::Timer
{
public:
    StudioView (Coach&, Studio&);
    ~StudioView() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void loadPreset (int index);
    std::function<void()> toCheck;
    float headerRoom = 170;

private:
    void timerCallback() override;
    void update();
    void moved (ui::Knob&);
    void open (Control);                                    // one undo step at a time
    void close();
    void choose (int module);
    void choosePreset();
    void nameSettings (bool start);
    juce::String words (const Live&, const StudioLive&) const;

    Coach& coach;
    Studio& studio;
    StudioLive now;
    float u = 1;
    int chosen = (int) Module::space;                       // kModules: the level
    Control moving = kControls;                             // whose move is open
    juce::uint32 closeAt = 0;                               // wheel and keys have no end of their own. 0: the mouse holds it
    double lastTime = 0;
    std::array<float, kModules + 1> smoothed {};
    int presetAt = 0;
    std::vector<PresetInfo> list;

    ui::Picture picture;
    ui::ToneLine line;
    ui::Button preset, before, after, undo, redo, sideA, sideB, copy, learn, warning, hearResult, hearBefore, hearChange, sitsVoice, sitsBeat;
    ui::Text says;
    std::vector<std::unique_ptr<ui::ModuleCard>> cards;
    std::vector<std::unique_ptr<ui::Power>> powers;
    std::vector<std::unique_ptr<ui::Knob>> dials;           // the first kModules + 1 sit on the cards
    juce::TextEditor name;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StudioView)
};
}
