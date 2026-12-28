#pragma once
// Finds out what somebody else's plug-in does by measuring it, and works out where its own controls must stand for a wanted result.
// Never needs to know the plug-in. Runs on a background thread, on a second copy that nobody hears.

#include "../Picker.h"
#include "../Studio.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <functional>
#include <map>

namespace vl
{
using Curve48 = std::array<float, kShapeBands>;                 // dB in the bands of shapeHz()

struct Mapping                                                  // one VocalLens control on the controls of one plug-in
{
    struct Row { float at = 0; std::vector<float> value; float trimDb = 0; Curve48 curve {}; float share = 1, part = 1; };      // at this value of ours, theirs stand here, and this comes out. share: of the wanted amount. part: how much of the plug-in is heard, the rest is the voice as it went in
    std::vector<int>  knob;                                     // which of theirs
    std::vector<bool> steps;                                    // chosen once for each direction, never slid through
    std::vector<Row>  rows;                                     // rising
    float miss = 1;                                             // how much of the wanted change is missing at a typical value, 0 to 1. The rest is filled in
    bool  works() const                                         { return ! rows.empty(); }

    // visit (their control, value). Any thread, no memory
    template <typename Visit> void look (float at, Visit&& visit, Curve48* curve = nullptr, float* trimDb = nullptr, float* heard = nullptr) const
    {
        if (rows.empty()) return;
        size_t hi = 0;
        while (hi + 1 < rows.size() && rows[hi].at < at) ++hi;
        const auto lo = hi > 0 ? hi - 1 : 0;
        const auto& a = rows[lo]; const auto& b = rows[hi];
        const auto part = b.at > a.at ? juce::jlimit (0.0f, 1.0f, (at - a.at) / (b.at - a.at)) : 1.0f;
        const auto& far = std::abs (a.at) > std::abs (b.at) ? a : b;
        for (size_t k = 0; k < knob.size(); ++k) visit (knob[k], steps[k] ? far.value[k] : a.value[k] + part * (b.value[k] - a.value[k]));
        if (curve != nullptr)  for (size_t i = 0; i < curve->size(); ++i) (*curve)[i] += a.curve[i] + part * (b.curve[i] - a.curve[i]);
        if (trimDb != nullptr) *trimDb += a.trimDb + part * (b.trimDb - a.trimDb);
        if (heard != nullptr) *heard = a.part + part * (b.part - a.part);
    }
};

inline constexpr std::array<Control, 4> kEqControls { cLowCut, cBody, cPresence, cAir };
constexpr float kHoldsBack = 0.08f;                             // dB per % of Ride: this much loud singing is held back, whichever compressors do it

constexpr float kMatches = 0.3f;                                // a control that was moved or made steeper goes to the plug-in only if it comes this close. Otherwise VocalLens does it, and exactly

struct Learned
{
    struct Part
    {
        Control control = kControls; Mapping map;
        std::array<float, 2> shape {}, tried { -1, -1 };        // EQ: the place and steepness it was learned for, and the last ones it could not follow
        void learnedFor (const Settings& s)                     { const auto x = shapeOf (control); if (x.hz != kControls) shape = { s[x.hz], s[x.steep] }; }
        static bool alike (const std::array<float, 2>& a, const std::array<float, 2>& b)       { return std::abs (a[0] - b[0]) <= 0.004f * std::abs (a[0]) + 0.01f && std::abs (a[1] - b[1]) < 0.015f; }
        std::array<float, 2> wants (const Settings& s) const    { const auto x = shapeOf (control); return x.hz == kControls ? shape : std::array<float, 2> { control == cLowCut ? shape[0] : s[x.hz], s[x.steep] }; }     // the low cut's place is what its map is about
        bool fits (const Settings& s) const                     { return alike (shape, wants (s)); }
    };
    std::vector<Part> parts;                                    // what is not here stays with VocalLens
    std::vector<std::pair<int, float>> before;                  // controls to set once, such as "band in use"
    float stands = -1;                                          // where VocalLens's control would stand for what the plug-in did before it was learned. -1: not known
    float trimDb = 0;                                           // what brings the level back when everything rests. For a reverb: as loud as VocalLens's own
    const Part* part (Control c) const                          { for (auto& p : parts) if (p.control == c) return &p; return nullptr; }
    const Mapping* find (Control c) const                       { for (auto& p : parts) if (p.control == c) return &p.map; return nullptr; }
};

class Bench
{
public:
    using Sound = juce::AudioBuffer<float>;
    Bench (juce::AudioProcessor& plugin, double sampleRate, std::atomic<bool>& stopNow);

    Learned learnEq();
    void reshape (Learned&);                                    // only the parts whose place or steepness has changed: their knobs are known, so it is quick
    Settings shape = neutral();                                 // the place and steepness that are wanted
    // sung: what goes in at this value of Ride. total: how much all compressors up to this one hold back together
    Learned learnComp (const std::function<const Sound& (float at)>& sung, const std::function<float (float at)>& already, float share);
    Learned learnEss (float voiceAt);
    Learned learnWarm (float voiceAt);
    Learned learnReverb (float voiceAt);
    Learned learnWide (float voiceAt);

    Curve48 response();                                         // as its controls stand now
    Sound render (const Sound& in);                             // in time with what went in
    void set (int knob, float value);
    std::vector<int> ours;                                      // learned again: bands that VocalLens itself had switched on
    bool keeps = false;                                         // learned again after its window: what was chosen there stays, also where it is more than our control ever asks for
    static float placeOf (float much, const std::vector<float>& at, const std::function<float (float at)>& wants);      // the other way round: the value of ours that does this much
    std::function<void (const juce::String&)> tell;             // for the tool that is run by hand
    std::function<void (int measured)> progress;
    static constexpr std::array<float, 7> kRideAt { 0, 12.5f, 25, 37.5f, 50, 75, 100 };       // places of Ride that are learned
    int pauses = 0;                                             // silent pieces that are the plug-in's own, such as the wait before a reverb
    int measured = 0;                                           // how many times something was measured

    float wanted (Control, float value, int band) const;        // what VocalLens's own control does in a band
    static Sound singing (double rate, float lufs);             // a made-up voice, with a quiet start: the same every time
    struct Heard { float back = 0, gain = 0, rest = 0; };       // dB: held back while singing, gain while singing, gain when it is quiet
    static Heard heldBack (const Sound& in, const Sound& out, double rate);

private:
    struct Fit { int mover = -1; float rest = 0, end = 0; std::vector<int> helper; std::vector<float> at; float miss = 1; };
    struct Amount { float much = 0, gain = 0; };
    void run (const Sound& in, Sound* out);
    std::vector<float> choices (int knob) const;                // the places worth trying
    Curve48 change();                                           // response() against the plug-in at rest
    Fit fit (Control, float sign, int mover, float rest, float end, const std::vector<int>& helpers);
    void rows (Mapping&, Control, float sign, const Fit&);
    static void rests (Mapping&, bool cuts, bool boosts);
    Mapping learnCut (const std::vector<int>& free, std::vector<bool>& taken);
    Mapping learnAmount (const std::vector<float>& at, const std::function<float (float at)>& wants, std::initializer_list<const char*> names,
                         const std::function<Amount (float at, bool brief)>& measure, float close, bool onlyNamed = false);
    Sound own (const Sound& in, float voiceAt, std::initializer_list<std::pair<Control, float>>) const;       // through VocalLens itself

    juce::AudioProcessor& p;
    const juce::Array<juce::AudioProcessorParameter*>& knobs;
    const double rate;
    std::atomic<bool>& stop;
    int channels = 2;
    bool moved = true;
    Sound work, test;
    juce::MidiBuffer midi;
    juce::dsp::FFT fft { 13 };
    Curve48 flat {};
};
}
