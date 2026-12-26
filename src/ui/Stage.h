#pragma once
// What both pages are painted with. The voice stretches the letters of a word, and every moment just sung lines up behind it as a stripe of colour.
// The stripes flow round the knobs, too. All places are design pixels on a page of 1280 by 800; a Place says where they are on the screen.

#include "../Coach.h"
#include "Glyphs.h"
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

constexpr float kLeft = 40, kWide = 1200, kBase = 590, kFloor = 598, kTall = 300;       // the graph, the floor under it, and how high a full scale is
inline float xOf (float hz)     { return kLeft + kWide * juce::jlimit (0.0f, 1.0f, bandOf (juce::jmax (kLowHz, hz)) / (float) (kBands - 1)); }
float at (const Curve&, float x);                               // between the bands, at a place across the page

struct Place                                                    // the page in the window: as large as fits, in the middle
{
    explicit Place (juce::Rectangle<int> window = { 1280, 800 });
    juce::Rectangle<int> box (float x, float y, float w, float h) const;
    juce::Point<float> back (juce::Point<float> onScreen) const { return { (onScreen.x - x) / u, (onScreen.y - y) / u }; }
    float u, x, y;
    juce::AffineTransform onto;                                 // page to screen
    juce::Rectangle<float> seen;                                // what the window shows of the page, and beside it
};

// Loudness by pitch as heights, 0 silence to 1 the top of the scale. The scale moves only when the sound leaves it, so the picture stands still.
class Heights
{
public:
    static constexpr float kSpan = 52;                          // dB from the floor to the top
    bool advance (const Live&, float seconds, bool onBeat = false);         // true if something moved that is shown. onBeat: the letters follow the beat
    Curve before {}, after {}, beat {};
    Curve crest {}, drum {};                                    // slow and round: what the letters and the stripes follow. drum: the same of the beat
    std::array<bool, kZones.size()> beatOnTop {};
    float top = 0, hit = 0;                                     // hit: the beat has just struck, 1 and falling
    bool topKnown = false, gapKnown = false;

private:
    Curve body {}, drumBody {}, gap {};
    float bassWas = 0;
};

struct Orb                                                      // a knob, as the stripes see it: it swings to its seat
{
    float x = 1085, y = 214, r = 0, tx = 1085, ty = 214, tr = 0, vx = 0, vy = 0, vr = 0;
    float push = 0, turn = 0, was = 0;                          // push: the ring a move sends out. turn: how fast it is being turned
    void sit()                  { x = tx; y = ty; r = tr; vx = vy = vr = 0; }
};

class Stripes
{
public:
    std::array<Orb, 7> orbs;
    bool swinging = false;                                  // a knob is on its way, or new colours
    void wear (int world)                                       { now = was = world; front = kDone; }
    void turnTo (int world, juce::Point<float> from);           // the new colours run out in a circle from here
    int  world() const                                          { return now; }
    const Skin& skin() const                                    { return skinOf (now); }
    bool advance (float seconds, const Curve& crest, float hit);
    void paint (juce::Graphics&, juce::Rectangle<float> seen);
    juce::Path below() const                                    { return edges[0]; }            // the part right under the voice

private:
    static constexpr int   kRows = 160;                         // the last 3.2 seconds
    static constexpr float kPerSecond = 50, kDone = 3000;
    struct Row { Curve crest {}; std::array<float, 8> push {}; };
    float crestAt (float x, float age) const;
    float pushAt (int orb, float age) const;
    void trace (juce::Rectangle<float> seen);
    juce::Path outline (int which);
    void paintAll (juce::Graphics&, const Skin&, juce::Rectangle<float>);

    std::array<Row, kRows> rows {};
    int head = kRows, quiet = kRows;                            // quiet: rows in a row that changed nothing
    float between = 0, front = kDone;
    int now = 0, was = 0;
    juce::Point<float> from;
    std::vector<float> field;
    std::array<std::vector<int>, 23> next, starts;              // one walk for each outline
    int across = 0, down = 0;
    juce::Point<float> corner;
    std::array<juce::Path, 6> edges, core;
    std::array<std::array<juce::Path, 2>, 6> shade;
};

// Adds one letter to a path. up: how high the letter stands at any place across the page, or nothing for a plain letter.
void addLetter (juce::Path&, const std::vector<Contour>&, float x, float baseline, float height, const std::function<float (float)>& stretch = {});
void addWord (juce::Path&, const juce::String&, float x, float baseline, float width, float height, float weight, float bar, float unit = 0);       // plain, in one go
juce::Path trace (const std::function<float (int band)>& y);     // a smooth line through the bands
juce::Path dashed (const juce::Path&, float width, float dash, float gap);
// A value as a big figure: its weight follows n, 0 to 1, and it leans with the hand. The unit stands small behind it
void paintFigure (juce::Graphics&, const juce::String& shown, float x, float baseline, float height, float wide, float n, float lean = 0);
void paintScale (juce::Graphics&, const Heights&, const Skin&, float tall);               // dB on the right, Hz under the floor
}
