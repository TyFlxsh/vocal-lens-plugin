#include "CoachView.h"

namespace vl
{
using namespace ui;
using juce::Justification;
using juce::roundToInt;

namespace
{
    constexpr auto kSongs = "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.json";

    bool usable (const juce::StringArray& files)
    {
        return files.size() == 1 && juce::File (files[0]).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg;json");
    }
}

CoachView::CoachView (Coach& c)
    : coach (c),
      headline (34, 700), detail (17, 400), help { { { 16, 400 }, { 16, 400 }, { 16, 400 } } },
      stepName (15, 400, Justification::centredRight),
      noticeTitle (17, 700), noticeLook (15, 400),
      gainName (15, 400, Justification::centredRight), gainValue (15, 700, Justification::centredRight),
      quieter (16, 400), louder (16, 400, Justification::topRight),
      note (13, 400, Justification::centredRight), cardTitle (18, 700), cardIdea (15, 400), cardTask (15, 400),
      addReference ("Add a reference", Button::Kind::quiet), viewLive ("Voice and beat", Button::Kind::quiet),
      viewTone ("Reference", Button::Kind::quiet), removeReference ("Remove", Button::Kind::quiet), leave ("Leave the check", Button::Kind::quiet),
      nextNotice ("Next", Button::Kind::quiet), dismissNotice ("Dismiss", Button::Kind::quiet),
      start ("Start the ear check", Button::Kind::main), goOn ("Continue", Button::Kind::main), play ("Play", Button::Kind::main),
      keep ("Sounds right", Button::Kind::main), back ("Back", Button::Kind::quiet),
      sideA ("A", Button::Kind::side), sideB ("B", Button::Kind::side),
      preferA ("Prefer A", Button::Kind::plain), same ("No difference", Button::Kind::plain), preferB ("Prefer B", Button::Kind::plain),
      useIt ("Use this level", Button::Kind::plain), keepMix ("Keep my mix", Button::Kind::plain),
      done ("Done", Button::Kind::main), takeOff ("Undo", Button::Kind::plain), again ("Check again", Button::Kind::quiet),
      gainReset ("Reset", Button::Kind::quiet), skipCard ("Skip", Button::Kind::quiet),
      wantName (15, 400), wantValue (15, 700), faderVoice (15, 400), faderBeat (15, 400, Justification::centredRight), faderUnit (15, 400),
      match ("Match", Button::Kind::main), unmatch ("Undo", Button::Kind::quiet), asReference ("As in the reference", Button::Kind::quiet)
{
    setWantsKeyboardFocus (true);
    setTitle ("VocalLens");

    addAndMakeVisible (headline);
    addAndMakeVisible (detail);
    for (auto* child : std::initializer_list<juce::Component*> { &help[0], &help[1], &help[2], &stepName, &noticeTitle, &noticeLook, &gainName, &gainValue, &quieter, &louder, &note, &cardTitle, &cardIdea, &cardTask, &skipCard,
             &addReference, &viewLive, &viewTone, &removeReference, &leave, &nextNotice, &dismissNotice, &sideA, &sideB, &ear, &settings,
             &start, &goOn, &play, &keep, &preferA, &same, &preferB, &useIt, &keepMix, &done, &takeOff, &again, &back, &gain, &gainReset })
        addChildComponent (child);

    for (auto* c : std::initializer_list<Scaled*> { &start, &goOn, &play, &keep, &preferA, &same, &preferB, &useIt, &keepMix, &done, &takeOff, &again, &gain, &gainReset, &gainName, &gainValue, &note, &quieter, &louder, &cardTitle, &cardIdea, &cardTask, &skipCard })
        c->onFloor = true;
    headline.setTitle ("VocalLens");
    quieter.set ("Voice quieter");
    louder.set ("Voice louder");
    for (size_t i = 0; i < help.size(); ++i)
        help[i].set (beatHelp()[(int) i]);
    gainName.set ("Voice level");
    skipCard.setTitle ("Skip this tip");
    gainReset.setTitle ("Reset the voice level");

    ear.setTitle ("How loud the voice is");
    ear.setDescription ("Left is quieter, right is louder.");
    ear.setRange (0.0, 1.0, 1.0 / 48.0);
    ear.textFromValueFunction = [] (double v) { return "Position " + juce::String (roundToInt (v * 48.0) + 1) + " of 49"; };
    ear.onValueChange = [this]
    {
        coach.setSlider ((float) ear.getValue());
        if (! check.playing)
            coach.setPlaying (true);                        // nobody can set a level in silence
    };

    gain.setTitle ("Voice level");
    gain.setRange (-24.0, 24.0, 0.5);
    gain.setDoubleClickReturnValue (true, 0.0);
    gain.textFromValueFunction = [] (double v) { return signedDecibels ((float) v); };
    gain.onValueChange = [this] { coach.setGain ((float) gain.getValue()); };
    gainReset.onClick  = [this] { coach.setGain (0); };

    for (auto* child : std::initializer_list<juce::Component*> { &wantName, &want, &wantValue, &match, &unmatch, &asReference, &faderVoice, &voiceFader, &faderBeat, &beatFader, &faderUnit })
        addChildComponent (child);
    wantName.set ("You want");
    want.setTitle ("How far over the beat you want your voice");
    want.setRange (-18.0, 12.0, 0.5);
    want.textFromValueFunction = [] (double v) { return signedDecibels ((float) v); };
    want.onValueChange  = [this] { coach.want ((float) want.getValue()); };
    match.setTitle ("Match: move the voice to the level you want");
    unmatch.setTitle ("Undo Match");
    match.onClick       = [this] { coach.match (true); };
    unmatch.onClick     = [this] { coach.match (false); };
    asReference.onClick = [this] { coach.want (reference.voiceOverBeatDb); };
    for (auto* f : { &voiceFader, &beatFader })
    {
        f->setInputRestrictions (6, "+-\xe2\x88\x92.,0123456789");
        f->setJustification (Justification::centred);
        f->setBorder ({});
        f->setIndents (4, 0);
        f->setSelectAllWhenFocused (true);
        f->onReturnKey = [this] { takeFaders(); grabKeyboardFocus(); };
        f->onEscapeKey = [this] { grabKeyboardFocus(); };
        f->onFocusLost = [this] { takeFaders(); };
    }
    voiceFader.setTitle ("Your voice's fader in your DAW, in dB");
    beatFader.setTitle ("Your beat's fader in your DAW, in dB");

    addReference.onClick    = [this] { chooseReference(); };
    viewLive.onClick        = [this] { toneView = false; };
    viewTone.onClick        = [this] { toneView = true; };
    removeReference.onClick = [this] { toneView = false; coach.clearReference(); };
    nextNotice.onClick      = [this] { ++noticeAt; };
    dismissNotice.onClick   = [this] { dismissed = check.problem + reference.problem; };

    start.onClick   = again.onClick = [this] { toneView = false; coach.startListening(); };
    goOn.onClick    = [this] { coach.finishListening(); };
    leave.onClick   = done.onClick = [this] { coach.cancel(); };
    play.onClick    = [this] { coach.setPlaying (! check.playing); };
    keep.onClick    = [this] { coach.keep(); };
    back.onClick    = [this] { coach.undo(); };
    sideA.onClick   = [this] { hear ('A'); };
    sideB.onClick   = [this] { hear ('B'); };
    preferA.onClick = [this] { coach.answer ('A'); };
    preferB.onClick = [this] { coach.answer ('B'); };
    same.onClick    = [this] { coach.answer ('='); };
    useIt.onClick   = [this] { coach.useResult (true); };
    takeOff.onClick = [this] { coach.useResult (false); };
    skipCard.onClick = [this] { cardSkipped = true; };
    keepMix.onClick = [this] { coach.useResult (false); coach.cancel(); };

    addMouseListener (this, true);
    stripes.wear (kBeatWorld);
    pose.fill (0.4f);
    setSize (1280, 800);
    frame (0);
}

CoachView::~CoachView()     { removeMouseListener (this); }

//==============================================================================
bool CoachView::frame (float seconds)
{
    const auto stepBefore = check.step;
    const auto roundBefore = check.round;
    live = coach.live();
    check = coach.check();
    reference = coach.reference();
    watch (seconds);

    const bool hadFocus = hasKeyboardFocus (true);
    bool changed = heights.advance (live, seconds);
    changed = notices() || changed;
    changed = controls() || changed;
    changed = words() || changed;
    changed = levels() || changed;
    if (changed)
        layOut();

    if (check.step != stepBefore || check.round != roundBefore)
    {
        if (auto* handler = headline.getAccessibilityHandler(); handler != nullptr && check.step != stepBefore)
            juce::AccessibilityHandler::postAnnouncement (headline.getTitle(), juce::AccessibilityHandler::AnnouncementPriority::medium);
        if (hadFocus)                                       // the control that had it may be gone
            switch (check.step)
            {
                case Step::live:    start.grabKeyboardFocus(); break;
                case Step::listen:  (goOn.isEnabled() ? goOn : leave).grabKeyboardFocus(); break;
                case Step::set:     ear.grabKeyboardFocus(); break;
                case Step::compare: sideA.grabKeyboardFocus(); break;
                case Step::result:  (done.isVisible() ? done : useIt).grabKeyboardFocus(); break;
            }
    }
    return stage (seconds) || changed;
}

void CoachView::watch (float seconds)
{
    const bool cable = live.beatArrived;
    voiceSeen = voiceSeen || live.voiceHeard;
    beatSeen  = beatSeen  || cable;
    if (live.beatArrived && ! voiceSeen) voiceWait += seconds;
    if (live.voiceHeard  && ! beatSeen)  beatWait  += seconds;

    // Someone may take the beat's cable out later. A quiet bridge is shorter than this.
    beatGone = live.hostPlaying && live.voiceHeard && ! cable ? beatGone + seconds : 0.0f;
    if (beatGone > 20.0f) { beatSeen = false; beatWait = 9; }

    const bool silence = ! live.voiceHeard && ! live.beatArrived;
    nothingFor = live.hostPlaying && silence ? nothingFor + seconds : 0.0f;

    // Once shown, help stays while the song stands still: that is when people do the clicking.
    missing = ! voiceSeen && beatSeen && voiceWait > 8.0f ? Missing::voice
            : ! beatSeen && beatWait > 3.0f               ? Missing::beat
            : nothingFor > 3.0f && ! live.overKnown       ? Missing::everything
            : silence && ! live.overKnown                 ? Missing::song
                                                          : Missing::nothing;

    if (! live.overKnown)
        overShown = false;
    else if (! overShown || std::abs (live.voiceOverBeatDb - shownOver) > 0.35f)
    {
        shownOver = std::round (live.voiceOverBeatDb * 2.0f) * 0.5f;
        overShown = true;
    }
}

bool CoachView::words()
{
    Words w;
    juce::String where;
    switch (check.step)
    {
        case Step::live:    w = toneView ? sayTone (live, reference, shownOver) : sayLive (live, missing, shownOver, heights.beatOnTop); break;
        case Step::listen:  w = missing == Missing::beat || missing == Missing::voice || missing == Missing::everything ? sayLive (live, missing, 0, heights.beatOnTop) : sayListen (live, check); break;
        case Step::set:     w = saySet (check);
                            where = "Setting " + juce::String (check.round) + " of " + juce::String (check.rounds); break;
        case Step::compare: w = sayCompare (check);
                            if (check.rounds > 1) where = "Comparison " + juce::String (check.round) + " of " + juce::String (check.rounds);
                            break;
        case Step::result:  w = sayResult (check.result);
                            if (check.result.inUse)
                                w = { "Your voice plays " + decibels (check.result.changeDb) + (check.result.changeDb > 0 ? " louder now." : " quieter now."),
                                      juce::String (oneSetting (check.result) ? "You found this level by ear. " : "This is the middle of your settings. ") + "Switching it on and off is no fair test, because the louder side always seems to win." };
                            break;
    }

    const auto wired = live.beatByCopy && check.problem.isNotEmpty() && check.problem != dismissed;     // the ear check plays the beat itself, and needs it after its fader
    const auto helped = (wired && check.step == Step::live && ! toneView) || (missing == Missing::beat && (check.step == Step::listen || (check.step == Step::live && ! toneView)));
    const auto db = signedDecibels (live.gainDb);
    bool changed = headline.set (w.headline);
    changed = detail.set (w.detail.trimEnd()) || changed;
    for (auto& step : help)
        if (step.isVisible() != helped)
        {
            step.setVisible (helped);
            changed = true;
        }

    // Said where it counts: a plug-in cannot see the fader of its own track, and the check would be wrong by just that much.
    const auto listening = check.step == Step::listen;
    changed = note.set (listening ? "Is VocalLens on the voice's own track?\nThen that track's fader must be at 0 dB."
                                  : "For this voice as it is now.\nIf you compress it, check again.") || changed;
    if (const auto noted = check.step == Step::result || (listening && ! helped); note.isVisible() != noted)
    {
        note.setVisible (noted);
        changed = true;
    }
    changed = stepName.set (where) || changed;
    gainValue.set (db.startsWith ("0.0") ? juce::String ("unchanged") : db);
    return changed;
}

void CoachView::takeFaders()
{
    const auto read = [] (const juce::TextEditor& t) -> std::optional<float>
    {
        const auto text = t.getText().trim().replaceCharacter ((juce::juce_wchar) 0x2212, '-').replaceCharacter (',', '.');
        return text.containsAnyOf ("0123456789") ? std::optional<float> (text.getFloatValue()) : std::nullopt;
    };
    coach.setFaders (read (voiceFader), read (beatFader));
}

bool CoachView::levels()
{
    bool changed = false;
    const auto show = [&] (juce::Component& c, bool v) { if (c.isVisible() != v) { c.setVisible (v); changed = true; } };
    const bool here = check.step == Step::live && ! toneView && ! help[0].isVisible();
    const bool reads = here && live.overKnown && overShown;
    const bool asks = here && live.beatArrived && (reads || live.beatByCopy);          // the faders
    if (levelsShown != reads) { levelsShown = reads; changed = true; }
    for (auto* c : std::initializer_list<juce::Component*> { &wantName, &want, &wantValue, &match }) show (*c, reads);
    show (unmatch, reads && live.matched);
    show (asReference, reads && reference.loaded && reference.voiceKnown);
    for (auto* c : std::initializer_list<juce::Component*> { &faderVoice, &voiceFader, &faderUnit }) show (*c, asks);
    show (faderBeat, asks && live.beatByCopy);
    show (beatFader, asks && live.beatByCopy);
    changed = faderVoice.set (live.beatByCopy ? "Faders in your DAW: voice" : "Your voice's fader in your DAW") || changed;
    changed = faderBeat.set ("dB, beat") || changed;
    changed = faderUnit.set ("dB") || changed;
    for (auto [field, value] : { std::pair { &voiceFader, live.voiceFader }, std::pair { &beatFader, live.beatFader } })
        if (const auto text = value ? signedDecibels (*value).upToFirstOccurrenceOf (juce::String::charToString (0xa0), false, false) : juce::String(); ! field->hasKeyboardFocus (true) && field->getText() != text)
            field->setText (text, juce::dontSendNotification);

    const auto wanted = live.wantedDb.value_or (shownOver);
    if (! want.isMouseButtonDown()) want.setValue (wanted, juce::dontSendNotification);
    changed = wantValue.set (std::abs (wanted) < 0.05f ? juce::String ("equally loud") : signedDecibels (wanted)) || changed;
    match.setEnabled (live.wantedDb && std::abs (*live.wantedDb - live.voiceOverBeatDb) >= 0.25f);
    return changed;
}

bool CoachView::notices()
{
    std::vector<Notice> list;
    if ((check.problem + reference.problem).isEmpty())
        dismissed = {};                                     // the same problem may come back later, and then counts again
    if (check.problem + reference.problem != dismissed)
    {
        if (check.problem.isNotEmpty())                             list.push_back ({ { check.problem, {} }, true });
        if (reference.problem.isNotEmpty() && ! inCheck())          list.push_back ({ { reference.problem, {} }, true });
    }
    if (check.step == Step::live && ! toneView)
        for (const auto& w : live.warnings)
            list.push_back ({ sayWarning (w), false });

    const auto many = list.size();
    noticeAt = many == 0 ? 0 : noticeAt % many;
    const auto n = many == 0 ? Notice() : list[noticeAt];
    bool changed = noticeTitle.set (n.words.headline);
    changed = noticeLook.set (n.words.detail) || changed;

    const auto show = [&] (juce::Component& c, bool v) { if (c.isVisible() != v) { c.setVisible (v); changed = true; } };
    show (noticeTitle, many > 0);
    show (noticeLook, n.words.detail.isNotEmpty());
    show (nextNotice, many > 1);
    show (dismissNotice, n.isProblem);
    if (many > 1)
        if (const auto text = "Next (" + juce::String (noticeAt + 1) + " of " + juce::String (many) + ")"; text != nextNotice.getButtonText())
        {
            nextNotice.setButtonText (text);
            changed = true;
        }
    return changed;
}

bool CoachView::controls()
{
    bool changed = false;
    const auto show = [&] (juce::Component& c, bool v)         { if (c.isVisible() != v) { c.setVisible (v); changed = true; } };
    const auto name = [&] (Button& b, const juce::String& t)   { if (b.getButtonText() != t) { b.setButtonText (t); b.setTitle (t); changed = true; } };
    const auto step = check.step;
    const auto& r = check.result;

    if (! reference.loaded)
        toneView = false;
    show (addReference, step == Step::live && ! reference.loaded);
    name (addReference, reference.busy ? "Reading the reference" : "Add a reference");
    addReference.setEnabled (! reference.busy);
    show (viewLive, step == Step::live && reference.loaded);
    show (viewTone, step == Step::live && reference.loaded);
    show (removeReference, step == Step::live && reference.loaded && toneView);
    viewLive.setToggleState (! toneView, juce::dontSendNotification);
    viewTone.setToggleState (toneView, juce::dontSendNotification);
    show (stepName, step == Step::set || step == Step::compare);
    show (leave, step == Step::listen || step == Step::set || step == Step::compare);

    show (start, step == Step::live);
    for (auto* c : std::initializer_list<juce::Component*> { &gainName, &gain, &gainValue })
        show (*c, step == Step::live);
    show (gainReset, step == Step::live && std::abs (live.gainDb) >= 0.05f);
    if (! gain.isMouseButtonDown())
        gain.setValue (live.gainDb, juce::dontSendNotification);

    show (goOn, step == Step::listen);
    goOn.setEnabled (check.canFinish);

    const bool waiting = check.songRunning;
    show (ear, step == Step::set);
    show (quieter, step == Step::set);
    show (louder, step == Step::set);
    show (play, step == Step::set);
    show (keep, step == Step::set);
    ear.setEnabled (! waiting);
    if (! ear.isMouseButtonDown())
        ear.setValue (check.slider, juce::dontSendNotification);
    name (play, check.playing ? "Stop" : "Play");
    play.setIcon (check.playing ? Button::Icon::stop : Button::Icon::play);
    play.setKind (check.playing || check.moved ? Button::Kind::plain : Button::Kind::main);
    play.setEnabled (! waiting);
    keep.setEnabled (check.moved && ! waiting);

    for (auto* c : { &sideA, &sideB, &preferA, &same, &preferB })
        show (*c, step == Step::compare);
    for (auto* c : { &sideA, &sideB })
    {
        const bool on = check.playing && ! waiting && check.hearing == (c == &sideA ? 'A' : 'B');
        c->setEnabled (! waiting);
        c->setToggleState (on, juce::dontSendNotification);
        c->setNote (on ? "Playing" : "Press to hear");
    }
    for (auto* c : { &preferA, &same, &preferB })
        c->setEnabled (check.heardBoth && ! waiting);

    const bool choice = step == Step::result && ! r.inUse && std::abs (r.changeDb) >= 0.5f;
    show (settings, step == Step::result);
    if (step == Step::result)
        settings.set (r);
    show (useIt, choice);
    name (useIt, keptMix (r) ? "Use my setting" : "Use this level");        // under "You preferred your mix", "this level" could be either
    show (keepMix, choice);
    show (done, step == Step::result && ! choice);
    show (takeOff, step == Step::result && r.inUse);
    show (again, step == Step::result);
    const auto card = step == Step::result ? cardFor (r) : Card();
    if (step != Step::result)
        cardSkipped = false;
    changed = cardTitle.set (card.title) || changed;
    changed = cardIdea.set (card.idea) || changed;
    changed = cardTask.set (card.task) || changed;
    for (auto* c : std::initializer_list<juce::Component*> { &cardTitle, &cardIdea, &cardTask, &skipCard })
        show (*c, card.title.isNotEmpty() && ! cardSkipped);
    show (back, inCheck() && step != Step::listen && check.canUndo && ! r.inUse);
    return changed;
}

//==============================================================================
void CoachView::mouseDown (const juce::MouseEvent& e)      { pressed = place.back (e.getEventRelativeTo (this).position); }

void CoachView::hear (char side)
{
    if (check.playing && check.hearing == side)
        return coach.setPlaying (false);
    coach.hear (side);
    if (! check.playing)
        coach.setPlaying (true);
}

bool CoachView::keyPressed (const juce::KeyPress& key)
{
    if (key.getModifiers().isAnyModifierKeyDown() || check.songRunning)
        return false;
    Ring::keyboard = true;
    const auto letter = juce::CharacterFunctions::toUpperCase (key.getTextCharacter());
    if (check.step == Step::compare && (letter == 'A' || letter == 'B'))    { hear ((char) letter); return true; }
    if (check.step == Step::set && key == juce::KeyPress::spaceKey)         { play.onClick(); return true; }
    if (check.step == Step::set && key == juce::KeyPress::returnKey && check.moved) { keep.onClick(); return true; }
    return false;
}

void CoachView::chooseReference()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a finished song, or a VocalLens reference file", juce::File(), kSongs);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& c) { if (c.getResult().existsAsFile()) coach.loadReference (c.getResult()); });
}

bool CoachView::isInterestedInFileDrag (const juce::StringArray& files)     { return check.step == Step::live && usable (files); }
void CoachView::fileDragEnter (const juce::StringArray&, int, int)          { dropping = true;  repaint(); }
void CoachView::fileDragExit (const juce::StringArray&)                     { dropping = false; repaint(); }
void CoachView::filesDropped (const juce::StringArray& files, int, int)     { dropping = false; repaint(); coach.loadReference (juce::File (files[0])); }

//==============================================================================
namespace
{
    // The ground each step stands on. It says nothing about the sound: in the ear check nothing on the page may.
    float ground (Step step, char playing, float x)
    {
        const auto wave = std::sin (x / 210.0f + 0.6f);
        if (step == Step::set)     return 0.24f + 0.05f * wave;
        if (step == Step::result)  return 0.84f + 0.03f * wave;
        const auto hill = [x] (float at_) { const auto d = (x - at_) / 210.0f; return 0.34f * std::exp (-d * d); };
        return 0.30f + (playing == 'A' ? hill (340) : playing == 'B' ? hill (940) : 0.0f);
    }
    const char* wordOf (Step step, bool tone) { return tone ? "SONG" : step == Step::live ? "CHECK" : step == Step::listen ? "LISTEN" : ""; }
}

bool CoachView::stage (float seconds)
{
    bool moved = false;
    const auto follow = [&] (float& x, float target, float speed)
    {
        if (juce::exactlyEqual (x, target)) return;
        x += (target - x) * ease (speed, seconds);
        if (std::abs (target - x) < 0.0015f) x = target;
        moved = true;
    };
    const auto step = check.step;
    const int world = step == Step::live ? (toneView ? 0 : kBeatWorld) : step == Step::listen ? 2 : step == Step::set ? 9 : step == Step::compare ? 4 : 5;
    if (world != stripes.world())
    {
        stripes.turnTo (world, pressed);
        rise = calm() ? 1.0f : 0.0f;
        dress();
        moved = true;
    }
    follow (rise, 1, 5);

    if (toneView)                                           // both songs on one scale of their own
    {
        float high = -200, low = 200;
        for (size_t i = 0; i < kBands; ++i)
        {
            high = juce::jmax (high, reference.tone[i], reference.yourToneKnown ? reference.yourTone[i] : -200.0f);
            low  = juce::jmin (low,  reference.tone[i], reference.yourToneKnown ? reference.yourTone[i] : 200.0f);
        }
        low = juce::jmax (low, high - 60.0f);
        const auto height = [&] (float db) { return juce::jmax (0.0f, 0.08f + 0.86f * (db - low) / juce::jmax (1.0f, high - low)); };
        for (size_t i = 0; i < kBands; ++i)
        {
            follow (theirs[i], height (reference.tone[i]), 8);
            follow (mine[i], reference.yourToneKnown ? height (reference.yourTone[i]) : 0.0f, 8);
        }
    }

    if (levelsShown)
    {
        const auto share = [] (float lufs) { return juce::jlimit (0.03f, 1.0f, (lufs + 42) / 38); };
        follow (voiceBar, share (live.sungBeatLufs + live.voiceOverBeatDb), 8);
        follow (beatBar, share (live.sungBeatLufs), 8);
    }
    const bool sound = step == Step::live || step == Step::listen;
    const auto playing = check.playing && ! check.songRunning ? check.hearing : ' ';
    for (int b = 0; b < kBands; ++b)
    {
        const auto i = (size_t) b;
        auto target = ground (step, playing, kLeft + kWide * (float) b / (float) (kBands - 1));
        if (toneView)
        {
            float sum = 0;
            for (int k = -6; k <= 6; ++k) sum += theirs[(size_t) juce::jlimit (0, kBands - 1, b + k)];
            target = 0.30f + 0.62f * sum / 13.0f;
        }
        else if (sound) target = heights.crest[i];
        follow (pose[i], target * tall / kTall, sound && ! toneView ? 20.0f : 6.0f);
    }
    for (size_t z = 0; z < clear.size(); ++z) follow (clear[z], heights.gapKnown && ! heights.beatOnTop[z] ? 1.0f : 0.0f, 6);
    moved = stripes.advance (seconds, pose, sound && ! toneView ? heights.hit : 0.0f) || moved;
    lively = stripes.swinging || rise < 1;
    return moved;
}

//==============================================================================
void CoachView::paintLive (juce::Graphics& g)
{
    const auto& k = skin();
    const juce::PathStrokeType round (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    const auto curve = [this] (const Curve& c) { return trace ([&] (int b) { return kBase - tall * c[(size_t) b]; }); };
    if (live.beatArrived && live.voiceHeard)                // where the beat stands over the voice
    {
        const auto px = [] (int b) { return kLeft + kWide * (float) b / (float) (kBands - 1); };
        juce::Path over;
        over.startNewSubPath (px (0), kBase - tall * juce::jmax (heights.beat[0], heights.after[0]));
        for (int b = 1; b < kBands; ++b) over.lineTo (px (b), kBase - tall * juce::jmax (heights.beat[(size_t) b], heights.after[(size_t) b]));
        for (int b = kBands; --b >= 0;)  over.lineTo (px (b), kBase - tall * heights.after[(size_t) b]);
        over.closeSubPath();
        g.setColour (k.change.withAlpha (0.24f));
        g.fillPath (over);
    }
    g.setColour (k.ink);
    g.fillPath (dashed (curve (heights.beat), 2.2f, 2.2f, 5.0f));
    const auto voice = curve (heights.after);
    g.setColour (k.paper().withAlpha (0.45f)); g.strokePath (voice, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved));
    g.setColour (k.change);                    g.strokePath (voice, round);
}

void CoachView::paintReference (juce::Graphics& g)
{
    const auto& k = skin();
    const auto curve = [this] (const Curve& c) { return trace ([&] (int b) { return kBase - tall * c[(size_t) b]; }); };
    const auto line = curve (theirs);
    g.setColour (k.paper().withAlpha (0.6f)); g.strokePath (line, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved));
    g.setColour (k.ink);                      g.fillPath (dashed (line, 2.6f, 9, 6));
    if (! reference.yourToneKnown) return;
    const auto own = curve (mine);
    g.setColour (k.paper().withAlpha (0.45f)); g.strokePath (own, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved));
    g.setColour (k.change);                    g.strokePath (own, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved));
}

void CoachView::paintLevels (juce::Graphics& g)
{
    constexpr float from = 134, wide = 440, high = 16;
    const auto& k = skin();
    const auto row = [&] (float y, const juce::String& name_, float share, juce::Colour c)
    {
        g.setColour (k.ink);
        g.setFont (font (15));
        g.drawText (name_, juce::Rectangle<float> (42, y - 2, 90, 20), Justification::centredLeft, false);
        g.fillRect (juce::Rectangle<float> (from, y + high * 0.5f - 0.75f, wide, 1.5f));
        g.setColour (c);
        g.fillRect (juce::Rectangle<float> (from, y, wide * share, high));
    };
    const auto y = levelsAt;
    row (y, "Your voice", voiceBar, k.change);
    row (y + 28, "The beat", beatBar, k.ink);

    // The distance between the two ends, and where the voice would end at the level that is wanted
    const auto a = from + wide * voiceBar, b = from + wide * beatBar;
    g.setColour (k.ink);
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (a, b), y + 21, juce::jmax (a, b), y + 23));
    for (const auto x : { a, b }) g.fillRect (juce::Rectangle<float> (x - 1, y + 17, 2, 10));
    g.setFont (font (15, 700));
    g.drawText (std::abs (shownOver) < 0.05f ? juce::String ("equal") : signedDecibels (shownOver), juce::Rectangle<float> (juce::jmax (a, b) + 10, y + 12, 90, 20), Justification::centredLeft, false);
    const auto mark = [&] (float over, bool filled)
    {
        const auto x = from + wide * juce::jlimit (0.0f, 1.0f, beatBar + over / 38);
        juce::Path p;
        p.addTriangle (x - 6, y - 11, x + 6, y - 11, x, y - 2);
        filled ? g.fillPath (p) : g.strokePath (p, juce::PathStrokeType (1.8f));
    };
    if (reference.loaded && reference.voiceKnown)
    {
        mark (reference.voiceOverBeatDb, false);
        const auto x = from + wide * juce::jlimit (0.0f, 1.0f, beatBar + reference.voiceOverBeatDb / 38);
        const bool left = live.wantedDb && *live.wantedDb > reference.voiceOverBeatDb;          // away from the other mark
        g.setFont (font (13));
        g.drawText ("reference", juce::Rectangle<float> (left ? x - 90 : x + 10, y - 15, 80, 16), left ? Justification::centredRight : Justification::centredLeft, false);
    }
    if (live.wantedDb) mark (*live.wantedDb, true);
}

void CoachView::paintPage (juce::Graphics& g)
{
    const auto& k = skin();
    const auto step = check.step;
    g.setColour (k.ink);
    if (help[0].isVisible())
    {
        g.setFont (font (16, 700));
        for (size_t i = 0; i < help.size(); ++i)
            g.drawText (juce::String (i + 1), juce::Rectangle<float> (42, place.back (help[i].getPosition().toFloat()).y, 18, 20), Justification::centredLeft, false);
    }
    if (noticeTitle.isVisible())
    {
        juce::Path p;
        p.addTriangle (warnSign.x + 10, warnSign.y, warnSign.x + 20, warnSign.y + 18, warnSign.x, warnSign.y + 18);
        g.fillPath (p);
        g.setColour (k.paper());
        g.fillRect (juce::Rectangle<float> (2, 6).withCentre ({ warnSign.x + 10, warnSign.y + 10 }));
        g.fillRect (juce::Rectangle<float> (2, 2).withCentre ({ warnSign.x + 10, warnSign.y + 15.5f }));
        g.setColour (k.ink);
    }
    if (levelsShown) paintLevels (g);
    if (step == Step::result)
        return ui::paintFigure (g, std::abs (check.result.changeDb) < 0.05f ? "0 dB" : signedDecibels (check.result.changeDb).replaceCharacter ((juce::juce_wchar) 0xa0, ' '), 48, 500, 130 * mix (0.1f, 1, rise), 330, clamp (std::abs (check.result.changeDb) / 10));

    const juce::String word (wordOf (step, toneView));
    if (word.isEmpty()) return;

    // The word, sung as high as the voice. While it listens, it fills up with the seconds it has heard.
    const auto line = setLine (word, kLeft + 90, kWide - 180, 0.28f, 0.085f);
    juce::Path letters;
    letters.setUsingNonZeroWinding (false);
    for (const auto& l : line.letters)
    {
        const auto high = kTall * juce::jmax (0.02f, at (pose, l.x + l.w * 0.5f) * rise);
        const auto weight = line.unit * (toneView ? 0.18f : 0.28f);
        addLetter (letters, glyph (l.c, l.w, high, weight, juce::jmin (weight * 0.85f, high * 0.12f)), l.x, kBase - 7, high, [&] (float X) { return kTall * at (pose, X) * rise / high; });
    }
    if (step == Step::listen)
    {
        g.strokePath (letters, juce::PathStrokeType (1.5f));
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (juce::Rectangle<float>::leftTopRightBottom (0, 0, kLeft + 90 + (line.end - kLeft - 90) * clamp (check.sungSeconds / juce::jmax (1.0f, check.sungNeeded)), kFloor).toNearestInt());
        g.fillPath (letters);
    }
    else g.fillPath (letters);

    if (toneView) paintReference (g); else paintLive (g);
    paintScale (g, toneView ? Heights() : heights, k, tall);

    // What is what, on the empty side of the floor's edge
    auto x = 42.0f;
    const auto y = kBase - tall - 14;
    g.setFont (font (14));
    const auto entry = [&] (const juce::String& text, int style)
    {
        juce::Path sample;
        sample.startNewSubPath (x, y); sample.lineTo (x + 28, y);
        g.setColour (style == 0 ? k.change : k.ink);
        if (style == 0) g.strokePath (sample, juce::PathStrokeType (2.8f)); else g.fillPath (style == 1 ? dashed (sample, 2.6f, 9, 6) : dashed (sample, 2.2f, 2.2f, 5.0f));
        const auto wide = juce::jmin (520.0f, juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 2);
        g.setColour (k.ink);
        g.drawText (text, juce::Rectangle<float> (x + 36, y - 10, wide, 20), Justification::centredLeft, true);
        x += wide + 58;
    };
    if (toneView) { if (reference.yourToneKnown) entry ("Your mix so far", 0); entry (reference.name, 1); }
    else          { entry ("Your voice", 0); entry ("The beat", 2); }

    // The five zones in the typeface of the tools: heavy where the voice stands clear of the beat
    for (size_t z = 0; z < kZones.size(); ++z)
    {
        const auto from = xOf (kZones[z].low), wide = xOf (kZones[z].high) - from;
        const auto name = juce::String (kZones[z].name).toUpperCase();
        const auto unit = juce::jmin (26.0f, (wide - 26) / setLine (name, 0, 0, 0.3f, 0.12f, 1).end);
        const auto start_ = from + (wide - setLine (name, 0, 0, 0.3f, 0.12f, unit).end) * 0.5f;
        juce::Path p;
        p.setUsingNonZeroWinding (false);
        const auto stem = unit * mix (0.13f, 0.36f, toneView ? 0.4f : clear[z]);
        for (const auto& l : setLine (name, start_, 0, 0.3f, 0.12f, unit).letters)
        {
            if (l.c == 'I') { addLetter (p, glyph ('I', stem, 38, stem, stem), l.x + (l.w - stem) * 0.5f, 676, 38); continue; }
            addLetter (p, glyph (l.c, l.w, 38, stem, juce::jmin (stem, 38 * 0.15f)), l.x, 676, 38);
        }
        g.setColour (k.pale());
        g.fillPath (p);
        g.fillRect (juce::Rectangle<float> (from + 3, 628, wide - 6, 1.5f));
        g.setFont (font (14));
        const auto centred = [&] (const juce::String& t, float cy) { g.drawText (t, juce::Rectangle<float> (from, cy, wide, 18), Justification::centred, false); };
        centred (kZones[z].range, 682);
        if (! toneView && heights.gapKnown) centred (heights.beatOnTop[z] ? "beat is louder" : "voice is clear", 701);
    }
}

void CoachView::paintOverChildren (juce::Graphics& g)
{
    if (! dropping) return;
    const auto& k = skin();
    g.fillAll (k.ink.withAlpha (0.95f));
    g.addTransform (place.onto);
    g.setColour (k.pale());
    juce::Path p;
    p.setUsingNonZeroWinding (false);
    addWord (p, "DROP", 160, 520, 960, 280, 0.34f, 0.15f);
    g.fillPath (p);
    g.setFont (font (28, 700));
    g.drawText ("Drop it to see it beside your mix", juce::Rectangle<float> (160, 560, 960, 40), Justification::centredLeft, false);
}

void CoachView::layOut()
{
    const auto u = place.u;
    // How tall a text gets depends on its width, so everything under it moves
    const auto stack = [&] (Text& t, float x, float y, float w)
    {
        const auto h = (float) t.heightFor (roundToInt (w * u)) / u;
        put (t, x, y, w, h + 1);
        return y + h;
    };
    const auto width = [&] (Button& b) { return (float) b.widthFor() / u + 1; };

    // Top: the way out or the reference on the right.
    auto right = 1240.0f;
    for (auto* b : { &leave, &back, &addReference, &viewTone, &viewLive, &removeReference })
        if (b->isVisible()) { const auto w = width (*b); put (*b, right - w, 20, w, 30); right -= w + 18; }
    put (stepName, right - 260, 20, 260, 30);

    // Words, then what is shown, then what can be done.
    auto y = stack (headline, 40, 68, 1100) + 6;
    y = stack (detail, 41, y, 900);
    for (auto& s : help) if (s.isVisible()) y = stack (s, 64, y + 9, 860);
    if (noticeTitle.isVisible())
    {
        y += 14;
        auto edge = 1240.0f;
        for (auto* b : { &nextNotice, &dismissNotice })
            if (b->isVisible()) { const auto w = width (*b); put (*b, edge - w, y - 5, w, 30); edge -= w + 18; }
        warnSign = { 42, y + 2 };
        y = stack (noticeTitle, 72, y, 840);
        if (noticeLook.isVisible()) y = stack (noticeLook, 72, y + 2, 840);
    }
    if (levelsShown || voiceFader.isVisible())
    {
        y = levelsAt = y + 26;
        if (levelsShown)
        {
            const auto w = width (match);
            put (match, 1240 - w, y - 9, w, 38);
            put (wantName, 700, y - 1, 76, 24); put (want, 776, y - 4, 220, 28); put (wantValue, 1006, y - 1, 110, 24);
            auto x = 776.0f;
            for (auto* b : { &asReference, &unmatch })
                if (b->isVisible()) { const auto wide = width (*b); put (*b, x, y + 28, wide, 30); x += wide + 22; }
            y += 56;
        }
        auto x = 42.0f;
        for (auto [t, f] : { std::pair { &faderVoice, &voiceFader }, std::pair { &faderBeat, &beatFader } })
        {
            if (! t->isVisible()) continue;
            const auto wide = (float) t->widthOf() / u + 2;
            put (*t, x, y + 4, wide, 22);
            f->setBounds (place.box (x + wide + 8, y, 64, 28));
            x += wide + 80;
        }
        put (faderUnit, x, y + 4, 30, 22);
        y += 30;
        for (auto* f : { &voiceFader, &beatFader })
        {
            f->setColour (juce::TextEditor::backgroundColourId, skin().paper()); f->setColour (juce::TextEditor::textColourId, skin().ink);
            f->setColour (juce::TextEditor::outlineColourId, skin().ink); f->setColour (juce::TextEditor::focusedOutlineColourId, skin().ink);
            f->setColour (juce::TextEditor::highlightColourId, skin().ink); f->setColour (juce::TextEditor::highlightedTextColourId, skin().paper()); f->setColour (juce::CaretComponent::caretColourId, skin().ink);
            f->applyFontToAllText (font (juce::jmax (12.5f, 15.0f * u), 700));
            f->applyColourToAllText (skin().ink);
            f->setTextToShowWhenEmpty ("0.0", skin().ink.withAlpha (0.7f));
        }
    }
    tall = juce::jlimit (90.0f, kTall, kBase - y - 44);

    // The stage
    ear.setBounds (place.box (0, 180, 1280, kFloor - 180).withX (0).withWidth (getWidth()));
    const auto ends = (float) quieter.heightFor (400) / u + 1;
    put (quieter, 62, 612, 400, ends); put (louder, 818, 612, 400, ends);
    put (sideA, 80, 210, 540, 376); put (sideB, 660, 210, 540, 376);
    put (settings, 470, 370, 760, 160);

    // The floor
    if (check.step == Step::result)
    {
        const auto w = width (skipCard);
        put (skipCard, 1240 - w, 612, w, 30);
        auto down = stack (cardTitle, 42, 616, 900) + 3;
        down = stack (cardIdea, 42, down, 1000) + 3;
        stack (cardTask, 42, down, 1000);
    }
    put (preferA, 240, 640, 256, 50); put (same, 512, 640, 256, 50); put (preferB, 784, 640, 256, 50);
    const bool sets = check.step == Step::set;
    if (sets) { put (play, 474, 654, 150, 52); put (keep, 640, 654, 166, 52); }
    play.design = keep.design = sets ? 18.0f : 15.0f;
    auto x = 40.0f;
    for (auto* b : { &useIt, &keepMix, &start, &goOn, &done, &takeOff })
        if (b->isVisible()) { const auto w = width (*b); put (*b, x, 742, w, 40); x += w + 12; }
    right = 1240;
    if (again.isVisible()) { const auto w = width (again); put (again, right - w, 747, w, 30); right -= w + 26; }
    if (note.isVisible())  { const auto h = (float) note.heightFor (roundToInt (320 * u)) / u + 1; put (note, right - 320, 762 - h * 0.5f, 320, h); }
    if (gain.isVisible())
    {
        put (gain, 1040, 748, 204, 28);
        put (gainValue, 936, 746, 96, 32);
        put (gainName, 836, 746, 92, 32);
        const auto w = width (gainReset);
        put (gainReset, 822 - w, 747, w, 30);
    }
}
}
