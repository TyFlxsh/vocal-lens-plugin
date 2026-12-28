#pragma once
// The contract between the voice chain and its window, beside Coach.h. Message thread only.
// Every control stands at "changes nothing" until somebody moves it. Nothing in here is advice.

#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace vl
{
enum class Module { clean, smooth, ess, ride, press, tone, warm, room, wide, space };      // in the order the sound runs through them
constexpr int kModules = 10;

enum Control                                                    // also the order in which a host lists them. Add new ones at the end only
{
    cRole, cVoiceAt, cBeatAt,
    cLowCut, cQuiet, cSmooth, cSmoothFocus, cEss, cEssHz, cRide, cRideBeat, cPress, cPressSpeed, cPressMix,
    cBody, cPresence, cAir, cWarm, cRoom, cReverb, cReverbSize, cEcho, cEchoTime, cEchoRepeat, cDuck,
    cCleanOn, cSmoothOn, cEssOn, cRideOn, cPressOn, cToneOn, cWarmOn, cRoomOn, cSpaceOn,
    cWidth, cWideLow, cWideOn,
    cCutSlope, cBodyHz, cBodyQ, cPresenceHz, cPresenceQ, cAirHz, cAirQ,
    kControls
};

struct ControlInfo
{
    const char *id, *name, *unit;
    float low, high, usual, middle;                             // middle: the value in the middle of the knob's travel
    Module module;
    const char* says;                                           // one line for the window
};

inline constexpr float kNoCut = 20.0f;
inline constexpr float kMuchLouder = 5.0f;                      // dB over the learned level at which the window says so. Lines within one part stay under it
inline constexpr std::array<const char*, 7> kEchoTimes { "Slap", "1/16", "1/8", "1/8 dotted", "1/4", "1/4 dotted", "1/2" };
inline constexpr std::array<const char*, 4> kSlopes { "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };

inline constexpr std::array<ControlInfo, kControls> kControlInfo {{
    { "role",         "Sits on",         "",   0, 1, 0, 0.5f,              Module::clean,  "Is this copy on the voice, or on the beat?" },
    { "voice_at",     "Voice arrives at","LUFS", -45, -6, -20, -25.5f,     Module::clean,  "How loud the voice comes in. Every control measures from here." },
    { "beat_at",      "Beat arrives at", "LUFS", -45, -6, -16, -25.5f,     Module::clean,  "How loud the beat comes in." },
    { "low_cut",      "Low cut",         "Hz", kNoCut, 300, kNoCut, 100,   Module::clean,  "Takes away rumble under the voice." },
    { "quiet",        "Quiet",           "%",  0, 100, 0, 50,              Module::clean,  "Turns down room and headphone spill between the lines." },
    { "smooth",       "Smooth",          "%",  0, 100, 0, 50,              Module::smooth, "Holds back single tones that ring out over their neighbours." },
    { "smooth_focus", "Focus",           "%",  0, 100, 50, 50,             Module::smooth, "Low: broad build-ups. High: narrow whistles." },
    { "ess",          "De-ess",          "%",  0, 100, 0, 50,              Module::ess,    "Softens S and T, equally on loud and quiet lines." },
    { "ess_hz",       "From",            "Hz", 3000, 10000, 5500, 5500,    Module::ess,    "Where the S sounds begin." },
    { "ride",         "Ride",            "%",  0, 100, 0, 50,              Module::ride,   "A slow hand on the fader: lifts quiet lines, holds loud ones." },
    { "ride_beat",    "Follow the beat", "%",  0, 100, 50, 50,             Module::ride,   "Lets the voice rise when the beat gets bigger." },
    { "press",        "Press",           "%",  0, 100, 0, 50,              Module::press,  "Two compressors in a row: one catches peaks, one holds the body." },
    { "press_speed",  "Speed",           "%",  0, 100, 50, 50,             Module::press,  "Slow keeps the punch of the words. Fast pins them down." },
    { "press_mix",    "Blend",           "%",  0, 100, 100, 50,            Module::press,  "Mixes the untouched voice back in." },
    { "body",         "Body",            "dB", -12, 12, 0, 0,              Module::tone,   "Turns the body of the voice up or down, around the place you choose." },
    { "presence",     "Presence",        "dB", -12, 12, 0, 0,              Module::tone,   "Turns the words up or down, around the place you choose." },
    { "air",          "Air",             "dB", -12, 12, 0, 0,              Module::tone,   "Turns the breath of the voice up or down, above the place you choose." },
    { "warm",         "Warm",            "%",  0, 100, 0, 50,              Module::warm,   "Adds harmonics, the way driven tubes and tape do." },
    { "room",         "Uncover",         "%",  0, 100, 0, 50,              Module::room,   "Moves the voice's energy to where the beat covers it, at the same loudness." },
    { "reverb",       "Reverb",          "%",  0, 100, 0, 35,              Module::space,  "A room around the voice." },
    { "reverb_size",  "Size",            "s",  0.3f, 6, 1.6f, 1.6f,        Module::space,  "How long the room rings." },
    { "echo",         "Echo",            "%",  0, 100, 0, 35,              Module::space,  "Repeats in time with the song." },
    { "echo_time",    "Time",            "",   0, 6, 4, 3,                 Module::space,  "The length of one repeat." },
    { "echo_repeat",  "Repeats",         "%",  0, 90, 30, 45,              Module::space,  "How much of each repeat comes back." },
    { "duck",         "Step aside",      "%",  0, 100, 50, 50,             Module::space,  "Reverb and echo wait while you sing, and bloom in the gaps." },
    { "clean_on",  "Clean on",   "", 0, 1, 1, 0.5f, Module::clean,  "" }, { "smooth_on", "Smooth on", "", 0, 1, 1, 0.5f, Module::smooth, "" },
    { "ess_on",    "De-ess on",  "", 0, 1, 1, 0.5f, Module::ess,    "" }, { "ride_on",   "Ride on",   "", 0, 1, 1, 0.5f, Module::ride,   "" },
    { "press_on",  "Press on",   "", 0, 1, 1, 0.5f, Module::press,  "" }, { "tone_on",   "Tone on",   "", 0, 1, 1, 0.5f, Module::tone,   "" },
    { "warm_on",   "Warm on",    "", 0, 1, 1, 0.5f, Module::warm,   "" }, { "room_on",   "Uncover on","", 0, 1, 1, 0.5f, Module::room,   "" },
    { "space_on",  "Space on",   "", 0, 1, 1, 0.5f, Module::space,  "" },
    { "width",        "Width",           "%",  -100, 100, 0, 0,            Module::wide,   "Turned right it opens the voice, turned left it folds doubles into one point. One speaker lets you hear what a phone plays." },
    { "wide_low",     "Centre below",    "Hz", kNoCut, 500, kNoCut, 150,   Module::wide,   "Keeps the deep part of the voice in the middle." },
    { "wide_on",      "Wide on",         "",   0, 1, 1, 0.5f,              Module::wide,   "" },
    { "low_cut_slope", "Low cut steepness",  "",   0, 3, 1, 1.5f,          Module::clean,  "How sharply the lows fall away under the cut." },
    { "body_hz",       "Body frequency",     "Hz", 60, 1000, 220, 245,     Module::tone,   "Where Body works. You can also drag its point sideways." },
    { "body_q",        "Body steepness",     "Q",  0.3f, 6, 0.7f, 1.3f,    Module::tone,   "Low: a wide, soft hill. High: a narrow, steep one." },
    { "presence_hz",   "Presence frequency", "Hz", 600, 9000, 3500, 2300,  Module::tone,   "Where Presence works. You can also drag its point sideways." },
    { "presence_q",    "Presence steepness", "Q",  0.3f, 6, 0.8f, 1.3f,    Module::tone,   "Low: a wide, soft hill. High: a narrow, steep one." },
    { "air_hz",        "Air frequency",      "Hz", 2500, 16000, 9000, 6300, Module::tone,  "Where Air begins. You can also drag its point sideways." },
    { "air_q",         "Air steepness",      "Q",  0.3f, 1.2f, 0.6f, 0.6f, Module::tone,   "Low: a gentle ramp. High: a steep step with a small lip." },
}};

inline constexpr bool isSwitch (int c)          { return c == cRole || (c >= cCleanOn && c <= cSpaceOn) || c == cWideOn; }
inline constexpr Control switchOf (Module m)    { return m == Module::wide ? cWideOn : m == Module::space ? cSpaceOn : (Control) (cCleanOn + (int) m); }
inline constexpr bool partOfSound (int c)       { return c > cBeatAt; }        // what presets, A/B and undo hold. Not where the copy sits, or how loud things come in

struct Shape { Control hz, steep; };                            // where an EQ control works, and how steeply
inline constexpr Shape shapeOf (Control c)
{
    return c == cLowCut ? Shape { cLowCut, cCutSlope } : c == cBody ? Shape { cBodyHz, cBodyQ } : c == cPresence ? Shape { cPresenceHz, cPresenceQ } : c == cAir ? Shape { cAirHz, cAirQ } : Shape { kControls, kControls };
}
inline constexpr Control bandOf (Control c)     { return c == cBodyHz || c == cBodyQ ? cBody : c == cPresenceHz || c == cPresenceQ ? cPresence : c == cAirHz || c == cAirQ ? cAir : c; }        // the control whose place or steepness this is

using Settings = std::array<float, kControls>;                  // real values, in the units above
inline Settings neutral()                       { Settings s {}; for (size_t i = 0; i < kControls; ++i) s[i] = kControlInfo[i].usual; return s; }

enum class Hearing { result, before, change, oneSpeaker };      // before: the untouched voice, as loud as the result. change: only what is different. oneSpeaker: the result, both sides added up

constexpr int kShapeBands = 48;                                 // the moving filter: six bands per octave from 80 Hz
inline float shapeHz (int band)                 { return 80.0f * std::pow (2.0f, (float) band / 6.0f); }

struct StudioLive
{
    std::array<float, kModules> doing {};                       // dB each module turns up or down now. warm: how loud its harmonics are, space: how loud the tail is, dB under the voice. wide: how loud the sides are against the middle
    std::array<float, kModules> wide {};                        // how much of the sound after each module is in the sides: 0 one point, 0.7 two unrelated sides, 1 nothing but sides. Its square is the share of the power that one speaker does not play
    bool  oneChannel = false;                                   // a mono track: nothing can be opened
    std::array<float, kShapeBands> shape {};                    // dB of the moving filter now
    float matchDb = 0;                                          // how much louder the result is than the untouched voice
    bool  matchKnown = false;
    Hearing hearing = Hearing::result;
    float learning = -1;                                        // 0 to 1 while the levels are being learned, otherwise -1
    bool  learned = false;                                      // the levels have been learned for this project
    float arrivesAt = -100;                                     // LUFS of the voice over the last 10 s of singing, if known
    bool  canUndo = false, canRedo = false;
    char  side = 'A';
    bool  sidesDiffer = false;
    juce::String preset;                                        // name of the last one chosen, with * once it was changed
    juce::String problem;
};

struct PresetInfo { juce::String name, says; bool yours = false; };

class Studio
{
public:
    virtual ~Studio() = default;
    virtual StudioLive studio() = 0;
    virtual float value (Control) const = 0;
    virtual void  beginMove (Control) = 0;                      // one undo step per move
    virtual void  setValue (Control, float) = 0;
    virtual void  endMove (Control) = 0;
    virtual void  hearAs (Hearing) = 0;
    virtual void  learn (bool start) = 0;
    virtual void  undoMove() = 0;
    virtual void  redoMove() = 0;
    virtual void  chooseSide (char) = 0;                        // A and B hold two whole settings
    virtual void  copySide() = 0;                               // the one that plays, to the other
    virtual std::vector<PresetInfo> presets() = 0;
    virtual void  loadPreset (int) = 0;
    virtual bool  savePreset (const juce::String& name, bool replace = false) = 0;       // false: there is one of that name already, and it stays as it is
};

juce::String controlText (Control, float value);
float toneDb (const Settings&, float hz);                       // low cut and tone controls at one frequency, for the picture
}
