#pragma once
// Colours, type and the few controls every screen of the window is made of.

#include <juce_gui_basics/juce_gui_basics.h>

namespace vl::ui
{
namespace colour
{
    // Contrast on dark, WCAG: ink 18.2, ink2 11.4, ink3 7.8, edge 4.7. All blues share one hue, so nothing drifts to cyan.
    inline const juce::Colour dark    { 0xff04060c }, surface { 0xff0a101c }, raised  { 0xff121b2e }, line    { 0xff22304d },
                              edge    { 0xff6079ae }, ink     { 0xffedf3ff }, ink2    { 0xffb4c3e2 }, ink3    { 0xff8fa1c8 },
                              blue900 { 0xff0b1a40 }, blue500 { 0xff2b5cf0 }, blue400 { 0xff6e9aff }, blue300 { 0xff9dbeff },
                              warn    { 0xffffb95e };       // the only warm colour: this needs you
}

juce::Font font (float size, bool bold = false);
juce::String utf8 (const char*);
bool calm();                                                // Windows is set to show no animations
void paintName (juce::Graphics&, float u);                  // mark and name, top left of every page
inline bool pretendCalm = false;                            // for the test

// What the window scales, and what the snapshot test asks: is anything cut off?
struct Scaled
{
    virtual ~Scaled() = default;
    virtual bool fits() const { return true; }
    float u = 1.0f;                                         // size of one design pixel
};

class Text : public juce::Component, public Scaled
{
public:
    Text (float size, bool bold, juce::Colour, juce::Justification = juce::Justification::topLeft);
    bool set (const juce::String&);                         // true if the words changed
    int  heightFor (int width) const;
    int  widthOf() const;                                   // on one line
    bool fits() const override;
    void paint (juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::TextLayout layoutFor (int width) const;
    juce::String words;
    float size;
    bool bold;
    juce::Colour colour;
    juce::Justification place;
};

// Shows a ring only to people who use the keyboard.
struct Ring
{
    void gained (juce::Component::FocusChangeType);
    void paint (juce::Graphics&, juce::Component&, float corner) const;
    bool on = false;
    static inline bool keyboard = false;                    // the last thing the user touched was a key
};

constexpr int kRing = 4;                                    // room around a control for its ring

class Button : public juce::Button, public Scaled
{
public:
    enum class Kind { main, plain, quiet, side };
    enum class Icon { none, play, stop, undo, redo, before, after, warn };

    Button (const juce::String& text, Kind);
    void place (juce::Rectangle<int> visible)  { setBounds (visible.expanded (kRing)); }
    void setKind (Kind);
    void setIcon (Icon);
    bool setNote (const juce::String&);                     // side: the line under the letter
    int  widthFor() const;
    void mayShorten()                          { shortens = true; }          // names people give may be longer than the button
    bool fits() const override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusGained (FocusChangeType) override;
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    float textSize() const;
    Kind kind;
    Icon icon = Icon::none;
    juce::String note;
    bool shortens = false;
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
