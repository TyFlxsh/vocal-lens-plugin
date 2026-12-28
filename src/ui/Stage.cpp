#include "Stage.h"

namespace vl::ui
{
float hzOf (int band)            { return kLowHz * std::pow (kHighHz / kLowHz, (float) band / (float) (kBands - 1)); }
float bandOf (float hz)          { return (float) (kBands - 1) * std::log (hz / kLowHz) / std::log (kHighHz / kLowHz); }

float zoneAverage (const Curve& c, const Zone& z)
{
    float sum = 0; int n = 0;
    for (int i = 0; i < kBands; ++i)
        if (const auto hz = hzOf (i); hz >= z.low && hz <= z.high) { sum += c[(size_t) i]; ++n; }
    return sum / (float) juce::jmax (1, n);
}

float at (const Curve& c, float x)
{
    const auto t = juce::jlimit (0.0f, (float) (kBands - 1), (x - kLeft) / kWide * (float) (kBands - 1));
    const auto i = juce::jmin (kBands - 2, (int) t);
    return mix (c[(size_t) i], c[(size_t) i + 1], t - (float) i);
}

Place::Place (juce::Rectangle<int> window)
{
    const auto w = (float) juce::jmax (1, window.getWidth()), h = (float) juce::jmax (1, window.getHeight());
    u = juce::jmin (w / 1280.0f, h / 800.0f);
    x = (w - 1280.0f * u) * 0.5f;
    y = (h - 800.0f * u) * 0.5f;
    onto = juce::AffineTransform::scale (u).translated (x, y);
    seen = { -x / u, -y / u, w / u, h / u };
}

juce::Rectangle<int> Place::box (float bx, float by, float w, float h) const
{
    return juce::Rectangle<float> (x + bx * u, y + by * u, w * u, h * u).toNearestInt();
}

//==============================================================================
bool Heights::advance (const Live& heard, float seconds, bool onBeat)
{
    bool moved = false;
    const auto follow = [&] (float& value, float target, float speed)
    {
        const auto d = target - value;
        if (std::abs (d) < 0.0008f) return;
        value += d * ease (speed, seconds);
        moved = true;
    };
    const bool sung = heard.voiceHeard && heard.singing;
    float loudest = kSilent;
    for (size_t i = 0; i < kBands; ++i)
        loudest = juce::jmax (loudest, heard.beatArrived ? heard.beat[i] : kSilent, sung ? juce::jmax (heard.voice[i], heard.before[i]) : kSilent);
    if (loudest > kSilent + 20.0f)
    {
        const auto room = top - loudest, was = top;
        if (! topKnown)        { top = loudest + 6.0f; topKnown = true; }
        else if (room < 2.0f)  top += (loudest + 4.0f - top) * ease (4, seconds);
        else if (room > 14.0f) top += (loudest + 12.0f - top) * ease (0.5f, seconds);
        moved = moved || std::abs (top - was) > 0.01f;
    }

    const auto height = [this] (float db)    { return topKnown ? juce::jlimit (0.0f, 1.12f, 1.0f + (db - top) / kSpan) : 0.0f; };
    for (size_t i = 0; i < kBands; ++i)
    {
        const auto b = heard.beatArrived ? height (heard.beat[i]) : 0.0f, v = heard.voiceHeard ? height (heard.voice[i]) : 0.0f, r = heard.voiceHeard ? height (heard.before[i]) : 0.0f;
        follow (beat[i],   b, b > beat[i]   ? 20.0f : 6.0f);
        follow (after[i],  v, v > after[i]  ? 20.0f : 8.0f);
        follow (before[i], r, r > before[i] ? 20.0f : 8.0f);
        if (sung && heard.beatArrived)
            gap[i] = gapKnown ? gap[i] + (heard.voice[i] - heard.beat[i] - gap[i]) * ease (0.67f, seconds) : heard.voice[i] - heard.beat[i];
    }
    gapKnown = heard.beatArrived && heard.voiceHeard && (gapKnown || sung);
    for (size_t z = 0; z < kZones.size(); ++z)
    {
        const auto mean = zoneAverage (gap, kZones[z]);
        const bool on = gapKnown && mean < (beatOnTop[z] ? 0.5f : -1.0f);
        if (on != beatOnTop[z]) { beatOnTop[z] = on; moved = true; }
    }

    // A word that shook with every syllable could not be read, and would flash. So its height is rounded across the pitch and slow in time.
    const auto roundOff = [&] (const Curve& from, Curve& body_, Curve& to, float speed, bool shown)
    {
        const bool before_ = moved;
        for (int i = 0; i < kBands; ++i)
        {
            float sum = 0, weight = 0;
            for (int k = -7; k <= 7; ++k) { const auto q = (float) (8 - std::abs (k)); sum += q * from[(size_t) juce::jlimit (0, kBands - 1, i + k)]; weight += q; }
            const auto t = sum / weight;
            follow (body_[(size_t) i], t, (t > body_[(size_t) i] ? 2.8f : 1.1f) * speed);
        }
        const auto b = [&body_] (int i) { return body_[(size_t) juce::jlimit (0, kBands - 1, i)]; };
        for (int i = 0; i < kBands; ++i) to[(size_t) i] = juce::jmin (0.94f, 0.40f + 0.72f * (b (i - 4) + 2 * b (i) + b (i + 4)) / 4.0f);       // under the knobs
        moved = before_ || (moved && shown);
    };
    roundOff (after, body, crest, 1.0f, ! onBeat);
    roundOff (beat, drumBody, drum, 0.2f, onBeat);

    const auto bass = zoneAverage (beat, kZones[0]);
    hit = juce::jmax (hit * std::exp (-7.0f * seconds), clamp ((bass - bassWas) * 6.0f));
    if (hit < 0.01f) hit = 0;
    bassWas = bass;
    return moved || hit > 0;
}

//============================================================================== stripes: every point asks how far it is from the voice and from the knobs. The further away, the older the sound it shows
float Stripes::crestAt (float x, float age) const
{
    const auto row = (float) (head - 2) + between - juce::jlimit (0.0f, 2.9f, age) * kPerSecond;
    const auto r = (int) std::floor (row);
    const auto t = juce::jlimit (0.0f, (float) (kBands - 1), (x - kLeft) / kWide * (float) (kBands - 1));
    const auto i = (size_t) juce::jmin (kBands - 2, (int) t);
    const auto f = t - (float) i;
    const auto &a = rows[(size_t) (r % kRows)].crest, &b = rows[(size_t) ((r + 1) % kRows)].crest;
    return mix (mix (a[i], a[i + 1], f), mix (b[i], b[i + 1], f), row - (float) r);
}

float Stripes::pushAt (int orb, float age) const
{
    return rows[(size_t) ((head - 1 - (int) (juce::jlimit (0.0f, 2.9f, age) * kPerSecond)) % kRows)].push[(size_t) orb];
}

void Stripes::turnTo (int world, juce::Point<float> place)
{
    if (world == now) return;
    was = now;
    now = world;
    from = place;
    front = calm() ? kDone : 0.0f;
}

bool Stripes::advance (float seconds, const Curve& crest, float hit)
{
    bool moved = false;
    const bool still = calm();
    swinging = false;
    for (auto& o : orbs)
    {
        const auto swing = [&] (float& x, float& v, float target, float k)
        {
            if (std::abs (target - x) < 0.05f && std::abs (v) < 1.0f) { moved = moved || ! juce::exactlyEqual (x, target); x = target; v = 0; return; }
            moved = swinging = true;
            if (still) { x = target; v = 0; return; }
            const int steps = 1 + (int) (seconds / 0.008f);
            const auto dt = seconds / (float) steps;
            for (int i = 0; i < steps; ++i) { v += ((target - x) * k - v * 17.0f) * dt; x += v * dt; }
        };
        swing (o.x, o.vx, o.tx, 150); swing (o.y, o.vy, o.ty, 150); swing (o.r, o.vr, o.tr, 210);
        const auto change = (o.was) / juce::jmax (0.004f, seconds);         // the page writes in here how far the value has moved since the last picture
        o.was = 0;
        o.turn += (juce::jlimit (-6.0f, 6.0f, change * 3.0f) - o.turn) * ease (10, seconds);
        o.push = juce::jmax (o.push * std::exp (-5.0f * seconds), juce::jlimit (0.0f, 22.0f, std::abs (change) * 9.0f));
        if (std::abs (o.turn) < 0.01f) o.turn = 0;
        if (o.push < 0.05f) o.push = 0;
        moved = moved || o.turn != 0 || o.push > 0;
    }

    if (still) { for (auto& r : rows) { r.crest = crest; r.push = {}; } }
    else for (between = juce::jmin (8.0f, between + seconds * kPerSecond); between >= 1; between -= 1)
    {
        auto& row = rows[(size_t) (head % kRows)];
        const auto& last = rows[(size_t) ((head - 1) % kRows)];
        float change = 0;
        for (size_t i = 0; i < kBands; ++i) change = juce::jmax (change, std::abs (crest[i] - last.crest[i]));
        row.crest = crest;
        for (size_t i = 0; i < orbs.size(); ++i) { row.push[i] = orbs[i].push; change = juce::jmax (change, orbs[i].push); }
        row.push[7] = hit * 9.0f;
        quiet = juce::jmax (change, hit) < 0.0005f ? quiet + 1 : 0;
        if (++head >= 1000 * kRows) head -= 999 * kRows;
    }
    if (front < kDone) { front = still || front > 1800 ? kDone : front + seconds * (1500.0f + front * 0.8f); moved = swinging = true; }
    return moved || (! still && quiet < kRows);
}

// How far from the voice every outline runs: six edges, a highlight inside five of them, and two soft shadows round each.
static const auto kLevels = []
{
    std::array<float, 23> l {};
    for (size_t k = 0; k < 6; ++k)
    {
        const auto edge = 33.0f * (float) k;
        l[k] = edge;
        if (k > 0) l[5 + k] = edge - 4.0f;
        l[11 + 2 * k] = edge + 11.0f; l[12 + 2 * k] = edge + 4.5f;
    }
    return l;
}();

void Stripes::trace (juce::Rectangle<float> seen)
{
    constexpr float step = 10;
    corner = { seen.getX() - step, seen.getY() - step };
    across = (int) std::ceil (seen.getWidth() / step) + 3;
    down   = (int) std::ceil ((kFloor - corner.y) / step) + 2;
    field.assign ((size_t) (across * down), 1.0e5f);            // the rim lies outside everything, so every outline closes
    for (int j = 1; j < down - 1; ++j)
        for (int i = 1; i < across - 1; ++i)
        {
            const auto x = corner.x + (float) i * step, y = corner.y + (float) j * step;
            auto d = kBase - y - kTall * crestAt (x, 0);
            for (int again = 0; again < 2; ++again)
            {
                const auto far = juce::jmax (d, 0.0f), age = far / 300.0f, w = 8.0f + far * 0.25f;
                d = kBase - y - kTall * (0.25f * (crestAt (x - w, age) + crestAt (x + w, age)) + 0.5f * crestAt (x, age));
            }
            for (int k = 0; k < (int) orbs.size(); ++k)
            {
                const auto& o = orbs[(size_t) k];
                if (o.r < 1) continue;
                auto e = std::hypot (x - o.x, y - o.y) - o.r - 7.0f;
                e -= pushAt (k, juce::jmax (e, 0.0f) / 300.0f);
                const auto h = clamp (0.5f + 0.5f * (e - d) / 54.0f);                // shapes that melt together when they come close
                d = mix (e, d, h) - 54.0f * h * (1 - h);
            }
            const auto s = clamp (d / 60.0f);
            field[(size_t) (j * across + i)] = d - pushAt (7, juce::jmax (d, 0.0f) / 300.0f) * s * s * (3 - 2 * s);
        }

    // Marching squares: a line runs through every square where the field passes its value. Every crossing is named by the grid edge it lies on.
    for (size_t l = 0; l < next.size(); ++l) { next[l].assign ((size_t) (2 * across * down), -1); starts[l].clear(); }
    for (int j = 0; j + 1 < down; ++j)
        for (int i = 0; i + 1 < across; ++i)
        {
            const auto n = (size_t) (j * across + i);
            const auto a = field[n], b = field[n + 1], c = field[n + 1 + (size_t) across], d = field[n + (size_t) across];
            const auto low = juce::jmin (juce::jmin (a, b), juce::jmin (c, d)), high = juce::jmax (juce::jmax (a, b), juce::jmax (c, d));
            for (size_t l = 0; l < next.size(); ++l)
            {
                const auto level = kLevels[l];
                if (level <= low || level > high) continue;
                const int north = 2 * (int) n, west = north + 1, south = north + 2 * across, east = west + 2;
                const auto go = [&] (int from_, int to) { next[l][(size_t) from_] = to; starts[l].push_back (from_); };
                switch ((a < level) | (b < level) << 1 | (c < level) << 2 | (d < level) << 3)
                {
                    case 1:  go (west, north); break;   case 2:  go (north, east); break;   case 3:  go (west, east); break;    case 4:  go (east, south); break;
                    case 6:  go (north, south); break;  case 7:  go (west, south); break;   case 8:  go (south, west); break;   case 9:  go (south, north); break;
                    case 11: go (south, east); break;   case 12: go (east, west); break;    case 13: go (east, north); break;   case 14: go (north, west); break;
                    case 5:  go (west, north); go (east, south); break;
                    case 10: go (north, east); go (south, west); break;
                    default: break;
                }
            }
        }
    for (int k = 0; k < 6; ++k)
    {
        edges[(size_t) k] = outline (k);
        if (k > 0) core[(size_t) k] = outline (5 + k);
        for (int s = 0; s < 2; ++s) shade[(size_t) k][(size_t) s] = outline (11 + 2 * k + s);
    }
}

// Walks along one line, and rounds it off.
juce::Path Stripes::outline (int which)
{
    const auto level = kLevels[(size_t) which];
    auto& next_ = next[(size_t) which];
    const auto& starts_ = starts[(size_t) which];
    const auto node = [this] (int i, int j) { return field[(size_t) (j * across + i)]; };
    const auto point = [&] (int edge)
    {
        const int i = (edge / 2) % across, j = (edge / 2) / across;
        const bool level_ = (edge & 1) == 0;                    // a level edge, or an upright one
        const auto a = node (i, j), b = level_ ? node (i + 1, j) : node (i, j + 1);
        const auto t = (level - a) / (b - a);
        return corner + juce::Point<float> ((float) i + (level_ ? t : 0), (float) j + (level_ ? 0 : t)) * 10.0f;
    };
    juce::Path p;
    p.preallocateSpace ((int) starts_.size() * 6);
    for (const auto start : starts_)
    {
        if (next_[(size_t) start] < 0) continue;
        auto last = point (start);
        auto edge = std::exchange (next_[(size_t) start], -1);
        const auto first = last;
        bool begun = false;
        juce::Point<float> begin;
        while (edge >= 0)
        {
            const auto here = point (edge);
            const auto half = (last + here) * 0.5f;
            if (! begun) { p.startNewSubPath (half); begin = half; begun = true; } else p.quadraticTo (last, half);
            last = here;
            edge = std::exchange (next_[(size_t) edge], -1);
        }
        if (begun) { p.quadraticTo (first, begin); p.closeSubPath(); }
    }
    return p;
}

void Stripes::paintAll (juce::Graphics& g, const Skin& s, juce::Rectangle<float> seen)
{
    g.setColour (s.stripe[6]);
    g.fillRect (seen);
    for (size_t k = edges.size(); k-- > 0;)
    {
        for (size_t i = 0; i < 2; ++i) { g.setColour (juce::Colours::black.withAlpha (std::array { 0.055f, 0.085f }[i])); g.fillPath (shade[k][i]); }
        const auto c = s.stripe[k];
        if (k > 0)
        {
            g.setColour (c.interpolatedWith (juce::Colours::white, 0.27f));
            g.fillPath (edges[k]);
        }
        g.setColour (c);
        g.fillPath (k > 0 ? core[k] : edges[k]);
    }
}

void Stripes::paint (juce::Graphics& g, juce::Rectangle<float> seen)
{
    trace (seen);
    paintAll (g, skinOf (front < kDone ? was : now), seen);
    if (front >= kDone) return;
    const auto circle = juce::Rectangle<float> (2 * front, 2 * front / 1.15f).withCentre (from);
    juce::Path clip;
    clip.addEllipse (circle);
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (clip);
    paintAll (g, skin(), seen);
    g.setColour (skinOf (was).paper().withAlpha (0.55f));
    g.drawEllipse (circle, 14.0f);
}

//==============================================================================
void addLetter (juce::Path& path, const std::vector<Contour>& letter, float x, float baseline, float height, const std::function<float (float)>& stretch)
{
    for (const auto& c : letter)
    {
        auto last = c.back();
        bool first = true;
        for (const auto& p : c)
        {
            const int steps = stretch ? juce::jmax (1, (int) std::ceil (p.getDistanceFrom (last) / 16.0f)) : 1;       // a long edge must be able to bend
            for (int j = 1; j <= steps; ++j)
            {
                const auto q = last + (p - last) * ((float) j / (float) steps);
                const auto X = x + q.x, up = (height - q.y) * (stretch ? stretch (X) : 1.0f);
                first ? path.startNewSubPath (X, baseline - up) : path.lineTo (X, baseline - up);
                first = false;
            }
            last = p;
        }
        path.closeSubPath();
    }
}

void addWord (juce::Path& path, const juce::String& text, float x, float baseline, float width, float height, float weight, float bar, float unit)
{
    const auto line = setLine (text, x, width, juce::jmax (0.12f, weight), 0.1f, unit);
    for (const auto& l : line.letters) addLetter (path, glyph (l.c, l.w, height, line.unit * weight, height * bar), l.x, baseline, height);
}

juce::Path trace (const std::function<float (int)>& y)
{
    const auto point = [&y] (int b) { return juce::Point<float> (kLeft + kWide * (float) b / (float) (kBands - 1), y (b)); };
    juce::Path p;
    p.preallocateSpace (kBands * 6);
    p.startNewSubPath (point (0));
    for (int b = 1; b < kBands - 1; ++b) { const auto here = point (b); p.quadraticTo (here, (here + point (b + 1)) * 0.5f); }
    p.lineTo (point (kBands - 1));
    return p;
}

juce::Path dashed (const juce::Path& line, float width, float dash, float gap)
{
    const float lengths[] { dash, gap };
    juce::Path p;
    juce::PathStrokeType (width).createDashedStroke (p, line, lengths, 2);
    return p;
}

void paintScale (juce::Graphics& g, const Heights& h, const Skin& skin, float tall)
{
    g.setFont (font (13));
    g.setColour (skin.ink);
    if (h.topKnown)
        for (auto db = 10.0f * std::floor (h.top / 10.0f); db > h.top - Heights::kSpan + 6.0f; db -= 10.0f)
        {
            const auto y = kBase - tall * (1.0f + (db - h.top) / Heights::kSpan);
            g.fillRect (juce::Rectangle<float> (1272, y - 0.75f, 8, 1.5f));
            const auto n = juce::roundToInt (db);
            g.drawText (n < 0 ? utf8 ("\xe2\x88\x92") + juce::String (-n) : juce::String (n), juce::Rectangle<float> (1210, y - 9, 58, 18), juce::Justification::centredRight, false);
        }
    g.setColour (skin.pale());
    for (const auto hz : { 100, 200, 500, 1000, 2000, 5000, 10000 })
        g.drawText (hz >= 1000 ? juce::String (hz / 1000) + "k" : juce::String (hz), juce::Rectangle<float> (60, 18).withCentre ({ xOf ((float) hz), 613 }), juce::Justification::centred, false);
}

void paintFigure (juce::Graphics& g, const juce::String& text, float x, float baseline, float h, float wide, float n, float lean)
{
    int digits = 0;
    if (! text.containsChar ('/') || text.endsWith ("/oct")) while (digits < text.length() && (juce::CharacterFunctions::isDigit (text[digits]) || text[digits] == '.' || text[digits] == '+' || text[digits] == 0x2212)) ++digits;
    const auto figure = (digits > 0 ? text.substring (0, digits) : text).toUpperCase();
    const auto stem = mix (0.12f, 0.44f, n);
    const auto unit = juce::jmin (78.0f, wide / juce::jmax (1.0f, setLine (figure, 0, 0, stem, 0.13f, 1).end));
    const auto line = setLine (figure, 0, 0, stem, 0.13f, unit);
    juce::Path p;
    p.setUsingNonZeroWinding (false);
    for (const auto& l : line.letters) addLetter (p, glyph (l.c, l.w, h, unit * mix (0.10f, 0.42f, n), h * mix (0.07f, 0.19f, n)), l.x, 0, h);
    juce::Graphics::ScopedSaveState state (g);
    g.addTransform (juce::AffineTransform (1, -juce::jlimit (-0.28f, 0.28f, lean), x, 0, 1, baseline));
    g.fillPath (p);
    if (digits == 0) return;
    g.setFont (font (34, 700));
    g.drawText (text.substring (digits).trim(), juce::Rectangle<float> (line.end + 12, -34, 120, 40), juce::Justification::bottomLeft, false);
}
}
