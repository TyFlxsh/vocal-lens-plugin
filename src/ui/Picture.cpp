#include "Picture.h"
#include <emmintrin.h>

namespace vl::ui
{
namespace
{
    constexpr float kSpan = 50.0f;                               // dB from the floor of the picture to its top
    constexpr int   kSmallWidth = 500;                           // light out of focus has no detail to lose, so it is drawn small and stretched
    constexpr float kBrightest = 2.0f;
    constexpr auto  kName = "Your voice";

    float step (float from, float to, float x)
    {
        const auto t = juce::jlimit (0.0f, 1.0f, (x - from) / (to - from));
        return t * t * (3.0f - 2.0f * t);
    }

    float at (const Curve& c, float t)
    {
        const auto i = juce::jlimit (0, kBands - 2, (int) t);
        return c[(size_t) i] + (c[(size_t) i + 1] - c[(size_t) i]) * (t - (float) i);
    }

    float smoothAt (const Curve& c, float t)                     // Catmull-Rom: no corners at the 96 points
    {
        const auto i = juce::jlimit (0, kBands - 2, (int) t);
        const auto f = t - (float) i;
        const auto p = [&] (int k) { return c[(size_t) juce::jlimit (0, kBands - 1, k)]; };
        const auto a = p (i - 1), b = p (i), d = p (i + 1), e = p (i + 2);
        return b + 0.5f * f * (d - a + f * (2.0f * a - 5.0f * b + 4.0f * d - e + f * (3.0f * (b - d) + e - a)));
    }


    // Brightness to colour, all in one hue: dark, deep cobalt, cobalt, pale blue, almost white where lights lie over each other.
    struct Palette
    {
        Palette()
        {
            const std::pair<float, juce::Colour> stops[] { { 0.0f, colour::dark }, { 0.18f, juce::Colour (0xff08122e) }, { 0.45f, juce::Colour (0xff14307f) },
                                                           { 0.8f, colour::blue500 }, { 1.15f, colour::blue400 }, { 1.55f, colour::blue300 }, { kBrightest, juce::Colour (0xffd9e6ff) } };
            for (int i = 0; i < size; ++i)
            {
                const auto x = kBrightest * (float) i / (float) (size - 1);
                size_t k = 0;
                while (k + 2 < std::size (stops) && x > stops[k + 1].first) ++k;
                const auto f = (x - stops[k].first) / (stops[k + 1].first - stops[k].first);
                const auto mix = [f] (float a, float b) { return (juce::int16) (255.0f * 128.0f * (a + (b - a) * f)); };
                const auto a = stops[k].second, b = stops[k + 1].second;
                bgra[(size_t) i] = { mix (a.getFloatBlue(), b.getFloatBlue()), mix (a.getFloatGreen(), b.getFloatGreen()), mix (a.getFloatRed(), b.getFloatRed()), 255 * 128 };
            }
        }
        static constexpr int size = 1024;
        std::array<std::array<juce::int16, 4>, size> bgra;
    };

    double now()                 { return juce::Time::getMillisecondCounterHiRes(); }
}

float hzOf (int band)            { return kLowHz * std::pow (kHighHz / kLowHz, (float) band / (float) (kBands - 1)); }

float bandOf (float hz)          { return (float) (kBands - 1) * std::log (hz / kLowHz) / std::log (kHighHz / kLowHz); }

float zoneAverage (const Curve& c, const Zone& z)
{
    float sum = 0; int n = 0;
    for (int i = 0; i < kBands; ++i)
        if (const auto hz = hzOf (i); hz >= z.low && hz <= z.high) { sum += c[(size_t) i]; ++n; }
    return sum / (float) juce::jmax (1, n);
}

//==============================================================================
Picture::Picture()
{
    setOpaque (true);
    setInterceptsMouseClicks (false, false);
    setTitle ("Your voice over the beat, by pitch");

    // Fixed lights, spread evenly: of a few candidates the one farthest from the others stays. The beat only lights them up.
    // Three depths: large and faint, middle, and a few small bright ones.
    juce::Random random (29);
    for (int n = 0; n < 300; ++n)
    {
        Light best {};
        float farthest = -1;
        for (int k = 0; k < 5; ++k)
        {
            const Light c { random.nextFloat() * 1.04f - 0.02f, random.nextFloat(), 0, 0 };
            float nearest = 9;
            for (const auto& l : lights)
                nearest = juce::jmin (nearest, std::hypot (c.x - l.x, (c.height - l.height) * 0.42f));
            if (nearest > farthest) { farthest = nearest; best = c; }
        }
        const auto more = random.nextFloat(), shine = random.nextFloat();
        if (n < 60)       { best.radius = 26.0f + 22.0f * more;  best.strength = 0.10f + 0.10f * shine; }
        else if (n < 190) { best.radius = 11.0f + 10.0f * more;  best.strength = 0.12f + 0.34f * shine * shine; }
        else              { best.radius = 3.5f + 4.5f * more;    best.strength = 0.20f + 0.95f * shine * shine * shine; }
        lights.push_back (best);
    }
}

float Picture::base() const      { return (float) getHeight() - 46.0f * u; }

juce::Rectangle<float> Picture::nameBox() const
{
    const auto y = juce::jmax (4.0f * u, yOf (nameHeight) - 30.0f * u);
    return { (float) getWidth() * 0.62f, y, juce::GlyphArrangement::getStringWidth (font (14.0f * u, true), kName) + 4.0f, 20.0f * u };
}

float Picture::yOfTone (float db) const
{
    const auto roof = 52.0f * u, floor = base() - 14.0f * u;
    return juce::jmin (base(), roof + (floor - roof) * (toneHigh - db) / juce::jmax (1.0f, toneHigh - toneLow));
}

void Picture::advance (const Live& heard, const Reference& reference, Show wanted, float seconds)
{
    const bool still = calm();
    const auto ease = [&] (float tau) { return still ? 1.0f : 1.0f - std::exp (-seconds / tau); };
    bool moved = wanted != show;
    show = wanted;

    const auto fade = [&] (float& value, float target)
    {
        if (juce::exactlyEqual (target, value)) return;
        value = std::abs (target - value) < 0.004f ? target : value + (target - value) * ease (0.12f);
        moved = old = true;
    };
    const auto follow = [&] (float& value, float target, float tau)
    {
        const auto d = target - value;
        if (std::abs (d) < 0.0008f) return;
        value += d * ease (tau);
        moved = old = true;
    };
    sungAgo = heard.singing ? 0.0f : sungAgo + seconds;          // the engine says no between two words; the picture waits for the end of the line
    const bool inLine = heard.voiceHeard && sungAgo < 0.6f;
    fade (lightAlpha, show == Show::quiet ? 0.0f : 1.0f);
    fade (voiceAlpha, show != Show::live || ! heard.voiceHeard ? 0.0f : inLine ? 1.0f : 0.5f);

    if (show == Show::tone)
    {
        float change = reference.name != toneName || reference.yourToneKnown != toneKnown ? 1.0f : 0.0f;
        for (size_t i = 0; i < kBands; ++i)
            change = juce::jmax (change, std::abs (reference.yourTone[i] - yourTone[i]), std::abs (reference.tone[i] - tone[i]));
        if (change > 0.1f)
        {
            tone = reference.tone;  yourTone = reference.yourTone;  toneName = reference.name;  toneKnown = reference.yourToneKnown;
            toneHigh = -200;  toneLow = 200;
            for (size_t i = 0; i < kBands; ++i)
            {
                toneHigh = juce::jmax (toneHigh, tone[i], toneKnown ? yourTone[i] : -200.0f);
                toneLow  = juce::jmin (toneLow,  tone[i], toneKnown ? yourTone[i] :  200.0f);
            }
            toneLow = juce::jmax (toneLow, toneHigh - 60.0f);
            moved = true;
        }
        for (size_t i = 0; i < kBands; ++i)                      // here the lights are the whole mix
            follow (beat[i], toneKnown ? (base() - yOfTone (yourTone[i])) / juce::jmax (1.0f, base() - 8.0f * u) : 0.0f, 0.12f);
    }
    else if (show == Show::live)
    {
        const bool sung = heard.voiceHeard && heard.singing;
        float loudest = kSilent;
        for (size_t i = 0; i < kBands; ++i)
            loudest = juce::jmax (loudest, heard.beatArrived ? heard.beat[i] : kSilent, sung ? heard.voice[i] : kSilent);
        if (loudest > kSilent + 20.0f)
        {
            const auto room = top - loudest;                     // the scale follows only when the sound leaves it, so the picture stands still
            if (! topKnown)                          { top = loudest + 6.0f; topKnown = true; }
            else if (room < 2.0f)                    top += (loudest + 4.0f - top) * ease (0.25f);
            else if (room > 14.0f)                   top += (loudest + 12.0f - top) * ease (2.0f);
        }

        const auto height = [this] (float db)        { return topKnown ? juce::jlimit (0.0f, 1.0f, 1.0f + (db - top) / kSpan) : 0.0f; };
        for (size_t i = 0; i < kBands; ++i)
        {
            const auto b = heard.beatArrived ? height (heard.beat[i]) : 0.0f;
            follow (beat[i], b, b > beat[i] ? 0.05f : 0.16f);

            if (sung || ! heard.voiceHeard)                      // between two lines the voice stays where it was, dimmed
            {
                const auto v = sung ? height (heard.voice[i]) : 0.0f;
                follow (voice[i], v, v > voice[i] ? 0.05f : 0.12f);
            }
            const bool both = sung && heard.beatArrived;
            if (both)
                gap[i] = gapKnown ? gap[i] + (heard.voice[i] - heard.beat[i] - gap[i]) * ease (1.5f) : heard.voice[i] - heard.beat[i];
            const auto out = both ? juce::jlimit (0.0f, 6.5f, 0.7f * (heard.beat[i] - heard.voice[i])) : heard.voiceHeard && heard.beatArrived ? soft[i] : 0.0f;
            if (std::abs (out - soft[i]) > 0.02f) { soft[i] += (out - soft[i]) * ease (0.25f); moved = old = true; }
        }
        fade (dusk, heard.beatArrived || heard.voiceHeard ? 0.0f : 1.0f);

        float highest = 0;                                       // the name follows the line, but slowly, so it can be read
        const auto box = nameBox();
        for (float x = box.getX() - 8.0f * u; x < box.getRight() + 8.0f * u; x += 4.0f)
            highest = juce::jmax (highest, at (voice, juce::jlimit (0.0f, 1.0f, x / (float) juce::jmax (1, getWidth())) * (float) (kBands - 1)));
        follow (nameHeight, highest, highest > nameHeight ? 0.12f : 0.6f);

        gapKnown = heard.beatArrived && heard.voiceHeard && (gapKnown || sung);
        for (size_t z = 0; z < kZones.size(); ++z)
        {
            const auto mean = zoneAverage (gap, kZones[z]);
            const bool on = gapKnown && mean < (beatOnTop[z] ? 0.5f : -1.0f);
            if (on != beatOnTop[z]) { beatOnTop[z] = on; moved = true; }
        }
    }

    if (moved)
        repaint();
}

//==============================================================================
void Picture::placeLights (int w, int h)
{
    smallWidth = w;
    smallHeight = h;
    discs.clear();
    discPixels.clear();
    const auto unit = (float) w / 1000.0f;
    for (const auto& l : lights)
    {
        const auto r = l.radius * unit, cx = l.x * (float) w, cy = (1.0f - l.height) * (float) h;
        const auto rim = juce::jmax (1.2f, r * 0.22f);           // the farther out of focus, the softer its edge
        const Disc d { juce::jlimit (0, w, (int) (cx - r)), juce::jlimit (0, h, (int) (cy - r)), juce::jlimit (0, w, (int) (cx + r) + 2), juce::jlimit (0, h, (int) (cy + r) + 2), discPixels.size() };
        for (int y = d.top; y < d.bottom; ++y)
            for (int x = d.left; x < d.right; ++x)
            {
                const auto far = std::hypot ((float) x + 0.5f - cx, (float) y + 0.5f - cy);
                const auto t = juce::jmin (1.0f, far / r);
                discPixels.push_back ((0.72f + 0.42f * t * t * t) * step (r, r - rim, far));
            }
        discs.push_back (d);
    }
}

void Picture::drawLights()
{
    const auto w = (size_t) smallWidth, h = (size_t) smallHeight;
    light.assign (w * h, 0.0f);

    // A glow under the beat, brightest near its edge. The edge itself is smoothed: single notes belong to the lights.
    std::vector<float> level (w), inverse (w);
    for (size_t x = 0; x < w; ++x)
    {
        const auto t = (float) x / (float) (w - 1) * (float) (kBands - 1);
        float sum = 0;
        for (int k = -3; k <= 3; ++k)
            sum += at (beat, juce::jlimit (0.0f, (float) (kBands - 1), t + (float) k * 1.4f));
        level[x] = sum / 7.0f;
        inverse[x] = 1.0f / juce::jmax (0.05f, level[x]);
    }
    for (size_t y = 0; y < h; ++y)
    {
        const auto v = 1.0f - ((float) y + 0.5f) / (float) h;
        const auto floor = step (0.0f, 0.35f, v) * lightAlpha;
        const auto middle = 1.0f - 0.5f * (float) getHeight() / base();
        const auto across = (1.0f - lightAlpha) * 0.23f * step (0.52f, 0.0f, std::abs (v - middle)) * step (0.0f, 0.15f, v);     // the glow while the lights are out
        auto* row = light.data() + y * w;
        for (size_t x = 0; x < w; ++x)
        {
            auto in = juce::jlimit (0.0f, 1.0f, (level[x] + 0.06f - v) * 5.5f);
            in = in * in * (3.0f - 2.0f * in);
            const auto r = juce::jmin (1.0f, v * inverse[x]);
            const auto side = std::abs (2.0f * (float) x / (float) (w - 1) - 1.0f);
            row[x] = in * floor * (0.13f + 0.27f * r * r) + across * step (1.05f, 0.35f, side);
        }
    }

    for (size_t n = 0; n < lights.size(); ++n)
    {
        const auto& l = lights[n];
        const auto& d = discs[n];
        const auto here = at (beat, juce::jlimit (0.0f, 1.0f, l.x) * (float) (kBands - 1));
        const auto lit = step (l.height - 0.04f, l.height + 0.09f, here) * (0.30f + 0.70f * l.height / juce::jmax (0.05f, here));
        const auto unlit = (0.09f + 0.30f * dusk) * step (1.0f, 0.75f, l.height);
        const auto power = l.strength * lightAlpha * step (0.02f, 0.28f, l.height) * (unlit + lit);
        if (power < 0.002f) continue;
        const auto* from = discPixels.data() + d.at;
        for (int y = d.top; y < d.bottom; ++y)
        {
            auto* row = light.data() + (size_t) y * w;
            for (int x = d.left; x < d.right; ++x)
                row[x] += power * *from++;
        }
    }

    static const Palette palette;
    colours.resize (w * h * 4);
    for (size_t i = 0; i < w * h; ++i)
    {
        const auto& c = palette.bgra[(size_t) juce::jmin (Palette::size - 1, (int) (light[i] * (float) (Palette::size - 1) / kBrightest))];
        std::copy (c.begin(), c.end(), colours.begin() + (std::ptrdiff_t) (i * 4));
    }
}

// Bilinear, by hand: JUCE's own took ten times as long, and this way a little grain can hide the bands that 8 bits leave in dark blue.
void Picture::stretch (juce::Image::BitmapData& to)
{
    using Lanes = __m128i;
    const auto between = [] (Lanes a, Lanes b, Lanes share) { return _mm_add_epi16 (a, _mm_slli_epi16 (_mm_mulhi_epi16 (_mm_sub_epi16 (b, a), share), 1)); };
    const auto place = [] (int i, int from, int into)            // which small pixel, and how far to the next, times 32768
    {
        const auto f = juce::jlimit (0.0f, (float) (from - 1) - 0.001f, ((float) i + 0.5f) * (float) from / (float) into - 0.5f);
        return std::pair<int, juce::int16> { (int) f, (juce::int16) (32767.0f * (f - std::floor (f))) };
    };
    static const auto grain = []
    {
        std::vector<juce::int16> g (4096 * 4);                   // under one step of colour, the same in blue, green and red
        juce::Random random (5);
        for (size_t i = 0; i < g.size(); i += 4)
            g[i] = g[i + 1] = g[i + 2] = (juce::int16) random.nextInt (128);
        return g;
    }();

    const int pairs = (to.width + 1) / 2;
    std::vector<std::pair<int, juce::int16>> across ((size_t) to.width);
    for (int x = 0; x < to.width; ++x)
        across[(size_t) x] = place (x, smallWidth, to.width);
    std::vector<juce::int16> upper ((size_t) pairs * 8), lower (upper);
    std::vector<juce::uint32> spare ((size_t) pairs * 2);        // an odd width would write one pixel too many
    const auto widen = [&] (int row, std::vector<juce::int16>& into)
    {
        const auto* from = colours.data() + (size_t) row * (size_t) smallWidth * 4;
        for (int x = 0; x < to.width; ++x)
        {
            const auto [k, share] = across[(size_t) x];
            const auto two = _mm_loadu_si128 (reinterpret_cast<const Lanes*> (from + k * 4));
            _mm_storel_epi64 (reinterpret_cast<Lanes*> (into.data() + x * 4), between (two, _mm_srli_si128 (two, 8), _mm_set1_epi16 (share)));
        }
    };

    int have = -2;                                               // the small row that `upper` holds
    for (int y = 0; y < to.height; ++y)
    {
        const auto [row, part] = place (y, smallHeight, to.height);
        if (row != have)
        {
            if (row == have + 1) std::swap (upper, lower); else widen (row, upper);
            widen (row + 1, lower);
            have = row;
        }
        const auto share = _mm_set1_epi16 (part);
        const auto start = y * 1811;
        for (int i = 0; i < pairs; ++i)
        {
            const auto a = _mm_loadu_si128 (reinterpret_cast<const Lanes*> (upper.data() + i * 8)), b = _mm_loadu_si128 (reinterpret_cast<const Lanes*> (lower.data() + i * 8));
            const auto noise = _mm_loadu_si128 (reinterpret_cast<const Lanes*> (grain.data() + (((start + i) & 2047) * 8)));
            const auto c = _mm_srli_epi16 (_mm_adds_epi16 (between (a, b, share), noise), 7);
            _mm_storel_epi64 (reinterpret_cast<Lanes*> (spare.data() + i * 2), _mm_packus_epi16 (c, c));
        }
        std::memcpy (to.getLinePointer (y), spare.data(), (size_t) to.width * 4);
    }
}

// A line whose sharpness changes along its length. Every column is painted from its distance to the curve, so there is no blur filter to wait for.
void Picture::drawVoice (juce::Image::BitmapData& to, float scale)
{
    static const auto fall = []
    {
        std::array<float, 257> t {};
        for (size_t i = 0; i < t.size(); ++i) t[i] = std::exp (-8.0f * (float) i / 256.0f);
        return t;
    }();

    const int w = to.width, h = to.height;
    std::vector<float> heights ((size_t) w), ys ((size_t) w);
    for (int x = 0; x < w; ++x)
    {
        heights[(size_t) x] = smoothAt (voice, ((float) x + 0.5f) / (float) w * (float) (kBands - 1));
        ys[(size_t) x] = yOf (heights[(size_t) x]) * scale;
    }

    const auto px = scale * u, half = 1.3f * px;
    const float sharpInk[] { colour::ink.getFloatRed() * 255, colour::ink.getFloatGreen() * 255, colour::ink.getFloatBlue() * 255 };
    const float softInk[]  { colour::blue300.getFloatRed() * 255, colour::blue300.getFloatGreen() * 255, colour::blue300.getFloatBlue() * 255 };
    for (int x = 0; x < w; ++x)
    {
        const auto there = voiceAlpha * step (0.04f, 0.16f, heights[(size_t) x]);       // no voice at this pitch, no line
        if (there < 0.01f) continue;
        const auto slope = (ys[(size_t) juce::jmin (w - 1, x + 1)] - ys[(size_t) juce::jmax (0, x - 1)]) * 0.5f;
        const auto lean = 1.0f / std::sqrt (1.0f + slope * slope);
        const auto blur = at (soft, (float) x / (float) (w - 1) * (float) (kBands - 1)) * px;
        const auto spread = half * half * 0.5f + blur * blur;
        const auto peak = std::pow (half * half * 0.5f / spread, 0.20f);
        const auto hazy = juce::jmin (1.0f, blur / (1.5f * px));
        const auto reach = (half + 2.0f * px + 2.8f * blur + 1.0f) / lean;
        const auto centre = ys[(size_t) x];
        float ink[3];
        for (int c = 0; c < 3; ++c) ink[c] = sharpInk[c] + (softInk[c] - sharpInk[c]) * hazy * 0.75f;

        for (int y = juce::jmax (0, (int) (centre - reach)); y < juce::jmin (h, (int) (centre + reach) + 1); ++y)
        {
            const auto d = std::abs ((float) y + 0.5f - centre) * lean;
            const auto sharp = juce::jlimit (0.0f, 1.0f, half + 0.5f - d);
            const auto haze = peak * fall[(size_t) juce::jmin (256.0f, d * d / (2.0f * spread) * 32.0f)];
            const auto a = there * (sharp + (haze - sharp) * hazy);
            const auto rim = there * juce::jlimit (0.0f, 1.0f, half + 2.2f * px - d) * 0.6f * (1.0f - hazy);       // keeps the line apart from bright lights
            auto* p = reinterpret_cast<juce::PixelARGB*> (to.getPixelPointer (x, y));
            const auto keep = (1.0f - rim) * (1.0f - a);
            p->setARGB (255, (juce::uint8) (p->getRed() * keep + ink[0] * a), (juce::uint8) (p->getGreen() * keep + ink[1] * a), (juce::uint8) (p->getBlue() * keep + ink[2] * a));
        }
    }
}

//==============================================================================
void Picture::paint (juce::Graphics& g)
{
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto w = juce::roundToInt ((float) getWidth() * scale), h = juce::roundToInt (base() * scale);
    if (w < 2 || h < 2)
        return;
    if (old || whole.getWidth() != w || whole.getHeight() != h)
    {
        if (whole.getWidth() != w || whole.getHeight() != h)
        {
            whole = juce::Image (juce::SoftwareImageType().create (juce::Image::ARGB, w, h, false));
            placeLights (kSmallWidth, juce::jmax (8, kSmallWidth * h / w));
        }
        const auto a = now();
        drawLights();
        const auto b = now();
        juce::Image::BitmapData pixels (whole, juce::Image::BitmapData::readWrite);
        stretch (pixels);
        const auto c = now();
        if (voiceAlpha > 0.01f)
            drawVoice (pixels, scale);
        lightMs = b - a;  stretchMs = c - b;  lineMs = now() - c;
        old = false;
    }
    g.setColour (colour::dark);
    g.fillRect (getLocalBounds().withTop ((int) base()));
    g.drawImage (whole, { 0.0f, 0.0f, (float) getWidth(), (float) h / scale });

    if (show == Show::quiet)
        return;

    if (show == Show::tone)
        paintTone (g);
    else if (named && topKnown && voiceAlpha > 0.4f)
    {
        g.setColour (colour::ink.withAlpha (juce::jmin (1.0f, voiceAlpha * 1.4f)));
        g.setFont (font (14.0f * u, true));
        g.drawText (kName, nameBox(), juce::Justification::centredLeft, false);
    }
    paintZones (g);
}

void Picture::paintZones (juce::Graphics& g)
{
    for (size_t z = 0; z < kZones.size(); ++z)
    {
        const auto& zone = kZones[z];
        const auto from = bandOf (zone.low) / (float) (kBands - 1) * (float) getWidth(), to = bandOf (zone.high) / (float) (kBands - 1) * (float) getWidth();
        const juce::Line<float> strip (from + 5.0f * u, base() + 4.0f * u, to - 5.0f * u, base() + 4.0f * u);
        const float dots[] { 1.5f * u, 5.0f * u };
        if (show == Show::tone || ! gapKnown) { g.setColour (colour::line);  g.drawLine (strip, 1.0f); }
        else if (beatOnTop[z])                { g.setColour (colour::ink3);  g.drawDashedLine (strip, dots, 2, 1.5f * u); }
        else                                  { g.setColour (colour::ink2);  g.drawLine (strip, 1.5f * u); }

        const juce::Rectangle<float> box (from, base() + 9.0f * u, to - from, 18.0f * u);
        g.setColour (colour::ink2);
        g.setFont (font (13.0f * u, true));
        g.drawText (zone.name, box, juce::Justification::centred, false);
        g.setColour (colour::ink3);
        g.setFont (font (12.0f * u));
        g.drawText (zone.range, box.translated (0, 17.0f * u), juce::Justification::centred, false);
    }
}

bool Picture::fits() const
{
    for (const auto& zone : kZones)
        if (juce::GlyphArrangement::getStringWidth (font (12.0f * u), zone.range) > (bandOf (zone.high) - bandOf (zone.low)) / (float) (kBands - 1) * (float) getWidth())
            return false;
    return true;
}

void Picture::paintTone (juce::Graphics& g)
{
    const auto draw = [&] (const Curve& c)
    {
        juce::Path p;
        for (int x = 0; x <= getWidth(); x += 2)
        {
            const auto y = yOfTone (smoothAt (c, (float) x / (float) getWidth() * (float) (kBands - 1)));
            x == 0 ? p.startNewSubPath (0, y) : p.lineTo ((float) x, y);
        }
        return p;
    };
    const juce::PathStrokeType solid (2.5f * u, juce::PathStrokeType::curved), thin (2.0f * u);
    const float dashes[] { 9.0f * u, 6.0f * u };
    const auto dashed = [&] (const juce::Path& p) { juce::Path d; thin.createDashedStroke (d, p, dashes, 2); return d; };

    if (toneKnown)
    {
        g.setColour (colour::blue400);
        g.strokePath (draw (yourTone), solid);
    }
    g.setColour (colour::ink);
    g.fillPath (dashed (draw (tone)));

    // What is what, always in the same place.
    auto x = 32.0f * u;
    const auto y = 20.0f * u;
    const auto f = font (14.0f * u, true);
    const auto legend = [&] (const juce::String& name, bool isDashed)
    {
        juce::Path sample;
        sample.startNewSubPath (x, y);
        sample.lineTo (x + 34.0f * u, y);
        g.setColour (isDashed ? colour::ink : colour::blue400);
        if (isDashed) g.fillPath (dashed (sample)); else g.strokePath (sample, solid);
        g.setColour (colour::ink);
        g.setFont (f);
        const auto room = juce::jmin ((float) getWidth() - x - 150.0f * u, juce::GlyphArrangement::getStringWidth (f, name) + 2.0f);
        g.drawText (name, juce::Rectangle<float> (x + 42.0f * u, y - 12.0f * u, room, 24.0f * u), juce::Justification::centredLeft, true);
        x += 42.0f * u + room + 28.0f * u;
    };
    if (toneKnown) legend ("Your mix so far", false);
    legend (toneName, true);
}
}
