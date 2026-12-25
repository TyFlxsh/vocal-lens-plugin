#pragma once
// Every sentence the window says about what was heard and chosen. Measured and chosen things only: never "should", "better" or a grade.

#include "../Coach.h"
#include "Picture.h"

namespace vl::ui
{
struct Words { juce::String headline, detail; };

enum class Missing { nothing, song, voice, beat, everything };   // what the picture still waits for. everything: the song runs, and no sound arrives

juce::String decibels (float);                                   // "2.5 dB", always positive
juce::String signedDecibels (float);                             // "+2.5 dB"

Words sayLive   (const Live&, Missing, float shownOver, const std::array<bool, kZones.size()>& covered);
Words sayTone   (const Live&, const Reference&, float shownOver);
Words sayListen (const Live&, const Check&);
Words saySet    (const Check&);
Words sayCompare (const Check&);
Words sayResult (const Result&);
struct Card { juce::String title, idea, task; };
Card cardFor    (const Result&);                                 // one thing to try, if the user wants it. Empty when none fits
bool keptMix    (const Result&);                                 // every blind answer was the mix as it is
bool oneSetting (const Result&);                                 // false: changeDb is the middle of settings that lie apart, not one the user made
Words sayWarning (const Warning&);                               // what it is, and where to look
juce::StringArray beatHelp();                                    // three steps for FL Studio
}
