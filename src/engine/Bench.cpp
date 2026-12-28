#include "Bench.h"
#include "Chain.h"
#include "Loudness.h"

namespace vl
{
namespace
{
constexpr int kPiece = 512, kSize = 1 << 13;
constexpr float kDeep = -24;                                    // further down than this makes no difference to anybody

bool has (const juce::String& s, std::initializer_list<const char*> words) { for (auto* w : words) if (s.contains (w)) return true; return false; }
float bulge (const Curve48& c)                                  { return *std::max_element (c.begin(), c.end()) - *std::min_element (c.begin(), c.end()); }
float furthest (const Curve48& a, const Curve48& b)             { float d = 0; for (size_t i = 0; i < a.size(); ++i) d = juce::jmax (d, std::abs (a[i] - b[i])); return d; }
float power (const Curve48& c)                                  { float s = 0; for (auto x : c) s += x * x; return s; }
}

float Bench::wanted (Control c, float value, int band) const
{
    auto s = shape;
    for (const auto k : kEqControls) s[(size_t) k] = kControlInfo[(size_t) k].usual;
    s[cRole] = 0; s[cCleanOn] = s[cToneOn] = 1;
    s[(size_t) c] = value;
    return juce::jmax (kDeep, toneDb (s, shapeHz (band)));
}

Bench::Bench (juce::AudioProcessor& plugin, double sampleRate, std::atomic<bool>& stopNow)
    : p (plugin), knobs (plugin.getParameters()), rate (sampleRate), stop (stopNow)
{
    channels = juce::jmax (2, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    work.setSize (channels, kPiece);
    // Many tones at once that repeat exactly: no window needed, and a delay in the plug-in changes nothing. About as loud as a voice
    std::vector<float> tones ((size_t) kSize * 2, 0.0f);
    juce::Random random (7);
    for (int i = 4; i < kSize / 2 - 8; ++i)
    {
        const auto a = 1.0f / std::sqrt ((float) i), turn = random.nextFloat() * juce::MathConstants<float>::twoPi;
        tones[(size_t) i * 2] = a * std::cos (turn); tones[(size_t) i * 2 + 1] = a * std::sin (turn);
        tones[(size_t) (kSize - i) * 2] = tones[(size_t) i * 2]; tones[(size_t) (kSize - i) * 2 + 1] = -tones[(size_t) i * 2 + 1];
    }
    fft.performRealOnlyInverseTransform (tones.data());
    double sum = 0;
    for (int i = 0; i < kSize; ++i) sum += tones[(size_t) i] * tones[(size_t) i];
    const auto gain = (float) (0.1 / std::sqrt (sum / kSize));
    test.setSize (2, kSize);
    for (int c = 0; c < 2; ++c) for (int i = 0; i < kSize; ++i) test.setSample (c, i, gain * tones[(size_t) i]);
}

void Bench::set (int knob, float value)                         { if (std::abs (knobs[knob]->getValue() - value) > 1e-6f) { knobs[knob]->setValue (value); moved = true; } }

void Bench::run (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>* out)
{
    for (int at = 0; at < in.getNumSamples(); at += kPiece)
    {
        const auto n = juce::jmin (kPiece, in.getNumSamples() - at);
        work.setSize (channels, n, false, false, true);
        work.clear();
        for (int c = 0; c < 2; ++c) work.copyFrom (c, 0, in, c, at, n);
        midi.clear();
        p.processBlock (work, midi);
        if (out != nullptr) for (int c = 0; c < 2; ++c) out->copyFrom (c, at, work, juce::jmin (c, juce::jmax (0, p.getTotalNumOutputChannels() - 1)), 0, n);
    }
}

// Listens round after round until nothing changes any more: many plug-ins slide their controls into place
Curve48 Bench::response()
{
    ++measured;
    if (progress) progress (measured);
    juce::AudioBuffer<float> out (2, kSize);
    std::vector<float> now ((size_t) kSize * 2), before ((size_t) kSize * 2);
    for (int i = 0; i < kSize; ++i) before[(size_t) i] = test.getSample (0, i);
    fft.performFrequencyOnlyForwardTransform (before.data());
    Curve48 last {}, c {};
    run (test, nullptr);
    for (int round = 0; round < 8 && ! stop; ++round)
    {
        run (test, &out);
        std::fill (now.begin(), now.end(), 0.0f);
        for (int i = 0; i < kSize; ++i) { const auto x = out.getSample (0, i); now[(size_t) i] = std::isfinite (x) ? x : 0.0f; }
        fft.performFrequencyOnlyForwardTransform (now.data());
        for (int b = 0; b < kShapeBands; ++b)
        {
            const auto line = [&] (float octaves) { return juce::jlimit (4, kSize / 2 - 9, (int) std::lround (shapeHz (b) * std::pow (2.0f, octaves) / rate * kSize)); };
            double a = 0, z = 0;
            for (int i = line (-1.0f / 24), end = juce::jmax (line (1.0f / 24), i); i <= end; ++i) { a += before[(size_t) i] * before[(size_t) i]; z += now[(size_t) i] * now[(size_t) i]; }
            c[(size_t) b] = (float) (10 * std::log10 ((z + 1e-12) / (a + 1e-12)));
        }
        if (round > 0 && furthest (c, last) < 0.12f) break;
        last = c;
    }
    return c;
}

Curve48 Bench::change()
{
    auto c = response();
    for (size_t i = 0; i < c.size(); ++i) c[i] = juce::jmax (kDeep, c[i] - flat[i]);
    return c;
}

std::vector<float> Bench::choices (int knob) const
{
    std::vector<float> all;
    juce::String last;
    constexpr int fine = 120;
    int from = 0;
    for (int i = 0; i <= fine; ++i)
    {
        const auto said = knobs[knob]->getText ((float) i / fine, 40);
        if (i > 0 && said == last) continue;
        if (i > 0) all.push_back ((float) (from + i - 1) / (2 * fine));                    // the middle of each step
        last = said; from = i;
    }
    all.push_back (from == 0 ? 0.5f : (float) (from + fine) / (2 * fine));
    if (all.size() <= 14) return all;
    all.clear();
    for (int i = 0; i <= 10; ++i) all.push_back ((float) i / 10);
    return all;
}

// The mover makes the change, the helpers (pitch, width, shape) give it its form. One after the other is tried until the form is as close as it gets
Bench::Fit Bench::fit (Control c, float sign, int mover, float rest, float end, const std::vector<int>& helpers)
{
    Fit f { mover, rest, end, helpers, {}, 1 };
    Curve48 want;
    for (int b = 0; b < kShapeBands; ++b) want[(size_t) b] = wanted (c, 6 * sign, b);
    const auto all = power (want);
    for (auto h : helpers) f.at.push_back (knobs[h]->getValue());
    const auto were = f.at;
    const auto missing = [&]
    {
        const auto got = change();
        float same = 0;
        for (size_t i = 0; i < got.size(); ++i) same += got[i] * want[i];
        const auto size = power (got), k = size > 0.5f ? juce::jlimit (0.0f, 4.0f, same / size) : 0.0f;       // only the form counts here, the amount comes later
        float left = 0;
        for (size_t i = 0; i < got.size(); ++i) left += juce::square (want[i] - k * got[i]);
        return std::sqrt (left / all);
    };
    set (mover, rest + 0.6f * (end - rest));
    f.miss = missing();
    for (int pass = 0; pass < 2 && ! stop; ++pass)
        for (size_t h = 0; h < helpers.size() && ! stop; ++h)
        {
            const auto options = choices (helpers[h]);
            const bool steps = options.size() < 11 || ! juce::exactlyEqual (options.back(), 1.0f);
            const auto attempt = [&] (float v) { set (helpers[h], v); if (const auto m = missing(); m < f.miss - 1e-4f) { f.miss = m; f.at[h] = v; } };
            if (pass == 0 || steps) for (auto v : options) attempt (v);
            if (! steps) for (float d = pass == 0 ? 0.05f : 0.04f; d > (pass == 0 ? 0.02f : 0.008f); d *= 0.5f) { const auto middle = f.at[h]; for (auto s : { -d, d }) if (middle + s >= 0 && middle + s <= 1) attempt (middle + s); }
            set (helpers[h], f.at[h]);
        }
    set (mover, rest);
    for (size_t h = 0; h < helpers.size(); ++h) set (helpers[h], were[h]);
    if (tell) tell (juce::String (kControlInfo[c].name) + (sign > 0 ? " up" : " down") + " with " + knobs[mover]->getName (40) + ": misses " + juce::String (juce::roundToInt (f.miss * 100)) + "%");
    return f;
}

void Bench::rows (Mapping& m, Control c, float sign, const Fit& f)
{
    std::vector<int> use { f.mover };
    use.insert (use.end(), f.helper.begin(), f.helper.end());
    for (size_t h = 0; h < f.helper.size(); ++h) set (f.helper[h], f.at[h]);
    constexpr int places = 12;
    std::array<Curve48, places + 1> seen {};
    for (int i = 1; i <= places && ! stop; ++i) { set (f.mover, f.rest + (f.end - f.rest) * (float) i / places); seen[(size_t) i] = change(); }
    set (f.mover, f.rest);

    for (auto k : use) if (std::find (m.knob.begin(), m.knob.end(), k) == m.knob.end())      // the other direction may use other controls: they rest in these rows
    {
        m.knob.push_back (k);
        m.steps.push_back (k != f.mover);
        for (auto& r : m.rows) r.value.push_back (knobs[k]->getValue());
    }
    for (const float size : { 0.0f, 1.5f, 3.0f, 4.5f, 6.0f, 9.0f, 12.0f })
    {
        const auto at = sign * size;
        if (size == 0 && ! m.rows.empty()) continue;
        Curve48 want;
        for (int b = 0; b < kShapeBands; ++b) want[(size_t) b] = wanted (c, at, b);
        float best = power (want), where = 0;
        Curve48 comes {};
        for (int i = 0; i < places * 8; ++i)
        {
            const auto lo = (size_t) (i / 8); const auto part = (float) (i % 8 + 1) / 8;
            Curve48 got; float left = 0;
            for (size_t b = 0; b < got.size(); ++b) { got[b] = seen[lo][b] + part * (seen[lo + 1][b] - seen[lo][b]); left += juce::square (want[b] - got[b]); }
            if (left < best) { best = left; where = ((float) lo + part) / places; comes = got; }
        }
        Mapping::Row r; r.at = at; r.curve = comes;
        for (auto k : m.knob)
        {
            const auto h = std::find (f.helper.begin(), f.helper.end(), k);
            r.value.push_back (k == f.mover ? f.rest + where * (f.end - f.rest) : h != f.helper.end() ? f.at[(size_t) (h - f.helper.begin())] : knobs[k]->getValue());
        }
        if (juce::exactlyEqual (size, 6.0f)) m.miss = juce::jmax (m.miss < 1 ? m.miss : 0.0f, std::sqrt (best / power (want)));
        m.rows.push_back (std::move (r));
    }
    std::sort (m.rows.begin(), m.rows.end(), [] (auto& a, auto& b) { return a.at < b.at; });
}

Mapping Bench::learnCut (const std::vector<int>& free, std::vector<bool>& taken)
{
    Mapping m;
    for (auto k : free)
    {
        if (stop || taken[(size_t) k]) continue;
        const auto name = knobs[k]->getName (60).toLowerCase();
        std::vector<int> also; std::vector<float> stands;
        const auto was = knobs[k]->getValue();
        const auto steepen = [&] (int slope)                    // the first step that is steep enough
        {
            const auto steep = 12 * (1 + std::round (shape[cCutSlope]));
            for (int i = 0; i <= 60; ++i) if (knobs[slope]->getText ((float) i / 60, 40).getFloatValue() >= steep) { set (slope, (float) i / 60); break; }
        };
        static constexpr std::initializer_list<const char*> cuts { "hp", "high pass", "highpass", "low cut", "lowcut", "locut", "lo cut" };
        if (has (name, { "shape", "type" }))                    // a band that can be made into a low cut: the pitch is its neighbour
        {
            float cut = -1;
            for (int i = 0; i <= 60 && cut < 0; ++i) if (has (knobs[k]->getText ((float) i / 60, 40).toLowerCase(), { "low cut", "high pass", "highpass", "low-cut" })) cut = (float) i / 60;
            if (cut < 0) continue;
            int pitch = -1, slope = -1;
            const auto band = knobs[k]->getName (60).upToLastOccurrenceOf (" ", false, false);
            for (auto q : free) if (knobs[q]->getName (60).startsWith (band + " "))
            {
                const auto n = knobs[q]->getName (60).toLowerCase();
                if (has (n, { "freq", "frq" })) pitch = q;
                if (has (n, { "slope" })) slope = q;
            }
            if (pitch < 0) continue;
            set (k, cut);
            if (slope >= 0) steepen (slope);
            also = { k }; stands = { cut };
            if (slope >= 0) { also.push_back (slope); stands.push_back (knobs[slope]->getValue()); }
            k = pitch;
        }
        else if (! has (name, cuts) || has (name, { "slope" })) continue;
        else
        {
            for (auto q : free)
                if (const auto n = knobs[q]->getName (60).toLowerCase(); has (n, cuts) && has (n, { "slope" }) && ! taken[(size_t) q]) { steepen (q); also = { q }; stands = { knobs[q]->getValue() }; break; }
            set (k, 1);
        }

        constexpr int places = 40;
        std::array<Curve48, places + 1> seen;
        for (int i = 0; i <= places && ! stop; ++i) { set (k, (float) i / places); seen[(size_t) i] = change(); }
        m.knob = { k }; m.steps = { false };
        for (auto a : also) { m.knob.push_back (a); m.steps.push_back (true); }
        m.miss = 0;
        for (const float hz : { kNoCut, 30.0f, 40.0f, 55.0f, 75.0f, 100.0f, 135.0f, 180.0f, 240.0f, 300.0f })
        {
            Curve48 want; float best = 1e9f; int where = 0;
            for (int b = 0; b < kShapeBands; ++b) want[(size_t) b] = wanted (cLowCut, hz, b);
            for (int i = 0; i <= places; ++i)
            {
                float left = 0;
                for (size_t b = 0; b < want.size(); ++b) left += juce::square (want[b] - seen[(size_t) i][b]);
                if (left < best - 0.01f) { best = left; where = i; }
            }
            Mapping::Row r; r.at = hz; r.curve = seen[(size_t) where]; r.value = { (float) where / places };
            for (float d = 0.5f / places; hz > kNoCut + 1 && d > 0.1f / places && ! stop; d *= 0.5f)
                for (const auto middle = r.value[0]; auto v : { middle - d, middle + d })
                {
                    if (v < 0 || v > 1) continue;
                    set (k, v);
                    const auto c = change(); float left = 0;
                    for (size_t b = 0; b < want.size(); ++b) left += juce::square (want[b] - c[b]);
                    if (left < best) { best = left; r.value[0] = v; r.curve = c; }
                }
            r.value.insert (r.value.end(), stands.begin(), stands.end());
            if (hz > 99 && hz < 101) m.miss = std::sqrt (best / juce::jmax (1.0f, power (want)));
            m.rows.push_back (std::move (r));
        }
        if (m.miss < 0.6f) { for (auto used : m.knob) taken[(size_t) used] = true; set (k, m.rows.front().value[0]); return m; }
        set (k, was);
        m = {};
    }
    return m;
}

Learned Bench::learnEq()
{
    Learned e;
    std::array<Mapping, 4> of;                                  // in the order of kEqControls
    std::vector<int> free;
    std::vector<bool> taken ((size_t) knobs.size(), false);
    std::vector<juce::String> theirs;                           // bands somebody has set up by hand: hands off
    for (int k = 0; k < knobs.size() && free.size() < 40; ++k)
    {
        const auto full = knobs[k]->getName (60);
        const auto name = full.toLowerCase();
        if (! knobs[k]->isAutomatable() || has (name, { "midi cc", "bypass", "solo", "audition", "side chain", "sidechain", "phase", "polarity", "bank", "program", "preset", "analog", "noise", "hum", "vu", "meter",
                "mono", "stereo", "placement", "speaker", "dynam", "thresh", "attack", "release", "comp", "exp", "gate", "ratio", "spectral", "output", "input", "trim", "volume", "power", "in/out", "master", "mix", "oversamp", "quality", "split" })) continue;
        const auto band = full.upToLastOccurrenceOf (" ", false, false);
        if (std::find (theirs.begin(), theirs.end(), band) != theirs.end()) continue;
        if (has (name, { " used" }))
        {
            if (knobs[k]->getValue() > 0.5f && std::find (ours.begin(), ours.end(), k) == ours.end()) theirs.push_back (band);
            else { e.before.push_back ({ k, 1.0f }); set (k, 1.0f); }
            continue;
        }
        if (has (name, { "enable" })) continue;
        free.push_back (k);
    }
    flat = response();
    float middle = 0; int n = 0;
    for (int b = 0; b < kShapeBands; ++b) if (shapeHz (b) > 200 && shapeHz (b) < 5000) { middle += flat[(size_t) b]; ++n; }
    e.trimDb = -middle / (float) n;
    of[0] = learnCut (free, taken);
    for (auto k : free)                                         // a gain that does nothing because the choice beside it says "Off"
    {
        if (stop || taken[(size_t) k] || ! has (knobs[k]->getName (60).toLowerCase(), { "gain", "boost" })) continue;
        const auto rest = knobs[k]->getValue();
        const auto dead = [&] { set (k, rest > 0.5f ? 0.0f : 1.0f); const auto b = bulge (change()); set (k, rest); return b < 1; };
        if (! dead()) continue;
        for (auto h : { k + 1, k - 1 })
        {
            if (std::find (free.begin(), free.end(), h) == free.end() || taken[(size_t) h] || ! has (knobs[h]->getText (knobs[h]->getValue(), 40).toLowerCase(), { "off", "out" })) continue;
            const auto was = knobs[h]->getValue();
            set (h, choices (h).back());
            if (! dead() && bulge (change()) < 1) { e.before.push_back ({ h, knobs[h]->getValue() }); break; }
            set (h, was);
        }
    }
    flat = response();

    struct Mover { int knob; float rest; std::array<float, 2> end; std::array<bool, 2> does; std::vector<int> helpers; };
    std::vector<Mover> movers;
    for (auto k : free)
    {
        if (stop || taken[(size_t) k]) continue;
        const auto rest = knobs[k]->getValue();
        Mover m { k, rest, { 0, 1 }, { false, false }, {} };
        bool up = false, down = false; std::array<float, 2> strong {};
        for (size_t i = 0; i < 2; ++i)
        {
            if (std::abs (m.end[i] - rest) < 0.02f) continue;
            set (k, m.end[i]);
            const auto c = change();
            strong[i] = bulge (c) > 2 ? (std::abs (*std::max_element (c.begin(), c.end())) > std::abs (*std::min_element (c.begin(), c.end())) ? 1.0f : -1.0f) : 0.0f;
            up = up || strong[i] > 0; down = down || strong[i] < 0;
        }
        set (k, rest);
        if (! up && ! down) continue;
        const auto end = m.end;
        if (up)   { m.does[1] = true; m.end[1] = end[strong[0] > 0 ? 0 : 1]; }          // [1]: the end that boosts, [0]: the one that cuts
        if (down) { m.does[0] = true; m.end[0] = end[strong[0] < 0 ? 0 : 1]; }
        movers.push_back (m);
    }
    const auto isMover = [&] (int k) { return std::any_of (movers.begin(), movers.end(), [k] (auto& m) { return m.knob == k; }); };
    for (auto& m : movers)
    {
        const auto end = m.end[m.does[1] ? 1 : 0];
        set (m.knob, m.rest + 0.6f * (end - m.rest));
        const auto as = change();
        for (auto h : free)
        {
            if (stop || taken[(size_t) h] || isMover (h) || (std::abs (h - m.knob) > 7 && knobs[h]->getName (60).upToFirstOccurrenceOf (" ", false, false) != knobs[m.knob]->getName (60).upToFirstOccurrenceOf (" ", false, false))) continue;
            const auto was = knobs[h]->getValue();
            float with = 0, alone = 0;
            for (auto v : { was < 0.5f ? 1.0f : 0.0f, 0.4f })
            {
                set (h, v);
                with = juce::jmax (with, furthest (change(), as));
                set (m.knob, m.rest);
                alone = juce::jmax (alone, bulge (change()), std::abs (change()[20]));
                set (m.knob, m.rest + 0.6f * (end - m.rest));
            }
            set (h, was);
            if (with > 1.0f && alone < 0.35f * with) m.helpers.push_back (h);     // alone it does next to nothing: it only bends what the mover does
        }
        std::stable_sort (m.helpers.begin(), m.helpers.end(), [&] (int a, int b) { const auto pitch = [&] (int k) { return has (knobs[k]->getName (60).toLowerCase(), { "freq", "frq" }) ? 0 : 1; }; return pitch (a) < pitch (b); });
        set (m.knob, m.rest);
    }

    // The best match first, until every control has one or nothing useful is left
    struct Open { size_t place; int side; };
    std::vector<Open> open;
    for (size_t t = 1; t < 4; ++t) for (int s : { 1, 0 }) open.push_back ({ t, s });
    std::array<std::array<bool, 2>, 4> done {};
    std::map<std::tuple<size_t, int, int, size_t>, Fit> known;
    while (! open.empty() && ! stop)
    {
        Fit best; Open whose {};
        for (auto& o : open)
            for (auto& m : movers)
            {
                if (! m.does[(size_t) o.side]) continue;
                const auto& mine = of[o.place].knob;
                const auto isMine = [&] (int k) { return std::find (mine.begin(), mine.end(), k) != mine.end(); };
                if (taken[(size_t) m.knob] && ! isMine (m.knob)) continue;
                std::vector<int> helpers;                       // what another control already holds stays where it is
                for (auto h : m.helpers) if (! taken[(size_t) h] || isMine (h)) helpers.push_back (h);
                const auto key = std::tuple (o.place, o.side, m.knob, helpers.size());
                if (! known.contains (key))
                {
                    if (best.miss < 0.08f) continue;            // good enough
                    known[key] = fit (kEqControls[o.place], o.side ? 1.0f : -1.0f, m.knob, m.rest, m.end[(size_t) o.side], helpers);
                }
                if (const auto& f = known[key]; f.miss < best.miss) { best = f; whose = o; }
            }
        if (best.mover < 0 || best.miss > 0.75f) break;
        auto& m = of[whose.place];
        rows (m, kEqControls[whose.place], whose.side ? 1.0f : -1.0f, best);
        done[whose.place][(size_t) whose.side] = true;
        for (auto k : m.knob) taken[(size_t) k] = true;
        std::erase_if (open, [&] (auto& o) { return o.place == whose.place && o.side == whose.side; });
    }
    for (size_t t = 1; t < 4; ++t) if (of[t].works()) rests (of[t], done[t][0], done[t][1]);
    for (size_t t = 0; t < 4; ++t) if (of[t].works()) { e.parts.push_back ({ kEqControls[t], std::move (of[t]) }); e.parts.back().learnedFor (shape); }
    for (auto& p : e.parts)
        if (Learned::Part usual { p.control, {} }; usual.learnedFor (neutral()), ! usual.fits (shape) && p.map.miss > kMatches) { p.tried = p.wants (shape); p.shape = { -1, -1 }; }        // moved, and out of its reach
    return e;
}

// A direction the plug-in cannot do: its controls rest, and VocalLens does it all
void Bench::rests (Mapping& m, bool cuts, bool boosts)
{
    auto& r = m.rows;
    if (! cuts)   { auto rest = r.front(); rest.at = -12; rest.curve = {}; r.insert (r.begin(), rest); }
    if (! boosts) { auto rest = r.back(); rest.at = 12; rest.curve = {}; r.push_back (rest); }
}

void Bench::reshape (Learned& l)
{
    for (auto& p : l.parts) p.map.look (p.control == cLowCut ? kNoCut : 0.0f, [&] (int k, float v) { set (k, v); });
    flat = response();
    for (auto& p : l.parts)
    {
        if (stop || p.fits (shape)) continue;
        Mapping m;
        const auto& was = p.map;
        if (p.control == cLowCut)
        {
            std::vector<bool> taken ((size_t) knobs.size(), false);
            m = learnCut (was.knob, taken);
        }
        else
        {
            std::vector<int> helpers;
            for (size_t k = 0; k < was.knob.size(); ++k) if (was.steps[k]) helpers.push_back (was.knob[k]);
            const auto rest = std::min_element (was.rows.begin(), was.rows.end(), [] (auto& a, auto& b) { return std::abs (a.at) < std::abs (b.at); });
            std::array<bool, 2> done {};
            for (const int side : { 1, 0 })
            {
                const auto& far = side ? was.rows.back() : was.rows.front();
                size_t mover = was.knob.size();
                for (size_t k = 0; k < was.knob.size(); ++k) if (! was.steps[k] && std::abs (far.value[k] - rest->value[k]) > 1e-3f && (mover == was.knob.size() || std::abs (far.value[k] - rest->value[k]) > std::abs (far.value[mover] - rest->value[mover]))) mover = k;
                if (mover == was.knob.size() || stop) continue;
                const auto f = fit (p.control, side ? 1.0f : -1.0f, was.knob[mover], rest->value[mover], far.value[mover] > rest->value[mover] ? 1.0f : 0.0f, helpers);
                if (f.miss > 0.75f) continue;
                rows (m, p.control, side ? 1.0f : -1.0f, f);
                done[(size_t) side] = true;
            }
            if (m.works()) rests (m, done[0], done[1]);
        }
        if (stop) return;
        if (m.works() && m.miss < kMatches) { p.map = std::move (m); p.learnedFor (shape); }
        else p.tried = p.wants (shape);                         // it has no control for that. VocalLens goes on doing it itself
        p.map.look (p.control == cLowCut ? kNoCut : 0.0f, [&] (int k, float v) { set (k, v); });
    }
}

//============================================================================== one amount
Bench::Sound Bench::render (const Sound& in)
{
    ++measured;
    if (progress) progress (measured);
    const auto late = juce::jlimit (0, (int) rate * 2, p.getLatencySamples()), n = in.getNumSamples();
    if (std::exchange (moved, false))                           // many plug-ins slide a control into place, some for a second. Wait until the level stands still
    {
        const auto head = juce::jmin (n, (int) (0.2 * rate));
        const Sound start (const_cast<float* const*> (in.getArrayOfReadPointers()), 2, head);
        Sound heard (2, head);
        double last = 0;
        for (int turn = 0; turn < 12 && ! stop; ++turn)
        {
            run (start, &heard);
            double power = 1e-14;
            for (int i = head / 2; i < head; ++i) power += juce::square ((double) heard.getSample (0, i));
            const auto db = 10 * std::log10 (power);
            if (turn > 0 && std::abs (db - last) < 0.08) break;
            last = db;
        }
    }
    Sound longer (2, n + late), out (2, n + late), result (2, n);
    longer.clear();
    for (int c = 0; c < 2; ++c) longer.copyFrom (c, 0, in, c, 0, n);
    // A trial version falls silent now and then. Learned from that, it would be made far too loud: listen again until the silence is over
    const auto most = in.getMagnitude (0, n);
    const auto piece = (int) (0.02 * rate);
    for (int heard = 0, last = -1; ; )
    {
        run (longer, &out);
        for (int c = 0; c < 2; ++c)
        {
            result.copyFrom (c, 0, out, c, late, n);
            for (int i = 0; i < n; ++i) if (! std::isfinite (result.getSample (c, i))) result.setSample (c, i, 0);
        }
        int loud = 0, silent = 0;
        for (int i = 0; i + piece <= n; i += piece) if (in.getMagnitude (i, piece) > 0.25f * most) { ++loud; silent += result.getMagnitude (i, piece) < 1e-7f; }
        heard += n + late;
        if (silent <= pauses || stop || heard > (int) (15 * rate)) return result;
        if (silent == last && silent < loud) { pauses = silent; return result; }
        last = silent;
    }
}

Bench::Sound Bench::own (const Sound& in, float voiceAt, std::initializer_list<std::pair<Control, float>> controls) const
{
    auto s = neutral();
    s[cVoiceAt] = voiceAt;
    for (auto& [c, v] : controls) s[(size_t) c] = v;
    auto chain = std::make_unique<Chain>();
    chain->prepare (rate);
    Sound out (in), nobody (2, in.getNumSamples());
    nobody.clear();
    float* x[] { out.getWritePointer (0), out.getWritePointer (1) };
    const float* side[] { nobody.getReadPointer (0), nobody.getReadPointer (1) };
    chain->process (x, 2, side, in.getNumSamples(), s, 120);
    return out;
}

// A buzz through three vowels, in syllables of different loudness, with a hiss between some of them
Bench::Sound Bench::singing (double rate, float lufs)
{
    const auto quiet = (int) (0.4 * rate), n = quiet + (int) (2.8 * rate);
    Sound s (2, n);
    juce::Random random (3);
    Svf vowel[3], hiss;
    constexpr float hz[] { 650, 1250, 2700 }, much[] { 1, 0.6f, 0.35f }, loud[] { 0.6f, 1, 0.45f, 0.85f, 1, 0.35f, 0.8f, 1, 0.55f, 0.9f, 0.7f, 1 };
    for (int i = 0; i < 3; ++i) vowel[i].bell (std::tan (juce::MathConstants<float>::pi * hz[i] / (float) rate), 4, 16 * much[i]);
    hiss.highPass (std::tan (juce::MathConstants<float>::pi * 6500 / (float) rate), 0.7f);
    double phase = 0, low = 0;
    for (int i = 0; i < n; ++i)
    {
        const auto t = (double) i / rate, beat = t / 0.27;
        const auto at = (int) beat; const auto in = (float) (beat - at);
        phase += (190 + 45 * std::sin (0.9 * at) + 4 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t)) / rate;
        if (phase >= 1) phase -= 1;
        low += 0.25 * ((2 * phase - 1) - low);
        float x = (float) low * 0.25f;
        for (auto& v : vowel) x = v.next (x, 0);
        const auto body = std::sin (juce::MathConstants<float>::pi * juce::jlimit (0.0f, 1.0f, in / 0.82f));
        x *= loud[at % 12] * std::sqrt (juce::jmax (0.0f, body));
        const auto s0 = hiss.next (random.nextFloat() * 2 - 1, 0);
        if (at % 3 == 1 && in > 0.72f) x += 0.35f * s0 * std::sin (juce::MathConstants<float>::pi * (in - 0.72f) / 0.28f);
        s.setSample (0, i, x); s.setSample (1, i, x);
    }
    double power = 0; KWeight k; k.prepare (rate, false);
    for (int i = 0; i < n; ++i) { const auto y = k.next (s.getSample (0, i)); if (i >= quiet) power += 2 * y * y; }
    s.applyGain (0, n, (float) toGain (lufs - toLufs (power / (n - quiet))));
    s.applyGain (0, quiet, 0.02f);
    return s;
}

Bench::Heard Bench::heldBack (const Sound& in, const Sound& out, double rate)
{
    const auto step = (int) (0.02 * rate), quiet = (int) (0.4 * rate) / step;
    std::vector<double> a, b;
    for (int at = 0; at + step <= in.getNumSamples(); at += step)
    {
        double x = 1e-14, y = 1e-14;
        for (int c = 0; c < 2; ++c) for (int i = at; i < at + step; ++i) { x += juce::square ((double) in.getSample (c, i)); y += juce::square ((double) out.getSample (c, i)); }
        a.push_back (x); b.push_back (y);
    }
    Heard h;
    if ((int) a.size() <= quiet + 4) return h;
    double qa = 0, qb = 0, sa = 0, sb = 0, sum = 0; int n = 0;
    for (int i = quiet / 3; i < quiet - 1; ++i) { qa += a[(size_t) i]; qb += b[(size_t) i]; }
    h.rest = (float) (10 * std::log10 (qb / qa));
    const auto top = *std::max_element (a.begin() + quiet + 2, a.end());
    for (size_t i = (size_t) quiet + 2; i < a.size(); ++i) if (a[i] > top * 0.02) { sa += a[i]; sb += b[i]; sum += 10 * std::log10 (b[i] / a[i]); ++n; }
    h.gain = (float) (10 * std::log10 (sb / sa));
    h.back = h.rest - (float) (sum / juce::jmax (1, n));
    return h;
}

// Which of the plug-in's controls makes the amount, and where it has to stand
Mapping Bench::learnAmount (const std::vector<float>& at, const std::function<float (float)>& wants, std::initializer_list<const char*> names,
                            const std::function<Amount (float, bool)>& measure, float close, bool onlyNamed)
{
    Mapping m;
    const auto top = at.back(), most = wants (top);
    std::vector<std::pair<int, int>> order;                     // names that mean the amount in most plug-ins come first
    for (int k = 0; k < knobs.size() && order.size() < 48; ++k)
    {
        const auto name = knobs[k]->getName (60).toLowerCase();
        if (! knobs[k]->isAutomatable() || has (name, { "midi cc", "bypass", "solo", "listen", "audition", "power", "enable", "on/off", "bank", "program", "preset", "noise", "hum", "vu", "meter", "oversamp", "quality", "lookahead", "link" }) || (! onlyNamed && name.contains ("stereo"))) continue;
        int rank = 100;
        int i = 0;
        for (auto* n : names) { if (name.contains (n)) { rank = i; break; } ++i; }
        order.push_back ({ rank, k });
    }
    std::stable_sort (order.begin(), order.end(), [] (auto& a, auto& b) { return a.first < b.first; });

    const auto bandless = [&] (int k) { auto n = knobs[k]->getName (60); for (auto* d : { "1", "2", "3", "4", "5", "6" }) n = n.replace (juce::String ("Band ") + d, "Band"); return n; };
    const auto bands = [&] (int k)                              // a width for every band: they move together
    {
        std::vector<int> all { k };
        if (onlyNamed && bandless (k) != knobs[k]->getName (60)) for (auto& o : order) if (o.second != k && bandless (o.second) == bandless (k)) all.push_back (o.second);
        return all;
    };
    int best = -1; float reach = 0;
    for (auto [rank, k] : order)
    {
        if (stop || (rank == 100 && (best >= 0 || onlyNamed))) break;
        const auto all = bands (k);
        if (std::ranges::any_of (all, [k = k] (int b) { return b < k; })) continue;       // seen with its first band
        std::vector<float> was; for (int b : all) was.push_back (knobs[b]->getValue());
        float lowest = 1e9f, highest = -1e9f;
        for (auto v : { 0.0f, 0.12f, 0.25f, 0.5f, 0.8f, 1.0f })
        {
            for (int b : all) set (b, v);
            const auto x = measure (top, true);
            if (std::abs (x.gain) < 45) { lowest = juce::jmin (lowest, x.much); highest = juce::jmax (highest, x.much); }
        }
        for (size_t i = 0; i < all.size(); ++i) set (all[i], was[i]);
        const auto r = juce::jmin (highest, most) - juce::jmax (0.0f, lowest);
        if (tell) tell ("  " + knobs[k]->getName (40) + ": from " + juce::String (lowest, 2) + " to " + juce::String (highest, 2) + ", wanted " + juce::String (most, 2));
        if (r > reach + 0.05f * most && r > 0.35f * most) { reach = r; best = k; }
        if (reach > 0.65f * most) break;
    }
    if (best < 0) return m;
    const auto twin = [&]                                       // left and right have a control each
    {
        const auto mine = knobs[best]->getName (60);
        for (int k = 0; k < knobs.size() && k < 200; ++k)
            for (auto& [l, r] : { std::pair { "Left", "Right" }, { " L", " R" }, { "(L)", "(R)" } })
                if (k != best && mine.contains (l) && knobs[k]->getName (60) == mine.replace (l, r).replace ("Lat", "Vert")) return k;
        return -1;
    }();
    m.knob = bands (best);
    if (twin >= 0) m.knob.push_back (twin);
    const auto turn = [&] (float v) { for (int k : m.knob) set (k, v); };

    constexpr int places = 24;
    std::array<Amount, places + 1> seen;
    for (int i = 0; i <= places && ! stop; ++i) { turn ((float) i / places); seen[(size_t) i] = measure (top, false); }
    const auto heard = [&] (int i) { return std::abs (seen[(size_t) i].gain) < 45; };          // an input control starts at silence
    int first = 0, last = places;
    while (first < places && ! heard (first)) ++first;
    while (last > first && ! heard (last)) --last;
    const bool upwards = seen[(size_t) last].much > seen[(size_t) first].much;
    if (tell) { juce::String t; for (auto& a : seen) t << juce::String (a.much, 1) << "/" << juce::String (a.gain, 0) << " "; tell ("  curve: " + t); }
    const auto place = [&] (int i) { return (size_t) (upwards ? i : places - i); };       // from little to much
    const auto audible = [&] (int i) { return heard ((int) place (i)); };
    int end = 0;
    for (int i = 0; i <= places; ++i) if (audible (i)) { if (! audible (end) || seen[place (i)].much > seen[place (end)].much) end = i; if (seen[place (i)].much >= 1.25f * most) break; }
    int rest = end;                                             // from there back to the last place where nothing happens yet
    while (rest > 0 && audible (rest - 1) && seen[place (rest)].much > juce::jmax (close, 0.04f * most)) --rest;
    const auto valueOf = [&] (float i) { const auto v = i / places; return upwards ? v : 1 - v; };

    m.steps.assign (m.knob.size(), false); m.miss = 0;
    float from = (float) rest;
    for (auto a : at)
    {
        if (stop) break;
        const auto want = wants (a);
        Mapping::Row row; row.at = a;
        if (want <= close * 0.5f) { turn (valueOf (from)); row.value.assign (m.knob.size(), valueOf (from)); row.trimDb = -measure (a, false).gain; m.rows.push_back (row); continue; }
        float lo = from, hi = (float) end, v = hi, much = 0, gain = 0;      // halving is safe with any curve, also with steps
        for (int i = (int) from; i < end; ++i) if (seen[place (i + 1)].much >= want) { lo = juce::jmax (from, (float) i - 1); hi = juce::jmin ((float) end, (float) i + 2); break; }
        float bestOff = 1e9f;
        for (int again = 0; again < 8 && ! stop; ++again)
        {
            const auto middle = 0.5f * (lo + hi);
            turn (valueOf (middle));
            const auto x = measure (a, false);
            if (std::abs (x.much - want) < bestOff) { bestOff = std::abs (x.much - want); v = middle; much = x.much; gain = x.gain; }
            if (bestOff < close) break;
            (x.much < want ? lo : hi) = middle;
        }
        row.value.assign (m.knob.size(), valueOf (v)); row.trimDb = -gain; row.share = juce::jlimit (0.0f, 1.0f, much / want);
        if (row.share > 0.95f) row.share = 1;
        m.miss = juce::jmax (m.miss, bestOff / most);
        if (tell) tell ("  at " + juce::String (a, 1) + ": wanted " + juce::String (want, 2) + ", got " + juce::String (much, 2) + " with " + knobs[best]->getText (valueOf (v), 30));
        m.rows.push_back (row);
        from = v;
    }
    if (stop || m.rows.empty()) return {};                      // interrupted: half a mapping is none
    turn (m.rows.front().value[0]);
    return m;
}

Learned Bench::learnComp (const std::function<const Sound& (float)>& sung, const std::function<float (float)>& already, float share)
{
    Learned l;
    auto map = learnAmount ({ kRideAt.begin(), kRideAt.end() }, [&] (float at) { return juce::jmax (0.0f, share * at * kHoldsBack - already (at)); },
        { "peak reduction", "threshold", "thresh", "compress", "input", "amount", "reduction", "squash", "drive" },
        [&] (float at, bool brief)
        {
            const auto& all = sung (at);
            const Sound part (const_cast<float* const*> (all.getArrayOfReadPointers()), 2, brief ? juce::jmin (all.getNumSamples(), (int) (1.7 * rate)) : all.getNumSamples());
            const auto h = heldBack (part, render (part), rate);
            return Amount { h.back, h.gain };
        }, 0.12f);
    if (map.works()) l.parts.push_back ({ cRide, std::move (map) });
    return l;
}

float Bench::placeOf (float much, const std::vector<float>& at, const std::function<float (float)>& wants)
{
    for (size_t i = 0; i < at.size(); ++i)
        if (const auto here = wants (at[i]); here >= much)
        {
            if (i == 0) return at[0];
            const auto before = wants (at[i - 1]);
            return at[i - 1] + (at[i] - at[i - 1]) * juce::jlimit (0.0f, 1.0f, (much - before) / juce::jmax (1e-6f, here - before));
        }
    return at.back();
}

Learned Bench::learnEss (float voiceAt)
{
    Learned l;
    const auto in = singing (rate, voiceAt);
    // How much less there is above 5.5 kHz in the hisses, against what happens to the rest
    const auto less = [this] (const Sound& a, const Sound& b)
    {
        const auto step = (int) (0.01 * rate);
        std::array<Svf, 2> high; for (auto& h : high) h.highPass (std::tan (juce::MathConstants<float>::pi * 5500 / (float) rate), 0.7f);
        struct Frame { double x = 0, y = 0, all = 0, out = 0; };
        std::vector<Frame> frames;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            if (i % step == 0) frames.push_back ({});
            const auto x = a.getSample (0, i), y = b.getSample (0, i), hx = high[0].next (x, 0), hy = high[1].next (y, 0);
            auto& f = frames.back(); f.x += hx * hx; f.y += hy * hy; f.all += x * x; f.out += y * y;
        }
        double top = 0, sx = 1e-14, sy = 1e-14, vx = 1e-14, vy = 1e-14;
        for (auto& f : frames) top = juce::jmax (top, f.x);
        for (size_t i = (size_t) (0.42 * rate / step); i < frames.size(); ++i) { const auto& f = frames[i]; if (f.x > 0.15 * top && f.x > 0.5 * f.all) { sx += f.x; sy += f.y; } else { vx += f.all; vy += f.out; } }
        const auto voice = 10 * std::log10 (vy / vx);
        return Amount { (float) (voice - 10 * std::log10 (sy / sx)), (float) voice };
    };
    std::map<float, float> known;
    const std::vector<float> places { 0, 25, 50, 75, 100 };
    const auto wants = [&] (float at) { auto [i, isNew] = known.try_emplace (at, 0.0f); if (isNew) i->second = at > 0 ? less (in, own (in, voiceAt, { { cEss, at } })).much : 0; return i->second; };
    const auto stood = less (in, render (in)).much;
    l.stands = placeOf (stood, places, wants);
    if (keeps) known[100] = juce::jmax (wants (100), stood);    // the end of the dial is then what was chosen
    auto map = learnAmount (places, wants,
        { "threshold", "thresh", "sens", "amount", "s-reduc", "reduction", "range", "depth", "ess" }, [&] (float, bool) { return less (in, render (in)); }, 0.25f);
    if (map.works()) l.parts.push_back ({ cEss, std::move (map) });
    return l;
}

// How loud this is to the ear, from there to the end. A test tone would not notice a preset that is far brighter or darker
static double loudFrom (const Bench::Sound& b, int from, double rate)
{
    double sum = 1e-14;
    for (int c = 0; c < 2; ++c) { KWeight ear; ear.prepare (rate, true); for (int i = 0; i < b.getNumSamples(); ++i) { const auto y = ear.next (b.getSample (c, i)); if (i >= from) sum += y * y; } }
    return sum;
}

Learned Bench::learnWarm (float voiceAt)
{
    Learned l;
    // A low tone: everything that comes out at its multiples is new. In percent, like a data sheet
    const auto n = (int) (0.35 * rate), from = (int) (0.15 * rate); const auto hz = 220.0;
    Sound tone (2, n);
    const auto level = (float) (toGain (voiceAt) * 1.4);
    for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) tone.setSample (c, i, level * juce::jmin (1.0f, (float) i / (0.02f * (float) rate)) * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
    const auto dirt = [&] (const Sound& b)
    {
        const auto length = (int) (std::floor ((n - from) * hz / rate) * rate / hz);
        const auto part = [&] (int k) { std::complex<double> z; for (int i = 0; i < length; ++i) z += (double) b.getSample (0, from + i) * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * k * i / rate); return std::abs (z) * 2 / length; };
        const auto first = juce::jmax (1e-9, part (1)); double sum = 0;
        for (int k = 2; k <= 9; ++k) sum += juce::square (part (k));
        return Amount { (float) (100 * std::sqrt (sum) / first), (float) (20 * std::log10 (first / level)) };
    };
    std::map<float, float> known;
    const std::vector<float> places { 0, 25, 50, 75, 100 };
    const auto wants = [&] (float at) { auto [i, isNew] = known.try_emplace (at, 0.0f); if (isNew) i->second = at > 0 ? dirt (own (tone, voiceAt, { { cWarm, at } })).much : 0; return i->second; };
    const auto stood = dirt (render (tone)).much;
    l.stands = placeOf (stood, places, wants);
    if (keeps) known[100] = juce::jmax (wants (100), stood);    // the end of the dial is then what was chosen
    auto map = learnAmount (places, wants,
        { "drive", "saturation", "amount", "warm", "input", "harmonic", "tape", "dirt", "gain" }, [&] (float, bool) { return dirt (render (tone)); }, 0.15f);
    if (map.works())
    {
        const auto sung = singing (rate, voiceAt); const auto was = loudFrom (sung, 0, rate);
        for (auto& row : map.rows) { for (size_t k = 0; k < map.knob.size(); ++k) set (map.knob[k], row.value[k]); row.trimDb = (float) (10 * std::log10 (was / loudFrom (render (sung), 0, rate))); }
        l.parts.push_back ({ cWarm, std::move (map) });
    }
    return l;
}

// How far it opens a voice that comes out of the middle: the sides against the middle. Sides that are only the middle again are a voice moved to one side, and don't count.
// Has it a control for the width, that is turned. Has it none, a doubler for example, it plays as it stands and Width says how much of it is heard.
Learned Bench::learnWide (float voiceAt)
{
    Learned l;
    const auto in = singing (rate, voiceAt);
    const auto from = (int) (0.4 * rate), n = in.getNumSamples();
    const auto opened = [&] (const Sound& b)
    {
        double middle = 1e-14, side = 0, both = 0;
        for (int i = from; i < n; ++i) { const double m = b.getSample (0, i) + b.getSample (1, i), s = b.getSample (0, i) - b.getSample (1, i); middle += m * m; side += s * s; both += m * s; }
        return (float) std::sqrt (juce::jmax (0.0, side - both * both / middle) / middle);
    };
    struct Own { float much = 0; double loud = 0; };
    std::map<float, Own> known;
    const std::vector<float> places { 0, 25, 50, 75, 100 };
    const auto mine = [&] (float at) -> const Own& { auto [i, isNew] = known.try_emplace (at); if (isNew) { const auto o = own (in, voiceAt, { { cWidth, at } }); i->second = { at > 0 ? opened (o) : 0.0f, loudFrom (o, from, rate) }; } return i->second; };
    auto most = mine (100).much;
    const auto wants = [&] (float at) { return at >= 100 ? most : mine (at).much; };
    const auto stands = render (in);
    const auto stood = opened (stands);
    l.stands = placeOf (stood, places, wants);
    if (keeps) most = juce::jmax (most, juce::jmin (3.0f, stood));       // the end of the dial is then what was chosen

    if (stood < 0.02f)                                          // some keep what makes sides out of a middle behind a switch of its own
        for (int k = 0; k < knobs.size() && l.before.empty(); ++k)
            if (const auto name = knobs[k]->getName (60).toLowerCase(); knobs[k]->isAutomatable() && knobs[k]->getNumSteps() == 2 && name.contains ("stereoiz") && has (name, { "enable", " on" })) { set (k, 1); l.before = { { k, 1.0f } }; }
    // Where it doesn't open the voice far enough, VocalLens adds sides of its own, and they are heard too: leave room for them.
    const auto loudAt = [&] (float at, float share) { const auto bare = mine (0).loud; return bare + share * share * (mine (at).loud - bare); };
    auto map = learnAmount (places, wants, { "width", "spread", "widen", "stereoize" }, [&] (float, bool) { return Amount { opened (render (in)), 0 }; }, 0.02f, true);
    if (map.works())
        for (auto& row : map.rows)                              // as loud as VocalLens's own at the same width
        {
            for (size_t k = 0; k < map.knob.size(); ++k) set (map.knob[k], row.value[k]);
            row.trimDb = (float) (10 * std::log10 (loudAt (row.at, row.share) / loudFrom (render (in), from, rate)));
        }
    else if (stood > 0.1f && ! stop)
    {
        const auto ear = [&] (const Sound& b) { Sound e (b); for (int c = 0; c < 2; ++c) { KWeight k; k.prepare (rate, true); for (int i = 0; i < n; ++i) e.setSample (c, i, (float) k.next (e.getSample (c, i))); } return e; };
        const auto a = ear (in), b = ear (stands);
        double aa = 1e-14, ab = 0, bb = 1e-14;
        for (int c = 0; c < 2; ++c) for (int i = from; i < n; ++i) { const double x = a.getSample (c, i), y = b.getSample (c, i); aa += x * x; ab += x * y; bb += y * y; }
        map.miss = 0;
        for (auto at : places)
        {
            Mapping::Row row; row.at = at; row.part = 0;
            float gain = 1, much = 0, lo = 0, hi = 1;
            for (int again = 0; again < 9; ++again)
            {
                const auto p = again == 0 ? 1.0f : 0.5f * (lo + hi);
                const double dry = 1 - p, c = dry * dry * aa - mine (at).loud, h = dry * ab;       // so loud that both together are as loud as VocalLens's own
                gain = (float) ((-h + std::sqrt (juce::jmax (0.0, h * h - bb * c))) / bb);
                Sound sum (in); for (int k = 0; k < 2; ++k) { sum.applyGain (k, 0, n, 1 - p); sum.addFrom (k, 0, stands, k, 0, n, gain); }
                much = opened (sum); row.part = p;
                if (again == 0 && much <= wants (at)) break;
                (much < wants (at) ? lo : hi) = p;
            }
            if (at <= 0) row.part = 0;
            row.trimDb = row.part > 0 ? juce::jlimit (-40.0f, 40.0f, 20 * std::log10 (juce::jmax (1e-4f, gain / row.part))) : 0.0f;
            row.share = at > 0 ? juce::jlimit (0.0f, 1.0f, much / wants (at)) : 1.0f;
            if (row.share > 0.95f) row.share = 1;
            else row.trimDb = (float) (10 * std::log10 (loudAt (at, row.share) / bb));       // all of it is heard
            map.miss = juce::jmax (map.miss, 1 - row.share);
            if (tell) tell ("  at " + juce::String (at, 0) + ": wanted " + juce::String (wants (at), 2) + ", got " + juce::String (much, 2) + " with " + juce::String (100 * row.part, 0) + "% of it, " + juce::String (row.trimDb, 1) + " dB");
            map.rows.push_back (row);
        }
        map.rows[0].trimDb = map.rows[1].trimDb;
    }
    if (map.works()) l.parts.push_back ({ cWidth, std::move (map) });
    return l;
}

Learned Bench::learnReverb (float voiceAt)
{
    Learned l;
    const auto n = (int) (4.0 * rate), burst = (int) (0.25 * rate);
    Sound in (2, n);
    in.clear();
    juce::Random random (5);
    Svf low; low.highPass (std::tan (juce::MathConstants<float>::pi * 300 / (float) rate), 0.7f);
    const auto level = (float) toGain (voiceAt + 4);
    float soft = 0;
    for (int i = 0; i < burst; ++i) { soft += 0.3f * (random.nextFloat() * 2 - 1 - soft); const auto x = level * 2.5f * low.next (soft, 0); in.setSample (0, i, x); in.setSample (1, i, x); }
    struct Tail { double dry = 0, power = 0; float seconds = 0; };
    const auto tail = [&] (const Sound& b)
    {
        Tail t; double inPower = 1e-14, cross = 0;
        for (int i = 0; i < burst; ++i) { inPower += juce::square ((double) in.getSample (0, i)); cross += (double) in.getSample (0, i) * b.getSample (0, i); }
        t.dry = std::abs (cross) / inPower;
        std::vector<double> left ((size_t) (n - burst) + 1, 0.0);
        for (int i = n - 1; i >= burst; --i) left[(size_t) (i - burst)] = left[(size_t) (i - burst) + 1] + juce::square ((double) b.getSample (0, i)) + juce::square ((double) b.getSample (1, i));
        t.power = left[0] + 1e-14;
        size_t a = 0, z = 0;                                    // Schroeder: how long from 3 to 23 dB down, times three
        while (a < left.size() && left[a] > 0.5 * t.power) ++a;
        z = a;
        while (z < left.size() && left[z] > 0.005 * t.power) ++z;
        t.seconds = (float) (3.0 * (double) (z - a) / rate);
        return t;
    };
    float mostWet = -1; int wet = -1;
    for (int k = 0; k < knobs.size() && k < 200; ++k)           // only its room is wanted: the voice itself never leaves VocalLens
    {
        const auto name = knobs[k]->getName (60).toLowerCase();
        if (! knobs[k]->isAutomatable() || ! has (name, { "mix", "wet", "blend", "balance" })) continue;
        const auto was = knobs[k]->getValue();
        const auto dryWas = tail (render (in)).dry;
        for (auto v : { 1.0f, 0.0f }) { set (k, v); const auto t = tail (render (in)); const auto worth = (float) (dryWas - t.dry); if (t.power > 1e-7 && worth > mostWet + 0.05f) { mostWet = worth; wet = k; l.before = { { k, v } }; } }
        set (k, was);
    }
    for (auto [k, v] : l.before) set (k, v);
    juce::ignoreUnused (wet);
    const auto usual = neutral()[cReverbSize];
    const auto mine = [&] (float seconds) { auto b = own (in, voiceAt, { { cReverb, 100.0f }, { cReverbSize, seconds }, { cDuck, 0.0f } }); for (int c = 0; c < 2; ++c) b.addFrom (c, 0, in, c, 0, n, -1.0f); return tail (b); };
    std::map<float, Tail> known;
    const auto target = [&] (float s) -> const Tail& { auto [i, isNew] = known.try_emplace (s); if (isNew) i->second = mine (s); return i->second; };
    const std::vector<float> places { 0.4f, 0.8f, 1.4f, 2.2f, 3.2f, 4.5f, 6.0f };
    float longest = 0;
    const auto wants = [&] (float s) { return s < places.back() ? target (s).seconds : juce::jmax (longest, target (s).seconds); };
    if (const auto rings = tail (render (in)); rings.power > 1e-9) { l.stands = placeOf (rings.seconds, places, wants); if (keeps) longest = rings.seconds; }
    auto map = learnAmount (places, wants, { "decay", "time", "size", "length", "reverb" },
        [&] (float, bool) { const auto t = tail (render (in)); return Amount { t.power > 1e-9 ? t.seconds : 0.0f, 0 }; }, 0.08f);
    // As loud as VocalLens's room would be after a sung word
    const auto end = (int) (0.6 * rate); const auto sung = singing (rate, voiceAt);
    Sound word (2, end + (int) (1.6 * rate)); word.clear(); for (int c = 0; c < 2; ++c) word.copyFrom (c, 0, sung, c, (int) (1.3 * rate), end);
    const auto quieter = [&] (float s) { return (float) (10 * std::log10 (loudFrom (own (word, voiceAt, { { cReverb, 100.0f }, { cReverbSize, s }, { cDuck, 0.0f } }), end, rate) / loudFrom (render (word), end, rate))); };
    if (map.works())
    {
        for (auto& row : map.rows) { for (size_t k = 0; k < map.knob.size(); ++k) set (map.knob[k], row.value[k]); row.trimDb = quieter (row.at); }
        l.parts.push_back ({ cReverbSize, std::move (map) });
    }
    else l.trimDb = quieter (usual);
    if (tell) tell ("  dry voice that still comes through: " + juce::String (tail (render (in)).dry, 3));
    return l;
}
}
