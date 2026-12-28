#pragma once
// The one contract between the sound engine (PluginProcessor and src/engine) and the window (PluginEditor and src/ui).
// Everything here is called on the message thread only. The engine hands its numbers over from the audio thread without locks.

#include <juce_core/juce_core.h>
#include <array>
#include <optional>
#include <vector>

namespace vl
{
constexpr int   kBands   = 96;        // points of a tone picture, equal steps in pitch from kLowHz to kHighHz
constexpr float kLowHz   = 60.0f;
constexpr float kHighHz  = 16000.0f;
constexpr float kSilent  = -100.0f;   // dB, for "nothing there"

using Curve = std::array<float, kBands>;   // dB per point

enum class Fault { clipping, noise, hum, voiceInBeat };

struct Warning                              // only faults that passed the planted-fault test
{
    Fault fault {};
    float amount = 0;                       // clipping: clipped places in 30 s. noise, hum: dB below the voice. voiceInBeat: how clear the match is, 2 or more
    float hz = 0;                           // hum: 50 or 60
};

struct Live                                 // what the plug-in hears now
{
    bool  hostPlaying = false;
    bool  voiceHeard  = false;              // something louder than -60 LUFS in the last 3 s
    bool  beatArrived = false;              // the side-chain is connected and carried sound in the last 3 s
    bool  beatByCopy  = false;              // the beat comes from a copy of VocalLens on its track, before that track's fader
    bool  singing     = false;
    float voiceLufs   = kSilent;            // last 3 s
    float beatLufs    = kSilent;
    float voicePeakDb = kSilent;            // highest sample of the last 2 s
    bool  overKnown   = false;              // enough singing over the beat to say how they relate
    float voiceOverBeatDb = 0;              // LU, while singing, over about the last 30 s of singing, without the deep bass, and with the faders below
    float sungBeatLufs = kSilent;           // the beat's part of it. The voice stands voiceOverBeatDb over it
    std::optional<float> voiceFader, beatFader;     // dB, typed: a DAW does not tell a plug-in where its faders stand. The beat's counts only if the beat comes from a copy
    std::optional<float> wantedDb;          // how far over the beat the user wants the voice. Never ours to say
    bool  matched = false;                  // the voice plays as Match set it, and it can be taken back
    Curve voice {}, beat {};                // smoothed for the eye
    Curve before {};                        // the voice as it came in, before anything here touched it
    std::vector<Warning> warnings;
    float gainDb = 0;                       // the change in use on the voice. 0 leaves the sound untouched
};

struct Reference                            // a finished song to compare with. It is described, never copied
{
    juce::String name, problem;             // problem: why the last file could not be used, in words for the user
    bool  loaded = false, busy = false;
    Curve tone {};                          // the whole song, average level 0 dB
    Curve yourTone {};                      // voice and beat together as heard so far, average level 0 dB
    bool  yourToneKnown = false;
    bool  voiceKnown = false;               // only from a VocalLens reference file, which knows the voice on its own
    float voiceOverBeatDb = 0;
};

enum class Step { live, listen, set, compare, result };

struct Result                               // all levels in dB against the mix as it was heard while listening
{
    float changeDb = 0;                     // the average setting: + is a louder voice
    float spreadDb = 0;                     // how far apart two settings of the same part were, on average
    bool  steady   = false;                 // spread of 3 dB or less
    std::vector<std::array<float, 2>> parts;       // the two settings of each part. Only one part used: the average from each side
    int   forCheck = 0, forNow = 0, same = 0;      // blind answers. All 0: check and mix were too alike to compare
    bool  inUse    = false;                 // the voice plays with changeDb now
};

struct Check                                // the ear check
{
    Step  step = Step::live;
    float sungSeconds = 0, sungNeeded = 10; // listen
    bool  canFinish = false;                // listen: enough heard to go on
    int   round = 0, rounds = 0;            // set and compare: 1-based
    float slider = 0;                       // set: 0 quietest voice, 1 loudest. Never show the level behind it
    bool  moved = false;                    // set: the slider was touched, so "Sounds right" may be pressed
    bool  playing = false;                  // set and compare: the part is sounding
    bool  songRunning = false;              // set and compare: FL Studio is playing, so the check waits until it stops
    char  hearing = 'A';                    // compare
    bool  heardBoth = false;                // compare: only then may an answer be given
    bool  canUndo = false;
    juce::String problem;                   // why a check could not start or go on, in words for the user
    Result result;
};

class Coach
{
public:
    virtual ~Coach() = default;

    virtual Live      live() = 0;
    virtual Check     check() = 0;
    virtual Reference reference() = 0;

    virtual void startListening() = 0;      // live or result -> listen
    virtual void finishListening() = 0;     // listen -> set
    virtual void cancel() = 0;              // anywhere -> live, and the voice passes again
    virtual void setSlider (float position) = 0;
    virtual void setPlaying (bool shouldPlay) = 0;
    virtual void keep() = 0;                // "Sounds right": next round, then compare or result
    virtual void hear (char side) = 0;      // 'A' or 'B'
    virtual void answer (char side) = 0;    // 'A', 'B' or '=' for no difference
    virtual void undo() = 0;                // back to the round before
    virtual void useResult (bool use) = 0;  // puts changeDb on the voice, or takes it off again
    virtual void setGain (float db) = 0;    // by hand, -24 to +24

    virtual void want (float overBeatDb) = 0;
    virtual void match (bool use) = 0;      // puts the voice where it is wanted, or back to where it was
    virtual void setFaders (std::optional<float> voice, std::optional<float> beat) = 0;

    virtual void loadReference (const juce::File&) = 0;    // a song, or a .vocallens-reference.json made by VocalLens Core
    virtual void clearReference() = 0;
};
}
