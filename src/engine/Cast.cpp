#include "Cast.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace vl
{
namespace
{
constexpr float kLevel = -20;                                   // LUFS every guest gets its voice at, however loud it comes in: what was learned stays true
constexpr int   kSlide = 64;                                    // while a control moves, a guest works in pieces this small
constexpr int   kMostLate = 48000;
float gainOf (float db) noexcept        { return std::pow (10.0f, db * 0.05f); }
float ease (float x) noexcept           { x = juce::jlimit (0.0f, 1.0f, x); return x * x * (3 - 2 * x); }
Role  role (int seat)                   { return roleOf (seat); }
bool  isComp (int seat)                 { return seat == seatComp1 || seat == seatComp2; }

// No plug-in needs more than this to be as loud as VocalLens. It was silent while it was measured, or the project is damaged
bool believable (const Learned& l)
{
    const auto fine = [] (float db) { return std::abs (db) <= 40; };
    return fine (l.trimDb) && std::all_of (l.parts.begin(), l.parts.end(), [&] (auto& p) { return std::all_of (p.map.rows.begin(), p.map.rows.end(), [&] (auto& r) { return fine (r.trimDb); }); });
}

juce::var toJson (const Learned& l)
{
    const auto numbers = [] (const auto& list) { juce::Array<juce::var> a; for (auto x : list) a.add (std::round ((double) x * 1e5) / 1e5); return juce::var (a); };
    auto* o = new juce::DynamicObject(); const juce::var out (o);
    juce::Array<juce::var> parts, before;
    for (auto& [k, v] : l.before) { before.add (k); before.add (v); }
    for (auto& p : l.parts)
    {
        auto* q = new juce::DynamicObject();
        juce::Array<juce::var> knobs, steps, rows;
        for (size_t i = 0; i < p.map.knob.size(); ++i) { knobs.add (p.map.knob[i]); steps.add ((bool) p.map.steps[i]); }
        for (auto& r : p.map.rows)
        {
            auto* w = new juce::DynamicObject();
            w->setProperty ("at", r.at); w->setProperty ("to", numbers (r.value)); w->setProperty ("trim", r.trimDb); w->setProperty ("share", r.share);
            if (r.part < 1) w->setProperty ("part", r.part);
            if (std::any_of (r.curve.begin(), r.curve.end(), [] (float x) { return std::abs (x) > 0.001f; })) w->setProperty ("curve", numbers (r.curve));
            rows.add (juce::var (w));
        }
        q->setProperty ("control", kControlInfo[(size_t) p.control].id); q->setProperty ("knobs", knobs); q->setProperty ("steps", steps); q->setProperty ("rows", rows); q->setProperty ("miss", p.map.miss);
        if (shapeOf (p.control).hz != kControls) { q->setProperty ("shape", numbers (p.shape)); q->setProperty ("tried", numbers (p.tried)); }
        parts.add (juce::var (q));
    }
    o->setProperty ("before", before); o->setProperty ("trim", l.trimDb); o->setProperty ("parts", parts);
    return out;
}

bool fromJson (const juce::var& v, Learned& l, int knobs)       // a project file may say anything
{
    const auto number = [] (const juce::var& x, double low, double high) { const auto d = (double) x; return (float) (std::isfinite (d) ? juce::jlimit (low, high, d) : 0.0); };
    const auto* parts = v["parts"].getArray();
    const auto* before = v["before"].getArray();
    if (parts == nullptr || before == nullptr || parts->size() > 8) return false;
    l = {};
    l.trimDb = number (v["trim"], -60, 60);
    for (int i = 0; i + 1 < before->size() && i < 400; i += 2)
    {
        const auto k = (int) (*before)[i];
        if (k < 0 || k >= knobs) return false;
        l.before.push_back ({ k, number ((*before)[i + 1], 0, 1) });
    }
    for (auto& p : *parts)
    {
        Learned::Part q;
        for (size_t c = 0; c < kControls; ++c) if (p["control"].toString() == kControlInfo[c].id) q.control = (Control) c;
        const auto *k = p["knobs"].getArray(), *s = p["steps"].getArray(), *rows = p["rows"].getArray();
        if (q.control == kControls || k == nullptr || s == nullptr || rows == nullptr || (k->isEmpty() && q.control != cWidth) || k->size() > 16 || s->size() != k->size() || rows->size() < 2 || rows->size() > 64) return false;
        for (int i = 0; i < k->size(); ++i) { const auto n = (int) (*k)[i]; if (n < 0 || n >= knobs) return false; q.map.knob.push_back (n); q.map.steps.push_back ((bool) (*s)[i]); }
        for (auto& r : *rows)
        {
            Mapping::Row w;
            w.at = number (r["at"], -100, 20000); w.trimDb = number (r["trim"], -60, 60); w.share = number (r["share"], 0, 1);
            if (r.hasProperty ("part")) w.part = number (r["part"], 0, 1);
            const auto* to = r["to"].getArray();
            if (to == nullptr || to->size() != k->size() || (! q.map.rows.empty() && w.at < q.map.rows.back().at)) return false;
            for (auto& x : *to) w.value.push_back (number (x, 0, 1));
            if (const auto* c = r["curve"].getArray(); c != nullptr && c->size() == kShapeBands) for (int i = 0; i < kShapeBands; ++i) w.curve[(size_t) i] = number ((*c)[i], -60, 60);
            q.map.rows.push_back (std::move (w));
        }
        q.map.miss = number (p["miss"], 0, 10);
        q.learnedFor (neutral());                               // projects from before the places could be moved
        for (auto [name, to] : { std::pair { "shape", &q.shape }, std::pair { "tried", &q.tried } })
            if (const auto* x = p[name].getArray(); x != nullptr && x->size() == 2) *to = { number ((*x)[0], -1, 20000), number ((*x)[1], -1, 20) };
        l.parts.push_back (std::move (q));
    }
    return ! l.parts.empty() && believable (l);
}
}

struct Cast::Guest
{
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    Learned learned;
    bool known = false;
    int late = 0;
    // audio thread
    struct Held { int knob; float sent; };
    std::vector<std::vector<Held>> held;                        // for each part of what was learned
    juce::AudioBuffer<float> work, line;                        // line: the voice, as late as the plug-in makes it
    juce::MidiBuffer midi;
    int lineAt = 0, wakes = 0, checks = 0;
    float mix = 0, in = 1, out = 1, part = 1, partTo = 1;       // part: of the plug-in against the voice as it went in
    std::atomic<bool> open { false };                           // its own window: then the plug-in leads, and runs even while it rests, or it would never take in what is changed there
    std::atomic<bool> touched { false };                        // something was changed there: that is heard, also when VocalLens's control stands at 0
    std::atomic<bool> dead { false };                           // it sends nothing but broken numbers. VocalLens does its work, until it is chosen again
    int sick = 0, rings = 0;                                    // samples: of broken numbers so far, and until a reverb that is not heard has died away
    std::array<std::array<KWeight, 2>, 2> ear;                  // how loud it makes the voice: what goes in, what comes out
    std::array<double, 2> power {};
    float weight = 0, usualDb = 0, matchDb = 0; bool usual = false;      // usual: before its window was opened. That is how loud it stays meanwhile
    // message thread, then the learning thread
    bool reshape = false;                                       // only a place or a steepness has changed
    bool follow = false;                                        // learned again after its window: VocalLens's control goes where the plug-in stood
    std::vector<bool> theirs;                                   // EQ: these parts were set up by hand meanwhile

    void ready()                                                // message thread, before it is handed over
    {
        late = juce::jlimit (0, kMostLate, plugin->getLatencySamples());
        work.setSize (juce::jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), kMost);
        line.setSize (2, late + kMost);
        work.clear(); line.clear();
        midi.ensureSize (256);
        lineAt = wakes = checks = sick = rings = 0; mix = 0; in = out = 1; dead = false;
        weight = usualDb = matchDb = 0; usual = false; power = {};
        for (auto& e : ear) for (auto& k : e) k.prepare (plugin->getSampleRate() > 0 ? plugin->getSampleRate() : 48000.0, true);
        held.clear();
        for (auto& p : learned.parts) { held.emplace_back(); for (auto k : p.map.knob) held.back().push_back ({ k, -1 }); }
    }
};

struct Cast::GuestWindow : juce::DocumentWindow
{
    GuestWindow (Cast& c, int s, juce::AudioProcessorEditor* editor)
        : DocumentWindow (c.chairs[(size_t) s].what.name, juce::Colours::black, closeButton), cast (c), seat (s)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        setAlwaysOnTop (true);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    void closeButtonPressed() override                          { juce::MessageManager::callAsync ([w = juce::WeakReference<Cast> (&cast), s = seat] { if (w != nullptr) w->windowShut (s); }); }
    Cast& cast;
    const int seat;
};

Cast::Cast (juce::AudioProcessor& p) : Thread ("VocalLens learns a plug-in"), owner (p) {}
Cast::~Cast()
{
    cancelPendingUpdate();
    stopTimer();
    stopLearning();
    for (auto& c : chairs) c.window.reset();
    rigs.give (nullptr);
}

//============================================================================== message thread
void Cast::prepare (double sampleRate)
{
    const bool other = ! juce::exactlyEqual (rate, sampleRate);
    if (other)
    {
        stopLearning();
        job.clear();
        rate = sampleRate;
        for (auto& c : chairs)
            if (c.guest != nullptr) { c.guest->plugin->releaseResources(); c.guest->plugin->prepareToPlay (rate, kMost); c.guest->ready(); }
        if (auto r = rigs.current()) { r->late = 0; for (auto& g : r->seat) if (g != nullptr) r->late += g == r->seat[seatReverb] ? 0 : g->late; owner.setLatencySamples (r->late); }
    }
    line.setSize (8, 6 * kMostLate + kMost, false, false, true);
    line.clear();
    sent.setSize (2, kMost);
    lineAt = 0; fresh = true; hushGain = 1; reverbEnv = spaceLoud = rideNow = essNow = weight = 0;
    for (auto& l : loud) { l.power = 0; for (auto& k : l.ear) k.prepare (rate, true); }
    if (std::any_of (chairs.begin(), chairs.end(), [] (auto& c) { return c.state != Place::State::own; })) startTimerHz (30);
}

Place Cast::place (int seat)
{
    auto& c = chairs[(size_t) seat];
    Place p;
    p.state = c.state; p.name = PlugInList::nameOf (c.what); p.id = c.state == Place::State::own ? juce::String() : c.what.createIdentifierString(); p.problem = c.problem; p.open = c.window != nullptr;
    const auto at = std::find (job.begin(), job.end(), seat);
    p.progress = at != job.end() ? juce::jlimit (0.0f, 1.0f, progress * (float) job.size() - (float) (at - job.begin())) : 0.0f;
    if (c.state == Place::State::ready && c.guest != nullptr && c.guest->dead) { p.state = Place::State::failed; p.problem = "Its sound broke off, so VocalLens does it itself now. Choose it again to start it anew."; }
    else if (c.state == Place::State::ready && c.guest != nullptr)
        for (auto& part : c.guest->learned.parts)
        {
            juce::StringArray names;
            for (auto k : part.map.knob) if (auto* knob = c.guest->plugin->getParameters()[k]) names.add (knob->getName (40).trim());
            p.holds.push_back ({ kControlInfo[(size_t) part.control].name, names.isEmpty() ? juce::String ("How much of it is heard") : part.control == cWidth && names.size() > 2 ? names[0] + " and " + juce::String (names.size() - 1) + " more" : names.joinIntoString (", ") });
            p.helped = p.helped || part.map.miss > 0.1f;
        }
    return p;
}

void Cast::choose (int seat, const juce::String& id)
{
    auto& c = chairs[(size_t) seat];
    if (std::find (job.begin(), job.end(), seat) != job.end()) { stopLearning(); job.clear(); }
    c.window.reset();
    c.base.reset(); c.learned = juce::var(); c.problem.clear(); c.guest = nullptr; c.what = juce::PluginDescription();
    c.state = Place::State::own;
    if (seat == seatComp1 && chairs[seatComp2].guest != nullptr) { chairs[seatComp2].guest->known = false; chairs[seatComp2].state = Place::State::learning; }     // it was learned behind the other one
    if (id.isNotEmpty())
    {
        if (! list->find (id, c.what)) { c.state = Place::State::missing; c.problem = "This plug-in is not on this computer any more."; }
        else
        {
            c.state = Place::State::loading;                    // the window says so before the loading holds everything up
            juce::Timer::callAfterDelay (60, [w = juce::WeakReference<Cast> (this), seat, id] { if (w != nullptr && w->chairs[(size_t) seat].state == Place::State::loading && w->chairs[(size_t) seat].what.createIdentifierString() == id) w->load (seat); });
        }
    }
    startTimerHz (30);
}

void Cast::load (int seat)
{
    auto& c = chairs[(size_t) seat];
    juce::String error;
    auto what = c.what;
    const auto at = rate > 0 ? rate : 48000.0;
    if (! juce::File (what.fileOrIdentifier).exists())          // the project comes from another computer: the same one may lie elsewhere here
        for (auto r : { Role::eq, Role::ess, Role::comp, Role::warm, Role::reverb, Role::wide }) for (auto& f : list->found (r)) if (juce::PluginDescription d; list->find (f.id, d) && d.isDuplicateOf (c.what)) what = d;
    juce::AudioPluginFormatManager formats;
    juce::addDefaultFormatsToManager (formats);
    auto plugin = juce::File (what.fileOrIdentifier).exists() ? formats.createPluginInstance (what, at, kMost, error) : nullptr;
    if (plugin == nullptr)
    {
        c.state = Place::State::missing;
        c.problem = error.isNotEmpty() ? error : "This plug-in is not on this computer.";
        return;
    }
    seated (seat, std::move (plugin));
}

void Cast::put (int seat, std::unique_ptr<juce::AudioPluginInstance> plugin)
{
    choose (seat, {});
    chairs[(size_t) seat].what = plugin->getPluginDescription();
    seated (seat, std::move (plugin));
    startTimerHz (30);
}

void Cast::seated (int seat, std::unique_ptr<juce::AudioPluginInstance> plugin)
{
    auto& c = chairs[(size_t) seat];
    for (const auto& set : { juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono() })
    {
        auto l = plugin->getBusesLayout();
        for (int i = 0; i < l.inputBuses.size(); ++i)  l.inputBuses.getReference (i)  = i == 0 ? set : juce::AudioChannelSet::disabled();
        for (int i = 0; i < l.outputBuses.size(); ++i) l.outputBuses.getReference (i) = i == 0 ? set : juce::AudioChannelSet::disabled();
        if (plugin->setBusesLayout (l)) break;
    }
    if (c.base.getSize() > 0) plugin->setStateInformation (c.base.getData(), (int) c.base.getSize());
    plugin->prepareToPlay (rate > 0 ? rate : 48000.0, kMost);
    if (plugin->getTotalNumInputChannels() < 1 || plugin->getTotalNumOutputChannels() < 1 || plugin->getLatencySamples() > kMostLate)
    {
        c.state = Place::State::failed;
        c.problem = plugin->getLatencySamples() > kMostLate ? "It delays the voice by more than a second." : "It has no sound going in or out.";
        return;
    }
    if (c.base.getSize() == 0) plugin->getStateInformation (c.base);
    c.guest = std::make_shared<Guest>();
    c.guest->plugin = std::move (plugin);
    c.guest->known = ! c.learned.isVoid() && fromJson (c.learned, c.guest->learned, c.guest->plugin->getParameters().size())
                     && std::all_of (c.guest->learned.parts.begin(), c.guest->learned.parts.end(), [&] (auto& p) { return (shapeOf (p.control).hz != kControls) == (seat == seatEq); });
    if (c.guest->known && c.learned["again"]) { c.guest->known = false; c.guest->follow = true; c.guest->theirs.assign (c.guest->learned.parts.size(), false); }       // saved while its window was open: as if it had been closed
    if (seat == seatComp2 && chairs[seatComp1].guest != nullptr && ! chairs[seatComp1].guest->known) c.guest->known = false;       // it was learned behind the other one
    c.state = c.guest->known ? Place::State::ready : Place::State::learning;
    if (c.guest->known) take (*c.guest);
}

// Its controls as they stand when VocalLens's rest
void Cast::take (Guest& g) noexcept
{
    const auto& knobs = g.plugin->getParameters();
    for (auto& [k, v] : g.learned.before) knobs[k]->setValue (v);
    for (auto& p : g.learned.parts) p.map.look (p.control == cLowCut ? kNoCut : 0.0f, [&] (int k, float v) { knobs[k]->setValue (v); });
    g.ready();
}

std::shared_ptr<Cast::Rig> Cast::wanted() const
{
    auto r = std::make_shared<Rig>();
    const bool comps = std::any_of (job.begin(), job.end(), isComp) || std::any_of (chairs.begin() + seatComp1, chairs.begin() + seatComp2 + 1, [] (auto& c) { return c.guest != nullptr && ! c.guest->known && c.state == Place::State::learning; });
    for (int i = 0; i < kSeats; ++i)
    {
        const auto& c = chairs[(size_t) i];
        if (c.guest == nullptr || ! c.guest->known || c.guest->learned.parts.empty() || (comps && isComp (i)) || std::find (job.begin(), job.end(), i) != job.end()) continue;
        r->seat[(size_t) i] = c.guest;
        if (i != seatReverb) r->late += c.guest->late;
    }
    return r;
}

void Cast::change()
{
    auto next = wanted();
    owner.setLatencySamples (next->late);
    rigs.give (std::move (next));
}

void Cast::timerCallback()
{
    if (jobDone.exchange (false))
    {
        stopThread (2000);
        for (auto s : job)
        {
            auto& c = chairs[(size_t) s];
            if (c.guest == nullptr) continue;
            c.guest->plugin->setStateInformation (c.base.getData(), (int) c.base.getSize());      // as if nobody had touched it
            c.guest->known = true;
            c.state = c.guest->learned.parts.empty() ? Place::State::failed : Place::State::ready;
            if (c.guest->learned.parts.empty()) c.problem = s == seatWide ? "It opens only what is stereo already, and a voice in the middle stays there. VocalLens does it itself." : "None of its controls does what is needed here. VocalLens does it itself.";
            take (*c.guest);
            if (std::exchange (c.guest->follow, false) && c.state == Place::State::ready && c.guest->learned.stands >= 0 && turn != nullptr)
            {
                const auto control = c.guest->learned.parts[0].control;
                const auto& info = kControlInfo[(size_t) control];
                if ((dial (control) > 0 || c.guest->learned.stands > 0) && std::abs (dial (control) - c.guest->learned.stands) > 0.04f * (info.high - juce::jmax (0.0f, info.low))) turn (control, juce::jlimit (info.low, info.high, c.guest->learned.stands));
            }
        }
        job.clear();
    }

    for (auto& c : chairs)
        if (c.window != nullptr && c.guest != nullptr && ! c.guest->touched)
        {
            const auto& knobs = c.guest->plugin->getParameters();
            for (int k = 0; k < knobs.size() && k < (int) c.atOpen.size(); ++k) if (knobs[k]->isAutomatable() && std::abs (knobs[k]->getValue() - c.atOpen[(size_t) k]) > 0.002f) { c.guest->touched = true; break; }
        }

    // Guests change behind a short silence, so that nothing clicks
    const auto next = wanted();
    const auto same = rigs.current() != nullptr ? rigs.current()->seat == next->seat : std::all_of (next->seat.begin(), next->seat.end(), [] (auto& g) { return g == nullptr; });
    const bool exports = owner.isNonRealtime(), idle = juce::Time::getMillisecondCounter() - lastPiece > (exports ? 2000u : 150u);
    if (exports && ! idle) { hush = false; return; }            // an export ends with the plug-ins it began with, and has no holes
    if (! same)
    {
        if (! hush) { hush = true; hushSince = juce::Time::getMillisecondCounter(); }
        if (! hushed && ! idle) return;
        change();
        hush = false;
        return;
    }
    hush = false;
    rigs.collect();
    if (rigs.waiting() > 0 && ! idle) return;

    if (job.empty() && ! isThreadRunning() && rate > 0)
    {
        for (int i = 0; i < kSeats; ++i)
            if (auto& c = chairs[(size_t) i]; c.guest != nullptr && ! c.guest->known && c.state == Place::State::learning)
            {
                job = isComp (i) ? std::vector<int> {} : std::vector<int> { i };
                if (isComp (i)) for (int s : { seatComp1, seatComp2 }) if (chairs[(size_t) s].guest != nullptr) job.push_back (s);
                progress = 0;
                stop = false;
                shape = dials();
                startThread();                                  // the sound has a far higher priority anyway, and somebody is waiting
                return;
            }
        if (std::all_of (chairs.begin(), chairs.end(), [] (auto& c) { return c.window == nullptr && c.state != Place::State::loading; })) { stopTimer(); toVar(); }
    }
}

// The EQ follows when a place or a steepness is changed: a moment after the hand has let go. Until then VocalLens does that control itself
void Cast::keepUp()
{
    auto& c = chairs[seatEq];
    if (c.guest == nullptr || c.state != Place::State::ready || c.window != nullptr || isTimerRunning() || dial == nullptr || owner.isNonRealtime()) return;
    const auto s = dials();
    bool same = true, asks = false;
    for (auto& p : c.guest->learned.parts)
    {
        const auto x = shapeOf (p.control);
        same = same && juce::exactlyEqual (s[x.hz], seen[x.hz]) && juce::exactlyEqual (s[x.steep], seen[x.steep]);
        asks = asks || (! p.fits (s) && ! Learned::Part::alike (p.tried, p.wants (s)));
    }
    seen = s;
    if (! same || ! asks) { stillSince = juce::Time::getMillisecondCounter(); return; }
    if (juce::Time::getMillisecondCounter() - stillSince < 900) return;
    c.guest->reshape = true;
    c.guest->known = false;
    c.state = Place::State::learning;
    startTimerHz (30);
}

Settings Cast::dials() const
{
    auto s = neutral();
    if (dial != nullptr) for (int k = 0; k < kControls; ++k) s[(size_t) k] = dial ((Control) k);
    return s;
}

bool Cast::settled() { return ! isTimerRunning() && ! isThreadRunning() && ! isUpdatePending(); }

void Cast::stopLearning()
{
    stop = true;
    stopThread (10000);
    jobDone = false;
}

void Cast::run()                                                // the guests of `job` are not in use anywhere else
{
    const juce::ScopedNoDenormals noDenormals;
    const auto count = (float) job.size();
    std::map<float, Bench::Sound> passed;                       // what the first compressor lets through, for each amount of Ride
    std::map<float, float> first;
    const auto sung = Bench::singing (rate, kLevel);
    float stood = 0;                                            // how much the compressors held back together, as they were left
    if (isComp (job[0]) && std::any_of (job.begin(), job.end(), [this] (int s) { return chairs[(size_t) s].guest->follow; }))
    {
        auto passes = sung;
        for (auto s : job) { Bench b (*chairs[(size_t) s].guest->plugin, rate, stop); auto out = b.render (passes); const auto h = Bench::heldBack (passes, out, rate); stood += h.back; out.applyGain (gainOf (-h.gain)); passes = std::move (out); }
    }
    for (size_t i = 0; i < job.size() && ! stop; ++i)
    {
        auto& g = *chairs[(size_t) job[i]].guest;
        const auto expected = role (job[i]) == Role::eq ? 700.0f : 65.0f;
        Bench bench (*g.plugin, rate, stop);
        bench.shape = shape;
        if (std::exchange (g.reshape, false) && ! g.follow && ! g.learned.parts.empty()) { bench.reshape (g.learned); continue; }
        if (role (job[i]) == Role::eq && g.follow)              // its bands go back to rest first, or what they do now would be taken for the plug-in's own sound and be added twice
        {
            const auto& knobs = g.plugin->getParameters();
            juce::StringArray bands;
            for (size_t p = 0; p < g.learned.parts.size(); ++p)
                if (! g.theirs[p]) g.learned.parts[p].map.look (g.learned.parts[p].control == cLowCut ? kNoCut : 0.0f, [&] (int k, float v) { bench.set (k, v); bands.add (knobs[k]->getName (60).upToLastOccurrenceOf (" ", false, false)); });
            for (auto& [k, v] : g.learned.before) if (bands.contains (knobs[k]->getName (60).upToLastOccurrenceOf (" ", false, false))) bench.ours.push_back (k);
        }
        bench.keeps = g.follow;
        bench.progress = [&, i] (int measured) { progress = ((float) i + juce::jmin (0.97f, (float) measured / expected)) / count; };
        if (isComp (job[i]))
        {
            if (! g.known)
                g.learned = i == 0 ? bench.learnComp ([&] (float) -> const Bench::Sound& { return sung; }, [] (float) { return 0.0f; }, 1)
                                   : bench.learnComp ([&] (float at) -> const Bench::Sound& { return passed.at (at); }, [&] (float at) { return first.at (at); }, 1);
            if (i == 0 && job.size() > 1 && ! g.learned.parts.empty())
            {
                const auto& map = g.learned.parts[0].map;
                for (auto at : Bench::kRideAt)
                {
                    float trim = 0;
                    map.look (at * 0.5f, [&] (int k, float v) { bench.set (k, v); }, nullptr, &trim);
                    auto out = bench.render (sung);
                    first[at] = at > 0 ? Bench::heldBack (sung, out, rate).back : 0.0f;
                    out.applyGain (gainOf (trim));
                    passed[at] = std::move (out);
                }
            }
            else if (i == 0) for (auto at : Bench::kRideAt) { first[at] = 0; passed[at] = sung; }
        }
        else g.learned = role (job[i]) == Role::eq ? bench.learnEq() : role (job[i]) == Role::ess ? bench.learnEss (kLevel) : role (job[i]) == Role::warm ? bench.learnWarm (kLevel) : role (job[i]) == Role::wide ? bench.learnWide (kLevel) : bench.learnReverb (kLevel);
        if (! believable (g.learned)) g.learned.parts.clear();
    }
    if (isComp (job[0])) for (auto s : job) { auto& g = *chairs[(size_t) s].guest; g.learned.stands = g.follow ? juce::jlimit (0.0f, 100.0f, stood / kHoldsBack) : -1.0f; }
    if (! stop) jobDone = true;
}

void Cast::openWindow (int seat)
{
    auto& c = chairs[(size_t) seat];
    if (c.guest == nullptr || c.state != Place::State::ready) return;
    if (c.window != nullptr) { c.window->toFront (true); return; }
    auto* editor = c.guest->plugin->hasEditor() ? c.guest->plugin->createEditorAndMakeActive() : nullptr;
    if (editor == nullptr) editor = new juce::GenericAudioProcessorEditor (*c.guest->plugin);
    c.atOpen.clear();
    for (auto* k : c.guest->plugin->getParameters()) c.atOpen.push_back (k->getValue());
    c.window = std::make_unique<GuestWindow> (*this, seat, editor);
    c.guest->touched = false;
    c.guest->open = true;
    startTimerHz (30);
}

// What is heard in its window is what stays. If only controls were moved that VocalLens holds, its own control goes where they stand now.
// If anything else was, such as the ratio, the tube or a whole preset, the way to an amount is a new one: it is learned again, and the control goes where the plug-in stood
void Cast::windowShut (int seat)
{
    auto& c = chairs[(size_t) seat];
    c.window.reset();
    if (c.guest == nullptr) return;
    c.guest->open = false;
    const auto& knobs = c.guest->plugin->getParameters();
    const auto now_ = dials();
    const auto elsewhere = [&] (Control control) { const auto* p = std::as_const (c.guest->learned).part (control); return p != nullptr && ! p->fits (now_); };       // VocalLens does this one itself
    const auto stood = [&] (Control control) { return elsewhere (control) || dial (switchOf (kControlInfo[(size_t) control].module)) < 0.5f ? (control == cLowCut ? kNoCut : 0.0f) : dial (control) * (seat == seatComp1 && chairs[seatComp2].guest != nullptr ? 0.5f : 1.0f); };
    auto& parts = c.guest->learned.parts;
    std::vector<bool> theirs (parts.size(), false);
    for (size_t p = 0; p < parts.size(); ++p)
        parts[p].map.look (stood (parts[p].control), [&] (int k, float v) { const auto x = knobs[k]->getValue(); theirs[p] = theirs[p] || (k < (int) c.atOpen.size() && std::abs (x - v) > 0.01f && std::abs (x - c.atOpen[(size_t) k]) > 0.002f); });
    bool other = false;
    for (int k = 0; k < knobs.size() && k < (int) c.atOpen.size(); ++k)
    {
        bool ours = false;
        for (auto& p : c.guest->learned.parts) ours = ours || std::find (p.map.knob.begin(), p.map.knob.end(), k) != p.map.knob.end();
        other = other || (! ours && knobs[k]->isAutomatable() && std::abs (knobs[k]->getValue() - c.atOpen[(size_t) k]) > 0.002f);
    }
    for (size_t p = 0; p < parts.size(); ++p)
    {
        const auto& map = parts[p].map;
        if (! theirs[p] || (other && seat != seatEq)) continue;
        auto best = parts[p].control == cLowCut ? kNoCut : 0.0f; float least = 1e9f;
        if (! other)
            for (int i = 0; i <= 400; ++i)
            {
                const auto at = map.rows.front().at + (map.rows.back().at - map.rows.front().at) * (float) i / 400;
                float off = 0; map.look (at, [&] (int k, float v) { off += juce::square (knobs[k]->getValue() - v); });
                if (off < least - 1e-7f) { least = off; best = at; }
            }
        turn (parts[p].control, best * (seat == seatComp1 && chairs[seatComp2].guest != nullptr ? 2.0f : 1.0f));       // an EQ's band that was set up anew is the user's own now
    }
    c.base.reset();                                             // also when no control was moved: a room or a sample is none
    c.guest->plugin->getStateInformation (c.base);
    if (! other) return;
    c.guest->follow = true;
    c.guest->theirs = theirs;
    c.guest->known = false;
    c.state = Place::State::learning;
    if (seat == seatComp1 && chairs[seatComp2].guest != nullptr) { chairs[seatComp2].guest->known = false; chairs[seatComp2].state = Place::State::learning; }
    startTimerHz (30);
}

juce::var Cast::toVar()
{
    if (! juce::MessageManager::existsAndIsCurrentThread()) { const juce::ScopedLock sl (saved); return pending.isVoid() ? lastSaved : pending; }
    juce::Array<juce::var> all;
    for (int i = 0; i < kSeats; ++i)
    {
        auto& c = chairs[(size_t) i];
        if (c.state == Place::State::own) continue;
        auto* o = new juce::DynamicObject();
        o->setProperty ("seat", i);
        o->setProperty ("name", PlugInList::nameOf (c.what));    // for the list of presets
        o->setProperty ("plugin", c.what.createXml()->toString (juce::XmlElement::TextFormat().singleLine()));
        auto settings = c.base;
        if (c.window != nullptr && c.guest != nullptr) { settings.reset(); c.guest->plugin->getStateInformation (settings); }      // the user is at it right now
        o->setProperty ("settings", settings.toBase64Encoding());
        if (c.guest != nullptr && c.guest->known)
        {
            const auto l = toJson (c.guest->learned);
            if (c.window != nullptr && c.guest->touched) l.getDynamicObject()->setProperty ("again", true);        // it no longer fits these settings
            o->setProperty ("learned", l);
        }
        else if (c.guest == nullptr && ! c.learned.isVoid()) o->setProperty ("learned", c.learned);       // not on this computer: nothing is lost
        all.add (juce::var (o));
    }
    const juce::ScopedLock sl (saved);
    return lastSaved = juce::var (all);
}

void Cast::fromVar (const juce::var& v)
{
    {
        const juce::ScopedLock sl (saved);
        if (! pending.isVoid() || juce::JSON::toString (v, true) != juce::JSON::toString (lastSaved, true)) pending = v.isArray() ? v : juce::var (juce::Array<juce::var>());
        else return;                                            // an undo in the host brings the same guests back: they stay where they are
    }
    if (juce::MessageManager::existsAndIsCurrentThread()) handleAsyncUpdate(); else triggerAsyncUpdate();
}

void Cast::handleAsyncUpdate()
{
    juce::var v;
    { const juce::ScopedLock sl (saved); std::swap (v, pending); }
    if (v.isVoid()) return;
    std::array<bool, kSeats> named {};
    if (const auto* all = v.getArray())
        for (auto& o : *all)
        {
            const auto s = (int) o["seat"];
            juce::PluginDescription d;
            const auto xml = juce::parseXML (o["plugin"].toString());
            if (s < 0 || s >= kSeats || named[(size_t) s] || ! o.hasProperty ("seat") || xml == nullptr || ! d.loadFromXml (*xml)) continue;
            named[(size_t) s] = true;
            auto& c = chairs[(size_t) s];
            choose (s, {});
            c.what = d;
            c.base.fromBase64Encoding (o["settings"].toString());
            c.learned = o["learned"];
            load (s);
        }
    for (int s = 0; s < kSeats; ++s) if (! named[(size_t) s] && chairs[(size_t) s].state != Place::State::own) choose (s, {});
    if (juce::Time::getMillisecondCounter() - lastPiece > 150) change();        // nothing sounds: an export that starts now has everything in place
    toVar();
    startTimerHz (30);
}

//============================================================================== audio thread
void Cast::hold (Guest& g, const Mapping& m, size_t part, float at) noexcept
{
    const auto& knobs = g.plugin->getParameters();
    auto& held = g.held[part];
    size_t i = 0;
    m.look (at, [&] (int k, float v)
    {
        auto& h = held[i++];
        if (std::abs (h.sent - v) > 1e-5f) { knobs[k]->setValue (v); h.sent = v; }
    });
}

void Cast::measure (Loud& l, const float* const* x, int channels, int n) noexcept
{
    double sum = 0;
    for (int c = 0; c < channels; ++c) for (int i = 0; i < n; ++i) { const auto y = l.ear[(size_t) c].next (std::isfinite (x[c][i]) ? x[c][i] : 0.0f); sum += y * y; }
    sum *= channels == 1 ? 2.0 / n : 1.0 / n;
    if (&l == loud.data()) sings = toLufs (sum) > juce::jmax (-60.0f, voiceAt - 16);
    if (! sings) return;
    const auto w = 1 - std::exp (-n / (3.0 * rate));
    l.power += w * (sum - l.power);
    if (&l == loud.data()) weight += (float) w * (1 - weight);
}

void Cast::rest (int n) noexcept
{
    lastPiece = juce::Time::getMillisecondCounter();
    rig = rigs.look();
    fresh = true;
    hushed = hush.load();                                       // no guest is heard, so they may be changed at once
    if (rig != nullptr) if (auto* g = rig->seat[seatReverb].get(); g != nullptr) { g->mix = 0; ringOut (*g, n); }
}

// A reverb that is no longer heard goes on with silence until it is empty. If it only stopped, its old tail would come out when it is turned up again
void Cast::ringOut (Guest& g, int n) noexcept
{
    if (g.rings <= 0 || g.dead) return;
    g.work.clear (0, n);
    juce::AudioBuffer<float> view (g.work.getArrayOfWritePointers(), g.work.getNumChannels(), n);
    g.midi.clear();
    g.plugin->setPlayHead (owner.getPlayHead());
    g.plugin->processBlock (view, g.midi);
    g.rings = view.getMagnitude (0, n) > 1e-5f ? g.late + (int) rate : g.rings - n;
}

// One guest. wetOnly: a reverb, whose sound comes on top of the voice instead of in its place
void Cast::play (Guest& g, float* const* x, int channels, int n, float in, float out, bool wants, float shows, const float* const* wetOnly) noexcept
{
    wants = (wants || (g.open && g.touched && wetOnly == nullptr)) && ! g.dead;
    const auto bare = out;
    out *= gainOf (g.matchDb);
    auto& line_ = g.line;
    const auto size = line_.getNumSamples();
    float dry[2][kSlide * 8];
    jassert (n <= kSlide * 8);
    const float* from[] { wetOnly != nullptr ? wetOnly[0] : x[0], wetOnly != nullptr ? wetOnly[channels - 1] : x[channels - 1] };
    for (int i = 0; i < n; ++i)
    {
        for (int c = 0; c < channels; ++c)
        {
            line_.setSample (c, g.lineAt, from[c][i]);
            const auto back = g.lineAt - g.late;
            dry[c][i] = line_.getSample (c, back < 0 ? back + size : back);
        }
        if (++g.lineAt == size) g.lineAt = 0;
    }
    if (g.mix <= 0 && ! wants && ! g.open)
    {
        g.wakes = g.late + (int) (0.05 * rate);                 // what is still inside belongs to another moment
        g.in = in; g.out = out;
        if (wetOnly == nullptr) for (int c = 0; c < channels; ++c) std::copy_n (dry[c], n, x[c]);
        else ringOut (g, n);
        return;
    }
    const auto step = 1.0f / (float) n;
    g.work.clear (0, n);
    for (int c = 0; c < juce::jmin (2, g.work.getNumChannels()); ++c)
    {
        auto* w = g.work.getWritePointer (c);
        const auto* s = from[juce::jmin (c, channels - 1)];
        for (int i = 0; i < n; ++i) w[i] = (std::isfinite (s[i]) ? s[i] : 0.0f) * (g.in + (in - g.in) * step * (float) (i + 1));
    }
    juce::AudioBuffer<float> view (g.work.getArrayOfWritePointers(), g.work.getNumChannels(), n);
    g.midi.clear();
    g.plugin->setPlayHead (owner.getPlayHead());
    g.plugin->processBlock (view, g.midi);
    const float *left = g.work.getReadPointer (0), *right = g.work.getReadPointer (g.plugin->getTotalNumOutputChannels() > 1 ? 1 : 0);
    if (wetOnly != nullptr) g.rings = g.late + (int) rate;
    bool whole = true;
    for (int i = 0; i < n; ++i) whole = whole && std::isfinite (left[i]) && std::isfinite (right[i]);
    g.sick = whole ? juce::jmax (0, g.sick - n) : g.sick + n;
    if (! whole) wants = false;                                 // the voice as it went in is better than none
    if (g.sick > (int) (0.1 * rate)) g.dead = true;
    if (g.wakes > 0) g.wakes -= n;
    if (sings && g.wakes <= 0)                                  // a preset may be far louder. While its window is open it stays as loud as it was; learning takes care of it afterwards
    {
        std::array<double, 2> sum {};
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
            {
                const auto y = c == 0 ? left[i] : right[i];
                sum[0] += juce::square ((double) g.ear[0][(size_t) c].next (dry[juce::jmin (c, channels - 1)][i]));
                sum[1] += juce::square ((double) g.ear[1][(size_t) c].next (std::isfinite (y) ? juce::jlimit (-16.0f, 16.0f, y * shows) : 0.0f));
            }
        const auto w = 1 - std::exp (-n / (0.6 * rate));
        for (size_t i = 0; i < 2; ++i) g.power[i] += w * (sum[i] / n - g.power[i]);
        g.weight += (float) w * (1 - g.weight);
        const auto db = (float) juce::jlimit (-40.0, 40.0, 10 * std::log10 ((g.power[1] + 1e-12) / (g.power[0] + 1e-12)));
        const auto slow = (float) (1 - std::exp (-n / (3.0 * rate)));
        float goal = 0;
        if (g.open) { if (g.touched && g.weight > 0.5f && (g.usual || wetOnly == nullptr)) { const auto off = g.usualDb - db; goal = off > 1.5f ? off - 1.5f : juce::jmin (0.0f, off + 1.5f); } }
        else if (g.weight > 0.8f) { g.usualDb = g.usual ? g.usualDb + slow * (db - g.usualDb) : db; g.usual = true; }
        g.matchDb += (float) (1 - std::exp (-n / (0.15 * rate))) * (juce::jlimit (-24.0f, 24.0f, goal) - g.matchDb);
        if (g.open && g.touched && (g.usual || wetOnly == nullptr))     // up it goes slowly, but down at once: what was lifted may come back at full level any moment
            if (const auto most = g.usualDb + 6 - (float) (10 * std::log10 ((sum[1] / n + 1e-12) / (juce::jmax (sum[0] / n, g.power[0]) + 1e-12))); g.matchDb > most)
            {
                g.matchDb = juce::jmax (-24.0f, most);
                out = bare * gainOf (g.matchDb);
                g.out = juce::jmin (g.out, out);
            }
    }
    const auto move = (float) (1 / (0.03 * rate));
    for (int i = 0; i < n; ++i)
    {
        if (g.wakes <= 0) g.mix = wants ? juce::jmin (1.0f, g.mix + move) : juce::jmax (0.0f, g.mix - move);
        g.part += move * juce::jlimit (-1.0f, 1.0f, (g.partTo - g.part) / move);
        const auto heard = g.mix * g.part, gain = (g.out + (out - g.out) * step * (float) (i + 1)) * heard;
        const auto l = std::isfinite (left[i]) ? juce::jlimit (-16.0f, 16.0f, left[i]) : 0.0f, r = std::isfinite (right[i]) ? juce::jlimit (-16.0f, 16.0f, right[i]) : 0.0f;
        const float wet[] { channels == 1 ? 0.5f * (l + r) : l, r };
        for (int c = 0; c < channels; ++c) x[c][i] = wetOnly != nullptr ? x[c][i] + gain * wet[c] : (1 - heard) * dry[c][i] + gain * wet[c];
    }
    g.in = in; g.out = out;
    if (g.open)
    {
        if (wetOnly != nullptr && ++g.checks > 40) { g.checks = 0; for (auto& [k, v] : g.learned.before) if (std::abs (g.plugin->getParameters()[k]->getValue() - v) > 0.02f) g.plugin->getParameters()[k]->setValue (v); }       // a preset with dry voice in it would double the voice
    }
    else if (++g.checks > 400) { g.checks = 0; for (size_t p = 0; p < g.held.size(); ++p) for (auto& h : g.held[p]) if (std::abs (g.plugin->getParameters()[h.knob]->getValue() - h.sent) > 0.02f) h.sent = -1; }     // somebody turned a control that VocalLens holds: it goes back
}

void Cast::before (float* const* x, int channels, int n, Settings& s, Chain::Help& help) noexcept
{
    lastPiece = juce::Time::getMillisecondCounter();
    rig = rigs.look();
    asked = s;
    help = {};
    if (rig == nullptr || std::all_of (rig->seat.begin(), rig->seat.end(), [] (auto& g) { return g == nullptr; })) { fresh = true; weight = 0; return; }
    voiceAt = s[cVoiceAt];
    const bool onBeat = s[cRole] > 0.5f;
    measure (loud[0], x, channels, n);

    // Where VocalLens's controls stand. A tool that is off, or a copy on the beat, wants nothing
    std::array<float, kControls> goal = asked;
    const auto on = [&] (Module m) { return ! onBeat && asked[(size_t) switchOf (m)] > 0.5f; };
    if (! on (Module::clean) || goal[cLowCut] <= kNoCut + 0.5f) goal[cLowCut] = kNoCut;
    if (! on (Module::tone)) goal[cBody] = goal[cPresence] = goal[cAir] = 0;
    if (! on (Module::ess))  goal[cEss] = 0;
    if (! on (Module::ride)) goal[cRide] = 0;
    if (! on (Module::warm)) goal[cWarm] = 0;
    if (! on (Module::space)) goal[cReverb] = 0;
    if (! on (Module::wide) || channels < 2) goal[cWidth] = 0;
    constexpr Control moves[] { cLowCut, cBody, cPresence, cAir, cEss, cRide, cWarm, cReverb, cReverbSize, cWidth };
    if (fresh) now = goal;
    if (auto* g = rig->seat[seatEq].get(); g != nullptr)
        for (auto& p : g->learned.parts)
        {
            auto& x = given[(size_t) p.control];
            const auto to = p.fits (asked) ? 1.0f : 0.0f;
            x = fresh ? to : x + (1 - (float) std::exp (-n / (0.02 * rate))) * (to - x);
            if (std::abs (x - to) < 0.002f) x = to;
        }
    fresh = false;

    const auto theirs = [this] (Control c) { const auto rest = kControlInfo[(size_t) c].usual; return rest + given[(size_t) c] * (now[(size_t) c] - rest); };
    const auto level = gainOf (kLevel - voiceAt);
    const bool two = rig->seat[seatComp1] != nullptr && rig->seat[seatComp2] != nullptr;
    for (int done = 0; done < n;)
    {
        bool slides = false;
        for (auto c : moves) slides = slides || std::abs (now[c] - goal[c]) > 0.0005f * (kControlInfo[c].high - kControlInfo[c].low);
        const auto m = slides ? juce::jmin (kSlide, n - done) : n - done;
        const auto move = slides ? 1 - (float) std::exp (-m / (0.02 * rate)) : 1.0f;
        for (auto c : moves) now[c] += move * (goal[c] - now[c]);
        float* y[] { x[0] + done, x[channels - 1] + done };
        for (int seat : { seatEq, seatEss, seatComp1, seatComp2, seatWarm, seatWide })
        {
            auto* g = rig->seat[(size_t) seat].get();
            if (g == nullptr) continue;
            float trim = g->learned.trimDb;
            bool wants = seat == seatEq && (on (Module::clean) || on (Module::tone));
            for (size_t p = 0; p < g->learned.parts.size(); ++p)
            {
                const auto& part = g->learned.parts[p];
                const auto at = seat == seatEq ? theirs (part.control) : now[(size_t) part.control] * (seat == seatComp1 && two ? 0.5f : 1.0f);
                hold (*g, part.map, p, at);
                part.map.look (at, [] (int, float) {}, nullptr, &trim, &g->partTo);
                if (seat == seatWide && g->open && g->touched) g->partTo = 1;            // its window leads: all of it is heard
                if (seat != seatEq) wants = goal[(size_t) part.control] > 0 || at > 0.5f;
            }
            double was = 1e-12, is = 1e-12;
            const bool shown = isComp (seat) || seat == seatEss;
            if (seat == seatWide && (wants || g->mix > 0)) { opening.add (y, m, 1 - std::exp (-m / (0.3 * rate))); help.widthBefore = opening.width(); }
            if (shown) for (int i = 0; i < m; ++i) was += y[0][i] * y[0][i];
            play (*g, y, channels, m, level, gainOf (trim) / level, wants, gainOf (trim) / level, nullptr);
            if (shown)                                          // for the picture: what it does to the level at this moment
            {
                for (int i = 0; i < m; ++i) is += y[0][i] * y[0][i];
                auto& meter = seat == seatEss ? essNow : rideNow;
                const auto change = was / m > 1e-7 ? (float) juce::jlimit (-24.0, 24.0, 10 * std::log10 (is / was)) : 0.0f;
                meter += (1 - (float) std::exp (-m / (0.05 * rate))) * (change - meter);
            }
        }
        done += m;
    }

    // What the guests do is taken out of VocalLens's own chain, and what they miss is added there
    for (int seat = 0; seat < kSeats; ++seat)
        if (const auto* g = rig->seat[(size_t) seat].get(); g != nullptr && ! g->dead)
            for (auto& part : g->learned.parts)
            {
                const auto at = now[(size_t) part.control];
                if (seat == seatEq)
                {
                    std::array<float, kShapeBands> curve {};
                    const auto guest = theirs (part.control), share = given[(size_t) part.control];
                    part.map.look (guest, [] (int, float) {}, &curve);
                    auto only = neutral();
                    only[(size_t) part.control] = guest;
                    if (const auto x = shapeOf (part.control); part.control == cLowCut) only[x.steep] = part.shape[1]; else { only[x.hz] = part.shape[0]; only[x.steep] = part.shape[1]; }
                    for (int b = 0; b < kShapeBands; ++b) help.fill[(size_t) b] += juce::jlimit (-24.0f, 24.0f, juce::jmax (-24.0f, toneDb (only, shapeHz (b))) - curve[(size_t) b]);
                    help.fills = true;
                    const auto rest = kControlInfo[(size_t) part.control].usual;
                    s[(size_t) part.control] = share >= 1 ? rest : part.control == cLowCut ? at : rest + (1 - share) * (at - rest);
                }
                else if (seat == seatReverb) s[cReverb] = 0;
                else if (seat == seatWide)
                {
                    if (asked[cWidth] <= 0) continue;           // folding together is not its job
                    const auto& rows = part.map.rows;
                    size_t r = 1; while (r + 1 < rows.size() && rows[r].at < at) ++r;
                    const auto share = rows[r - 1].share + (rows[r].share - rows[r - 1].share) * juce::jlimit (0.0f, 1.0f, (at - rows[r - 1].at) / juce::jmax (1.0f, rows[r].at - rows[r - 1].at));
                    s[cWidth] = asked[cWidth] * std::sqrt (juce::jmax (0.0f, 1 - share * share));      // sides that have nothing to do with each other add up as power
                }
                else
                {
                    const auto& rows = part.map.rows;
                    float share = 1;
                    for (size_t r = 1; r < rows.size(); ++r) if (at > rows[r - 1].at) share = rows[r].share;
                    if (isComp (seat)) { help.rides = true; if (seat == seatComp2 || ! two) help.rideMisses = 1 - share; }
                    else s[(size_t) part.control] = asked[(size_t) part.control] * (1 - share);
                }
            }
    measure (loud[1], x, channels, n);
}

void Cast::after (float* const* x, int channels, int n, Chain& chain) noexcept
{
    if (rig == nullptr || fresh) return;
    measure (loud[2], x, channels, n);
    if (auto* g = rig->seat[seatReverb].get(); g != nullptr && ! g->dead)
    {
        const auto amount = now[cReverb] * 0.01f;
        float trim = g->learned.trimDb;
        for (size_t p = 0; p < g->learned.parts.size(); ++p)
        {
            hold (*g, g->learned.parts[p].map, p, now[cReverbSize]);
            g->learned.parts[p].map.look (now[cReverbSize], [] (int, float) {}, nullptr, &trim);
        }
        const auto level = gainOf (kLevel - voiceAt);
        const float* in[] { sent.getReadPointer (0), sent.getReadPointer (1) };
        for (int c = 0; c < 2; ++c) sent.copyFrom (c, 0, x[juce::jmin (c, channels - 1)], n);
        // It steps aside while the voice sings, like VocalLens's own
        const auto heard = 1 - (float) std::exp (-n / (0.008 * rate)), letGo = 1 - (float) std::exp (-n / (0.26 * rate));
        float loudest = 0;
        for (int i = 0; i < n; ++i) loudest = juce::jmax (loudest, std::abs (in[0][i] + in[1][i]) * 0.5f);
        reverbEnv += (loudest * 0.6f > reverbEnv ? heard : letGo) * (loudest * 0.6f - reverbEnv);
        const auto aside = gainOf (-20 * asked[cDuck] * 0.01f * ease (reverbEnv / gainOf (voiceAt + 4) * 1.6f));
        play (*g, x, channels, n, level, amount * amount * gainOf (trim) * aside / level, amount > 0, gainOf (trim) / level, in);
        float most = 0;
        for (int i = 0; i < n; ++i) most = juce::jmax (most, std::abs (x[0][i] - in[0][i]));
        spaceLoud = juce::jmax (most, spaceLoud * std::pow (0.001f, (float) n / (0.4f * (float) rate)));
        chain.doing[(size_t) Module::space] = spaceLoud > 1e-5f ? 20 * std::log10 (spaceLoud) - voiceAt - 12 : 0.0f;
    }
    measure (loud[3], x, channels, n);
    if (rig->seat[seatComp1] != nullptr || rig->seat[seatComp2] != nullptr) chain.doing[(size_t) Module::ride] = rideNow + chain.doing[(size_t) Module::ride];
    if (rig->seat[seatEss] != nullptr && ! rig->seat[seatEss]->dead) chain.doing[(size_t) Module::ess] = juce::jmin (0.0f, essNow);
    if (rig->seat[seatWarm] != nullptr && now[cWarm] > 0) chain.doing[(size_t) Module::warm] = 20 * std::log10 (0.0774f * now[cWarm] * 0.01f + 1e-4f);
    if (weight > 0.15f && loud[0].power > 1e-10 && loud[2].power > 1e-10 && loud[1].power > 1e-10 && loud[3].power > 1e-10)
        chain.extraDb = (float) juce::jlimit (-24.0, 24.0, 10 * std::log10 (loud[1].power / loud[0].power * loud[3].power / loud[2].power));
}

void Cast::wait (float* const* sounds, int count, int n) noexcept
{
    const auto late = rig != nullptr ? rig->late : 0;
    const auto size = line.getNumSamples();
    if (size == 0) return;
    for (int c = 0; c < count; ++c)
    {
        auto* d = line.getWritePointer (c);
        auto at = lineAt;
        for (int i = 0; i < n; ++i)
        {
            d[at] = sounds[c][i];
            const auto back = at - late;
            sounds[c][i] = d[back < 0 ? back + size : back];
            if (++at == size) at = 0;
        }
    }
    lineAt = (lineAt + n) % size;
}

void Cast::fade (float* const* out, int channels, int n) noexcept
{
    const auto goal = hush ? 0.0f : 1.0f;
    if (juce::exactlyEqual (hushGain, goal)) { hushed = goal < 0.5f; if (goal > 0.5f) return; }
    const auto move = (float) (1 / (0.012 * rate));
    for (int i = 0; i < n; ++i)
    {
        hushGain = goal > hushGain ? juce::jmin (goal, hushGain + move) : juce::jmax (goal, hushGain - move);
        for (int c = 0; c < channels; ++c) out[c][i] *= hushGain;
    }
}
}
