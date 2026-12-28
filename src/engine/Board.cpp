#include "Board.h"

namespace vl
{
namespace
{
constexpr size_t kLearnBlocks = 80, kKnownBlocks = 20, kSungBlocks = 100, kLessonBlocks = 6000;       // a block starts every 0.1 s
constexpr size_t kMostUndo = 100;

struct Factory { const char *name, *says; std::vector<std::pair<Control, float>> set; };

// Places to start from. None of them claims to be right for a voice: the listening tests found no setting that is.
const std::vector<Factory>& factory()
{
    static const std::vector<Factory> list {
        { "Untouched", "Everything at rest. The voice passes bit for bit.", {} },
        { "Tidy take", "Rumble, room and ringing tones held back. Nothing is added.",
          { { cLowCut, 80.0f }, { cQuiet, 45.0f }, { cSmooth, 30.0f }, { cEss, 25.0f } } },
        { "Up front", "Dense and dry, for rap that rides on top.",
          { { cLowCut, 90.0f }, { cQuiet, 40.0f }, { cSmooth, 35.0f }, { cEss, 45.0f }, { cRide, 40.0f }, { cPress, 55.0f }, { cPressSpeed, 65.0f }, { cPresence, 1.5f }, { cAir, 2.0f }, { cWarm, 25.0f }, { cRoom, 35.0f } } },
        { "Close and soft", "Slow, gentle hold with a little air.",
          { { cLowCut, 70.0f }, { cSmooth, 30.0f }, { cEss, 40.0f }, { cRide, 45.0f }, { cPress, 35.0f }, { cPressSpeed, 25.0f }, { cBody, 1.0f }, { cAir, 3.0f }, { cReverb, 22.0f }, { cReverbSize, 1.1f } } },
        { "Melodic and wide", "Tuned hooks in a room that waits for the gaps.",
          { { cLowCut, 110.0f }, { cQuiet, 35.0f }, { cSmooth, 40.0f }, { cEss, 50.0f }, { cRide, 35.0f }, { cPress, 50.0f }, { cAir, 3.0f }, { cWarm, 15.0f }, { cRoom, 30.0f },
            { cReverb, 38.0f }, { cReverbSize, 2.4f }, { cEcho, 30.0f }, { cEchoTime, 3.0f }, { cEchoRepeat, 35.0f }, { cDuck, 65.0f } } },
        { "Doubles", "Thin and steady, to sit under a lead.",
          { { cLowCut, 170.0f }, { cQuiet, 55.0f }, { cSmooth, 40.0f }, { cEss, 75.0f }, { cRide, 50.0f }, { cPress, 70.0f }, { cBody, -3.0f }, { cReverb, 18.0f } } },
        { "Ad-libs", "Small, driven, thrown to the sides.",
          { { cLowCut, 240.0f }, { cQuiet, 50.0f }, { cEss, 50.0f }, { cPress, 80.0f }, { cPressSpeed, 80.0f }, { cBody, -4.0f }, { cPresence, 3.0f }, { cWarm, 55.0f }, { cEcho, 42.0f }, { cEchoTime, 2.0f }, { cEchoRepeat, 45.0f }, { cDuck, 30.0f } } },
        { "Big hall", "Long tail that steps aside for the words.",
          { { cLowCut, 90.0f }, { cEss, 45.0f }, { cPress, 35.0f }, { cReverb, 52.0f }, { cReverbSize, 4.5f }, { cDuck, 80.0f } } },
        { "Old phone", "No bottom, hard drive.",
          { { cLowCut, 300.0f }, { cBody, -12.0f }, { cPresence, 9.0f }, { cAir, -12.0f }, { cPress, 85.0f }, { cPressSpeed, 85.0f }, { cWarm, 90.0f } } },
    };
    return list;
}

juce::NormalisableRange<float> rangeOf (const ControlInfo& i)
{
    juce::NormalisableRange<float> r (i.low, i.high);
    if (std::abs (i.middle - (i.low + i.high) * 0.5f) > 0.01f) r.setSkewForCentre (i.middle);
    return r;
}
}

Board::Board (juce::AudioProcessor& p, const Chain& c) : chain (c)
{
    for (int i = 0; i < kControls; ++i)
    {
        const auto& info = kControlInfo[(size_t) i];
        const juce::ParameterID id { info.id, 2 };
        const auto which = (Control) i;
        const bool still = ! partOfSound (i);                   // set up once, not played like an instrument
        juce::RangedAudioParameter* made;
        if (i == cRole)          made = new juce::AudioParameterChoice (id, info.name, { "The voice", "The beat" }, 0, juce::AudioParameterChoiceAttributes().withAutomatable (false));
        else if (i == cEchoTime) made = new juce::AudioParameterChoice (id, info.name, juce::StringArray (kEchoTimes.data(), (int) kEchoTimes.size()), (int) info.usual);
        else if (i == cCutSlope) made = new juce::AudioParameterChoice (id, info.name, juce::StringArray (kSlopes.data(), (int) kSlopes.size()), (int) info.usual);
        else if (isSwitch (i))   made = new juce::AudioParameterBool (id, info.name, info.usual > 0.5f, juce::AudioParameterBoolAttributes().withAutomatable (! still));
        else made = new juce::AudioParameterFloat (id, info.name, rangeOf (info), info.usual, juce::AudioParameterFloatAttributes().withAutomatable (! still)
                        .withStringFromValueFunction ([which] (float v, int) { return controlText (which, v); }));
        knobs[(size_t) i] = made;
        p.addParameter (made);
    }
}

Settings Board::read() const noexcept
{
    Settings s;
    for (int i = 0; i < kControls; ++i) s[(size_t) i] = value ((Control) i);
    return s;
}

float Board::value (Control c) const
{
    const auto& k = *knobs[(size_t) c];
    const auto v = k.convertFrom0to1 (k.getValue());
    return std::abs (v) < 0.005f ? 0.0f : v;                    // a host may hand zero back as 0.0000001
}

//============================================================================== levels
void Board::prepare (double sampleRate)
{
    const juce::ScopedLock sl (ears);
    rate = sampleRate;
    meter.prepare (rate, true);
    hops.clear(); recent.clear(); sung.clear();
    even = false;
}

void Board::add (const float* const* voice, const float* const* beat, int n)
{
    const juce::ScopedLock sl (ears);
    const auto push = [] (auto& list, const Powers& x, size_t most) { list.push_back (x); if (list.size() > most) list.pop_front(); };
    meter.add (voice, beat, n, [&] (const Powers& p, float)
    {
        push (hops, p, (size_t) kHopsPerBlock);
        even = ! even;
        if (! even || hops.size() < (size_t) kHopsPerBlock) return;
        const std::vector<Powers> last (hops.begin(), hops.end());
        push (recent, average (last), 600);
        if (recent.back().vv <= juce::jmax (fromLufs (-60.0), sungFloor (recent, [] (const Powers& b) { return b.vv; }))) return;
        push (sung, recent.back(), kSungBlocks);
        if (learning && lesson.size() < kLessonBlocks) lesson.push_back (recent.back());
    });
}

void Board::learn (bool start)
{
    const juce::ScopedLock sl (ears);
    if (start) { sung.clear(); recent.clear(); lesson.clear(); lesson.reserve (kLessonBlocks); ranOnce = false; }
    learning = start;
    problem = {};
}

StudioLive Board::studio()
{
    StudioLive l;
    for (size_t i = 0; i < l.doing.size(); ++i) { l.doing[i] = chain.doing[i]; l.wide[i] = chain.wide[i]; }
    l.oneChannel = chain.oneChannel;
    for (size_t i = 0; i < l.shape.size(); ++i) l.shape[i] = chain.shapeNow[i];
    l.matchDb = chain.matchDb; l.matchKnown = chain.matchKnown;

    double voiceAt = -100, beatAt = -100;
    size_t heardBlocks = 0;
    {
        const juce::ScopedLock sl (ears);
        const std::vector<Powers> list (sung.begin(), sung.end());
        heardBlocks = list.size();
        if (heardBlocks >= kKnownBlocks) { voiceAt = voiceLoudness (list); beatAt = beatLoudness (list); }
    }
    if (learning)                                               // it goes on as long as the song plays: a verse alone says little about the hook
    {
        const juce::ScopedLock sl (ears);
        heardBlocks = lesson.size();
        voiceAt = beatAt = -100;
        if (heardBlocks >= kLearnBlocks) { voiceAt = voiceLoudness (lesson); beatAt = beatLoudness (lesson); }
        ranOnce = ranOnce || songRuns;
    }
    if (learning && heardBlocks >= kLearnBlocks)
    {
        learned = true;
        if (ranOnce && ! songRuns) learning = false;
        const auto put = [this] (Control c, double v)
        {
            const auto to = juce::jlimit (kControlInfo[(size_t) c].low, kControlInfo[(size_t) c].high, (float) v);
            if (std::abs (value (c) - to) < 0.1f) return;
            auto& k = *knobs[(size_t) c]; k.beginChangeGesture(); k.setValueNotifyingHost (k.convertTo0to1 (to)); k.endChangeGesture();
        };
        put (cVoiceAt, voiceAt);
        if (beatAt > -60) put (cBeatAt, beatAt);
    }
    l.learning  = learning ? juce::jmin (1.0f, (float) heardBlocks / (float) kLearnBlocks) : -1.0f;
    l.learned   = learned;
    l.arrivesAt = (float) voiceAt;

    l.hearing = heard;
    auto& h = history[side == 'B'];
    l.canUndo = ! h.before.empty(); l.canRedo = ! h.after.empty();
    l.side = side;
    const auto now = read();
    l.sidesDiffer = ! equal (now, other);
    l.preset = presetName.isEmpty() ? juce::String() : equal (now, chosen) ? presetName : presetName + " *";
    l.problem = problem;
    return l;
}

//============================================================================== moving things
bool Board::equal (const Settings& a, const Settings& b)
{
    for (int i = 0; i < kControls; ++i)
        if (partOfSound (i) && std::abs (a[(size_t) i] - b[(size_t) i]) > 0.0015f * (kControlInfo[(size_t) i].high - kControlInfo[(size_t) i].low)) return false;
    return true;
}

void Board::remember (const Settings& s, const juce::var& guestsBefore)
{
    auto& h = history[side == 'B'];
    h.before.push_back ({ s, guestsBefore });
    if (h.before.size() > kMostUndo) h.before.erase (h.before.begin());
    h.after.clear();
}

void Board::apply (const Settings& s)
{
    for (int i = 0; i < kControls; ++i)
        if (partOfSound (i) && std::abs (value ((Control) i) - s[(size_t) i]) > 1e-6f)
        {
            auto& k = *knobs[(size_t) i];
            k.beginChangeGesture();
            k.setValueNotifyingHost (k.convertTo0to1 (s[(size_t) i]));
            k.endChangeGesture();
        }
}

void Board::beginMove (Control c)       { atStart = read(); knobs[(size_t) c]->beginChangeGesture(); }
void Board::setValue (Control c, float v)
{
    if (! std::isfinite (v)) return;
    const auto& i = kControlInfo[(size_t) c];
    knobs[(size_t) c]->setValueNotifyingHost (knobs[(size_t) c]->convertTo0to1 (juce::jlimit (i.low, i.high, v)));
    if (c == cVoiceAt) learned = true;
}
void Board::endMove (Control c)
{
    knobs[(size_t) c]->endChangeGesture();
    if (partOfSound (c) && ! equal (atStart, read())) { remember (atStart); atStart = read(); }        // two controls let go together are one step
}

Board::Step Board::stepBack (const Step& to)
{
    Step from { read(), to.guests.isVoid() ? juce::var() : guests() };
    if (! to.guests.isVoid()) bring (to.guests);
    apply (to.set);
    return from;
}

void Board::undoMove()
{
    auto& h = history[side == 'B'];
    if (h.before.empty()) return;
    const auto to = h.before.back(); h.before.pop_back();
    h.after.push_back (stepBack (to));
}
void Board::redoMove()
{
    auto& h = history[side == 'B'];
    if (h.after.empty()) return;
    const auto to = h.after.back(); h.after.pop_back();
    h.before.push_back (stepBack (to));
}

void Board::chooseSide (char s)
{
    if ((s != 'A' && s != 'B') || s == side) return;
    const auto now = read();
    const auto next = other;
    { const juce::ScopedLock sl (own); other = now; side = s; }
    apply (next);
}
void Board::copySide() { const juce::ScopedLock sl (own); other = read(); }

void Board::hearAs (Hearing h) { heard = h; }

//============================================================================== presets
juce::File Board::presetFolder()
{
    return presetFolderForTests != juce::File() ? presetFolderForTests
         : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("VocalLens").getChildFile ("Presets");
}

std::vector<PresetInfo> Board::presets()
{
    std::vector<PresetInfo> list;
    for (const auto& f : factory()) list.push_back ({ f.name, f.says, false });
    files.clear();
    for (const auto& f : presetFolder().findChildFiles (juce::File::findFiles, false, "*.json")) files.push_back (f);
    std::sort (files.begin(), files.end(), [] (const auto& a, const auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    for (const auto& f : files)
    {
        juce::var v; juce::StringArray with;
        if (f.getSize() <= kMostState && juce::JSON::parse (f.loadFileAsString(), v).wasOk())
            if (const auto* all = v["plugins"].getArray()) for (auto& g : *all) with.addIfNotAlreadyThere (g["name"].toString().substring (0, 40));
        with.removeEmptyStrings();
        list.push_back ({ f.getFileNameWithoutExtension(), with.isEmpty() ? juce::String ("Yours") : "Yours, with " + with.joinIntoString (", "), true });
    }
    return list;
}

void Board::loadPreset (int index)
{
    problem = {};
    auto s = neutral();
    juce::String name;
    juce::var chain_;
    if (index >= 0 && index < (int) factory().size())
    {
        name = factory()[(size_t) index].name;
        for (const auto& [c, v] : factory()[(size_t) index].set) s[(size_t) c] = v;
    }
    else if (const auto i = (size_t) (index - (int) factory().size()); index >= 0 && i < files.size())
    {
        juce::var v;
        if (files[i].getSize() > kMostState || juce::JSON::parse (files[i].loadFileAsString(), v).failed() || v["format"] != "vocallens-preset")
        {
            problem = files[i].getFileName() + " is not a VocalLens preset.";
            return;
        }
        name = files[i].getFileNameWithoutExtension();
        s = fromObject (v["studio"]);
        chain_ = v["plugins"];                                     // none in presets from before 0.4: those leave the plug-ins alone, like the ones that come with VocalLens
    }
    else return;
    const auto before = read();
    juce::var guestsBefore;
    if (chain_.isArray() && guests != nullptr)
    {
        guestsBefore = guests();
        if (juce::JSON::toString (guestsBefore, true) == juce::JSON::toString (chain_, true)) guestsBefore = juce::var();
        else bring (chain_);
    }
    apply (s);
    if (! equal (before, read()) || ! guestsBefore.isVoid()) remember (before, guestsBefore);
    const juce::ScopedLock sl (own);
    presetName = name;
    chosen = read();
}

bool Board::savePreset (const juce::String& wanted, bool replace)
{
    problem = {};
    const auto name = juce::File::createLegalFileName (wanted.trim()).substring (0, 60).trim();
    if (name.isEmpty()) { problem = "A preset needs a name."; return true; }
    const auto file = presetFolder().getChildFile (name + ".json");
    if (! replace && file.exists()) return false;
    auto* o = new juce::DynamicObject();
    const juce::var preset (o);
    o->setProperty ("format", "vocallens-preset");
    o->setProperty ("studio", toObject (read(), false));
    if (guests != nullptr) o->setProperty ("plugins", guests());
    if (! presetFolder().createDirectory() || ! file.replaceWithText (juce::JSON::toString (preset)))
    {
        problem = "The preset could not be saved in " + presetFolder().getFullPathName() + ".";
        return true;
    }
    const juce::ScopedLock sl (own);
    presetName = name;
    chosen = read();
    return true;
}

//============================================================================== the project
juce::var Board::toObject (const Settings& s, bool all)
{
    auto* o = new juce::DynamicObject();
    for (int i = 0; i < kControls; ++i) if (all || partOfSound (i)) o->setProperty (kControlInfo[(size_t) i].id, s[(size_t) i]);
    return juce::var (o);
}

Settings Board::fromObject (const juce::var& v) const
{
    auto s = neutral();
    for (int i = 0; i < kControls; ++i)
    {
        const auto& info = kControlInfo[(size_t) i];
        const auto& x = v[info.id];
        if ((x.isDouble() || x.isInt() || x.isInt64()) && std::isfinite ((double) x)) s[(size_t) i] = juce::jlimit (info.low, info.high, (float) (double) x);
    }
    return s;
}

juce::var Board::toVar()
{
    auto* o = new juce::DynamicObject();
    const juce::ScopedLock sl (own);
    o->setProperty ("now", toObject (read(), true));
    o->setProperty ("other", toObject (other, false));
    o->setProperty ("side", juce::String::charToString (side));
    o->setProperty ("learned", learned.load());
    o->setProperty ("preset", presetName);
    o->setProperty ("preset_was", toObject (chosen, false));
    return juce::var (o);
}

void Board::fromVar (const juce::var& v)
{
    const auto s = fromObject (v["now"]);
    {
        const juce::ScopedLock sl (own);
        other = fromObject (v["other"]);
        side = v["side"].toString() == "B" ? 'B' : 'A';
        presetName = v["preset"].toString().substring (0, 80);
        chosen = fromObject (v["preset_was"]);
        history = {};
    }
    learned = (bool) v["learned"];
    learning = false;
    heard = Hearing::result;
    for (int i = 0; i < kControls; ++i) knobs[(size_t) i]->setValueNotifyingHost (knobs[(size_t) i]->convertTo0to1 (s[(size_t) i]));
}
}
