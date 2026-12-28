// Draws every state of the window to PNG with a made-up Coach, and uses the window like a person would: mouse only, then keys only.
//   Snapshots.exe <output folder> [only the states and parts whose name contains this]
// Exit code 0 only if nothing is cut off, nothing overlaps, every control does what it says, and the ear check gives nothing away.

#include "ui/Window.h"
#include <iostream>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

using namespace vl;

static int failures = 0;
static void expect (bool ok, const juce::String& what)
{
    if (! ok) { ++failures; std::cout << "FAILED: " << what << std::endl; }
}

//==============================================================================
struct MadeUpCoach : Coach
{
    Live l; Check c; Reference r;
    juce::StringArray log;
    static inline int asked = 0;                            // how often the window looked, whichever Coach it was
    float time = 0;
    bool moving = false;

    static float hump (float hz, float at, float db, float octaves) { const auto o = std::log2 (hz / at) / octaves; return db * std::exp (-o * o); }

    static Curve madeUpBeat (float t)                       // low end, a hole in the middle, bright hats
    {
        Curve b;
        for (int i = 0; i < kBands; ++i)
        {
            const auto hz = ui::hzOf (i);
            b[(size_t) i] = -52 + hump (hz, 75, 26, 0.9f) + hump (hz, 190, 14, 0.8f) + hump (hz, 520, 9, 0.7f) + hump (hz, 2100, 8, 0.6f) + hump (hz, 9500, 21, 0.75f)
                          + 2.0f * std::sin ((float) i * 0.9f + 3.0f * t) + 2.5f * std::sin ((float) i * 0.31f - 5.0f * t);
        }
        return b;
    }
    static Curve madeUpVoice (float t)
    {
        Curve v;
        for (int i = 0; i < kBands; ++i)
        {
            const auto hz = ui::hzOf (i);
            v[(size_t) i] = -66 + hump (hz, 230, 30, 0.55f) + hump (hz, 640, 27, 0.6f) + hump (hz, 1350, 25, 0.5f) + hump (hz, 2900, 24, 0.55f) + hump (hz, 6800, 18, 0.6f)
                          + 1.8f * std::sin ((float) i * 1.3f + 4.0f * t) + (hz < 130 ? -14.0f * std::log2 (130 / hz) : 0.0f);
        }
        return v;
    }
    static Curve madeUpTone (float bass, float air)
    {
        Curve t;
        for (int i = 0; i < kBands; ++i)
        {
            const auto hz = ui::hzOf (i);
            t[(size_t) i] = 6 - 2.4f * std::log2 (hz / 200) + hump (hz, 80, bass, 0.8f) + hump (hz, 9500, air, 1.0f) + 1.2f * std::sin ((float) i * 0.5f);
        }
        return t;
    }

    void singing()
    {
        l.hostPlaying = l.voiceHeard = l.beatArrived = l.singing = l.overKnown = true;
        l.voiceLufs = -21; l.beatLufs = -18.5f; l.voicePeakDb = -7; l.voiceOverBeatDb = -2.6f; l.sungBeatLufs = -18.5f;
        l.voice = l.before = madeUpVoice (0); l.beat = madeUpBeat (0);
        for (int i = 0; i < kBands; ++i) l.before[(size_t) i] += hump (ui::hzOf (i), 330, 5, 0.4f) - hump (ui::hzOf (i), 5000, 4, 0.8f);
    }
    void addReference (bool voiceKnown)
    {
        r = {};
        r.name = "Victoria Beckham Freestyle"; r.loaded = true; r.voiceKnown = voiceKnown; r.voiceOverBeatDb = 1.4f;
        r.tone = madeUpTone (10, 7); r.yourTone = madeUpTone (5, 1); r.yourToneKnown = true;
    }

    Live live() override
    {
        ++asked;
        if (moving) { time += 1.0f / 30.0f; l.voice = l.before = madeUpVoice (time); l.beat = madeUpBeat (time); }
        return l;
    }
    Check check() override          { return c; }
    Reference reference() override  { return r; }

    void startListening() override  { log.add ("listen"); c = {}; c.step = Step::listen; }
    void finishListening() override { log.add ("finish"); c.step = Step::set; c.round = 1; c.rounds = 4; c.slider = 0; }
    void cancel() override          { log.add ("cancel"); c = {}; }
    void setSlider (float p) override { log.add ("slider"); c.slider = p; c.moved = true; }
    void setPlaying (bool p) override { log.add (p ? "play" : "stop"); c.playing = p; }
    void keep() override
    {
        log.add ("keep");
        c.canUndo = true; c.moved = false;
        if (++c.round > c.rounds) { c.step = Step::compare; c.round = 1; c.rounds = 2; c.playing = false; }
    }
    void hear (char side) override
    {
        log.add (juce::String ("hear ") + side);
        heard[side == 'B'] = true; c.hearing = side; c.heardBoth = heard[0] && heard[1];
    }
    void answer (char side) override
    {
        log.add (juce::String ("answer ") + side);
        heard[0] = heard[1] = c.heardBoth = c.playing = false;
        if (++c.round > c.rounds) { c.step = Step::result; c.result = steadyResult(); l.gainDb = 0; }
    }
    void undo() override             { log.add ("undo"); c.round = juce::jmax (1, c.round - 1); }
    void useResult (bool use) override { log.add (use ? "use" : "take off"); c.result.inUse = use; l.gainDb = use ? c.result.changeDb : 0; }
    void setGain (float db) override { log.add ("gain " + juce::String (db, 1)); l.gainDb = db; }
    void want (float db) override    { log.add ("want " + juce::String (db, 1)); l.wantedDb = db; }
    void match (bool use) override   { log.add (use ? "match" : "unmatch"); const auto by = use ? *l.wantedDb - l.voiceOverBeatDb : -l.gainDb; l.gainDb += by; l.voiceOverBeatDb += by; l.matched = use; }
    void setFaders (std::optional<float> v, std::optional<float> b) override { l.voiceFader = v; l.beatFader = b; if (b) l.overKnown = true; }
    void loadReference (const juce::File& f) override { log.add ("load " + f.getFileName()); addReference (false); }
    void clearReference() override   { log.add ("clear"); r = {}; }

    static Result steadyResult()
    {
        Result x; x.changeDb = 2.5f; x.spreadDb = 1.1f; x.steady = true; x.parts = { { 2.0f, 3.2f }, { 1.9f, 2.9f } }; x.forCheck = 2; return x;
    }
    bool heard[2] {};
};

struct MadeUpStudio : Studio
{
    Settings s = neutral();
    StudioLive l;
    juce::StringArray log;
    int open = 0;                                           // moves begun and not ended
    std::array<int, kControls> opened {};
    std::vector<PresetInfo> list { { "Untouched", "Everything at rest.", false }, { "Tidy take", "Rumble and room held back.", false }, { "Mine", "Yours", true } };

    StudioLive studio() override                    { return l; }
    float value (Control c) const override          { return s[(size_t) c]; }
    void beginMove (Control c) override             { ++open; ++opened[(size_t) c]; log.add (juce::String ("begin ") + kControlInfo[(size_t) c].id); }
    void setValue (Control c, float v) override     { expect (opened[(size_t) c] == 1, "a value moves outside a move"); s[(size_t) c] = v; }
    void endMove (Control c) override               { --open; --opened[(size_t) c]; log.add (juce::String ("end ") + kControlInfo[(size_t) c].id); l.canUndo = true; }
    void hearAs (Hearing h) override                { l.hearing = h; }
    void learn (bool start) override                { l.learning = start ? 0.4f : -1.0f; }
    void undoMove() override                        { log.add ("undo"); l.canRedo = true; }
    void redoMove() override                        { log.add ("redo"); }
    void chooseSide (char c) override               { l.side = c; }
    void copySide() override                        { log.add ("copy"); l.sidesDiffer = false; }
    std::vector<PresetInfo> presets() override      { return list; }
    void loadPreset (int i) override                { l.preset = list[(size_t) i].name; log.add ("preset " + juce::String (i)); }
    bool savePreset (const juce::String& n, bool replace) override { if (n == "Taken" && ! replace) return false; log.add ((replace ? "replace " : "save ") + n); return true; }

    void working()
    {
        for (const auto& [c, v] : std::vector<std::pair<Control, float>> { { cLowCut, 95.0f }, { cSmooth, 40.0f }, { cEss, 45.0f }, { cRide, 35.0f }, { cPress, 55.0f }, { cPresence, 2.5f }, { cAir, 4.0f }, { cBody, -2.0f }, { cWarm, 25.0f }, { cRoom, 45.0f }, { cWidth, 55.0f }, { cWideLow, 160.0f }, { cReverb, 30.0f }, { cEcho, 20.0f } }) s[(size_t) c] = v;
        l.learned = l.canUndo = l.canRedo = l.sidesDiffer = l.matchKnown = true;
        l.matchDb = 2.3f; l.preset = "Melodic and wide *";
        l.doing = { 0, -3.4f, -5, 2.6f, -4.2f, 0, -22, 3.8f, -7, -19 };
        l.wide = { 0.04f, 0.04f, 0.04f, 0.04f, 0.04f, 0.04f, 0.05f, 0.05f, 0.42f, 0.5f };
        for (int i = 0; i < kShapeBands; ++i) l.shape[(size_t) i] = MadeUpCoach::hump (shapeHz (i), 2100, 4, 0.7f) - MadeUpCoach::hump (shapeHz (i), 3300, 5, 0.12f) - MadeUpCoach::hump (shapeHz (i), 820, 3.4f, 0.12f) - MadeUpCoach::hump (shapeHz (i), 420, 1.6f, 0.8f);
    }
};

struct MadeUpPicker : Picker
{
    std::array<Place, kSeats> at;
    std::array<std::vector<PlugIn>, 6> list;
    Looking l;
    juce::StringArray log;
    MadeUpPicker()
    {
        list[(size_t) Role::eq] = { { "Clear EQ", "Somebody", "e1" }, { "Old Tube EQ", "Another", "e2" } };
        list[(size_t) Role::comp] = { { "Fast 76", "Somebody", "c1" }, { "Slow Opto 2", "Another", "c2" }, { "A compressor whose maker could not stop writing its name", "A maker with a long name, too", "c3" }, { "Glue", "Somebody", "c4" }, { "Bus", "Somebody", "c5" }, { "Tube 670", "Another", "c6" }, { "Clean Comp", "Another", "c7" } };
        list[(size_t) Role::ess] = { { "Sharp S", "Another", "s1" } };
        list[(size_t) Role::warm] = { { "Tape", "Another", "w1" } };
        list[(size_t) Role::wide] = { { "Side Opener", "Somebody", "o1" }, { "Double Voice", "Another", "o2" } };
    }
    void look (bool) override                                    { log.add ("look"); }
    Looking looking() override                              { return l; }
    std::vector<PlugIn> found (Role r) override             { return list[(size_t) r]; }
    Place place (int s) override                            { return at[(size_t) s]; }
    void choose (int s, const juce::String& id) override    { log.add ("choose " + juce::String (s) + " " + id); at[(size_t) s] = {}; if (id.isNotEmpty()) sits (s, id); }
    void openWindow (int s) override                        { log.add ("window " + juce::String (s)); }
    void sits (int s, const juce::String& id, Place::State state = Place::State::ready)
    {
        auto& p = at[(size_t) s];
        p.state = state; p.id = id; p.progress = 0.4f;
        for (auto& i : list[(size_t) roleOf (s)]) if (i.id == id) p.name = i.name;
        if (state != Place::State::ready) return;
        if (roleOf (s) == Role::eq) { p.helped = true; p.holds = { { "Body", "Low Shelf Gain, Low Shelf Freq" }, { "Air", "High Shelf Gain" } }; }
        else p.holds = { { kControlInfo[(size_t) (roleOf (s) == Role::comp ? cRide : roleOf (s) == Role::ess ? cEss : roleOf (s) == Role::warm ? cWarm : roleOf (s) == Role::wide ? cWidth : cReverbSize)].name, s == seatComp1 ? "Input" : "Peak Reduction" } };
    }
};

static void save (const juce::File& folder, const juce::Image& image, const juce::String& name)
{
    const auto file = folder.getChildFile (name + ".png");
    file.deleteFile();
    juce::FileOutputStream out (file);
    expect (juce::PNGImageFormat().writeImageToStream (image, out), "cannot write " + file.getFullPathName());
}

//==============================================================================
// Stands in for the window FL Studio gives us: real mouse and key events, no window on the screen, no focus taken from anyone.
struct NoWindow : juce::ComponentPeer
{
    using ComponentPeer::ComponentPeer;
    juce::RectangleList<int> dirty;
    juce::Rectangle<int> box;
    bool minimised = false;

    void* getNativeHandle() const override                              { return nullptr; }
    void setVisible (bool) override {}
    void setTitle (const juce::String&) override {}
    void setBounds (const juce::Rectangle<int>& b, bool) override       { box = b; handleMovedOrResized(); }
    juce::Rectangle<int> getBounds() const override                     { return box; }
    juce::Point<float> localToGlobal (juce::Point<float> p) override    { return p + box.getPosition().toFloat(); }
    juce::Point<float> globalToLocal (juce::Point<float> p) override    { return p - box.getPosition().toFloat(); }
    using ComponentPeer::localToGlobal;
    using ComponentPeer::globalToLocal;
    void setMinimised (bool m) override                                 { minimised = m; }
    bool isMinimised() const override                                   { return minimised; }
    bool isShowing() const override                                     { return ! minimised; }
    void setFullScreen (bool) override {}
    bool isFullScreen() const override                                  { return false; }
    void setIcon (const juce::Image&) override {}
    bool contains (juce::Point<int> p, bool) const override             { return box.withZeroOrigin().contains (p); }
    OptionalBorderSize getFrameSizeIfPresent() const override           { return {}; }
    juce::BorderSize<int> getFrameSize() const override                 { return {}; }
    bool setAlwaysOnTop (bool) override                                 { return false; }
    void toFront (bool) override {}
    void toBehind (ComponentPeer*) override {}
    bool isFocused() const override                                     { return true; }
    void grabFocus() override {}
    void repaint (const juce::Rectangle<int>& r) override               { dirty.add (r); }
    void performAnyPendingRepaintsNow() override {}
    void setAlpha (float) override {}
    juce::StringArray getAvailableRenderingEngines() override           { return { "none" }; }
    void textInputRequired (juce::Point<int>, juce::TextInputTarget&) override {}
};

struct Host : juce::Component
{
    explicit Host (MadeUpCoach& c, bool studioPage = false) : coach (c), window (c, studio, picker), view (studioPage ? *window.getChildComponent (1) : *window.getChildComponent (0))
    {
        window.show (studioPage ? Window::Page::studio : Window::Page::check);
        addAndMakeVisible (window);
        setSize (window.getWidth(), window.getHeight());
        addToDesktop (0);                                   // first the window, then showing it: the order of JUCE's VST3 wrapper
        setVisible (true);
        peer().handleFocusGain();
    }
    ~Host() override { removeFromDesktop(); }
    void resized() override { window.setBounds (getLocalBounds()); }
    juce::ComponentPeer* createNewPeer (const juce::DesktopWindowOptions&) override { return new NoWindow (*this, 0); }
    NoWindow& peer() { return *static_cast<NoWindow*> (getPeer()); }

    MadeUpCoach& coach;
    MadeUpStudio studio;
    MadeUpPicker picker;
    Window window;
    juce::Component& view;                                  // the page under test
    CoachView& check() { return dynamic_cast<CoachView&> (view); }
};

static void run (int milliseconds, bool awake = true)       // lets the window's own timer work, and on a busy PC waits until it has
{
    const auto start = juce::Time::getMillisecondCounter();
    const auto seen = MadeUpCoach::asked;
    const auto passed = [&] { return (int) (juce::Time::getMillisecondCounter() - start); };
    while (passed() < milliseconds || (awake && MadeUpCoach::asked < seen + 3 && passed() < 5000))
    {
        MSG message;
        while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&message); DispatchMessageW (&message); }
        Sleep (4);
    }
}

//==============================================================================
static juce::Component* find (juce::Component& in, const juce::String& title)
{
    for (auto* child : in.getChildren())
        if (child->isVisible() && child->getTitle() == title)
            return child;
    if (auto* window = dynamic_cast<Window*> (in.getParentComponent()))     // the tabs belong to both pages
        for (auto* child : window->getChildren())
            if (child->isVisible() && child->getTitle() == title && dynamic_cast<ui::Button*> (child) != nullptr) return child;
    return nullptr;
}

static void mouse (Host& host, juce::Point<float> at, bool down)
{
    host.peer().handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at, down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys(),
                                  0.0f, 0.0f, juce::Time::currentTimeMillis());
}

static void click (Host& host, const juce::String& title, bool corner = false)
{
    auto* c = find (host.view, title);
    expect (c != nullptr, "no control called " + title);
    if (c == nullptr) return;
    const auto at = corner ? c->getBounds().getTopLeft().toFloat().translated (13, 14) : c->getBounds().getCentre().toFloat();
    mouse (host, at, false); mouse (host, at, true); mouse (host, at, false);
    mouse (host, { 2, 2 }, false);
    run (80);
}

static void key (Host& host, const juce::KeyPress& k)       { host.peer().handleKeyPress (k); run (60); }

static bool tabTo (Host& host, const juce::String& title)
{
    for (int i = 0; i < 80; ++i)
    {
        if (auto* f = juce::Component::getCurrentlyFocusedComponent(); f != nullptr && f->getTitle() == title)
            return true;
        host.peer().handleKeyPress (juce::KeyPress (juce::KeyPress::tabKey));
    }
    expect (false, "Tab never reaches " + title);
    return false;
}

static juce::Image picture (juce::Component& c, float scale = 1.0f)
{
    return c.createComponentSnapshot (c.getLocalBounds(), false, scale, juce::SoftwareImageType()).convertedToFormat (juce::Image::RGB);
}

static bool alike (const juce::Image& a, const juce::Image& b, juce::Rectangle<int> except)
{
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (! except.contains (x, y) && a.getPixelAt (x, y) != b.getPixelAt (x, y))
                return false;
    return true;
}

// Nothing cut off, nothing outside the window, nothing on top of something else.
static void checkLayout (Host& host, const juce::String& where)
{
    std::vector<juce::Component*> seen;
    auto all = host.view.getChildren();
    for (auto* tab : host.window.getChildren()) if (dynamic_cast<ui::Button*> (tab) != nullptr) all.add (tab);
    for (auto* child : all)
    {
        if (! child->isVisible() || child->getBounds().isEmpty()) continue;
        const auto name = where + ": " + child->getTitle();
        if (auto* s = dynamic_cast<ui::Scaled*> (child))
            expect (s->fits(), name + " is cut off");
        expect (host.view.getLocalBounds().contains (child->getBounds()), name + " leaves the window");
        if (! child->isAccessible() || dynamic_cast<ui::PresetList*> (child) != nullptr) continue;      // these lie under or over others on purpose
        if (auto* curtain = dynamic_cast<ui::PickerView*> (child))
        {
            for (auto* a : curtain->getChildren())
            {
                if (! a->isVisible()) continue;
                if (auto* s = dynamic_cast<ui::Scaled*> (a)) expect (s->fits(), where + ": " + a->getTitle() + " is cut off");
                expect (curtain->getLocalBounds().contains (a->getBounds()), where + ": " + a->getTitle() + " leaves the curtain");
                for (auto* b : curtain->getChildren()) if (b > a && b->isVisible()) expect (! a->getBounds().reduced (ui::kRing).intersects (b->getBounds().reduced (ui::kRing)), where + ": " + a->getTitle() + " overlaps " + b->getTitle());
            }
            for (auto* c : host.view.getChildren()) if (c != child && c->isVisible() && c->isAccessible() && dynamic_cast<ui::PresetList*> (c) == nullptr) expect (! curtain->getBounds().intersects (c->getBounds().reduced (ui::kRing)), where + ": the curtain covers " + c->getTitle());
            continue;
        }
        seen.push_back (child);
    }
    for (size_t i = 0; i < seen.size(); ++i)
        for (size_t k = i + 1; k < seen.size(); ++k)
        {
            const auto inner = [] (juce::Component* c) { return dynamic_cast<ui::Text*> (c) ? c->getBounds() : c->getBounds().reduced (ui::kRing); };
            expect (! inner (seen[i]).intersects (inner (seen[k])), where + ": " + seen[i]->getTitle() + " overlaps " + seen[k]->getTitle());
        }
}

//==============================================================================
// The song stops: the picture may go dark, but it must not claim anything.
static void silence (Host& host);
struct State { juce::String name; std::function<void (MadeUpCoach&)> set; std::function<void (Host&)> then; int settle = 700; };

static std::vector<State> allStates()
{
    const auto inSet = [] (MadeUpCoach& c) { c.singing(); c.c.step = Step::set; c.c.round = 2; c.c.rounds = 4; c.c.canUndo = true; };
    const auto inResult = [] (MadeUpCoach& c, Result r) { c.singing(); c.c.step = Step::result; c.c.canUndo = true; c.c.result = std::move (r); };
    return {
        { "01_idle",            [] (MadeUpCoach&) {}, {} },
        { "02_no_sound",        [] (MadeUpCoach& c) { c.l.hostPlaying = true; }, {}, 4200 },
        { "02_no_voice",        [] (MadeUpCoach& c) { c.singing(); c.l.voiceHeard = c.l.singing = c.l.overKnown = false; }, {}, 9000 },
        { "03_no_beat",         [] (MadeUpCoach& c) { c.singing(); c.l.beatArrived = c.l.overKnown = false; }, {}, 4200 },
        { "03_beat_by_copy",    [] (MadeUpCoach& c) { c.singing(); c.l.beatByCopy = true; c.l.overKnown = false; }, {}, 4200 },
        { "03_beat_by_copy_faders", [] (MadeUpCoach& c) { c.singing(); c.l.beatByCopy = true; c.l.voiceFader = -3.0f; c.l.beatFader = -6.5f; c.l.wantedDb = 1.0f; }, {}, 4200 },
        { "04_listening",       [] (MadeUpCoach& c) { c.singing(); c.l.overKnown = false; }, {} },
        { "05_live",            [] (MadeUpCoach& c) { c.singing(); }, {} },
        { "05_live_wanted",     [] (MadeUpCoach& c) { c.singing(); c.addReference (true); c.l.wantedDb = -0.5f; c.l.matched = true; }, {} },
        { "05_live_raw",        [] (MadeUpCoach& c) { c.singing(); for (auto& v : c.l.voice) v -= 14.0f; c.l.voiceOverBeatDb = -16.6f; }, {} },
        { "06_live_gain",       [] (MadeUpCoach& c) { c.singing(); c.l.gainDb = 2.5f; c.l.voiceOverBeatDb = 0.2f; for (auto& v : c.l.voice) v += 6; }, {} },
        { "07_warning",         [] (MadeUpCoach& c) { c.singing(); c.l.warnings = { { Fault::noise, 31, 0 } }; }, {} },
        { "08_warnings",        [] (MadeUpCoach& c) { c.singing(); c.l.warnings = { { Fault::clipping, 12, 0 }, { Fault::hum, 28, 50 }, { Fault::voiceInBeat, 0.9f, 0 } }; }, {} },
        { "09_problem",         [] (MadeUpCoach& c) { c.singing(); c.r.problem = "This file could not be read. A WAV, MP3, FLAC, OGG or AIFF of the finished song works."; }, {} },
        { "10_reference_file",  [] (MadeUpCoach& c) { c.singing(); c.addReference (true); }, [] (Host& h) { click (h, "Reference"); } },
        { "11_reference_song",  [] (MadeUpCoach& c) { c.singing(); c.addReference (false); c.r.name = juce::String::repeatedString ("A long file name ", 12); }, [] (Host& h) { click (h, "Reference"); } },
        { "12_listen",          [] (MadeUpCoach& c) { c.singing(); c.c.step = Step::listen; c.c.sungSeconds = 6.4f; }, {} },
        { "13_listen_enough",   [] (MadeUpCoach& c) { c.singing(); c.c.step = Step::listen; c.c.sungSeconds = 14; c.c.canFinish = true; }, {} },
        { "14_set_start",       [=] (MadeUpCoach& c) { inSet (c); c.c.round = 1; c.c.canUndo = false; }, {} },
        { "15_set",             [=] (MadeUpCoach& c) { inSet (c); c.c.moved = c.c.playing = true; c.c.slider = 0.62f; }, {} },
        { "16_set_song_runs",   [=] (MadeUpCoach& c) { inSet (c); c.c.songRunning = true; c.c.slider = 1; }, {} },
        { "17_compare",         [=] (MadeUpCoach& c) { inSet (c); c.c.step = Step::compare; c.c.round = 1; c.c.rounds = 2; c.c.playing = true; }, {} },
        { "18_compare_both",    [=] (MadeUpCoach& c) { inSet (c); c.c.step = Step::compare; c.c.round = 1; c.c.rounds = 2; c.c.playing = c.c.heardBoth = true; c.c.hearing = 'B'; }, {} },
        { "19_result",          [=] (MadeUpCoach& c) { inResult (c, MadeUpCoach::steadyResult()); }, {} },
        { "20_result_range",    [=] (MadeUpCoach& c) { Result r; r.changeDb = 1.6f; r.spreadDb = 5; r.parts = { { -1.2f, 4.1f }, { -0.6f, 4.1f } }; r.forNow = 1; r.same = 1; inResult (c, r); }, {} },
        { "21_result_parts",    [=] (MadeUpCoach& c) { Result r; r.changeDb = 5.6f; r.spreadDb = 0.9f; r.steady = true; r.parts = { { 0.4f, 1.4f }, { 9.8f, 10.6f } }; r.forCheck = 1; r.same = 1; inResult (c, r); }, {} },
        { "21_result_far",      [=] (MadeUpCoach& c) { Result r; r.changeDb = 18.6f; r.spreadDb = 1.3f; r.steady = true; r.parts = { { 17.8f, 19.2f }, { 18.1f, 19.3f } }; r.forCheck = 2; inResult (c, r); }, {} },
        { "21_result_far_down", [=] (MadeUpCoach& c) { Result r; r.changeDb = -10.1f; r.spreadDb = 4.4f; r.parts = { { -12.4f, -7.9f } }; r.forCheck = 1; r.forNow = 1; inResult (c, r); }, {} },
        { "21_result_kept_mix", [=] (MadeUpCoach& c) { Result r; r.changeDb = 9.8f; r.spreadDb = 3.5f; r.parts = { { 4.5f, 11.5f }, { 11.5f, 11.5f } }; r.forNow = 2; inResult (c, r); }, {} },
        { "22_result_in_use",   [=] (MadeUpCoach& c) { auto r = MadeUpCoach::steadyResult(); r.inUse = true; inResult (c, r); }, {} },
        { "23_result_same",     [=] (MadeUpCoach& c) { Result r; r.changeDb = 0.3f; r.spreadDb = 0.8f; r.steady = true; r.parts = { { -0.1f, 0.7f } }; inResult (c, r); }, {} },
        { "24_drop",            [] (MadeUpCoach& c) { c.singing(); }, [] (Host& h) { h.check().fileDragEnter ({ "C:/x.wav" }, 5, 5); } },
        { "25_reference_busy",  [] (MadeUpCoach& c) { c.singing(); c.r.busy = true; }, {} },
        { "26_listen_no_beat",  [] (MadeUpCoach& c) { c.singing(); c.l.beatArrived = c.l.overKnown = false; c.c.step = Step::listen; }, {}, 4200 },
        { "27_listen_problem",  [] (MadeUpCoach& c) { c.singing(); c.c.step = Step::listen; c.c.sungSeconds = 16; c.c.problem = "The beat input carries the same sound as the voice. Click the gear icon, then Processing, and set the second input to the beat's track."; }, {} },
        { "28_set_problem",     [=] (MadeUpCoach& c) { inSet (c); c.c.problem = "Your DAW is not sending sound through this plug-in, so the part cannot be heard."; }, {} },
        { "29_silence",         [] (MadeUpCoach& c) { c.singing(); }, [] (Host& h) { silence (h); } },
    };
}

struct StudioState { juce::String name; std::function<void (MadeUpCoach&, MadeUpStudio&)> set; std::function<void (Host&)> then; };

static std::vector<StudioState> studioStates()
{
    return {
        { "40_studio_first",   [] (MadeUpCoach&, MadeUpStudio&) {}, {} },
        { "41_studio_rest",    [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.l.learned = true; }, {} },
        { "42_studio_working", [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); }, {} },
        { "43_studio_space",   [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); s.l.hearing = Hearing::before; }, [] (Host& h) { click (h, "Open Space", true); } },
        { "44_studio_clean",   [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); s.l.learning = 0.6f; }, [] (Host& h) { click (h, "Open Clean", true); } },
        { "45_studio_beat",    [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); s.s[cRole] = 1; }, [] (Host& h) { click (h, "Open Clean", true); } },
        { "46_studio_warning", [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); c.l.voicePeakDb = 1; s.s[cPressOn] = 0; c.l.warnings = { { Fault::clipping, 12, 0 }, { Fault::hum, 28, 50 } }; s.l.preset = juce::String::repeatedString ("A long name ", 5); }, {} },
        { "47_studio_problem", [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); s.l.problem = "The preset could not be saved in C:/Users/Somebody/Documents/VocalLens/Presets."; }, [] (Host& h) { click (h, "Open Tone", true); } },
        { "55_studio_no_beat", [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); c.l.beatArrived = c.l.overKnown = false; }, {} },
        { "56_studio_beat_heard", [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); s.s[cRole] = 1; c.l.beatByCopy = true; }, {} },
        { "57_studio_picker_own",   [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); }, [] (Host& h) { click (h, "Open Ride", true); run (700); click (h, "Runs on VocalLens: choose a plug-in"); run (600); } },
        { "58_studio_picker_two",   [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); }, [] (Host& h) { h.picker.sits (seatComp1, "c1"); h.picker.sits (seatComp2, "c2"); click (h, "Open Ride", true); run (700); click (h, "Runs on Fast 76 + Slow Opto 2: choose a plug-in"); run (600); } },
        { "59_studio_picker_eq",    [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); }, [] (Host& h) { h.picker.sits (seatEq, "e2"); h.picker.l = { true, 43, 210 }; click (h, "Open Tone", true); run (700); click (h, "Runs on Old Tube EQ: choose a plug-in"); run (600); } },
        { "60_studio_picker_learns", [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); }, [] (Host& h) { h.picker.sits (seatComp1, "c3", Place::State::learning); click (h, "Open Ride", true); run (900); click (h, "Runs on " + h.picker.at[seatComp1].name + " (learning): choose a plug-in"); run (600); } },
        { "61_studio_picker_missing", [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); }, [] (Host& h) { h.picker.sits (seatReverb, "x", Place::State::missing); h.picker.at[seatReverb].name = "Old Hall"; h.picker.at[seatReverb].problem = "This plug-in is not on this computer. VocalLens does it itself."; click (h, "Open Space", true); run (900); click (h, "Runs on Old Hall (missing): choose a plug-in"); run (600); } },
        { "62_studio_wide",       [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); }, [] (Host& h) { click (h, "Open Wide", true); run (900); } },
        { "63_studio_wide_most",  [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); s.s[cWidth] = 100; s.l.wide[8] = 0.72f; s.l.wide[9] = 0.74f; }, [] (Host& h) { click (h, "Open Wide", true); run (900); } },
        { "64_studio_wide_one",   [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); s.l.hearing = Hearing::oneSpeaker; }, [] (Host& h) { click (h, "Open Wide", true); run (900); } },
        { "65_studio_wide_folded", [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); s.s[cWidth] = -100; for (auto& w : s.l.wide) w = 0.7f; s.l.wide[8] = 0; s.l.wide[9] = 0.2f; s.l.doing[8] = -60; }, [] (Host& h) { click (h, "Open Wide", true); run (900); } },
        { "66_studio_picker_wide", [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); }, [] (Host& h) { h.picker.sits (seatWide, "o1"); click (h, "Open Wide", true); run (700); click (h, "Runs on Side Opener: choose a plug-in"); run (600); } },
        { "49_studio_louder",  [] (MadeUpCoach& c, MadeUpStudio& s) { c.singing(); s.working(); s.l.arrivesAt = s.s[cVoiceAt] + 9; }, {} },
    };
}

static void studioByHand (const juce::File& folder)
{
    MadeUpCoach coach; coach.singing();
    Host host (coach, true);
    auto& s = host.studio;
    s.l.learned = true;
    run (300);

    // Every dial: drag moves it in one step, a double-click takes it home, a wheel and the keys move it too.
    for (int c = cVoiceAt; c < kControls; ++c)
    {
        if (isSwitch (c)) continue;
        const auto& info = kControlInfo[(size_t) c];
        static const char* open[] { "Open Clean", "Open Smooth", "Open De-ess", "Open Ride", "Open Press", "Open Tone", "Open Warm", "Open Uncover", "Open Wide", "Open Space" };
        click (host, open[(int) info.module], true);
        run (700);                                          // until the knobs have swung to their seats
        const auto shown = [&host] (int which) { for (auto* child : host.view.getChildren()) if (auto* k = dynamic_cast<ui::Knob*> (child); k != nullptr && k->isVisible() && k->which == which) return k; return (ui::Knob*) nullptr; };
        if (const auto band = bandOf ((Control) c); band != c)          // the two knobs for place and steepness follow the control that was touched last
            if (auto* owner = shown (band)) { const juce::Point<float> on ((float) owner->getX() + 22, (float) owner->getBounds().getCentreY()); mouse (host, on, false); mouse (host, on, true); mouse (host, on, false); run (700); }
        auto* dial = shown (c);
        expect (dial != nullptr, juce::String ("no dial for ") + info.name);
        if (dial == nullptr) continue;
        const auto at = juce::Point<float> ((float) dial->getX() + 22, (float) dial->getBounds().getCentreY());
        s.log.clear();
        s.s[(size_t) c] = info.usual; run (60);
        const auto up = info.usual < info.high ? -40.0f : 40.0f;
        mouse (host, at, false); mouse (host, at, true); mouse (host, at.translated (0, up * 0.5f), true); mouse (host, at.translated (0, up), true); mouse (host, at.translated (0, up), false);
        run (700);
        expect (std::abs (s.s[(size_t) c] - info.usual) > 0.02f * (info.high - info.low), juce::String (info.name) + " does not follow a drag");
        expect (s.open == 0 && s.log.size() == 2, juce::String (info.name) + ": one drag must be one step, not " + s.log.joinIntoString (", "));
        dial->setValue (dial->rest, juce::dontSendNotification); s.s[(size_t) c] = info.usual;
        dial->grabKeyboardFocus();
        key (host, juce::KeyPress (info.usual < info.high ? juce::KeyPress::upKey : juce::KeyPress::downKey));
        expect (std::abs (s.s[(size_t) c] - info.usual) > 0.001f, juce::String (info.name) + " does not follow the arrows");
        key (host, juce::KeyPress (juce::KeyPress::homeKey));
        expect (std::abs (s.s[(size_t) c] - info.usual) < 0.02f, juce::String (info.name) + " does not go home");
        run (600);
        expect (s.open == 0, juce::String (info.name) + " leaves a move open");
    }

    // The points on the line.
    s.s = neutral(); run (100);
    ui::ToneLine* line = nullptr;
    for (auto* child : host.view.getChildren()) if (auto* l = dynamic_cast<ui::ToneLine*> (child)) line = l;
    for (int p = 0; p < (int) ui::ToneLine::points.size(); ++p)
    {
        click (host, p == 0 ? "Open Clean" : p == 4 ? "Open De-ess" : "Open Tone", true); run (700);
        const auto from = line->placeOf (p) + line->getPosition().toFloat(), to = from + (p == 0 ? juce::Point<float> (140, 0) : p == 4 ? juce::Point<float> (60, 0) : juce::Point<float> (0, -40));
        mouse (host, from, false); mouse (host, from, true); mouse (host, from + (to - from) * 0.5f, true); mouse (host, to, true); mouse (host, to, false); run (80);
        const auto c = ui::ToneLine::points[(size_t) p];
        expect (p == 0 ? s.s[(size_t) c] > 60 : p == 4 ? s.s[(size_t) c] > 6000 : s.s[(size_t) c] > 3, juce::String (kControlInfo[(size_t) c].name) + " cannot be dragged on the line: " + juce::String (s.s[(size_t) c]));
        expect (s.open == 0, "the line leaves a move open");
        const auto shape = shapeOf (c);
        if (shape.steep == kControls) continue;
        const auto point = [&] { return line->placeOf (p) + line->getPosition().toFloat(); };
        if (shape.hz != c)
        {
            const auto was = s.s;
            const auto at = point();
            mouse (host, at, false); mouse (host, at, true); mouse (host, at.translated (-30, 1), true); mouse (host, at.translated (-60, 2), true); mouse (host, at.translated (-60, 2), false); run (80);
            expect (s.s[shape.hz] < was[shape.hz] * 0.8f && juce::exactlyEqual (s.s[(size_t) c], was[(size_t) c]), juce::String (kControlInfo[(size_t) c].name) + ": sideways must move the frequency and nothing else");
            expect ([&] { for (auto* child : host.view.getChildren()) if (auto* k = dynamic_cast<ui::Knob*> (child); k != nullptr && k->isVisible() && k->which == shape.hz) return true; return false; }(), "its frequency knob does not show");
        }
        const auto was = s.s[shape.steep];
        const auto at = point();
        juce::MouseWheelDetails up {}; up.deltaY = 0.24f;
        host.peer().handleMouseWheel (juce::MouseInputSource::InputSourceType::mouse, at, juce::Time::currentTimeMillis(), up); run (80);
        expect (s.s[shape.steep] > was * 1.1f, juce::String (kControlInfo[(size_t) c].name) + ": the wheel does not make it steeper");
        run (600);
        expect (s.open == 0, "the wheel leaves a move open");
        save (folder, picture (host.window), "67_studio_point_" + juce::String (p));
        for (int i = 0; i < 2; ++i) { mouse (host, at, true); mouse (host, at, false); } run (80);
        expect (juce::exactlyEqual (s.s[(size_t) c], kControlInfo[(size_t) c].usual) && juce::exactlyEqual (s.s[shape.hz], kControlInfo[(size_t) shape.hz].usual) && juce::exactlyEqual (s.s[shape.steep], kControlInfo[(size_t) shape.steep].usual) && s.open == 0,
                juce::String (kControlInfo[(size_t) c].name) + ": a double-click does not bring everything back");
    }

    click (host, "Press on", true);         expect (s.s[cPressOn] < 0.5f, "a module cannot be switched off");
    click (host, "Press on", true);         expect (s.s[cPressOn] > 0.5f, "or on again");
    click (host, "Undo");                   expect (s.log[s.log.size() - 1] == "undo", "undo");
    click (host, "Redo");                   expect (s.log[s.log.size() - 1] == "redo", "redo");
    click (host, "Settings B");             expect (s.l.side == 'B', "B");
    s.l.sidesDiffer = true; run (80);
    click (host, "Copy to A");              expect (s.log[s.log.size() - 1] == "copy", "copy");
    click (host, "Hear the voice before");  expect (s.l.hearing == Hearing::before, "before");
    click (host, "Hear only the change");   expect (s.l.hearing == Hearing::change, "change");
    click (host, "Hear only the change");   expect (s.l.hearing == Hearing::result, "a second press goes back");
    click (host, "Hear it on one speaker"); expect (s.l.hearing == Hearing::oneSpeaker, "one speaker");
    click (host, "Hear it on one speaker"); expect (s.l.hearing == Hearing::result, "one speaker, back");
    click (host, "Next preset");            expect (s.l.preset == "Tidy take", "next preset");
    click (host, "Previous preset"); click (host, "Previous preset"); expect (s.l.preset == "Mine", "presets go round");
    click (host, "Preset: Mine");
    auto* presets = dynamic_cast<ui::PresetList*> (find (host.view, "Presets"));
    expect (presets != nullptr, "the presets do not open");
    if (presets != nullptr)
    {
        run (700);
        save (folder, picture (host.window), "50_studio_presets");
        const auto row = presets->getRowPosition (1, true).getCentre().toFloat() + presets->getPosition().toFloat();
        mouse (host, row, false); mouse (host, row, true); mouse (host, row, false); run (100);
        expect (s.l.preset == "Tidy take" && ! presets->isVisible(), "a preset cannot be picked from the list");
        click (host, "Preset: Tidy take"); mouse (host, { 600, 500 }, true); mouse (host, { 600, 500 }, false); run (100);
        expect (! presets->isVisible(), "a press beside the list leaves it open");
        click (host, "Preset: Tidy take"); key (host, juce::KeyPress (juce::KeyPress::endKey)); key (host, juce::KeyPress (juce::KeyPress::returnKey));
        auto* name = dynamic_cast<juce::TextEditor*> (find (host.view, "Name for these settings"));
        expect (name != nullptr, "settings cannot be saved from the list");
        if (name != nullptr)
        {
            name->setText ("Taken"); key (host, juce::KeyPress (juce::KeyPress::returnKey)); run (100);
            save (folder, picture (host.window), "50_studio_replace");
            expect (name->isVisible() && ! s.log.contains ("replace Taken"), "a preset of the same name is replaced without a question");
            key (host, juce::KeyPress (juce::KeyPress::returnKey)); expect (s.log[s.log.size() - 1] == "replace Taken" && ! name->isVisible(), "Enter does not answer the question");
            click (host, "Preset: Tidy take"); key (host, juce::KeyPress (juce::KeyPress::endKey)); key (host, juce::KeyPress (juce::KeyPress::returnKey));
        }
        if (name != nullptr) { name->setText ("My voice"); key (host, juce::KeyPress (juce::KeyPress::returnKey)); expect (s.log[s.log.size() - 1] == "save My voice" && ! name->isVisible(), "saving a preset"); }
    }

    // The big figure: drag it like the knob, press it to type.
    s.l.preset = "Mine"; s.s = neutral(); click (host, "Open Press", true); run (700);
    const juce::Point<float> figure ((float) host.view.getWidth() * 0.09f, (float) host.view.getHeight() * 0.22f);
    mouse (host, figure, false); mouse (host, figure, true); mouse (host, figure.translated (0, -30), true); mouse (host, figure.translated (0, -60), true); mouse (host, figure.translated (0, -60), false); run (700);
    expect (s.s[cPress] > 10 && s.open == 0, "the big figure does not follow a drag");
    mouse (host, figure, false); mouse (host, figure, true); mouse (host, figure, false); run (100);
    auto* entry = dynamic_cast<juce::TextEditor*> (find (host.view, "Type a value for Press"));
    expect (entry != nullptr, "no value can be typed");
    if (entry != nullptr) { entry->setText ("42 %"); save (folder, picture (host.window), "51_studio_typing"); key (host, juce::KeyPress (juce::KeyPress::returnKey)); expect (std::abs (s.s[cPress] - 42) < 0.01f && s.open == 0, "a typed value is not taken: " + juce::String (s.s[cPress])); }
    key (host, juce::KeyPress ('9', {}, '9')); run (700);
    expect (find (host.view, "Width") != nullptr, "the number keys do not open the tools");
    key (host, juce::KeyPress ('0', {}, '0')); run (700);
    expect (find (host.view, "Reverb") != nullptr, "0 does not open the tenth");

    click (host, "Learn again");            expect (s.l.learning >= 0, "learn");
    click (host, "Stop listening");         expect (s.l.learning < 0, "stop learning");
    const auto saysLouder = [&] (float more)
    {
        s.l.arrivesAt = s.s[cVoiceAt] + more; host.view.grabKeyboardFocus(); mouse (host, { 4, 4 }, false); run (150);
        for (auto* child : host.view.getChildren()) if (auto* t = dynamic_cast<ui::Text*> (child); t != nullptr && t->isVisible() && t->getTitle().contains ("dB louder than what VocalLens learned")) return true;
        return false;
    };
    expect (saysLouder (9), "a voice 9 dB louder than learned: nothing says so");
    expect (! saysLouder (3), "3 dB is ordinary singing, no hint");
    s.l.arrivesAt = -100;
    click (host, "Open Clean", true); click (host, "On the beat"); expect (s.s[cRole] > 0.5f, "on the beat");
    run (100);
    for (auto* child : host.view.getChildren()) if (auto* k = dynamic_cast<ui::Knob*> (child); k != nullptr && k->which == cPress) expect (! k->isEnabled(), "Press works on the beat");
    click (host, "On the voice");           expect (s.s[cRole] < 0.5f, "on the voice");
    coach.l.warnings = { { Fault::hum, 28, 50 } }; run (100);
    click (host, "See: " + ui::sayWarning (coach.l.warnings[0]).headline);  expect (&host.window.shown() != &host.view, "a warning does not lead to its page");
    host.window.show (Window::Page::studio); run (100);
    click (host, "Check");                  expect (&host.window.shown() != &host.view, "no way to the other page");
    coach.c.step = Step::listen; run (200);
    expect (find (host.view, "Studio") == nullptr, "a running check can be left by the tab");
    coach.c.step = Step::live; run (200);
    click (host, "Studio");                 expect (&host.window.shown() == &host.view, "no way back");

    host.window.grabKeyboardFocus();
    for (const auto* title : { "Preset: Mine", "Undo", "Open Warm", "Warm on", "Level", "Hear the result" }) host.view.grabKeyboardFocus(), tabTo (host, title);
    click (host, "Open Press", true); run (700);
    if (tabTo (host, "Press"))
    {
        run (300);
        const auto file = folder.getChildFile ("48_studio_focus.png"); file.deleteFile();
        juce::FileOutputStream out (file); juce::PNGImageFormat().writeImageToStream (picture (host.window), out);
    }
    std::cout << "studio by hand: done" << std::endl;
}

// Any tool, any of the user's own plug-ins: by mouse, by search, by keys.
static void pickerByHand()
{
    MadeUpCoach coach; coach.singing();
    Host host (coach, true);
    host.studio.s[cRide] = 35;                              // at 0% it says that nothing is heard yet
    auto& p = host.picker;
    auto& log = p.log;
    const auto last = [&] { return log[log.size() - 1]; };
    const auto curtain = [&] () -> ui::PickerView* { for (auto* c : host.view.getChildren()) if (auto* v = dynamic_cast<ui::PickerView*> (c); v != nullptr && v->isVisible()) return v; return nullptr; };
    const auto press = [&] (const juce::String& title) { auto* c = curtain() != nullptr ? find (*curtain(), title) : nullptr; expect (c != nullptr, "the curtain has no " + title); if (c == nullptr) return; const auto at = host.view.getLocalPoint (c, c->getLocalBounds().getCentre()).toFloat(); mouse (host, at, false); mouse (host, at, true); mouse (host, at, false); run (300); };
    const auto row = [&] (int n) { auto* l = dynamic_cast<juce::ListBox*> (find (*curtain(), "Your plug-ins")); const auto at = host.view.getLocalPoint (l, l->getRowPosition (n, true).getCentre()).toFloat(); mouse (host, at, false); mouse (host, at, true); mouse (host, at, false); run (300); };
    run (300);
    expect (find (host.view, "Runs on VocalLens: choose a plug-in") == nullptr, "Press has nobody to stand in for it, and yet it offers to choose");
    click (host, "Open Ride", true); run (900);
    click (host, "Runs on VocalLens: choose a plug-in"); run (600);
    expect (curtain() != nullptr && last() == "look", "the plug-ins do not open, or nobody looks for them");
    if (curtain() == nullptr) return;
    row (1);                                                expect (last() == "choose 2 c1", "the first compressor is not chosen: " + last());
    press ("Second compressor: No second one"); row (2);    expect (last() == "choose 3 c2", "the second compressor is not chosen: " + last());
    expect (find (*curtain(), "Second compressor: Slow Opto 2") != nullptr, "the second one is not named");
    expect (find (host.view, "Runs on Fast 76 + Slow Opto 2: choose a plug-in") != nullptr, "the tool does not say what it runs on");
    bool mapped = false;
    for (auto* c : curtain()->getChildren()) mapped = mapped || c->getTitle().startsWith ("Ride is mapped to Fast 76 + Slow Opto 2.");
    expect (mapped, "nothing says what Ride is mapped to");
    press ("Open its own window");                          expect (last() == "window 3", "its own window does not open");
    auto* dial = [&] () -> ui::Knob* { for (auto* c : host.view.getChildren()) if (auto* k = dynamic_cast<ui::Knob*> (c); k != nullptr && k->which == cRide) return k; return nullptr; }();
    const auto at = dial->getBounds().getCentre().toFloat();
    mouse (host, at, false); mouse (host, at, true); mouse (host, at.translated (0, -30), true); mouse (host, at.translated (0, -60), true); mouse (host, at.translated (0, -60), false); run (700);
    expect (host.studio.s[cRide] > 10 && curtain() != nullptr, "Ride cannot be turned while its plug-ins are being chosen");
    press ("Close the plug-ins"); run (900);                expect (curtain() == nullptr, "it does not close");

    // The same by keys. Letters search, arrows walk, Enter takes, Escape leaves
    click (host, "Runs on Fast 76 + Slow Opto 2: choose a plug-in"); run (600);
    for (const auto c : { 't', 'u', 'b', 'e', ' ', '6' }) key (host, juce::KeyPress ((int) (c == ' ' ? juce::KeyPress::spaceKey : c), {}, (juce::juce_wchar) c));
    run (200); key (host, juce::KeyPress (juce::KeyPress::returnKey)); run (200);
    expect (last() == "choose 2 c6", "typing and Enter does not choose: " + last());
    // A second search starts afresh, and hyphens don't matter
    for (const auto c : { 'f', 'a', 's', 't', '7', '6' }) key (host, juce::KeyPress ((int) c, {}, (juce::juce_wchar) c));
    run (200); key (host, juce::KeyPress (juce::KeyPress::returnKey)); run (200);
    expect (last() == "choose 2 c1", "a second search does not start afresh: " + last());
    for (const auto c : { 'z', 'z', 'z' }) key (host, juce::KeyPress ((int) c, {}, (juce::juce_wchar) c));
    run (400);
    bool told = false;
    for (auto* c : curtain()->getChildren()) told = told || c->getTitle() == "Nothing with this name";
    expect (told, "an empty list says nothing");
    key (host, juce::KeyPress (juce::KeyPress::escapeKey)); run (100);
    expect (curtain() != nullptr, "Escape closes before the search is empty");
    key (host, juce::KeyPress (juce::KeyPress::upKey)); key (host, juce::KeyPress (juce::KeyPress::homeKey)); run (100);
    key (host, juce::KeyPress (juce::KeyPress::escapeKey)); run (900);
    expect (curtain() == nullptr, "Escape does not close it");
    click (host, "Open Warm", true); run (900); click (host, "Runs on VocalLens: choose a plug-in"); run (600);
    click (host, "Open Space", true); run (900);            expect (curtain() != nullptr && find (*curtain(), "Chosen: VocalLens itself") != nullptr, "it does not go along to the next tool");
    click (host, "Open Uncover", true); run (900);          expect (curtain() == nullptr, "it stays open over a tool that has no use for it");
    run (8000); host.peer().dirty.clear(); run (1000);
    std::cout << "picker by hand: done" << std::endl;
}

static void studioRests()
{
    MadeUpCoach coach; coach.singing();
    Host host (coach, true);
    host.studio.working();
    run (9000);                                             // the stripes carry the last three seconds
    host.peer().dirty.clear();
    run (1000);
    expect (host.peer().dirty.isEmpty(), "Studio draws although nothing changes: " + host.peer().dirty.getBounds().toString());
}

//==============================================================================
static void mouseOnly()
{
    MadeUpCoach coach; coach.singing();
    Host host (coach);
    run (200);
    const auto last = [&] { return coach.log[coach.log.size() - 1]; };

    click (host, "Start the ear check");        expect (coach.c.step == Step::listen, "start does not listen");
    click (host, "Continue");                   expect (coach.c.step == Step::listen, "continue works before enough was heard");
    coach.c.sungSeconds = 12; coach.c.canFinish = true; run (80);
    click (host, "Continue");                   expect (coach.c.step == Step::set, "continue does not go on");
    click (host, "Sounds right");               expect (coach.c.round == 1, "sounds right works before a move");

    auto* ear = find (host.view, "How loud the voice is");
    for (int round = 1; round <= 4; ++round)
    {
        const auto box = ear->getBounds().toFloat();
        const auto from = juce::Point<float> (box.getX() + 60, box.getCentreY()), to = juce::Point<float> (box.getX() + box.getWidth() * 0.6f, box.getCentreY());
        mouse (host, from, false); mouse (host, from, true); mouse (host, from.translated (60, 0), true); mouse (host, to, true); mouse (host, to, false); run (80);
        expect (coach.c.moved && std::abs (coach.c.slider - 0.6f) < 0.08f, "dragging lands at " + juce::String (coach.c.slider));
        expect (coach.c.playing, "dragging does not start the sound");
        if (round == 1) { click (host, "Stop"); expect (! coach.c.playing, "stop does not stop"); click (host, "Play"); expect (coach.c.playing, "play does not play"); }
        if (round == 2) { click (host, "Back"); expect (last() == "undo" && coach.c.round == 1, "back does not go back"); coach.c.round = 2; }
        click (host, "Sounds right");
    }
    expect (coach.c.step == Step::compare, "four settings do not lead to the comparison");
    click (host, "Prefer A");                 expect (coach.c.round == 1, "an answer counts before both were heard");
    click (host, "A");                          expect (coach.c.playing && coach.c.hearing == 'A', "A does not play A");
    click (host, "Prefer B");                 expect (coach.c.round == 1, "an answer counts after only one was heard");
    click (host, "B");                          expect (coach.c.hearing == 'B', "B does not play B");
    click (host, "B");                          expect (! coach.c.playing, "a second press on B does not stop it");
    click (host, "Prefer B");                 expect (last() == "answer B" && coach.c.round == 2, "B is not answered");
    click (host, "A"); click (host, "B"); click (host, "No difference");
    expect (last() == "answer =" && coach.c.step == Step::result, "no difference is not answered");
    click (host, "Skip this tip");              expect (find (host.view, "Now play it all") == nullptr, "a tip cannot be skipped");
    click (host, "Use this level");             expect (coach.c.result.inUse && coach.l.gainDb > 2, "use does not use");
    click (host, "Undo");                       expect (! coach.c.result.inUse, "undo does not take it off");
    click (host, "Use this level"); click (host, "Done");   expect (coach.c.step == Step::live, "done does not go home");
    coach.l.gainDb = 0; coach.want (1); run (300);
    click (host, "Match: move the voice to the level you want");  expect (last() == "match" && std::abs (coach.l.voiceOverBeatDb - 1) < 0.01f, "Match does not match");
    run (300); click (host, "Undo Match");      expect (last() == "unmatch", "Match cannot be taken back");
    if (auto* f = dynamic_cast<juce::TextEditor*> (find (host.view, "Your voice's fader in your DAW, in dB")); f != nullptr) { f->grabKeyboardFocus(); f->setText ("-4,5"); key (host, juce::KeyPress (juce::KeyPress::returnKey)); expect (coach.l.voiceFader && std::abs (*coach.l.voiceFader + 4.5f) < 0.01f, "a typed fader is not taken"); }
    else expect (false, "no place to type the fader");
    coach.l.gainDb = 2.5f; run (80);
    click (host, "Reset the voice level");      expect (last() == "gain 0.0", "reset does not reset");
    click (host, "Start the ear check"); click (host, "Leave the check");       expect (coach.c.step == Step::live, "leave does not leave");
    coach.c.step = Step::result; coach.c.result = MadeUpCoach::steadyResult(); run (80);
    click (host, "Check again");                expect (coach.c.step == Step::listen, "check again does not listen");
    coach.c.step = Step::result; coach.c.result = MadeUpCoach::steadyResult(); run (80);
    click (host, "Keep my mix");                expect (coach.c.step == Step::live && coach.log[coach.log.size() - 2] == "take off", "keep my mix does not keep it");

    const juce::StringArray song ("C:/somewhere/Finished song.mp3"), text ("C:/somewhere/notes.txt");
    expect (host.check().isInterestedInFileDrag (song) && ! host.check().isInterestedInFileDrag (text), "the wrong files may be dropped");
    host.check().filesDropped (song, 10, 10); run (80);
    expect (last() == "load Finished song.mp3", "a dropped song is not loaded");
    click (host, "Reference"); click (host, "Remove");      expect (last() == "clear" && find (host.view, "Add a reference") != nullptr, "remove does not remove");
    coach.l.warnings = { { Fault::hum, 28, 50 }, { Fault::voiceInBeat, 1, 0 } }; run (80);
    click (host, "Next");                       expect (find (host.view, "This voice is already in the beat.") != nullptr, "next shows no other warning");
    coach.l.warnings.clear(); coach.c.problem = "Not enough singing was heard."; run (80);
    click (host, "Dismiss");                    expect (find (host.view, "Not enough singing was heard.") == nullptr, "dismiss does not dismiss");
    std::cout << "mouse only: " << coach.log.size() << " calls to the Coach" << std::endl;
}

static void keysOnly (const juce::File& folder)
{
    MadeUpCoach coach; coach.singing();
    Host host (coach);
    run (200);
    const juce::KeyPress enter (juce::KeyPress::returnKey), space (juce::KeyPress::spaceKey);
    const auto shot = [&] (const char* name)
    {
        run (500);
        const auto file = folder.getChildFile (name);
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (picture (host.view), out);
    };

    host.view.grabKeyboardFocus();
    if (tabTo (host, "Voice level"))            { key (host, juce::KeyPress (juce::KeyPress::rightKey)); expect (std::abs (coach.l.gainDb - 0.5f) < 0.01f, "right arrow gives a gain of " + juce::String (coach.l.gainDb)); }
    if (tabTo (host, "Reset the voice level"))  { key (host, enter); expect (std::abs (coach.l.gainDb) < 0.01f, "reset by key"); }
    host.view.grabKeyboardFocus();
    if (tabTo (host, "Start the ear check"))    { shot ("30_focus_start.png"); key (host, enter); }
    expect (coach.c.step == Step::listen, "start by key");
    coach.c.sungSeconds = 12; coach.c.canFinish = true; run (80);
    if (tabTo (host, "Continue")) key (host, space);
    expect (coach.c.step == Step::set, "continue by key");

    const auto focused = [] (const char* title) { auto* f = juce::Component::getCurrentlyFocusedComponent(); return f != nullptr && f->getTitle() == title; };
    expect (focused ("How loud the voice is"), "the slider has no focus when a setting starts");
    for (int round = 1; round <= 4; ++round)
    {
        const auto before = coach.c.slider;
        key (host, juce::KeyPress (juce::KeyPress::rightKey));
        if (before < 0.97f) expect (std::abs (coach.c.slider - before - 1.0f / 48.0f) < 0.002f, "one arrow press moves by " + juce::String (coach.c.slider - before, 4));
        key (host, juce::KeyPress (juce::KeyPress::pageUpKey));
        key (host, space); expect (! coach.c.playing, "space does not stop");
        key (host, space); expect (coach.c.playing, "space does not play again");
        if (round == 1) shot ("31_focus_slider.png");
        key (host, enter);
    }
    expect (coach.c.step == Step::compare, "four settings by key");
    for (int round = 1; round <= 2; ++round)
    {
        key (host, juce::KeyPress ('a', {}, 'a')); expect (coach.c.hearing == 'A' && coach.c.playing, "key A");
        key (host, juce::KeyPress ('b', {}, 'b')); expect (coach.c.hearing == 'B', "key B");
        if (tabTo (host, round == 1 ? "Prefer A" : "No difference"))
        {
            if (round == 1) shot ("32_focus_answer.png");
            key (host, enter);
        }
    }
    expect (coach.c.step == Step::result, "answers by key");
    if (tabTo (host, "Use this level")) key (host, enter);
    expect (coach.c.result.inUse, "use by key");
    if (tabTo (host, "Done")) key (host, enter);
    expect (coach.c.step == Step::live, "done by key");
    std::cout << "keys only: " << coach.log.size() << " calls to the Coach" << std::endl;
}

// While a level is being set, neither the position nor the song may change anything but the handle.
static void givesNothingAway()
{
    MadeUpCoach coach; coach.singing();
    Host host (coach);
    run (300);
    coach.c.step = Step::set; coach.c.rounds = 4; coach.c.round = 1; coach.c.playing = coach.c.moved = true; coach.c.slider = 0.2f;
    run (1200);
    const auto before = picture (host.view);
    auto* ear = find (host.view, "How loud the voice is");
    coach.c.slider = 0.9f; coach.l.gainDb = 9; coach.l.voiceOverBeatDb = 7;
    for (auto& v : coach.l.voice) v += 12;
    for (auto& b : coach.l.beat) b -= 12;
    coach.moving = true;
    run (600);
    expect (alike (before, picture (host.view), ear->getBounds()), "the picture tells where the slider is");

    // Inside the control only the handle may differ: put it over the same place and both pictures must be one.
    coach.c.slider = 0.2f; run (100);
    expect (alike (before, picture (host.view), {}), "the control looks different at the same position");
    if (auto* handler = ear->getAccessibilityHandler())
        expect (! handler->getValueInterface()->getCurrentValueAsString().contains ("dB"), "the slider reads out a level");
}

static void restsWhenStill()
{
    MadeUpCoach coach; coach.singing();
    Host host (coach);
    run (9000);                                             // the stripes carry the last three seconds
    host.peer().dirty.clear();
    run (1000);
    expect (host.peer().dirty.isEmpty(), "something is drawn although nothing changes: " + host.peer().dirty.getBounds().toString());

    coach.moving = true; run (500);
    expect (! host.peer().dirty.isEmpty(), "a moving song moves nothing");

    host.peer().dirty.clear(); host.peer().minimised = true; coach.asked = 0;
    run (500, false);
    expect (coach.asked == 0 && host.peer().dirty.isEmpty(), "a minimised window still works");
    host.peer().minimised = false; host.setVisible (false); coach.asked = 0;
    run (500, false);
    expect (coach.asked == 0, "a hidden window still asks the Coach");
}

// Windows set to show no animations: at most ten pictures a second, and a new screen is there at once instead of fading in.
static void keepsCalm()
{
    ui::pretendCalm = true;
    {
        MadeUpCoach coach; coach.singing(); coach.moving = true;
        Host host (coach);
        run (300);
        const auto before = coach.asked, start = (int) juce::Time::getMillisecondCounter();
        run (2000);
        const auto perSecond = 1000.0 * (coach.asked - before) / ((int) juce::Time::getMillisecondCounter() - start);
        expect (perSecond < 11.5, "reduced motion still draws " + juce::String (perSecond, 1) + " times a second");
        coach.moving = false; coach.c.step = Step::set; coach.c.rounds = 4; coach.c.round = 1;
        run (260);
        const auto first = picture (host.view);
        run (900);
        expect (alike (first, picture (host.view), {}), "reduced motion still fades");
    }
    ui::pretendCalm = false;
}

static void silence (Host& host)
{
    auto& l = host.coach.l;
    l = {};
    run (900);
    expect (find (host.view, "Play your song.") != nullptr, "silence is described as something heard");
}

// What this thread itself worked. Windows counts in steps of 15.6 ms, so only sums over many pictures mean something.
static double cpuMs()
{
    FILETIME a, b, kernel, user;
    GetThreadTimes (GetCurrentThread(), &a, &b, &kernel, &user);
    return (double) (((juce::int64) kernel.dwHighDateTime << 32) + kernel.dwLowDateTime + ((juce::int64) user.dwHighDateTime << 32) + user.dwLowDateTime) / 10000.0;
}

// The sentence about two parts names the right part, whichever way both have to go.
static void namesTheRightPart()
{
    const auto says = [] (float first, float second)
    {
        Result r; r.steady = true; r.changeDb = (first + second) * 0.5f; r.spreadDb = 0; r.parts = { { first, first }, { second, second } };
        const auto text = ui::sayResult (r).detail;
        return text.fromFirstOccurrenceOf ("needs turning ", false, false).upToFirstOccurrenceOf (" part than", false, false);
    };
    expect (says (1, 10) == "up more in the second",    "parts: up, second");
    expect (says (10, 1) == "up more in the first",     "parts: up, first");
    expect (says (-1, -9) == "down more in the second", "parts: down, second");
    expect (says (-9, -1) == "down more in the first",  "parts: down, first");
    expect (says (4, 5).isEmpty(),                      "parts: one decibel is no difference");
    expect (says (4, -2).startsWith ("up in the first part and down in the second"),  "parts: opposite ways, first up");
    expect (says (-2, 4).startsWith ("up in the second part and down in the first"),  "parts: opposite ways, second up");
    expect (says (4, -0.2f) == "up more in the first",  "parts: a hair below now is not down");

    Result kept; kept.changeDb = 9.8f; kept.spreadDb = 3.5f; kept.parts = { { 4.5f, 11.5f }, { 11.5f, 11.5f } }; kept.forNow = 2;
    expect (ui::sayResult (kept).headline == "You preferred your mix as it is." && ui::sayResult (kept).detail.contains ("up to"), "the blind answers lead when both chose the mix");
    expect (ui::cardFor (kept).title == "Leaving it is a choice", "the mix was kept, and the card says something else");
}

// Direct2D is what the plug-in's window uses; an image can be painted with it too, without showing anything on the screen.
static void timing()
{
    for (const auto size : { juce::Point<int> (1120, 700), juce::Point<int> (2000, 1250) })
        for (const bool direct2D : { true, false })
        {
            MadeUpCoach coach; coach.singing(); coach.moving = true;
            Host host (coach, true);
            host.studio.working();
            host.setSize (size.x, size.y);
            run (400);
            auto* shown = &host.view;
            juce::Image target (direct2D ? juce::NativeImageType().create (juce::Image::ARGB, shown->getWidth(), shown->getHeight(), true)
                                         : juce::SoftwareImageType().create (juce::Image::ARGB, shown->getWidth(), shown->getHeight(), true));
            std::vector<double> whole, drawing;
            double cpu = 0;
            for (int i = 0; i < 90; ++i)
            {
                run (34);
                const auto started = juce::Time::getMillisecondCounterHiRes(), cpuBefore = cpuMs();
                {
                    juce::Graphics g (target);
                    shown->paintEntireComponent (g, true);
                    drawing.push_back (juce::Time::getMillisecondCounterHiRes() - started);
                }
                cpu += cpuMs() - cpuBefore;
                whole.push_back (juce::Time::getMillisecondCounterHiRes() - started);
            }
            const auto middle = [] (std::vector<double>& v) { std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
            const auto usual = middle (whole), work = cpu / (double) whole.size();
            std::cout << (direct2D ? "Direct2D" : "software") << " at " << size.x << "x" << size.y << ": " << juce::String (usual, 1) << " ms a picture (fastest " << juce::String (whole.front(), 1)
                      << ", slowest " << juce::String (whole.back(), 1) << "), own work " << juce::String (work, 1) << ", of the picture " << juce::String (middle (drawing), 1) << " before it is handed to the graphics card" << std::endl;
            // The limit is on this thread's own work, because the clock also counts whatever else the PC does, and on Direct2D, because the plug-in uses it.
            expect (! direct2D || work < 33.0, "a picture takes longer than a thirtieth of a second");
        }
}

// Ink on every stripe and the pale stripe on ink: 4.5:1. The line of the voice under itself: 3:1.
static void readable()
{
    const auto light = [] (juce::Colour c)
    {
        const auto part = [] (float v) { return v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * part (c.getFloatRed()) + 0.7152f * part (c.getFloatGreen()) + 0.0722f * part (c.getFloatBlue());
    };
    const auto contrast = [&] (juce::Colour a, juce::Colour b) { const auto x = light (a), y = light (b); return (juce::jmax (x, y) + 0.05f) / (juce::jmin (x, y) + 0.05f); };
    for (int w = 0; w < ui::kWorlds; ++w)
    {
        const auto& k = ui::skinOf (w);
        for (const auto& stripe : k.stripe) expect (contrast (k.ink, stripe) >= 4.5f, "world " + juce::String (w) + ": ink on a stripe has " + juce::String (contrast (k.ink, stripe), 2));
        expect (contrast (k.change, k.paper()) >= 3, "world " + juce::String (w) + ": the line has " + juce::String (contrast (k.change, k.paper()), 2));
    }
}

//==============================================================================
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2) { std::cout << "Snapshots.exe <output folder> [only the states whose name contains this]" << std::endl; return 2; }
    const juce::File folder (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (juce::CharPointer_UTF8 (argv[1]))));
    folder.createDirectory();
    const juce::String only (argc > 2 ? argv[2] : "");


    for (const auto& state : allStates())
    {
        if (only.isNotEmpty() && ! state.name.contains (only)) continue;
        MadeUpCoach coach;
        state.set (coach);
        const auto wanted = coach.c;                        // a check starts from the live window, as in real life
        Host host (coach);
        if (wanted.step != Step::live) { coach.c = {}; run (500); coach.c = wanted; }
        run (state.settle);
        if (state.then) { state.then (host); run (500); }
        for (const auto size : { juce::Point<int> (1040, 650), juce::Point<int> (1120, 700), juce::Point<int> (1600, 1000), juce::Point<int> (2000, 1250), juce::Point<int> (1500, 650), juce::Point<int> (1040, 1000) })
        {
            host.setSize (size.x, size.y);
            run (60);
            const auto at = "_" + juce::String (size.x) + "x" + juce::String (size.y);
            checkLayout (host, state.name + at);
            save (folder, picture (host.window), state.name + at);
        }
    }

    for (const auto& state : studioStates())
    {
        if (only.isNotEmpty() && ! state.name.contains (only)) continue;
        MadeUpCoach coach;
        Host host (coach, true);
        state.set (coach, host.studio);
        run (700);
        if (state.then) { state.then (host); run (300); }
        for (const auto size : { juce::Point<int> (1040, 650), juce::Point<int> (1120, 700), juce::Point<int> (1600, 1000), juce::Point<int> (2000, 1250), juce::Point<int> (1500, 650), juce::Point<int> (1040, 1000) })
        {
            host.setSize (size.x, size.y);
            run (60);
            const auto at = "_" + juce::String (size.x) + "x" + juce::String (size.y);
            checkLayout (host, state.name + at);
            save (folder, picture (host.window), state.name + at);
        }
    }

    readable();
    const auto part = [&only] (const char* n, const std::function<void()>& body) { if (only.isEmpty() || juce::String (n).contains (only)) body(); };
    part ("studio by hand", [&] { studioByHand (folder); });
    part ("picker by hand", [] { pickerByHand(); });
    part ("studio rests",   [] { studioRests(); });
    part ("mouse only",     [] { mouseOnly(); });
    part ("keys only",      [&] { keysOnly (folder); });
    part ("nothing away",   [] { givesNothingAway(); namesTheRightPart(); });
    part ("rests",          [] { restsWhenStill(); });
    part ("calm",           [] { keepsCalm(); });
    part ("timing",         [] { timing(); });                    // on its own: it measures this PC
    std::cout << (failures == 0 ? juce::String ("window: all checks passed") : "window: " + juce::String (failures) + " checks FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
