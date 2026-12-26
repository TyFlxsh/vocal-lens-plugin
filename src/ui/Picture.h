#pragma once
// The picture: the beat as a field of lights out of focus, the voice as one sharp line over it.
// Where the beat is louder than the voice, the line goes soft and the strip under it is dotted.

#include "../Coach.h"
#include "Look.h"

namespace vl::ui
{
struct Zone { const char *name, *range; float low, high; };
inline constexpr std::array<Zone, 5> kZones {{ { "Bass",     "under 150 Hz",      kLowHz, 150.0f },
                                               { "Body",     "150 to 600 Hz",     150.0f, 600.0f },
                                               { "Words",    "600 Hz to 3.5 kHz", 600.0f, 3500.0f },
                                               { "Presence", "3.5 to 8 kHz",      3500.0f, 8000.0f },
                                               { "Air",      "above 8 kHz",       8000.0f, kHighHz } }};

float hzOf (int band);
float bandOf (float hz);                                        // the other way round
float zoneAverage (const Curve&, const Zone&);

class Picture : public juce::Component, public Scaled
{
public:
    enum class Show { live, tone, quiet };                  // quiet: the lights are out. An even glow is left, the same on both sides

    Picture();
    void advance (const Live&, const Reference&, Show, float seconds);      // repaints itself, and only if something moved
    const std::array<bool, kZones.size()>& covered() const      { return beatOnTop; }
    bool fits() const override;
    void paint (juce::Graphics&) override;
    void resized() override                                      { old = true; }
    float base() const;                                          // where silence lies
    bool named = true;                                           // writes "Your voice" on the line
    double lightMs = 0, stretchMs = 0, lineMs = 0;               // what the last drawing cost

private:
    struct Light { float x, height, radius, strength; };
    struct Disc  { int left, top, right, bottom; size_t at; };   // where a light falls in the small picture, and its first pixel in discPixels
    float yOf (float height) const                               { return base() - height * (base() - 8.0f * u); }
    float yOfTone (float db) const;
    juce::Rectangle<float> nameBox() const;
    void placeLights (int w, int h);
    void drawLights();
    void stretch (juce::Image::BitmapData&);
    void drawVoice (juce::Image::BitmapData&, float scale);
    void paintTone (juce::Graphics&);
    void paintZones (juce::Graphics&);

    Show show = Show::live;
    Curve voice {}, beat {};                                     // heights, 0 silence to 1 the top of the picture
    Curve soft {};                                               // how far out of focus the voice is, in design pixels
    Curve gap {};                                                // voice minus beat while singing, slowly averaged
    Curve tone {}, yourTone {};
    float toneHigh = 0, toneLow = -60;
    juce::String toneName;
    bool toneKnown = false, gapKnown = false, topKnown = false;
    std::array<bool, kZones.size()> beatOnTop {};
    float sungAgo = 9;                                           // seconds
    float top = 0, voiceAlpha = 0, lightAlpha = 1, dusk = 1;                // dusk: nothing plays, so the lights may glow a little by themselves
    float nameHeight = 0;                                        // where "Your voice" rides on the line

    std::vector<Light> lights;
    std::vector<Disc> discs;
    std::vector<float> discPixels, light;                        // light: the small picture, brightness only
    std::vector<juce::int16> colours;                            // the same in blue, green, red, alpha, times 128
    int smallWidth = 0, smallHeight = 0;
    juce::Image whole;
    bool old = true;
};
}
