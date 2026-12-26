#pragma once
// Colours, type and the few controls every screen of the window is made of.

#include <juce_gui_basics/juce_gui_basics.h>

namespace vl::ui
{
// One colour world: under the voice, five stripes of sound sung earlier, the sky. Ink stands on all of them (4.6:1 or more),
// the pale second stripe stands on ink, and the colour of change stands on the first (3:1 or more). A test keeps it so.
struct Skin
{
    std::array<juce::Colour, 7> stripe;
    juce::Colour ink, change;
    juce::Colour paper() const              { return stripe[0]; }
    juce::Colour pale() const               { return stripe[1]; }
};
constexpr int kBeatWorld = 10, kWorlds = 11;                // 0 to 9: the tools, in their order
const Skin& skinOf (int world);

juce::Font font (float size, int weight = 400);             // weight: 300 to 700, it slides
juce::String utf8 (const char*);
bool calm();                                                // Windows is set to show no animations
inline bool pretendCalm = false;                            // for the test
inline float ease (float speed, float seconds)              { return calm() ? 1.0f : 1.0f - std::exp (-speed * seconds); }
inline float mix (float a, float b, float t)                { return a + (b - a) * t; }
inline float clamp (float x)                                { return juce::jlimit (0.0f, 1.0f, x); }

// What the window scales and dresses, and what the snapshot test asks: is anything cut off?
struct Scaled
{
    virtual ~Scaled() = default;
    virtual bool fits() const               { return true; }
    virtual bool tick (float)               { return false; }       // moves a hover or a press on by this many seconds. True if there is something new to draw
    float size (float design) const         { return juce::jmax (12.5f, design * u); }           // of text: never too small to read
    juce::Colour words() const              { return onFloor ? skin->pale() : skin->ink; }
    juce::Colour under() const              { return onFloor ? skin->ink : skin->paper(); }
    float u = 1.0f;                                         // size of one design pixel
    const Skin* skin = &skinOf (0);
    bool onFloor = false;                                   // on the dark floor instead of on the stripes
};

class Text : public juce::Component, public Scaled
{
public:
    Text (float size, int weight, juce::Justification = juce::Justification::topLeft);
    bool set (const juce::String&);                         // true if the words changed
    int  heightFor (int width) const;
    int  widthOf() const;                                   // on one line
    bool fits() const override;
    void paint (juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::TextLayout layoutFor (int width) const;
    juce::String shown;
    float design;
    int weight;
    juce::Justification place;
};

// Shows a ring only to people who use the keyboard.
struct Ring
{
    void gained (juce::Component::FocusChangeType);
    void paint (juce::Graphics&, const juce::Component&, juce::Colour) const;
    bool on = false;
    static inline bool keyboard = false;                    // the last thing the user touched was a key
};

constexpr int kRing = 4;                                    // room around a control for its ring

class Button : public juce::Button, public Scaled
{
public:
    enum class Kind { main, plain, quiet, side };           // side: one giant letter that grows while it plays
    enum class Icon { none, play, stop, before, after, warn, up };

    Button (const juce::String& text, Kind);
    void place (juce::Rectangle<int> visible)  { setBounds (visible.expanded (kRing)); }
    void setKind (Kind);
    void setIcon (Icon);
    bool setNote (const juce::String&);                     // side: the line under the letter
    int  widthFor() const;
    void mayShorten()                          { shortens = true; }          // names people give may be longer than the button
    bool fits() const override;
    bool tick (float) override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusGained (FocusChangeType) override;
    void paintButton (juce::Graphics&, bool over, bool down) override;
    float design = 15;                                      // text size
    juce::Justification lies { juce::Justification::centred };

protected:
    void paintFace (juce::Graphics&, juce::Rectangle<float>, juce::Colour, int weight) const;
    Kind kind;
    Icon icon = Icon::none;
    juce::String note;
    bool shortens = false;
    float heat = 0, lit = 0, press = 0, grow = 0, speed = 0;            // under the mouse, chosen, held. grow: the giant letter's spring
    Ring ring;
};

class Fader : public juce::Slider, public Scaled
{
public:
    explicit Fader (bool isBig);                            // big: the ear check's, which gives nothing away
    ~Fader() override;
    void place (juce::Rectangle<int> visible)  { setBounds (visible.expanded (kRing)); }
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;
    void paint (juce::Graphics&) override;
    const bool big;

private:
    struct Look : juce::LookAndFeel_V4 { int getSliderThumbRadius (juce::Slider&) override; };
    Look look;
    Ring ring;
};
}
