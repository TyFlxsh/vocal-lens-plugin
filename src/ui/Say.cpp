#include "Say.h"

namespace vl::ui
{
namespace
{
    juce::String button (const juce::String& s)      // what is written on a button in FL Studio stays on one line
    {
        return utf8 ("\xe2\x80\x9c") + s.replaceCharacter (' ', (juce::juce_wchar) 0xa0) + utf8 ("\xe2\x80\x9d");
    }

    juce::String quoted (const juce::String& s)      { return utf8 ("\xe2\x80\x9c") + s + utf8 ("\xe2\x80\x9d"); }

    const juce::String kNoBass ("Leaving out the deep bass. ");      // a long 808 changes the number by up to 9 dB without covering the voice

    juce::String louder (float db)                   { return decibels (db) + (db > 0 ? " louder" : " quieter"); }

    juce::String times (int n)                       { return n == 1 ? "once" : n == 2 ? "twice" : juce::String (n) + " times"; }

    juce::String all (int n)                         { return n == 1 ? "" : n == 2 ? " both times" : " all " + juce::String (n) + " times"; }

    juce::String listed (const juce::StringArray& s) // "the body, the words and the air"
    {
        if (s.size() < 2) return s.joinIntoString ({});
        return s.joinIntoString (", ", 0, s.size() - 1) + " and " + s[s.size() - 1];
    }

    const auto kRightClick = utf8 (", then right\xe2\x80\x91" "click the ");       // with a hyphen that stays on its line

    juce::String sendVoiceHere()                     // for a VocalLens that sits on a track of its own already
    {
        return "Click the mixer track of your voice" + kRightClick + "small arrow at the bottom of the VocalLens track and choose " + button ("Route to this track only") + ".";
    }

    float firstOverSecond (const Result& r)          // dB, how much louder the voice was set in the first part
    {
        return r.parts.size() == 2 ? (r.parts[0][0] + r.parts[0][1] - r.parts[1][0] - r.parts[1][1]) * 0.5f : 0.0f;
    }

    juce::String overBeat (float db)                 // "2.5 dB louder than the beat"
    {
        return std::abs (db) < 0.5f ? juce::String ("as loud as the beat") : louder (db) + " than the beat";
    }
}

juce::String decibels (float db)                     { return juce::String (std::abs (db), 1) + utf8 ("\xc2\xa0" "dB"); }      // never "2.5" on one line and "dB" on the next

juce::String signedDecibels (float db)
{
    const auto rounded = juce::String (std::abs (db), 1);
    return (rounded == "0.0" ? juce::String() : db > 0 ? juce::String ("+") : utf8 ("\xe2\x88\x92")) + rounded + utf8 ("\xc2\xa0" "dB");
}

Words sayLive (const Live& now, Missing missing, float shownOver, const std::array<bool, kZones.size()>& covered)
{
    if (missing == Missing::song)
        return { "Play your song.", "You will see your voice as a line over the lights of the beat." };
    if (missing == Missing::everything)
        return { "Your song plays, but no sound arrives here.", "VocalLens hears only what is sent to its mixer track. " + sendVoiceHere() };
    if (missing == Missing::voice)
        return { "The beat is here, your voice is not.", "If someone is singing now, send the voice here. " + sendVoiceHere() };
    if (missing == Missing::beat && now.beatByCopy)
        return { "The beat comes from the other VocalLens.", "It hears the beat before its fader. This page needs it after the fader, in three steps." };
    if (missing == Missing::beat)
        return { "Your voice is here, the beat is not.", "Three steps in FL Studio. Skip what you have done already." };
    if (! now.overKnown)
        return { "Listening.", "After a few more seconds of singing you will read how loud the voice is over the beat." };

    juce::StringArray names;                         // a voice hardly reaches the bass, so naming that zone would say nothing
    for (size_t z = 1; z < kZones.size(); ++z)
        if (covered[z])
            names.add ("the " + juce::String (kZones[z].name).toLowerCase());

    return { "While you sing, your voice is " + overBeat (shownOver) + ".",
             kNoBass + (names.isEmpty() ? juce::String ("The line is sharp all along: nowhere does the beat cover it.")
                                        : "Where the line turns soft, the beat is louder: in " + listed (names) + ".") };
}

Words sayTone (const Live& now, const Reference& ref, float shownOver)
{
    Words w;
    const auto name = quoted (ref.name.length() > 44 ? ref.name.substring (0, 42).trimEnd() + utf8 ("\xe2\x80\xa6") : ref.name);
    if (! ref.voiceKnown)
        w.headline = ref.yourToneKnown ? "Your mix so far, beside " + name + "." : "Play your song to see it beside " + name + ".";
    else if (now.overKnown)
        w.headline = "In " + name + " the voice is " + overBeat (ref.voiceOverBeatDb) + ". In your mix it is " + (std::abs (shownOver) < 0.5f ? overBeat (shownOver) : louder (shownOver)) + ".";
    else
        w.headline = "In " + name + " the voice is " + overBeat (ref.voiceOverBeatDb) + ".";

    if (ref.voiceKnown)
        w.detail = kNoBass;
    if (ref.yourToneKnown)
    {
        juce::StringArray parts;
        for (const auto& zone : kZones)
            if (const auto d = zoneAverage (ref.tone, zone) - zoneAverage (ref.yourTone, zone); std::abs (d) >= 2.0f)
                parts.add ("the " + juce::String (zone.name).toLowerCase() + " is " + louder (std::round (d)).replace (".0", ""));
        w.detail << (parts.isEmpty() ? juce::String ("Their tone is within 2 dB of each other everywhere. ")
                                     : "In the reference " + listed (parts) + ". ");
    }
    w.detail << (ref.voiceKnown ? "This shows how two songs differ, nothing more."
                                : "A plain song file shows its tone only. Its voice level needs a reference file made by VocalLens Core.");
    return w;
}

Words sayListen (const Live& now, const Check& check)
{
    const auto heard = (int) check.sungSeconds, needed = juce::roundToInt (check.sungNeeded);
    const auto count = juce::String (heard) + (heard < needed ? " of " + juce::String (needed) : juce::String()) + " seconds of singing heard. ";
    return { "Play your song, the fullest part first and a quieter one too.",
             count + (check.canFinish ? "Play on for a quieter part, or continue."
                      : ! now.hostPlaying ? "Press play in FL Studio."
                      : now.singing ? "Hearing your voice now." : "Waiting for your voice.") };
}

Words saySet (const Check& check)
{
    if (check.songRunning)
        return { "Stop your song in FL Studio.", "The check plays its own short part. It goes on by itself as soon as your song stands still." };
    return { "Move the voice until it sounds right to you.",
             ! check.playing && ! check.moved ? "Press play, then drag. The picture is off, so only your ears decide."
                                              : "Go too far both ways, then settle. The whole always stays equally loud." };
}

Words sayCompare (const Check& check)
{
    if (check.songRunning)
        return saySet (check);
    return { "Which one do you prefer?",
             "One is the setting you chose, one is your mix now, both equally loud. " + juce::String (check.heardBoth ? "Go back and forth as often as you like." : "Listen to both, then answer.") };
}

bool keptMix (const Result& r)          { return r.forNow > 0 && r.forCheck + r.same == 0; }
bool oneSetting (const Result& r)       { return r.steady && std::abs (firstOverSecond (r)) <= 3.0f; }

Words sayResult (const Result& r)
{
    Words w;
    float low = r.changeDb, high = r.changeDb;
    bool eachSteady = true;
    for (const auto& p : r.parts)
    {
        low  = juce::jmin (low, p[0], p[1]);
        high = juce::jmax (high, p[0], p[1]);
        eachSteady = eachSteady && std::abs (p[0] - p[1]) <= 3.0f;
    }

    const int n = r.forCheck + r.forNow + r.same;
    const juce::String blind ("Without knowing which was which, you ");
    if (keptMix (r))                                // the blind answers outweigh the setting
        return { "You preferred your mix as it is.",
                 blind + "chose it" + all (n) + ". You had set the voice " + (oneSetting (r) ? "" : "around ") + louder (r.changeDb) + ". "
                 + (r.steady ? "On average, your two settings of the same part were " + decibels (r.spreadDb) + " apart."
                             : "Your settings lay up to " + decibels (high - low) + " apart.") };

    // Far apart is not failed: the middle of a wide range still lands close, so it is said as a result, with its range.
    if (std::abs (r.changeDb) < 0.5f)
        w.headline = r.steady ? "You set the voice where it is now." : "You set the voice close to where it is now.";
    else
        w.headline = "You set the voice " + juce::String (oneSetting (r) ? "" : "around ") + louder (r.changeDb) + " than your mix now.";

    if (r.steady)
        w.detail = "On average, your two settings of the same part were " + decibels (r.spreadDb) + " apart. ";
    else
        w.detail = "This is the middle of your settings, from " + (low >= 0 ? decibels (low) + " to " + louder (high) : high <= 0 ? decibels (high) + " to " + louder (low) : louder (low) + " to " + louder (high))
                 + ". They lie that far apart when the voice itself moves between quiet and loud, or when it is hard to hear here. ";

    // What the settings show is how much the fader has to do, not a wish: the raw voice may simply be quieter in one part.
    if (r.parts.size() == 2 && eachSteady)
        if (const auto d = firstOverSecond (r); std::abs (d) > 3.0f)
        {
            const auto a = (r.parts[0][0] + r.parts[0][1]) * 0.5f, b = (r.parts[1][0] + r.parts[1][1]) * 0.5f;
            const bool up = a + b >= 0;
            const bool first = (d > 0) == up;
            if (juce::jmin (a, b) < -0.5f && juce::jmax (a, b) > 0.5f)
                w.detail << "The voice needs turning up in the " << (a > b ? "first part and down in the second" : "second part and down in the first");
            else
                w.detail << "The voice needs turning " << (up ? "up" : "down") << " more in the " << (first ? "first" : "second") << " part than in the " << (first ? "second" : "first");
            w.detail << ". One fader position cannot do both; volume automation can. ";
        }

    if (n == 0)                      w.detail << "Your setting and your mix now are too alike to compare blind.";
    else if (r.forCheck == n)         w.detail << blind << "preferred your setting" << all (n) << ".";
    else if (r.same == n)             w.detail << blind << "heard no difference" << all (n) << ".";
    else
    {
        juce::StringArray parts;
        if (r.forCheck > 0) parts.add ("preferred your setting " + times (r.forCheck));
        if (r.forNow > 0)   parts.add ((r.forCheck > 0 ? "" : "preferred ") + juce::String ("your mix as it is ") + times (r.forNow));
        if (r.same > 0)     parts.add ("heard no difference " + times (r.same));
        w.detail << blind << listed (parts) << ".";
    }
    return w;
}

// Three of the 18 cards in phase14/coaching_cards.json, kept word for word. Not used: "Maybe it is the take" reads like a failed check,
// and "The beat moved, not you" can be untrue, because some raw voices are simply quieter in one part.
Card cardFor (const Result& r)
{
    if (keptMix (r))
        return { "Leaving it is a choice",
                 "You heard both without names and stayed with your mix. Knowing what to leave alone is part of mixing too.",
                 "Go to the next thing that bothers you. The voice can wait." };
    if (! r.steady)
        return { "Keep both versions",
                 "The level of the voice is what people most often want changed later. Many mixers save a second version with the voice up, just in case.",
                 "Export the song at both of your settings. Choose tomorrow, without looking at the names." };
    if (! oneSetting (r))
        return {};
    return { "Now play it all",
             "You landed in nearly the same place from both sides, on a few seconds of music. A whole song shows what a loop hides, like one line that jumps out.",
             "Play the song from start to end, screen off, hands off." };
}

Words sayWarning (const Warning& warning)
{
    switch (warning.fault)
    {
        case Fault::clipping:
        {
            const auto n = juce::roundToInt (warning.amount);
            return { "The voice clips in " + juce::String (n) + (n == 1 ? " place." : " places."),
                     "Look at the recording level, and at any plug-in before VocalLens that runs into red." };
        }
        case Fault::noise:
            return { "There is hiss behind the voice, " + decibels (std::round (warning.amount)).replace (".0", "") + " under it.",
                     "Listen to the gaps between the lines. Look at the mic gain, and at a compressor that lifts the quiet parts." };
        case Fault::hum:
            return { "There is mains hum at " + juce::String (juce::roundToInt (warning.hz)) + " Hz, " + decibels (std::round (warning.amount)).replace (".0", "") + " under the voice.",
                     "Look at the mic cable, the interface's power supply, and lamps or chargers close to the mic." };
        case Fault::voiceInBeat:
            return { "This voice is already in the beat.",
                     "Look for a second vocal track, or a send, that also runs into the beat's mixer track." };
    }
    return {};
}

juce::StringArray beatHelp()
{
    // Effects sit before the fader of their track and sends after it: on the voice's own track, a fader at -6 dB makes every level 6 dB wrong.
    return { "Click the mixer track of your voice" + kRightClick + "small arrow at the bottom of an empty track and choose " + button ("Route to this track only")
                 + ". Move VocalLens to that track and leave its fader at 0 dB, so that your voice arrives here after its own fader.",
             "Click the mixer track of the beat" + kRightClick + "arrow of the VocalLens track and choose " + button ("Sidechain to this track") + ". The one with " + button ("only") + " mutes the beat.",
             "Above this window: gear icon, then Processing. Right-click the second input's number and pick the beat." };
}
}
