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
      headline (26, true, colour::ink), detail (15, false, colour::ink2), help { { { 14, false, colour::ink }, { 14, false, colour::ink }, { 14, false, colour::ink } } },
      stepName (14, false, colour::ink2, Justification::centredRight),
      noticeTitle (14, true, colour::ink), noticeLook (14, false, colour::ink2),
      gainName (14, false, colour::ink2, Justification::centredRight), gainValue (14, true, colour::ink, Justification::centredRight),
      quieter (14, false, colour::ink2), louder (14, false, colour::ink2, Justification::topRight),
      note (13, false, colour::ink3, Justification::centredRight), cardTitle (14, true, colour::ink), cardIdea (14, false, colour::ink2), cardTask (14, false, colour::ink),
      addReference ("Add a reference", Button::Kind::quiet), viewLive ("Voice and beat", Button::Kind::quiet),
      viewTone ("Reference", Button::Kind::quiet), removeReference ("Remove", Button::Kind::quiet), leave ("Leave the check", Button::Kind::quiet),
      nextNotice ("Next", Button::Kind::quiet), dismissNotice ("Dismiss", Button::Kind::quiet),
      start ("Start the ear check", Button::Kind::main), goOn ("Continue", Button::Kind::main), play ("Play", Button::Kind::main),
      keep ("Sounds right", Button::Kind::main), back ("Back", Button::Kind::quiet),
      sideA ("A", Button::Kind::side), sideB ("B", Button::Kind::side),
      preferA ("Prefer A", Button::Kind::plain), same ("No difference", Button::Kind::plain), preferB ("Prefer B", Button::Kind::plain),
      useIt ("Use this level", Button::Kind::plain), keepMix ("Keep my mix", Button::Kind::plain),
      done ("Done", Button::Kind::main), takeOff ("Undo", Button::Kind::plain), again ("Check again", Button::Kind::quiet),
      gainReset ("Reset", Button::Kind::quiet), skipCard ("Skip", Button::Kind::quiet)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
    setTitle ("VocalLens");

    addAndMakeVisible (picture);
    addAndMakeVisible (headline);
    addAndMakeVisible (detail);
    for (auto* child : std::initializer_list<juce::Component*> { &help[0], &help[1], &help[2], &stepName, &noticeTitle, &noticeLook, &gainName, &gainValue, &quieter, &louder, &note, &cardTitle, &cardIdea, &cardTask, &skipCard,
             &addReference, &viewLive, &viewTone, &removeReference, &leave, &nextNotice, &dismissNotice, &sideA, &sideB, &ear, &settings,
             &start, &goOn, &play, &keep, &preferA, &same, &preferB, &useIt, &keepMix, &done, &takeOff, &again, &back, &progress, &gain, &gainReset })
        addChildComponent (child);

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

    setSize (1000, 640);
    update();
    startTimerHz (30);
}

CoachView::~CoachView() = default;

//==============================================================================
void CoachView::timerCallback()
{
    // The timer itself keeps running: nobody tells a child when a host shows its window later. Hidden or minimised, this is all it does.
    if (isShowing())
        update();
}

void CoachView::update()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto seconds = (float) juce::jlimit (0.0, 0.2, (now - lastTime) * 0.001);
    const auto lastPicture = (float) (picture.lightMs + picture.stretchMs + picture.lineMs) * 0.001f;
    if (seconds < (calm() ? 0.09f : juce::jmin (0.09f, 3.0f * lastPicture)))
        return;                                             // reduced motion, or a busy PC: fewer pictures. FL Studio shares this thread
    lastTime = now;

    const auto stepBefore = check.step;
    const auto roundBefore = check.round;
    live = coach.live();
    check = coach.check();
    reference = coach.reference();
    watch (seconds);

    const bool hadFocus = hasKeyboardFocus (true);
    bool changed = notices();
    changed = controls() || changed;
    changed = words() || changed;
    if (changed)
        resized();

    using Show = Picture::Show;
    const bool pictured = check.step == Step::live || check.step == Step::listen;
    picture.advance (live, reference, ! pictured ? Show::quiet : toneView ? Show::tone : Show::live, seconds);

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
}

void CoachView::watch (float seconds)
{
    voiceSeen = voiceSeen || live.voiceHeard;
    beatSeen  = beatSeen  || live.beatArrived;
    if (live.beatArrived && ! voiceSeen) voiceWait += seconds;
    if (live.voiceHeard  && ! beatSeen)  beatWait  += seconds;

    // Someone may take the beat's cable out later. A quiet bridge is shorter than this.
    beatGone = live.hostPlaying && live.voiceHeard && ! live.beatArrived ? beatGone + seconds : 0.0f;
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
        case Step::live:    w = toneView ? sayTone (live, reference, shownOver) : sayLive (live, missing, shownOver, picture.covered()); break;
        case Step::listen:  w = missing == Missing::beat || missing == Missing::voice || missing == Missing::everything ? sayLive (live, missing, 0, picture.covered()) : sayListen (live, check); break;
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

    const auto helped = missing == Missing::beat && (check.step == Step::listen || (check.step == Step::live && ! toneView));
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
    show (progress, step == Step::listen);
    goOn.setEnabled (check.canFinish);
    progress.set (check.sungSeconds, check.sungNeeded);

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
void CoachView::paint (juce::Graphics& g)
{
    g.fillAll (colour::dark);

    // The mark: the split image of an old camera's focusing screen.
    const juce::Point<float> c (43.0f * u, 26.0f * u);
    const auto r = 10.0f * u;
    g.setColour (colour::blue400);
    g.drawEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (c), 1.5f * u);
    g.setColour (colour::ink);
    g.fillRect (juce::Rectangle<float> (c.x - r * 0.82f, c.y + 1.5f * u, r * 0.82f, 2.2f * u));
    g.setColour (colour::blue300);
    g.fillRect (juce::Rectangle<float> (c.x, c.y - 3.0f * u, r * 0.82f, 2.2f * u));

    g.setColour (colour::ink);
    g.setFont (font (15.0f * u, true));
    g.drawText ("VocalLens", juce::Rectangle<float> (62.0f * u, 14.0f * u, 100.0f * u, 24.0f * u), Justification::centredLeft, false);

    if (help[0].isVisible())
    {
        g.setColour (colour::blue300);
        g.setFont (font (14.0f * u, true));
        for (size_t i = 0; i < help.size(); ++i)
            g.drawText (juce::String (i + 1), help[i].getBounds().withX (roundToInt (32.0f * u)).withWidth (roundToInt (20.0f * u)).withHeight (roundToInt (19.0f * u)), Justification::centredLeft, false);
    }

    if (! warnSign.isEmpty())
    {
        const auto box = warnSign.toFloat().reduced (1.5f * u);
        juce::Path p;
        p.addTriangle (box.getCentreX(), box.getY(), box.getRight(), box.getBottom(), box.getX(), box.getBottom());
        g.setColour (colour::warn);
        g.strokePath (p, juce::PathStrokeType (1.8f * u, juce::PathStrokeType::curved));
        g.fillRect (juce::Rectangle<float> (1.8f * u, 5.0f * u).withCentre ({ box.getCentreX(), box.getY() + box.getHeight() * 0.56f }));
        g.fillRect (juce::Rectangle<float> (1.8f * u, 1.8f * u).withCentre ({ box.getCentreX(), box.getY() + box.getHeight() * 0.84f }));
    }
}

void CoachView::paintOverChildren (juce::Graphics& g)
{
    if (! dropping)
        return;
    g.fillAll (colour::dark.withAlpha (0.93f));
    g.setColour (colour::blue400);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (12.0f * u), 6.0f * u, 2.0f);
    g.setColour (colour::ink);
    g.setFont (font (22.0f * u, true));
    g.drawText ("Drop it to see it beside your mix", getLocalBounds(), Justification::centred, false);
}

void CoachView::resized()
{
    const auto fit = juce::jmin ((float) getWidth() / 1000.0f, (float) getHeight() / 640.0f);
    u = fit > 1.0f ? 1.0f + 0.6f * (fit - 1.0f) : 1.0f;     // a bigger window gives more room and somewhat bigger words
    for (auto* child : getChildren())
        if (auto* s = dynamic_cast<Scaled*> (child))
            s->u = u;

    const auto px = [this] (float v) { return roundToInt (v * u); };
    auto area = getLocalBounds();
    const int margin = px (32), gap = px (8), tall = px (40);
    const int inset = px (10);                              // a quiet button has no edge, so its text is what lines up

    // Top: name on the left, the way out or the reference on the right.
    auto header = area.removeFromTop (px (52)).withTrimmedRight (margin - inset).withTrimmedLeft (px (170));
    const auto right = [&] (Button& b, juce::Rectangle<int>& row, int height)
    {
        if (b.isVisible())
        {
            b.place (row.removeFromRight (b.widthFor()).withSizeKeepingCentre (b.widthFor(), height));
            row.removeFromRight (gap);
        }
    };
    const auto left = [&] (Button& b, juce::Rectangle<int>& row, int width = 0)
    {
        if (b.isVisible())
        {
            const auto wide = juce::jmax (width, b.widthFor());
            b.place (row.removeFromLeft (wide).withSizeKeepingCentre (wide, tall));
            row.removeFromLeft (gap);
        }
    };
    for (auto* b : { &leave, &back, &addReference, &viewTone, &viewLive })
        right (*b, header, px (32));
    header.removeFromRight (gap);
    stepName.setBounds (header);

    // Words, then what is shown, then what can be done.
    auto text = area.withTrimmedLeft (margin).withTrimmedRight (margin);
    text.removeFromTop (px (10));
    const auto lines = juce::jmin (text.getWidth(), px (860));
    headline.setBounds (text.removeFromTop (headline.heightFor (text.getWidth())));
    text.removeFromTop (px (6));
    detail.setBounds (text.removeFromTop (detail.heightFor (lines)).withWidth (lines));

    for (auto& step : help)
        if (step.isVisible())
        {
            text.removeFromTop (px (&step == &help[0] ? 12.0f : 6.0f));
            const auto wide = lines - px (24);
            step.setBounds (text.removeFromTop (step.heightFor (wide)).withWidth (wide).translated (px (24), 0));
        }

    const auto oldSign = warnSign;
    warnSign = {};
    if (noticeTitle.isVisible())
    {
        text.removeFromTop (px (14));
        auto row = text.withTrimmedRight (-inset);
        for (auto* b : { &nextNotice, &dismissNotice })
            if (b->isVisible())
            {
                b->place (row.removeFromRight (b->widthFor()).withHeight (px (32)).translated (0, -px (7)));      // on the line of the words beside it
                row.removeFromRight (gap);
            }
        warnSign = row.removeFromLeft (px (20)).withHeight (px (18));
        row.removeFromLeft (px (10));
        row.setWidth (juce::jmin (row.getWidth(), px (740)));
        auto rest = row;
        noticeTitle.setBounds (rest.removeFromTop (noticeTitle.heightFor (row.getWidth())));
        rest.removeFromTop (px (2));
        noticeLook.setBounds (rest.removeFromTop (noticeLook.heightFor (row.getWidth())));
        text.setTop (juce::jmax (noticeLook.getBottom(), nextNotice.isVisible() || dismissNotice.isVisible() ? row.getY() + px (25) : 0));
    }
    if (oldSign != warnSign || help[0].isVisible())
        repaint();

    area.setTop (text.getY() + px (12));
    auto bar = area.removeFromBottom (px (76)).withTrimmedLeft (margin).withTrimmedRight (margin);

    picture.setBounds (area);
    if (removeReference.isVisible())                        // beside the name of what it removes
        removeReference.place (area.withTrimmedRight (margin - inset).withHeight (px (32)).translated (0, px (4)).removeFromRight (removeReference.widthFor()));

    const auto stage = area.withTrimmedLeft (margin).withTrimmedRight (margin);
    const auto answerWidth = (juce::jmin (stage.getWidth(), px (600)) - 2 * gap) / 3;
    const auto trio = 3 * answerWidth + 2 * gap;            // A and B, and the three answers under them, share one width
    if (ear.isVisible())
    {
        auto box = stage.withSizeKeepingCentre (juce::jmin (stage.getWidth(), px (720)), px (76));
        ear.place (box);
        auto ends = box.translated (0, px (76 + 14)).withHeight (quieter.heightFor (box.getWidth())).reduced (px (18), 0);
        quieter.setBounds (ends.removeFromLeft (ends.getWidth() / 2));
        louder.setBounds (ends);
    }
    if (sideA.isVisible())
    {
        const auto space = px (20);
        auto box = stage.withSizeKeepingCentre (trio, juce::jmin (stage.getHeight() - px (16), px (210)));
        const auto wide = (box.getWidth() - space) / 2;
        sideA.place (box.removeFromLeft (wide));
        sideB.place (box.removeFromRight (wide));
    }
    if (settings.isVisible())
    {
        auto rest = stage.withTrimmedBottom (px (10));
        const auto wide = juce::jmin (stage.getWidth() - skipCard.widthFor() - px (24), px (680));
        const auto needed = cardTitle.heightFor (wide) + cardIdea.heightFor (wide) + cardTask.heightFor (wide) + px (8);
        const bool room = cardTitle.isVisible() && rest.getHeight() >= needed + px (140 + 12);       // in a small window the result comes first
        auto card = room ? rest.removeFromBottom (needed).withTrimmedRight (-inset) : juce::Rectangle<int>();
        skipCard.setBounds ({});
        if (room)
            skipCard.place (card.removeFromRight (skipCard.widthFor()).withHeight (px (32)).translated (0, -px (7)));
        card.setWidth (room ? wide : 0);
        cardTitle.setBounds (card.removeFromTop (cardTitle.heightFor (wide)));
        card.removeFromTop (juce::jmin (px (3), card.getHeight()));
        cardIdea.setBounds (card.removeFromTop (cardIdea.heightFor (wide)));
        card.removeFromTop (juce::jmin (px (3), card.getHeight()));
        cardTask.setBounds (card);
        settings.setBounds (rest.withSizeKeepingCentre (stage.getWidth(), px (140)).constrainedWithin (rest));
    }

    // Actions. The three answers sit under A and B, in the same order.
    if (preferA.isVisible())
    {
        auto answers = area.withTop (bar.getY()).withBottom (bar.getBottom()).withSizeKeepingCentre (trio, tall);
        for (auto* b : { &preferA, &same, &preferB })
            left (*b, answers, answerWidth);
    }
    bar.setRight (bar.getRight() + inset);
    right (again, bar, px (32));
    const auto choiceWidth = juce::jmax (useIt.widthFor(), keepMix.widthFor());
    left (useIt, bar, choiceWidth);
    left (keepMix, bar, choiceWidth);
    for (auto* b : { &start, &goOn, &play, &keep, &done, &takeOff })
        left (*b, bar, b == &play ? px (110) : 0);

    if (note.isVisible())
    {
        bar.removeFromRight (again.isVisible() ? px (4) : inset);
        const auto wide = juce::jmin (bar.getWidth() - px (12), px (260));
        note.setBounds (bar.removeFromRight (wide).withSizeKeepingCentre (wide, note.heightFor (wide)));
    }
    if (progress.isVisible())
        progress.setBounds (bar.withTrimmedLeft (px (16)).withWidth (progress.widthFor()));

    if (gain.isVisible())
    {
        bar.removeFromRight (inset);
        gain.place (bar.removeFromRight (px (180)).withSizeKeepingCentre (px (180), px (28)));
        bar.removeFromRight (px (8));
        gainValue.setBounds (bar.removeFromRight (px (76)));
        gainName.setBounds (bar.removeFromRight (gainName.widthOf()));
        bar.removeFromRight (px (6));
        right (gainReset, bar, px (32));
    }
}
}
