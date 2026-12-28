#include "Chain.h"
#include <emmintrin.h>

namespace vl
{
namespace
{
constexpr float kPi = juce::MathConstants<float>::pi;
constexpr float kBankQ = 5.0f;
constexpr float kNowhereDb = -140.0f;

float dbOf (float x) noexcept               { return 20.0f * std::log10 (juce::jmax (std::abs (x), 1e-7f)); }
float gainOf (float db) noexcept            { return std::pow (10.0f, db * 0.05f); }
float share (double rate, float ms) noexcept { return 1.0f - (float) std::exp (-1000.0 / (rate * ms)); }     // of the way in one sample
float beatLift (const Settings& s, float beatLufs) noexcept    { return beatLufs > -50 ? juce::jlimit (-6.0f, 6.0f, (beatLufs - s[cBeatAt]) * 0.6f) : 0.0f; }
float rideTowards (float wantedLufs, float voiceLufs) noexcept { return juce::jlimit (-9.0f, 9.0f, (wantedLufs - voiceLufs) * 0.85f); }
float ease (float x) noexcept               { x = juce::jlimit (0.0f, 1.0f, x); return x * x * (3 - 2 * x); }
float warpHz (double rate, float hz) noexcept { return std::tan (kPi * juce::jmin (0.47f, (float) (hz / rate))); }

// How far a compressor with a soft knee turns down, in dB (Giannoulis, Massberg and Reiss 2012)
float squeeze (float db, float threshold, float ratio, float knee) noexcept
{
    const auto over = db - threshold, slope = 1 - 1 / ratio;
    if (2 * over <= -knee) return 0;
    if (2 * over < knee) return slope * (over + knee / 2) * (over + knee / 2) / (2 * knee);
    return slope * over;
}

struct PressCurve
{
    PressCurve (float amount, float voiceAt)
        : peakAt (voiceAt + 13 - 11 * amount), peakRatio (1 + 5 * amount), bodyAt (voiceAt + 4 - 12 * amount), bodyRatio (1 + 2.5f * amount) {}
    float peak (float db) const noexcept    { return squeeze (db, peakAt, peakRatio, 6); }
    float body (float db) const noexcept    { return squeeze (db, bodyAt, bodyRatio, 10); }
    float peakAt, peakRatio, bodyAt, bodyRatio;
};

constexpr std::array<int, 4> kSmear { 142, 107, 379, 277 };                                  // samples at 29761 Hz, Dattorro 1997
constexpr std::array<float, 8> kTailMs { 29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 61.7f, 71.9f, 83.1f };
constexpr float kMostWobbleMs = 0.6f;
}

//============================================================================== getting ready
void Chain::prepare (double sampleRate)
{
    rate = sampleRate;
    glide = 1 - std::pow (1 - share (rate, 22), (float) kStep);
    const auto order = juce::jlimit (10, 14, 11 + (int) std::lround (std::log2 (rate / 48000)));
    fft  = std::make_unique<juce::dsp::FFT> (order);
    size = 1 << order;
    hop  = size / 4;
    ring.assign ((size_t) size, {}); in = out = ring;
    window.resize ((size_t) size);
    double energy = 0;
    for (int i = 0; i < size; ++i) { window[(size_t) i] = 0.5f - 0.5f * std::cos (2 * kPi * (float) i / (float) size); energy += window[(size_t) i] * window[(size_t) i]; }
    const auto scale = (float) std::sqrt (2.0 / (size * energy));
    for (auto& w : window) w *= scale;

    bands = 0;
    while (bands < kShapeBands && shapeHz (bands) < 0.42 * rate) ++bands;
    for (int b = 0; b < kShapeBands; ++b)
    {
        const auto line = [&] (float octaves) { return juce::jlimit (1, size / 2 - 1, (int) std::lround (shapeHz (b) * std::pow (2.0f, octaves) / rate * size)); };
        lineLow[(size_t) b]  = line (-1.0f / 12);
        lineHigh[(size_t) b] = juce::jmax (line (1.0f / 12), lineLow[(size_t) b] + 1);
        bandG[(size_t) b] = warpHz (rate, shapeHz (b));
    }
    solveBank();
    for (auto* set : { &kDry, &kSide, &kWet }) for (auto& k : *set) k.prepare (rate, true);
    essHear[0].highPass (warpHz (rate, 5500), 0.7f);
    const auto ms = [this] (float t) { return (int) (rate * t * 0.001); };
    for (size_t i = 0; i < smear.size(); ++i) smear[i].prepare ((smearLength[i] = (int) (kSmear[i] * rate / 29761)) + 2);
    for (size_t i = 0; i < tail.size(); ++i)
    {
        tailLength[i] = ms (kTailMs[i]) | 1;
        tail[i].prepare (tailLength[i] + ms (kMostWobbleMs) + 4);
    }
    ahead.prepare (ms (30));
    for (size_t i = 0; i < haze.size(); ++i) haze[i].prepare (hazeLength[i] = ms (std::array { 7.1f, 11.3f, 17.9f }[i]) | 1);
    for (auto& e : echo) e.prepare (ms (3100));
    reset();
}

// Neighbouring bells add up. This works out how far each must be turned so that together they reach the wanted curve.
void Chain::solveBank()
{
    const auto n = bands;
    std::vector<double> m ((size_t) (n * n)), inv ((size_t) (n * n), 0.0);
    constexpr float test = 6;
    for (int j = 0; j < n; ++j)
    {
        const double a = std::pow (10.0, test / 40.0), g = bandG[(size_t) j], k = 1 / (kBankQ * a);
        for (int i = 0; i < n; ++i)
        {
            const std::complex<double> s (0, (double) bandG[(size_t) i] / g);
            m[(size_t) (i * n + j)] = 20 * std::log10 (std::abs ((s * s + s * (k * a * a) + 1.0) / (s * s + s * k + 1.0))) / test;
        }
        inv[(size_t) (j * n + j)] = 1;
    }
    for (int c = 0; c < n; ++c)
    {
        int best = c;
        for (int r = c; r < n; ++r) if (std::abs (m[(size_t) (r * n + c)]) > std::abs (m[(size_t) (best * n + c)])) best = r;
        for (int k = 0; k < n; ++k) { std::swap (m[(size_t) (c * n + k)], m[(size_t) (best * n + k)]); std::swap (inv[(size_t) (c * n + k)], inv[(size_t) (best * n + k)]); }
        const auto d = m[(size_t) (c * n + c)];
        for (int k = 0; k < n; ++k) { m[(size_t) (c * n + k)] /= d; inv[(size_t) (c * n + k)] /= d; }
        for (int r = 0; r < n; ++r)
            if (const auto f = m[(size_t) (r * n + c)]; r != c && ! juce::exactlyEqual (f, 0.0))
                for (int k = 0; k < n; ++k) { m[(size_t) (r * n + k)] -= f * m[(size_t) (c * n + k)]; inv[(size_t) (r * n + k)] -= f * inv[(size_t) (c * n + k)]; }
    }
    solve.fill (0);
    for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) solve[(size_t) (i * kShapeBands + j)] = (float) inv[(size_t) (i * n + j)];
}

void Chain::reset() noexcept
{
    phase = 0; fresh = true; to = {};
    for (auto& f : cut) f.clear();
    cutMix = openEnv = 0; quietGain = 1; openFor = 0;
    std::fill (ring.begin(), ring.end(), juce::dsp::Complex<float>());
    ringAt = 0; untilHop = hop;
    voiceDb.fill (kNowhereDb); sideDb = voiceSlow = sideSlow = voiceDb; target = bandDb = standSlow = {};
    for (auto& f : bank) { f = {}; }
    bankRuns = false; roomTrim = roomAim = roomTrimNow = 0; aim = {}; aroundFocus = -1;
    essShelf.clear(); essHear[0].clear(); essHigh = essLow = essDb = 0; essRuns = false;
    for (auto* set : { &kDry, &kSide, &kWet }) for (auto& k : *set) k.prepare (juce::jmax (1.0, rate), true);
    loudVoice = loudSide = 0; rideDb = 0; rideFrom = rideTo = rideCatch = 1; sungLately = 0;
    voiceLufs = sideLufs = -100; sings = presses = false; makeUpNow = bodyWants = 0;
    hearLow = {}; peakHold = peakSmooth = rms = bodyFast = bodySlow = bodySmooth = 0;
    for (auto& f : tone) f.clear();
    toneRuns = {}; warmLast = {};
    sideCut.clear(); sideCutMix = 0; hazeRuns = false; sides = {};
    emptySpace();
    dryPower = wetPower = matchWeight = 0; matchKnown = false; matchDb = 0;
    for (auto& d : doing) d = 0;
    for (auto& w : wide) w = 0;
    for (auto& s : shapeNow) s = 0;
}

double Chain::tailSeconds (const Settings& s)
{
    const double opened = s[cRole] < 0.5f && s[cWideOn] > 0.5f && s[cWidth] > 0 ? 0.2 : 0;
    if (s[cSpaceOn] < 0.5f || s[cRole] > 0.5f) return opened;
    const double repeats = s[cEchoRepeat] > 1 ? 1 + std::log (0.001) / std::log (s[cEchoRepeat] * 0.01) : 1;
    return opened + (s[cReverb] > 0 ? s[cReverbSize] + 0.2 : 0) + (s[cEcho] > 0 ? juce::jmin (30.0, 3.0 * repeats) : 0);
}

float Chain::matchGain() const noexcept { return matchKnown ? gainOf (matchDb) : 1.0f; }

//============================================================================== running
void Chain::process (float* const* voice, int channels, const float* const* side, int numSamples, const Settings& settings, double bpm) noexcept
{
    want = settings;
    tempo = bpm;
    for (int done = 0; done < numSamples;)
    {
        const auto n = juce::jmin (kStep - phase, numSamples - done);
        float* x[] { voice[0] + done, channels > 1 ? voice[1] + done : voice[0] + done };
        const float* s[] { side[0] + done, side[1] + done };
        step (x, channels, s, n, phase == 0);
        phase = (phase + n) % kStep;
        done += n;
    }
}

void Chain::step (float* const* x, int channels, const float* const* side, int n, bool begins) noexcept
{
    const bool onBeat = want[cRole] > 0.5f;
    if (begins)
    {
        for (int c = cLowCut; c < kControls; ++c)
        {
            if (isSwitch (c)) continue;
            const auto& info = kControlInfo[(size_t) c];
            const bool amount = c == cQuiet || c == cSmooth || c == cEss || c == cRide || c == cPress || c == cBody || c == cPresence || c == cAir || c == cWarm || c == cRoom || c == cReverb || c == cEcho || c == cWidth;
            auto goal = juce::jlimit (info.low, info.high, want[(size_t) c]);
            if (amount && (want[(size_t) switchOf (info.module)] < 0.5f || (onBeat && info.module != Module::room))) goal = 0;
            auto& t = to[(size_t) c];
            t.before = t.now;
            t.now = fresh ? goal : t.now + glide * (goal - t.now);
            if (std::abs (t.now - goal) < 0.0005f * (info.high - info.low)) t.now = goal;
            if (fresh) t.before = t.now;
        }
        fresh = false;
        atRest = want[cLowCut] <= kNoCut + 0.5f && want[cWideLow] <= kNoCut + 0.5f && juce::exactlyEqual (sideCutMix, 0.0f) && juce::exactlyEqual (cutMix, 0.0f) && ! bankRuns && ! essRuns && ! presses && juce::exactlyEqual (quietGain, 1.0f) && juce::exactlyEqual (rideTo, 1.0f) && juce::exactlyEqual (roomTrimNow, 0.0f);
        for (const auto c : { cQuiet, cSmooth, cEss, cRide, cPress, cBody, cPresence, cAir, cWarm, cRoom, cReverb, cEcho, cWidth }) atRest = atRest && juce::exactlyEqual (to[c].now, 0.0f) && juce::exactlyEqual (to[c].before, 0.0f);
    }
    const auto now = [this] (Control c) { return to[(size_t) c].now; };
    const auto part = [this] (Control c) { return to[(size_t) c].now * 0.01f; };
    // where a moving amount is at one sample of this step
    const auto at = [this] (Control c, int i) { const auto& t = to[(size_t) c]; return (t.before + (t.now - t.before) * (float) (phase + i + 1) / (float) kStep) * 0.01f; };
    const auto perSample = [this] (float ms) { return share (rate, ms); };
    // How wide the voice is after each tool. When a plug-in in front has opened it already, the tools before Wide show how it was before that
    const auto keeps = 1 - std::exp (-n / (0.3 * rate));
    const auto width = [&] (Module m)
    {
        if (channels < 2 || atRest) return;
        auto& s = sides[(size_t) m];
        s.add (x, n, keeps);
        wide[(size_t) m] = m < Module::wide && help.widthBefore >= 0 ? help.widthBefore : s.width();
    };

    if (begins)
    {
        const auto whole = [this] (float ms) { return 1 - std::pow (1 - share (rate, ms), (float) kStep); };
        voiceAt   = want[cVoiceAt];
        voiceLufs = (float) toLufs (loudVoice);
        sideLufs  = (float) toLufs (loudSide);
        sings     = voiceLufs > juce::jmax (-60.0f, voiceAt - 16);
        if (essRuns && juce::exactlyEqual (part (cEss), 0.0f) && essDb > -0.001f) { essRuns = false; essDb = 0; }
        sungLately = sings ? (int) (0.4 * rate) : juce::jmax (0, sungLately - kStep);
        roomAim   = roomTrim;
        // Between the lines the hand stays where it is, then goes home: a breath must not be lifted like a quiet word
        const auto lift = beatLift (want, sideLufs) * part (cRideBeat);
        const auto rideAim = ! sings ? 0.0f : part (cRide) * (help.rides ? 0.85f * lift + help.rideMisses * rideTowards (voiceAt, voiceLufs) : rideTowards (voiceAt + lift, voiceLufs));
        rideDb += (part (cRide) <= 0 ? whole (60) : sings ? whole (180) : sungLately > 0 ? 0.0f : whole (900)) * (rideAim - rideDb);
        if (part (cRide) <= 0 && (std::abs (rideDb) < 0.003f)) rideDb = 0;
        else if (part (cRide) <= 0 && ! sings) rideDb *= 0.98f;
        rideFrom = rideTo;
        rideTo = juce::exactlyEqual (rideDb, 0.0f) ? 1.0f : gainOf (rideDb);
        if (juce::exactlyEqual (part (cPress), 0.0f)) for (auto* held : { &peakHold, &bodyFast, &bodySlow }) *held *= 0.98f;
        presses = part (cPress) > 0 || peakSmooth > 0.0005f || bodySmooth > 0.0005f || std::abs (makeUpNow) > 0.0005f;
    }
    if (begins)
    {
        const auto down = 1 - std::pow (1 - perSample (7), (float) kStep), up = 1 - std::pow (1 - perSample (70), (float) kStep);
        bool any = false;
        for (int b = 0; b < bands; ++b)
        {
            auto& db = bandDb[(size_t) b];
            const auto to0 = aim[(size_t) b];
            db += (to0 < db ? down : up) * (to0 - db);
            if (std::abs (db) < 0.002f && std::abs (to0) < 0.002f) db = 0;
            any = any || ! juce::exactlyEqual (db, 0.0f);
        }
        if (any && ! bankRuns) for (auto& f : bank) f.clear();
        bankRuns = any;
        if (any) for (int b = 0; b < bands; ++b) bank[(size_t) b].bell (bandG[(size_t) b], kBankQ, bandDb[(size_t) b]);
    }
    //---------------------------------------------------------------- how loud things are (everything measures from the untouched input)
    const auto slow = (double) perSample (300);
    double dryNow = 0;
    for (int i = 0; i < n; ++i)
    {
        const auto whole = [] (float y) { return std::isfinite (y) ? juce::jlimit (-1000.0f, 1000.0f, y) : 0.0f; };        // the square of a huge one is infinite
        const float in0[] { whole (x[0][i]), whole (x[1][i]) };
        if (! atRest) for (int c = 0; c < channels; ++c) x[c][i] = in0[c];                   // one bad sample from the plug-in before must not live on in the filters
        double v = 0, b = 0;
        for (size_t c = 0; c < 2; ++c)
        {
            const auto d = kDry[c].next (in0[c]), s = kSide[c].next (whole (side[c][i]));
            v += d * d; b += s * s;
        }
        loudVoice += slow * (v - loudVoice);
        loudSide  += slow * (b - loudSide);
        dryNow += v;
        // the ring of the moving filter: voice in the real part, the other side in the imaginary part
        ring[(size_t) ringAt] = { 0.5f * (in0[0] + in0[1]), 0.5f * (whole (side[0][i]) + whole (side[1][i])) };
        ringAt = (ringAt + 1) & (size - 1);
        if (--untilHop == 0) { untilHop = hop; analyse(); }
    }
    dryNow /= n;

    //---------------------------------------------------------------- Clean: low cut
    const auto cutAim = want[cLowCut] > kNoCut + 0.5f && want[cCleanOn] > 0.5f && ! onBeat ? 1.0f : 0.0f;
    if (cutMix > 0 || cutAim > 0)
    {
        static constexpr float q[4][4] { { 0.7071f }, { 0.5412f, 1.3066f }, { 0.5176f, 0.7071f, 1.9319f }, { 0.5098f, 0.6013f, 0.9f, 2.5629f } };       // Butterworth
        const auto stages = juce::jlimit (1, 4, 1 + juce::roundToInt (want[cCutSlope]));
        const bool begun = ! juce::exactlyEqual (cutMix, 0.0f);
        if (cutAim > 0) cutHz = juce::jmax (30.0f, now (cLowCut));
        const auto g = warpHz (rate, cutHz);
        const auto turn = 1 - std::exp ((float) -n / (0.01f * (float) rate));
        for (int k = 0; k < 4; ++k)
        {
            const auto t = (size_t) k;
            if (k < stages && (! begun || juce::exactlyEqual (cutPart[t], 0.0f))) { cut[t].clear(); cutQ[t] = q[stages - 1][k]; }
            if (! begun) cutPart[t] = k < stages ? 1.0f : 0.0f;
            if (k < stages) { cutQ[t] += turn * (q[stages - 1][k] - cutQ[t]); if (std::abs (cutQ[t] - q[stages - 1][k]) < 1e-4f) cutQ[t] = q[stages - 1][k]; }
            if (k < stages || cutPart[t] > 0) cut[t].highPass (g, cutQ[t]);
        }
        const auto move = perSample (8);
        for (int i = 0; i < n; ++i)
        {
            cutMix += move * (cutAim - cutMix);
            if (std::abs (cutMix - cutAim) < 1e-4f) cutMix = cutAim;
            std::array<float, 2> y { x[0][i], x[channels - 1][i] };
            for (int k = 0; k < 4; ++k)
            {
                auto& heard = cutPart[(size_t) k];
                const auto to1 = k < stages ? 1.0f : 0.0f;
                if (heard <= 0 && to1 <= 0) continue;
                if (! juce::exactlyEqual (heard, to1)) { heard += move * (to1 - heard); if (std::abs (heard - to1) < 1e-4f) heard = to1; }
                for (size_t c = 0; c < (size_t) channels; ++c) { const auto f = cut[(size_t) k].next (y[c], c); y[c] = heard >= 1 ? f : y[c] + heard * (f - y[c]); }
            }
            for (int c = 0; c < channels; ++c)
            {
                x[c][i] += cutMix * (y[(size_t) c] - x[c][i]);
            }
        }
    }

    //---------------------------------------------------------------- Clean: quiet between the lines
    if (part (cQuiet) > 0 || quietGain < 1)
    {
        const auto floorGain = gainOf (-30 * part (cQuiet)), shutsAt = gainOf (voiceAt - 14 - 6 * (1 - part (cQuiet)));
        const auto fall = perSample (25), opens = perSample (1.5f), shuts = perSample (160);
        for (int i = 0; i < n; ++i)
        {
            const auto loudest = juce::jmax (std::abs (x[0][i]), std::abs (x[1][i]));
            openEnv = juce::jmax (loudest, openEnv + fall * (loudest - openEnv));
            if (openEnv > shutsAt * (openFor > 0 ? 0.6f : 1.0f)) openFor = (int) (0.14 * rate); else openFor = juce::jmax (0, openFor - 1);
            const auto goal = openFor > 0 ? 1.0f : floorGain;
            quietGain += (goal > quietGain ? opens : shuts) * (goal - quietGain);
            if (quietGain > 0.99999f) quietGain = 1;
            for (int c = 0; c < channels; ++c) x[c][i] *= quietGain;
        }
    }
    doing[(size_t) Module::clean] = dbOf (quietGain);
    width (Module::clean);

    //---------------------------------------------------------------- Smooth and Uncover: the moving filter
    if (bankRuns)                                               // both sides at once. A bell at 0 dB passes its input unchanged, but its memory must keep running
    {
        alignas (16) float both[kStep][4] {};
        for (int i = 0; i < n; ++i) { both[i][0] = x[0][i]; both[i][1] = x[1][i]; }
        for (int b = 0; b < bands; ++b)
        {
            auto& f = bank[(size_t) b];
            const auto a1 = _mm_set1_ps (f.a1), a2 = _mm_set1_ps (f.a2), a3 = _mm_set1_ps (f.a3), m1 = _mm_set1_ps (f.m1);
            auto s1 = _mm_set_ps (0, 0, f.s1[1], f.s1[0]), s2 = _mm_set_ps (0, 0, f.s2[1], f.s2[0]);
            for (int i = 0; i < n; ++i)
            {
                const auto in0 = _mm_load_ps (both[i]), v3 = _mm_sub_ps (in0, s2);
                const auto v1 = _mm_add_ps (_mm_mul_ps (a1, s1), _mm_mul_ps (a2, v3));
                const auto v2 = _mm_add_ps (s2, _mm_add_ps (_mm_mul_ps (a2, s1), _mm_mul_ps (a3, v3)));
                s1 = _mm_sub_ps (_mm_add_ps (v1, v1), s1);
                s2 = _mm_sub_ps (_mm_add_ps (v2, v2), s2);
                _mm_store_ps (both[i], _mm_add_ps (in0, _mm_mul_ps (m1, v1)));
            }
            alignas (16) float k1[4], k2[4];
            _mm_store_ps (k1, s1); _mm_store_ps (k2, s2);
            f.s1 = { k1[0], k1[1] }; f.s2 = { k2[0], k2[1] };
        }
        for (int c = 0; c < channels; ++c) for (int i = 0; i < n; ++i) x[c][i] = both[i][c];
    }
    if (! juce::exactlyEqual (roomTrimNow, roomAim) || ! juce::exactlyEqual (roomTrimNow, 0.0f))
    {
        const auto move = perSample (60);
        for (int i = 0; i < n; ++i)
        {
            roomTrimNow += move * (roomAim - roomTrimNow);
            if (std::abs (roomTrimNow - roomAim) < 1e-4f) roomTrimNow = roomAim;
            const auto g = 1 + roomTrimNow;
            for (int c = 0; c < channels; ++c) x[c][i] *= g;
        }
    }

    width (Module::smooth);

    //---------------------------------------------------------------- De-ess
    if (part (cEss) > 0 || essRuns)
    {
        if (! essRuns) { essShelf.clear(); essHear[0].clear(); essHigh = essLow = essDb = 0; essRuns = true; }
        const auto hz = juce::jmin (now (cEssHz), (float) rate * 0.4f), g = warpHz (rate, hz);
        essHear[0].highPass (g, 0.7f);
        const auto attack = perSample (0.8f / 4), release = perSample (35.0f / 4), hears = perSample (4);
        const auto silent = gainOf (voiceAt - 32), most = 16 * part (cEss);
        for (int i = 0; i < n; ++i)
        {
            const auto mid = 0.5f * (x[0][i] + x[1][i]), high = essHear[0].next (mid, 0), low = mid - high;
            essHigh += hears * (high * high - essHigh);
            essLow  += hears * (low * low - essLow);
            if (((phase + i) & 3) == 0)
            {
                // an S has more above the corner than under it, however loudly it is sung
                const auto over = essHigh > silent * silent ? 10 * std::log10 ((essHigh + 1e-12f) / (essLow + 1e-12f)) + 5 : -1.0f;
                const auto wants = over > 0 ? -most * ease (over / 12) : 0.0f;
                essDb += (wants < essDb ? attack : release) * (wants - essDb);
                essShelf.highShelf (g, 0.8f, essDb);
            }
            for (int c = 0; c < channels; ++c) x[c][i] = essShelf.next (x[c][i], (size_t) c);
        }
    }
    doing[(size_t) Module::ess] = essDb;
    width (Module::ess);

    //---------------------------------------------------------------- Ride
    if (! juce::exactlyEqual (rideFrom, 1.0f) || ! juce::exactlyEqual (rideTo, 1.0f))
    {
        const auto most = gainOf (voiceAt + 10), lets = perSample (50);
        for (int i = 0; i < n; ++i)
        {
            auto g = rideFrom + (rideTo - rideFrom) * (float) (phase + i + 1) / (float) kStep;
            // A loud word after a quiet line: the lift lets go at once, or the first peak would be lifted too
            rideCatch += lets * (1 - rideCatch);
            if (g > 1) { rideCatch = juce::jlimit (rideCatch, juce::jmax (rideCatch, g), juce::jmax (std::abs (x[0][i]), std::abs (x[1][i])) * g / most); g = juce::jmax (1.0f, g / rideCatch); }
            for (int c = 0; c < channels; ++c) x[c][i] *= g;
        }
    }
    else rideCatch = 1;
    doing[(size_t) Module::ride] = rideDb;
    width (Module::ride);

    //---------------------------------------------------------------- Press
    if (presses)
    {
        const auto amount = part (cPress), quick = std::pow (4.0f, 1 - 2 * part (cPressSpeed));       // 4: slow, 1/4: fast
        const PressCurve curve (amount, voiceAt);
        const auto lift = 0.75f * curve.body (voiceAt + 1), makeUp = lift + 0.4f * curve.peak (voiceAt + 12);
        const auto peakFrom = gainOf (curve.peakAt - 3 - lift), punch = 1.6f * std::pow (quick, 0.9f);         // dB a first consonant may stand out
        const auto peakOn = perSample (0.4f * quick), peakOff = perSample (60 * quick), bodyOn = perSample (14 * quick),
                   offSlow = perSample (900.0f / 4), onSlow = perSample (400.0f / 4), offFast4 = perSample (90 * quick / 4),
                   feel = perSample (12), bass = perSample (1.3f), settle = perSample (6);
        for (int i = 0; i < n; ++i)
        {
            float loudest = 0, power = 0;
            for (size_t c = 0; c < 2; ++c)                      // both sides together, and deep notes count less, so a plosive does not pull everything down
            {
                hearLow[c] += bass * (x[c][i] - hearLow[c]);
                const auto h = x[c][i] - hearLow[c];
                loudest = juce::jmax (loudest, std::abs (h));
                power += h * h;
            }
            rms += feel * (0.5f * power - rms);
            // The slow stage comes first and lifts; the fast one catches what it lifted, so the first word after a break does not jump out
            const auto p = loudest > peakFrom ? curve.peak (dbOf (loudest) + lift - bodySmooth) : 0.0f;
            peakHold = juce::jmax (p, peakHold + peakOff * (p - peakHold));
            peakSmooth = juce::jmax (peakSmooth + peakOn * (peakHold - peakSmooth), p - punch);
            if (((phase + i) & 3) == 0)
            {
                const auto b = curve.body (10 * std::log10 (rms + 1e-14f) + 3);
                bodyFast = juce::jmax (b, bodyFast + offFast4 * (b - bodyFast));             // two memories, like the light cell of an opto: a short
                bodySlow += (b > bodySlow ? onSlow : offSlow) * (b - bodySlow);              // word is let go at once, a long line slowly
                bodyWants = juce::jmax (0.65f * bodyFast + 0.35f * bodySlow, bodySlow);
            }
            bodySmooth += bodyOn * (bodyWants - bodySmooth);
            makeUpNow += settle * (makeUp - makeUpNow);
            const auto g = 1 + at (cPressMix, i) * (std::exp ((makeUpNow - peakSmooth - bodySmooth) * 0.11512925f) - 1);
            for (int c = 0; c < channels; ++c) x[c][i] *= g;
        }
    }
    else peakSmooth = bodySmooth = peakHold = bodyFast = bodySlow = bodyWants = makeUpNow = 0;
    doing[(size_t) Module::press] = -(peakSmooth + bodySmooth);
    width (Module::press);

    //---------------------------------------------------------------- Tone
    for (size_t t = 0; t < 3; ++t)
    {
        const auto& knob = to[(size_t) (cBody + (int) t)];
        if (juce::exactlyEqual (knob.now, 0.0f) && juce::exactlyEqual (knob.before, 0.0f)) { toneRuns[t] = false; continue; }
        if (! toneRuns[t]) tone[t].clear();
        toneRuns[t] = true;
        const auto shape = shapeOf ((Control) (cBody + (int) t));
        const auto g = warpHz (rate, now (shape.hz)), q = now (shape.steep);
        const auto turn = [&] (float db) { if (t < 2) tone[t].bell (g, q, db); else tone[t].highShelf (g, q, db); };
        const bool moves = ! juce::exactlyEqual (knob.now, knob.before);
        if (! moves) turn (knob.now);
        for (int i = 0; i < n; ++i)
        {
            if (moves) turn (knob.before + (knob.now - knob.before) * (float) (phase + i + 1) / (float) kStep);
            for (int c = 0; c < channels; ++c) x[c][i] = tone[t].next (x[c][i], (size_t) c);
        }
    }

    width (Module::tone);

    //---------------------------------------------------------------- Warm
    float harmonics = 0;
    if (part (cWarm) > 0 || to[cWarm].before > 0)
    {
        const auto drive = gainOf (-(voiceAt + 9)), back = 1 / drive;
        for (int i = 0; i < n; ++i)
        {
            const auto a = at (cWarm, i);
            for (int c = 0; c < channels; ++c)
            {
                const auto added = a * back * warmShape ((double) x[c][i] * drive, (size_t) c);
                x[c][i] += added;
                harmonics = juce::jmax (harmonics, std::abs (added));
            }
        }
    }
    else warmLast = {};
    doing[(size_t) Module::warm] = harmonics > 0 ? dbOf (harmonics) - voiceAt : 0.0f;

    width (Module::warm);
    width (Module::room);                                       // Uncover shares the filter with Smooth, further up

    //---------------------------------------------------------------- Wide and Space
    widen (x, channels, n);
    width (Module::wide);
    space (x, channels, n);
    width (Module::space);
    oneChannel = channels < 2;
    if (atRest && channels > 1)                                 // one measurement is true for all
    {
        sides[0].add (x, n, keeps);
        sides.fill (sides[0]);
        for (int m = 0; m < kModules; ++m) wide[(size_t) m] = m < (int) Module::wide && help.widthBefore >= 0 ? help.widthBefore : sides[0].width();
    }

    //---------------------------------------------------------------- how much louder the result is, for a fair comparison
    double wetNow = 0;
    for (int i = 0; i < n; ++i)
        for (size_t c = 0; c < 2; ++c) { const auto w = kWet[c].next (std::isfinite (x[c][i]) ? x[c][i] : 0.0f); wetNow += w * w; }
    wetNow /= n;
    if (sings || onBeat)
    {
        const auto w = 1 - std::exp (-n / (3.0 * rate));
        dryPower += w * (dryNow - dryPower); wetPower += w * (wetNow - wetPower); matchWeight += w * (1 - matchWeight);
        if (matchWeight > 0.15 && dryPower > 1e-9 && wetPower > 1e-9)
        {
            matchDb = juce::jlimit (-24.0f, 24.0f, (float) (10 * std::log10 (wetPower / dryPower)) + extraDb);
            matchKnown = true;
        }
    }
}

//============================================================================== the ear of the moving filter
void Chain::analyse() noexcept
{
    const auto amountSmooth = to[cSmooth].now, amountRoom = to[cRoom].now;
    if (amountSmooth <= 0 && amountRoom <= 0 && ! help.fills)
    {
        target = aim = {}; roomTrim = 0;
        doing[(size_t) Module::smooth] = doing[(size_t) Module::room] = 0;
        for (auto& s : shapeNow) s = 0;
        return;
    }
    for (int i = 0; i < size; ++i) in[(size_t) i] = ring[(size_t) ((ringAt + i) & (size - 1))] * window[(size_t) i];
    fft->perform (in.data(), out.data(), false);
    for (int b = 0; b < bands; ++b)
    {
        float v = 0, s = 0;
        for (int k = lineLow[(size_t) b]; k < lineHigh[(size_t) b]; ++k)
        {
            const auto z = out[(size_t) k], m = std::conj (out[(size_t) (size - k)]);
            v += std::norm ((z + m) * 0.5f); s += std::norm ((z - m) * 0.5f);
        }
        voiceDb[(size_t) b] = 10 * std::log10 (v + 1e-14f);
        sideDb[(size_t) b]  = 10 * std::log10 (s + 1e-14f);
    }
    shapeTargets();
}

void Chain::shapeTargets() noexcept
{
    const auto smooth = to[cSmooth].now * 0.01f, focus = to[cSmoothFocus].now * 0.01f, room = to[cRoom].now * 0.01f;
    const bool onBeat = want[cRole] > 0.5f;
    const auto hopMs = (float) (1000.0 * hop / rate), slow = 1 - std::exp (-hopMs / 140), lasts = 1 - std::exp (-hopMs / 1200);
    std::array<float, kShapeBands> cutDb {}, moveDb {};
    float loudest = kNowhereDb, sideTop = kNowhereDb;
    for (int b = 0; b < bands; ++b)
    {
        const auto i = (size_t) b;
        voiceSlow[i] += slow * (voiceDb[i] - voiceSlow[i]);
        sideSlow[i]  += slow * (sideDb[i] - sideSlow[i]);
        loudest = juce::jmax (loudest, voiceDb[i]);
        sideTop = juce::jmax (sideTop, sideSlow[i]);
    }

    if (smooth > 0 && loudest > voiceAt - 34)
    {
        // A tone rings when it stands out over the power around it. Power, not dB: the gaps between the harmonics of a high voice must not make each harmonic look like a ring
        const auto width = 7.0f - 4.0f * focus, threshold = 7.5f - 4.5f * smooth;
        if (! juce::exactlyEqual (aroundFocus, focus))
        {
            aroundFocus = focus;
            for (int b = 0; b < bands; ++b)
            {
                std::array<float, 2> weight {};
                for (int k = 0; k < 25; ++k)
                {
                    const auto j = b + k - 12;
                    const auto d = (float) (k - 12) / width, w = j < 0 || j >= bands || std::abs (k - 12) < 2 ? 0.0f : std::exp (-0.5f * d * d);      // a ring must not hide behind itself
                    around[(size_t) b][(size_t) k] = w * std::pow (10.0f, 0.06f * (float) (k - 12));                  // a voice falls about 3.6 dB per octave
                    weight[k > 12] += w;
                }
                // Each side counts for itself. A side that hardly exists says nothing
                for (int k = 0; k < 25; ++k) around[(size_t) b][(size_t) k] *= weight[k > 12] > 0.5f ? 1 / weight[k > 12] : 0.0f;
            }
        }
        std::array<float, kShapeBands> power;
        for (int b = 0; b < bands; ++b) power[(size_t) b] = std::pow (10.0f, 0.1f * voiceDb[(size_t) b]);
        for (int b = 0; b < bands; ++b)
        {
            // Over both sides, not over their average: where a recording ends at 16 kHz its last bands are loud beside nothing, and are no ring
            std::array<float, 2> sides {};
            for (int k = juce::jmax (0, 12 - b); k < juce::jmin (25, bands + 12 - b); ++k) sides[k > 12] += around[(size_t) b][(size_t) k] * power[(size_t) (b + k - 12)];
            const auto sum = 0.75f * juce::jmax (sides[0], sides[1]) + 0.25f * juce::jmin (sides[0], sides[1]);
            const auto stands = voiceDb[(size_t) b] - 10 * std::log10 (sum + 1e-14f) - 7 * ease (std::log2 (1500 / shapeHz (b)) / 2.6f);     // down there single harmonics stand apart by nature
            // A ring stays where it is while notes and vowels move on, so what has only just begun to stand out needs to do so further
            standSlow[(size_t) b] += lasts * (juce::jlimit (0.0f, 12.0f, stands) - standSlow[(size_t) b]);
            const auto over = stands - threshold - 4 * (1 - ease ((standSlow[(size_t) b] - 1) / 4));
            const auto counts = ease ((shapeHz (b) - 150) / 450);                            // low down single harmonics are the voice itself
            const auto audible = ease ((voiceDb[(size_t) b] - loudest + 45) / 15);
            cutDb[(size_t) b] = -juce::jlimit (0.0f, 4 + 10 * smooth, over * (0.6f + 1.2f * smooth)) * counts * audible;
        }
    }

    roomTrim = 0;
    float moved = 0;
    if (room > 0)
    {
        if (onBeat)                                             // here the voice is the other side: the beat steps back where the voice is strong
        {
            const auto there = ease ((sideTop + 62) / 12);
            for (int b = 0; b < bands; ++b)
            {
                const auto strong = ease ((sideSlow[(size_t) b] - sideTop + 26) / 22), keepsBass = ease ((shapeHz (b) - 110) / 180);
                moveDb[(size_t) b] = -10 * room * strong * keepsBass * there;
                moved = juce::jmin (moved, moveDb[(size_t) b]);
            }
        }
        else
        {
            float voiceTop = kNowhereDb;
            for (int b = 0; b < bands; ++b) voiceTop = juce::jmax (voiceTop, voiceSlow[(size_t) b]);
            const auto there = sideTop > -70 && voiceTop > voiceAt - 34 ? 1.0f : 0.0f;
            double before = 0, after = 0;
            for (int b = 0; b < bands; ++b)
            {
                const auto i = (size_t) b;
                const auto covered = juce::jlimit (0.0f, 12.0f, sideSlow[i] - voiceSlow[i] + 3);
                const auto worth = ease ((voiceSlow[i] - voiceTop + 38) / 14) * ease ((shapeHz (b) - 170) / 200);         // nothing is dug out of silence or rumble
                moveDb[i] = there * room * 0.6f * covered * worth;
                moved = juce::jmax (moved, moveDb[i]);
                const auto p = std::pow (10.0, 0.1 * (voiceSlow[i] + 3 * ease ((shapeHz (b) - 900) / 1800)));               // about how the ear weighs it
                before += p; after += p * std::pow (10.0, 0.1 * moveDb[i]);
            }
            // The same loudness as before. Otherwise it would seem better only because it is louder
            if (before > 0) roomTrim = (float) std::sqrt (before / after) - 1;
        }
    }

    float deepest = 0;
    for (int b = 0; b < bands; ++b)
    {
        const auto i = (size_t) b;
        target[i] = cutDb[i] + moveDb[i];
        deepest = juce::jmin (deepest, cutDb[i]);
        shapeNow[i] = target[i] + 20 * std::log10 (1 + roomTrim);
        target[i] += help.fill[i];
    }
    for (int b = 0; b < bands; ++b)
    {
        float sum = 0;
        for (int j = 0; j < bands; ++j) sum += solve[(size_t) (b * kShapeBands + j)] * target[(size_t) j];
        aim[(size_t) b] = juce::jlimit (-24.0f, help.fills ? 24.0f : 12.0f, sum);
    }
    doing[(size_t) Module::smooth] = deepest;
    doing[(size_t) Module::room] = moved;
}

//============================================================================== harmonics
// Only what the curve adds, averaged between two samples along its integral: that keeps most of the mirrored tones out without oversampling, and the voice itself is not delayed
// (antiderivative anti-aliasing, Parker et al. 2016)
float Chain::warmShape (double u, size_t c) noexcept
{
    constexpr double lean = 0.35;                               // off centre, so that even harmonics come too
    static const double t0 = std::tanh (lean), slope = 1 - t0 * t0;
    const auto curve = [] (double v) { return (std::tanh (v + lean) - t0) / slope - v; };
    const auto integral = [] (double v)
    {
        const auto a = std::abs (v + lean);
        return (a + std::log1p (std::exp (-2 * a)) - std::log (2.0) - t0 * v) / slope - 0.5 * v * v;
    };
    u = juce::jlimit (-60.0, 60.0, u);
    const auto last = std::exchange (warmLast[c], u), d = u - last;
    return (float) (std::abs (d) < 1e-3 ? curve (0.5 * (u + last)) : (integral (u) - integral (last)) / d);
}

//============================================================================== the sides
// Only the sides are touched: what is added on the left is taken away on the right, so one speaker, which plays both, plays what it played before.
void Chain::widen (float* const* x, int channels, int n) noexcept
{
    const auto& w = to[cWidth];
    const bool opens = w.now > 0 || w.before > 0;
    const auto cutAim = want[cWideLow] > kNoCut + 0.5f && want[cWideOn] > 0.5f && want[cRole] < 0.5f ? 1.0f : 0.0f;
    const auto loud = [&s = sides[(size_t) Module::wide]] { return s.middle > 0 ? juce::jlimit (-60.0f, 24.0f, (float) (10 * std::log10 ((s.side + 1e-12) / s.middle))) : -60.0f; };
    if (channels < 2 || (! opens && juce::exactlyEqual (w.now, 0.0f) && juce::exactlyEqual (w.before, 0.0f) && juce::exactlyEqual (sideCutMix + cutAim, 0.0f)))
    {
        hazeRuns = false;
        doing[(size_t) Module::wide] = channels > 1 && help.widthBefore >= 0 ? loud() : 0.0f;
        return;
    }
    if (opens && ! hazeRuns)                                    // what is still in there belongs to another moment
    {
        for (auto& l : haze) std::fill (l.data.begin(), l.data.end(), 0.0f);
        hazeCut.clear();
        hazeCut.highPass (warpHz (rate, 200), 0.7071f);
        hazeAge = 0;
    }
    hazeRuns = opens;
    if (juce::exactlyEqual (sideCutMix, 0.0f)) sideCut.clear();
    if (cutAim > 0) sideCutHz = juce::jmax (30.0f, to[cWideLow].now);
    sideCut.highPass (warpHz (rate, sideCutHz), 0.7071f);
    const bool cuts = cutAim > 0 || sideCutMix > 0;
    const auto move = share (rate, 8), full = (float) (0.04 * rate);
    for (int i = 0; i < n; ++i)
    {
        const auto a = (w.before + (w.now - w.before) * (float) (phase + i + 1) / (float) kStep) * 0.01f;
        const auto was = 0.5f * (x[0][i] - x[1][i]);
        auto side = a < 0 ? was * (1 + a) : was;
        if (opens)                                              // the voice through three allpasses: every tone as loud as it was, at another moment
        {
            auto s = 0.5f * (x[0][i] + x[1][i]);
            for (size_t k = 0; k < 3; ++k)
            {
                const float g = k < 2 ? 0.6f : 0.5f, late = haze[k].back (hazeLength[k]);
                const auto in0 = s + g * late;
                haze[k].push (in0);
                s = late - g * in0;
            }
            hazeAge = juce::jmin (hazeAge + 1, 1 << 24);        // heard once the lines are full: what drops out of an empty one is a click
            side += juce::jmax (0.0f, a) * ease ((float) hazeAge / full - 1) * hazeCut.next (s, 0);
        }
        if (cuts)
        {
            sideCutMix += move * (cutAim - sideCutMix);
            if (std::abs (sideCutMix - cutAim) < 1e-4f) sideCutMix = cutAim;
            side += sideCutMix * (sideCut.next (side, 0) - side);
        }
        x[0][i] += side - was;
        x[1][i] -= side - was;
    }
    doing[(size_t) Module::wide] = loud();
}

//============================================================================== reverb and echo
void Chain::emptySpace() noexcept
{
    for (auto& l : smear) l.forget();
    for (auto& l : tail) l.forget();
    for (auto& l : echo) l.forget();
    ahead.forget();
    damp = {}; echoDamp = echoCut = {}; wetCut = wetDamp = spaceEnv = spaceLevel = 0; wobble = 0;
    echoNow = echoNext = echoFade = 0; spaceRuns = false;
}

void Chain::space (float* const* x, int channels, int n) noexcept
{
    const auto reverb = to[cReverb].now, repeats = to[cEcho].now;
    const bool feeds = reverb > 0 || repeats > 0 || to[cReverb].before > 0 || to[cEcho].before > 0;
    if (! feeds)                                                // the amounts have glided to zero: nothing is heard, so nothing needs to run
    {
        doing[(size_t) Module::space] = 0;
        if (spaceRuns) emptySpace();                            // or what rang at that moment would come back when it is turned up again
        return;
    }
    spaceRuns = true;
    const auto perSample = [this] (float ms) { return share (rate, ms); };

    static constexpr float beats[] { 0, 0.25f, 0.5f, 0.75f, 1, 1.5f, 2 };
    const auto choice = juce::jlimit (0, 6, (int) std::lround (want[cEchoTime]));
    const auto length = juce::jlimit (32, (int) (3 * rate), (int) (rate * (choice == 0 ? 0.11 : beats[choice] * 60.0 / (tempo > 20 ? tempo : 120.0))));
    if (echoNow == 0) echoNow = echoNext = length;
    if (echoFade == 0 && length != echoNow) { echoNext = length; echoFade = (int) (0.05 * rate); }

    const auto seconds = to[cReverbSize].now;
    std::array<float, 8> back;
    for (size_t i = 0; i < 8; ++i) back[i] = std::pow (10.0f, -3.0f * (float) tailLength[i] / ((float) rate * seconds));
    const auto dull = perSample (0.035f), lowCut = perSample (0.8f), heard = perSample (8), letGo = perSample (260), echoDull = perSample (0.045f), echoLow = perSample (0.7f);
    const auto keeps = juce::jmin (0.9f, to[cEchoRepeat].now * 0.01f), stepsAside = to[cDuck].now * 0.01f;
    const auto fullAt = gainOf (voiceAt + 4);
    const auto pre = juce::jmax (1, (int) (0.018 * rate));
    const auto fadeLength = (float) (0.05 * rate);
    const auto wobbleMost = (float) (kMostWobbleMs * 0.001 * rate);
    float loudest = 0;

    for (int i = 0; i < n; ++i)
    {
        const auto line = (float) (phase + i + 1) / (float) kStep;
        const auto amount = [&] (Control c) { const auto& t = to[(size_t) c]; const auto a = (t.before + (t.now - t.before) * line) * 0.01f; return a * a; };    // finer near zero
        const auto left = x[0][i], right = x[1][i], mid = 0.5f * (left + right);
        const auto level = std::abs (mid);
        spaceEnv += (level > spaceEnv ? heard : letGo) * (level - spaceEnv);
        const auto aside = gainOf (-20 * stepsAside * ease (spaceEnv / fullAt * 1.6f));

        // Echo, from side to side
        const auto read = [&] (size_t c)
        {
            const auto a = echo[c].back (echoNow);
            return echoFade > 0 ? a + (echo[c].back (echoNext) - a) * (1 - (float) echoFade / fadeLength) : a;
        };
        std::array<float, 2> e { read (0), read (1) };
        for (size_t c = 0; c < 2; ++c)
        {
            echoDamp[c] += echoDull * (e[c] - echoDamp[c]);
            echoCut[c]  += echoLow * (echoDamp[c] - echoCut[c]) * 0.35f;
            e[c] = echoDamp[c] - echoCut[c];
        }
        echo[0].push (channels > 1 ? left * 0.7f + right * 0.3f + keeps * e[1] : mid + keeps * e[0]);
        echo[1].push (channels > 1 ? keeps * e[0] : 0.0f);
        if (echoFade > 0 && --echoFade == 0) echoNow = echoNext;

        // Reverb: eight lines feeding each other through a Householder mirror
        ahead.push (mid + 0.35f * (e[0] + e[1]) * amount (cEcho));
        auto s = ahead.back (pre);
        wetCut += lowCut * 0.35f * (s - wetCut);
        s -= wetCut;
        for (size_t k = 0; k < 4; ++k)
        {
            const float g = k < 2 ? 0.75f : 0.625f, d = smear[k].back (smearLength[k]);
            const auto w = s - g * d;
            smear[k].push (w);
            s = d + g * w;
        }
        wobble += 0.7 / rate;
        if (wobble > 1) wobble -= 1;
        std::array<float, 8> r;
        float sum = 0;
        for (size_t k = 0; k < 8; ++k)
        {
            float v;
            if (k < 4)                                          // half of the lines drift a little, so that no tone rings on
            {
                auto p = (float) wobble + 0.25f * (float) k; p -= std::floor (p);
                const auto swing = 8 * p * (1 - p) - 1, bent = p < 0.5f ? 16 * p * (0.5f - p) : -16 * (p - 0.5f) * (1 - p);
                v = tail[k].back ((float) tailLength[k] + wobbleMost * 0.5f * (1 + (k & 1 ? bent : swing * 0.9f)));
            }
            else v = tail[k].back (tailLength[k]);
            damp[k] += dull * (v - damp[k]);
            r[k] = damp[k] * back[k];
            sum += r[k];
        }
        for (size_t k = 0; k < 8; ++k) tail[k].push (s * (k & 1 ? -0.35f : 0.35f) + r[k] - 0.25f * sum);
        const auto rl = r[0] + r[2] - r[4] + r[6], rr = r[1] - r[3] + r[5] + r[7];

        const auto ga = amount (cReverb) * 1.6f * aside, gb = amount (cEcho) * aside;
        const float add[] { ga * rl + gb * e[0], ga * rr + gb * e[1] };
        if (channels > 1) { x[0][i] += add[0]; x[1][i] += add[1]; }
        else x[0][i] += 0.7f * (add[0] + add[1]);
        loudest = juce::jmax (loudest, std::abs (add[0]), std::abs (add[1]));
    }
    spaceLevel = juce::jmax (loudest, spaceLevel * std::pow (0.001f, (float) n / (0.4f * (float) rate)));
    doing[(size_t) Module::space] = spaceLevel > 1e-5f ? dbOf (spaceLevel) - voiceAt - 12 : 0.0f;
}

//============================================================================== for the picture
float toneDb (const Settings& s, float hz)
{
    if (s[cRole] > 0.5f) return 0;
    const auto bell = [hz] (float at, float q, float db) { const std::complex<float> p (0, hz / at); const auto a = std::pow (10.0f, db / 40), k = 1 / (q * a);
                                                           return 20 * std::log10 (std::abs ((p * p + p * (k * a * a) + 1.0f) / (p * p + p * k + 1.0f))); };
    const auto shelf = [hz] (float at, float q, float db) { const auto a = std::pow (10.0f, db / 40), k = std::sqrt (a) / q; const std::complex<float> p (0, hz / at);
                                                            return 20 * std::log10 (std::abs (a * (a * p * p + k * p + 1.0f) / (p * p + k * p + a))); };
    float db = 0;
    if (s[cToneOn] > 0.5f) db += bell (s[cBodyHz], s[cBodyQ], s[cBody]) + bell (s[cPresenceHz], s[cPresenceQ], s[cPresence]) + shelf (s[cAirHz], s[cAirQ], s[cAir]);
    if (s[cCleanOn] > 0.5f && s[cLowCut] > kNoCut + 0.5f) { const auto r = juce::jmax (30.0f, s[cLowCut]) / hz; db -= 10 * std::log10 (1 + std::pow (r, 4.0f * (1 + std::round (s[cCutSlope])))); }
    return db;
}

juce::String controlText (Control c, float v)
{
    if (c == cRole) return v > 0.5f ? "The beat" : "The voice";
    if (isSwitch (c)) return v > 0.5f ? "On" : "Off";
    if (c == cEchoTime) return kEchoTimes[(size_t) juce::jlimit (0, 6, juce::roundToInt (v))];
    if (c == cCutSlope) return kSlopes[(size_t) juce::jlimit (0, 3, juce::roundToInt (v))];
    if ((c == cLowCut || c == cWideLow) && v <= kNoCut + 0.5f) return "Off";
    if (c == cWidth) return (v >= 0.5f ? "+" : "") + juce::String (juce::roundToInt (v)) + "%";
    const juce::String unit (kControlInfo[(size_t) c].unit);
    if (unit == "Hz") return v >= 1000 ? juce::String (v / 1000, 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
    if (unit == "Q")  return "Q " + juce::String (v, v < 0.995f ? 2 : 1);
    if (unit == "%")  return juce::String (juce::roundToInt (v)) + "%";
    if (unit == "s")  return juce::String (v, 1) + " s";
    if (unit == "dB") return (v > 0.04f ? "+" : "") + juce::String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB";
    return juce::String (v, 1) + (unit.isEmpty() ? "" : " " + unit);
}
}
