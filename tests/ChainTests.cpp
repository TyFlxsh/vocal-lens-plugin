// Checks what each module of the voice chain does to sound, by measuring the sound. One line per test; returns 1 when one fails.
//   ChainTests.exe [only tests with this in their name]

#include "engine/Chain.h"
#include <iostream>
#include <functional>

using namespace vl;
using juce::AudioBuffer; using juce::String;
using Buffer = AudioBuffer<float>;

namespace
{
int failures = 0; bool fine = true; String notes, only;
void expect (bool ok, const String& what)   { if (! ok) { fine = false; notes << "\n    WRONG: " << what; } }
void note (const String& s)                 { notes << (notes.isEmpty() ? "" : ", ") << s; }
String dB (double x)                        { return String (x, 2) + " dB"; }
void test (const char* name, const std::function<void()>& body)
{
    static int count = 0;
    if (only.startsWithChar ('#'))                              // "#2/5": every fifth test, so that five programs share the work. What measures the PC runs alone
    {
        const bool always = String (name).contains ("never asked for memory");
        if (String (name).startsWith ("cost") || (! always && count++ % only.fromLastOccurrenceOf ("/", false, false).getIntValue() != only.substring (1).getIntValue())) return;
    }
    else if (! String (name).contains (only)) return;
    fine = true; notes.clear(); body();
    std::cout << (fine ? "ok    " : "FAIL  ") << name << ": " << notes << std::endl;
    failures += ! fine;
}

using Wave = std::function<float (int, double)>;
Buffer make (double rate, double seconds, const Wave& w)
{
    Buffer b (2, (int) (rate * seconds));
    for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, w (c, i / rate));
    return b;
}
float sine (double hz, double t) { return (float) std::sin (juce::MathConstants<double>::twoPi * hz * t); }
Buffer silence (double rate, double s) { return make (rate, s, [] (int, double) { return 0.0f; }); }
Buffer noise (double rate, double s, float level, int seed) { juce::Random r (seed); return make (rate, s, [&] (int, double) { return level * (r.nextFloat() * 2 - 1); }); }

// A sung line: harmonics that fall off, syllables, breaks between the lines. About -20 LUFS at level 1
float voiceAt (double t, double hz = 180)
{
    const auto line = std::fmod (t, 4.0) < 3.1 ? 1.0 : 0.0, syllable = 0.25 + 0.75 * std::pow (std::abs (std::sin (juce::MathConstants<double>::pi * 2.5 * t)), 0.6);
    float x = 0;
    for (int h = 1; h <= 40 && hz * h < 15000; ++h) x += sine (hz * h, t + 0.0007 * h * h) / (float) std::pow (h, 0.9);
    return (float) (0.13 * line * syllable) * x;
}

Settings with (std::initializer_list<std::pair<Control, float>> set) { auto s = neutral(); for (auto [c, v] : set) s[(size_t) c] = v; return s; }
Settings everything() { return with ({ { cLowCut, 90 }, { cQuiet, 60 }, { cSmooth, 60 }, { cEss, 60 }, { cRide, 60 }, { cPress, 60 }, { cBody, 2 }, { cPresence, 3 }, { cAir, 3 }, { cWarm, 50 }, { cRoom, 60 }, { cReverb, 40 }, { cEcho, 40 }, { cWidth, 60 }, { cWideLow, 150 } }); }

Buffer run (Chain& chain, const Buffer& voice, const Buffer& side, const Settings& s, double, int block = 512, int channels = 2, juce::Random* random = nullptr)
{
    Buffer out (voice);
    for (int at = 0; at < out.getNumSamples();)
    {
        const auto n = juce::jmin (out.getNumSamples() - at, random != nullptr ? 1 + random->nextInt (block) : block);
        float* x[] { out.getWritePointer (0, at), out.getWritePointer (1, at) };
        const float* b[] { side.getReadPointer (0, at), side.getReadPointer (1, at) };
        chain.process (x, channels, b, n, s, 120);
        at += n;
    }
    return out;
}
Buffer run (const Buffer& voice, const Buffer& side, const Settings& s, double rate, int block = 512, int channels = 2, juce::Random* random = nullptr)
{
    Chain c; c.prepare (rate); return run (c, voice, side, s, rate, block, channels, random);
}

bool identical (const Buffer& a, const Buffer& b, int from = 0)
{
    for (int c = 0; c < 2; ++c) if (std::memcmp (a.getReadPointer (c, from), b.getReadPointer (c, from), sizeof (float) * (size_t) (a.getNumSamples() - from)) != 0) return false;
    return true;
}
double rmsDb (const Buffer& b, int from, int n) { double s = 0; for (int i = from; i < from + n; ++i) s += juce::square ((double) b.getSample (0, i)); return 10 * std::log10 (s / n + 1e-20); }
double toneAt (const Buffer& b, double hz, double rate, int from, int n)              // dB of one frequency, Hann window
{
    double re = 0, im = 0, sum = 0;
    for (int i = 0; i < n; ++i) { const auto w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n), p = juce::MathConstants<double>::twoPi * hz * (from + i) / rate; re += w * b.getSample (0, from + i) * std::cos (p); im += w * b.getSample (0, from + i) * std::sin (p); sum += w; }
    return 20 * std::log10 (2 * std::sqrt (re * re + im * im) / sum + 1e-12);
}
double lufs (const Buffer& b, double rate, double from, double to)
{
    PowerMeter m; m.prepare (rate, true); std::vector<Powers> hops; const auto a = (int) (from * rate), n = (int) ((to - from) * rate);
    const float* x[] { b.getReadPointer (0, a), b.getReadPointer (1, a) };
    m.add (x, x, n, [&] (const Powers& p, float) { hops.push_back (p); });
    return voiceLoudness (blocks (hops));
}
double band (const Buffer& b, double low, double high, double rate, double from, double to)      // dB of a band, by filtering
{
    std::array<Biquad, 2> hp { Biquad::highPass (rate, low, 0.54), Biquad::highPass (rate, low, 1.31) }, top { Biquad::highPass (rate, high, 0.54), Biquad::highPass (rate, high, 1.31) };
    double s = 0; int n = 0;
    double all = 0;
    for (int i = 0; i < (int) (to * rate); ++i)
    {
        const auto x = hp[1].next (hp[0].next (b.getSample (0, i))), over = top[1].next (top[0].next (x));
        if (i >= (int) (from * rate)) { s += x * x; all += over * over; ++n; }
    }
    return 10 * std::log10 (juce::jmax (1e-20, (s - all) / n));
}
}

int main (int argc, char** argv)
{
    const juce::ScopedNoDenormals quick;
    only = argc > 1 ? argv[1] : "";

    test ("untouched controls leave every bit", []
    {
        for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (const int channels : { 1, 2 })
            {
                const auto v = make (rate, 2, [] (int c, double t) { return voiceAt (t, 180 + c); });
                expect (identical (run (v, noise (rate, 2, 0.2f, 3), neutral(), rate, 700, channels), v), String (rate) + " Hz, " + String (channels));
            }
        note ("44.1 to 192 kHz, mono and stereo");
    });

    test ("the host's block size changes nothing, and the same song gives the same sound", []
    {
        const auto v = make (48000, 8, [] (int c, double t) { return voiceAt (t, 180 + 3 * c); }), b = noise (48000, 8, 0.1f, 5);
        const auto a = run (v, b, everything(), 48000, 512);
        juce::Random r (4);
        expect (identical (a, run (v, b, everything(), 48000, 512)), "a second run");
        expect (identical (a, run (v, b, everything(), 48000, 900, 2, &r)), "random blocks");
        expect (identical (a, run (v, b, everything(), 48000, 1)), "blocks of one sample");
        for (int m = 0; m < kModules; ++m)                      // and says which module it is
        {
            auto s = everything();
            for (int k = 0; k < kModules; ++k) if (k != m) s[(size_t) switchOf ((Module) k)] = 0;
            expect (identical (run (v, b, s, 48000, 512), run (v, b, s, 48000, 1)), String ("module ") + kControlInfo[(size_t) (switchOf ((Module) m))].name);
        }
        note ("everything on: bit for bit");
    });

    test ("after every control goes back to rest, the voice is untouched again", []
    {
        const auto v = make (48000, 16, [] (int, double t) { return voiceAt (t) + 0.03f * sine (2700, t) + (std::fmod (t, 0.6) > 0.5 ? 0.15f * sine (8000, t) : 0.0f); }), b = noise (48000, 16, 0.1f, 5);      // with a ring and an S, or two modules have nothing to do
        for (int m = -1; m < kModules; ++m)
        {
            auto s = everything();
            if (m >= 0) for (int k = 0; k < kModules; ++k) if (k != m) s[(size_t) switchOf ((Module) k)] = 0;
            Chain c; c.prepare (48000);
            Buffer first (2, 48000 * 4), second (2, 48000 * 12), side (2, 48000 * 12);
            for (int k = 0; k < 2; ++k) { first.copyFrom (k, 0, v, k, 0, 48000 * 4); second.copyFrom (k, 0, v, k, 48000 * 4, 48000 * 12); side.copyFrom (k, 0, b, k, 0, 48000 * 12); }
            const auto on = run (c, first, side, s, 48000);
            expect (! identical (on, first), "module " + String (m) + " does nothing");
            expect (identical (run (c, second, side, neutral(), 48000), second, 48000 * 9), "module " + String (m) + " leaves something behind");
        }
        note ("each module alone, and all together, within 9 s");
    });

    test ("tone and low cut do what the picture shows", []
    {
        double worst = 0;
        for (const auto& s : { with ({ { cBody, 6 } }), with ({ { cPresence, -8 } }), with ({ { cAir, 9 } }), with ({ { cLowCut, 150 } }), with ({ { cBody, -4 }, { cPresence, 5 }, { cAir, -6 }, { cLowCut, 80 } }),
                               with ({ { cBody, 6 }, { cBodyHz, 500 }, { cBodyQ, 4 } }), with ({ { cPresence, -8 }, { cPresenceHz, 1200 }, { cPresenceQ, 0.4f } }), with ({ { cAir, 9 }, { cAirHz, 4000 }, { cAirQ, 1.1f } }),
                               with ({ { cLowCut, 150 }, { cCutSlope, 0 } }), with ({ { cLowCut, 150 }, { cCutSlope, 2 } }), with ({ { cLowCut, 150 }, { cCutSlope, 3 } }) })
        {
            auto in = silence (48000, 2); in.setSample (0, 48000, 1); in.setSample (1, 48000, 1);
            Chain c; c.prepare (48000);
            const auto out = run (c, in, silence (48000, 2), s, 48000);
            for (const auto hz : { 60.0, 120.0, 220.0, 500.0, 1200.0, 3500.0, 6000.0, 9000.0, 12000.0 })
            {
                double re = 0, im = 0;
                for (int i = 48000; i < 96000; ++i) { const auto p = juce::MathConstants<double>::twoPi * hz * i / 48000; re += out.getSample (0, i) * std::cos (p); im += out.getSample (0, i) * std::sin (p); }
                worst = juce::jmax (worst, std::abs (10 * std::log10 (re * re + im * im) - toneDb (s, (float) hz)));
            }
        }
        note ("largest difference " + dB (worst));
        expect (worst < 1.0, "picture and sound differ");
    });

    test ("Smooth: takes out a ringing tone and little else", []
    {
        const auto plain = make (48000, 8, [] (int, double t) { return voiceAt (t); });
        for (const auto hz : { 900.0, 2700.0, 6100.0 })
        {
            auto in = plain;
            const auto near = juce::Decibels::decibelsToGain (hz < 1500 ? -26.0 : hz < 4000 ? -30.0 : -36.0);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < in.getNumSamples(); ++i) in.addSample (c, i, (float) (near * (std::fmod (i / 48000.0, 4.0) < 3.1)) * sine (hz + 7, i / 48000.0));
            const auto out = run (in, silence (48000, 8), with ({ { cSmooth, 70 }, { cSmoothFocus, 70 } }), 48000);
            const auto ring = toneAt (out, hz + 7, 48000, 48000 * 5, 48000 * 2) - toneAt (in, hz + 7, 48000, 48000 * 5, 48000 * 2);
            note (String (hz, 0) + " Hz ring " + dB (ring));
            expect (ring < -5, "the ring stays");
        }
        const auto clean = run (plain, silence (48000, 8), with ({ { cSmooth, 70 } }), 48000);
        const auto change = lufs (clean, 48000, 4, 7) - lufs (plain, 48000, 4, 7);
        note ("a voice without a ring " + dB (change));
        expect (std::abs (change) < 2.5, "an ordinary voice loses too much");
    });

    test ("De-ess: S sounds go down by the same amount on loud and quiet lines, vowels stay", []
    {
        std::array<double, 2> ess, vowel;
        for (size_t k = 0; k < 2; ++k)
        {
            juce::Random r (2); Biquad hp = Biquad::highPass (48000, 5500, 0.7);
            const auto level = k == 0 ? 1.0f : 0.4f;
            auto in = silence (48000, 6);
            for (int i = 0; i < in.getNumSamples(); ++i)
            {
                const auto t = i / 48000.0; const bool s = std::fmod (t, 0.6) > 0.45;
                const auto x = level * (s ? 0.12f * (float) hp.next (r.nextFloat() * 2 - 1) : 0.7f * voiceAt (std::fmod (t, 3.0)));
                in.setSample (0, i, x); in.setSample (1, i, x);
            }
            const auto out = run (in, silence (48000, 6), with ({ { cEss, 60 } }), 48000);
            double a = 0, b = 0; int n = 0;
            for (double t = 1.2; t < 5; t += 0.6, ++n)
            {
                a += rmsDb (out, (int) ((t + 0.49) * 48000), 3800) - rmsDb (in, (int) ((t + 0.49) * 48000), 3800);
                b += rmsDb (out, (int) ((t + 0.15) * 48000), 9600) - rmsDb (in, (int) ((t + 0.15) * 48000), 9600);
            }
            ess[k] = a / n; vowel[k] = b / n;
        }
        note ("S " + dB (ess[0]) + " loud, " + dB (ess[1]) + " at 8 dB less; vowels " + dB (vowel[0]));
        expect (ess[0] < -5 && std::abs (ess[0] - ess[1]) < 1, "S sounds");
        expect (std::abs (vowel[0]) < 0.4 && std::abs (vowel[1]) < 0.4, "vowels");
    });

    test ("Ride: evens out quiet and loud lines, leaves the breaks alone, follows the beat", []
    {
        juce::Random r (3);
        const auto v = make (48000, 24, [&] (int, double t) { return voiceAt (t) * (std::fmod (t, 8.0) < 4 ? 1.0f : 0.35f) + 0.0004f * (r.nextFloat() - 0.5f); });
        const auto spread = [] (const Buffer& b) { return lufs (b, 48000, 17, 19) - lufs (b, 48000, 21, 23); };
        const auto out = run (v, silence (48000, 24), with ({ { cRide, 80 } }), 48000);
        note ("lines " + dB (spread (v)) + " apart, then " + dB (spread (out)));
        expect (spread (out) < 0.5 * spread (v), "still uneven");
        const auto breath = rmsDb (out, (int) (19.4 * 48000), 20000) - rmsDb (v, (int) (19.4 * 48000), 20000);
        note ("the break " + dB (breath));
        expect (breath < 4.5, "the break was lifted");

        const auto even = make (48000, 16, [] (int, double t) { return voiceAt (t); });
        auto beat = noise (48000, 16, 0.12f, 9); beat.applyGain (0, 8 * 48000, 0.5f);
        const auto with0 = run (even, beat, with ({ { cRide, 100 }, { cRideBeat, 0 }, { cBeatAt, -23 } }), 48000), with1 = run (even, beat, with ({ { cRide, 100 }, { cRideBeat, 100 }, { cBeatAt, -23 } }), 48000);
        const auto rises = [] (const Buffer& b) { return lufs (b, 48000, 12, 15) - lufs (b, 48000, 4, 7); };
        note ("beat 6 dB up: voice " + dB (rises (with1)) + " up, without following " + dB (rises (with0)));
        expect (rises (with1) > 2 && std::abs (rises (with0)) < 0.7, "following");
    });

    test ("the first loud word after a break or a quiet line does not jump out", []
    {
        // Real voices showed this, not the even ones above: quiet line, half a second of nothing, then a word that starts hard
        const auto v = make (48000, 16, [] (int, double t)
        {
            const auto at = std::fmod (t, 4.0), hard = at - 2.5;
            return hard < -0.5 ? 0.3f * voiceAt (0.2 + std::fmod (at, 2.0)) : hard < 0 ? 0.0f : voiceAt (0.2 + hard) * (float) (1 + 1.2 * std::exp (-hard / 0.03));
        });
        const auto peak = [] (const Buffer& b) { return 20 * std::log10 (b.getMagnitude (4 * 48000, 12 * 48000)); };
        const auto quiet = silence (48000, 16);
        const auto crest = [&] (const Buffer& b) { return peak (b) - lufs (b, 48000, 4, 16); };
        const auto ride = run (v, quiet, with ({ { cRide, 60 } }), 48000), press = run (v, quiet, with ({ { cPress, 70 } }), 48000);
        note ("Ride lifts the highest peak by " + dB (peak (ride) - peak (v)) + ", Press changes peak over loudness by " + dB (crest (press) - crest (v)));
        expect (peak (ride) - peak (v) < 1, "Ride lifts the peak");
        expect (crest (press) - crest (v) < 0, "Press lets the first word through");
    });
    test ("Smooth: notes that move on stay, the same tone held is a ring", []
    {
        // One overtone stands out at a time, as vowels do. Either it moves every 0.2 s, or it stays
        const std::array<double, 5> places { 1300, 2900, 1900, 4100, 2300 };
        const auto sung = [&] (bool moves, float level) { return make (48000, 12, [&, moves, level] (int, double t) { return voiceAt (0.3 + std::fmod (t, 2.7)) + level * sine (moves ? places[(size_t) (t / 0.2) % 5] : 2900, t); }); };
        const auto taken = [] (const Buffer& in)
        {
            const auto out = run (in, silence (48000, 12), with ({ { cSmooth, 40 } }), 48000);
            return band (out, 1000, 5000, 48000, 5, 11) - band (in, 1000, 5000, 48000, 5, 11);
        };
        const auto moving = taken (sung (true, 0.025f)), held = taken (sung (false, 0.025f));
        note ("moving " + dB (moving) + ", held " + dB (held));
        expect (moving > -0.4, "ordinary notes are cut");
        expect (held < 3 * moving, "a ring is treated like a note");
    });
    test ("Press: a loud low note stays clean", []
    {
        const auto in = make (48000, 6, [] (int, double t) { return 0.35f * sine (110, t); });
        for (const auto speed : { 50.0f, 100.0f })
        {
            const auto out = run (in, silence (48000, 6), with ({ { cPress, 70 }, { cPressSpeed, speed } }), 48000);
            const auto third = toneAt (out, 330, 48000, 48000 * 3, 48000 * 2) - toneAt (out, 110, 48000, 48000 * 3, 48000 * 2);
            note ("speed " + String (speed, 0) + ": third harmonic " + dB (third));
            expect (third < -40, "it distorts");
        }
    });
    test ("Press: holds the peaks, keeps the loudness, and more is more", []
    {
        const auto v = make (48000, 12, [] (int, double t) { return voiceAt (t) * (1 + 0.8f * (std::fmod (t, 1.0) < 0.06)); });
        double before = 99;
        for (const auto amount : { 20.0f, 50.0f, 100.0f })
        {
            const auto out = run (v, silence (48000, 12), with ({ { cPress, amount } }), 48000);
            const double loud = lufs (out, 48000, 4, 11), peak = 20 * std::log10 (out.getMagnitude (4 * 48000, 7 * 48000)), crest = peak - loud;
            note (String (amount, 0) + "%: peak over loudness " + dB (crest) + ", loudness " + dB (loud - lufs (v, 48000, 4, 11)));
            expect (crest < before, "more is not more");
            expect (std::abs (loud - lufs (v, 48000, 4, 11)) < 3, "the loudness runs away");
            before = crest;
        }
    });

    test ("Warm: even and odd harmonics, hardly any mirrored tones", []
    {
        const auto low = make (48000, 2, [] (int, double t) { return 0.2f * sine (500, t); });
        const auto out = run (low, silence (48000, 2), with ({ { cWarm, 60 } }), 48000);
        const auto h = [&] (double hz) { return toneAt (out, hz, 48000, 48000, 40000) - toneAt (out, 500, 48000, 48000, 40000); };
        note ("2nd " + dB (h (1000)) + ", 3rd " + dB (h (1500)));
        expect (h (1000) > -50 && h (1500) > -50 && h (1000) < -8, "harmonics");
        const auto high = make (48000, 2, [] (int, double t) { return 0.2f * sine (7000, t); });
        const auto o = run (high, silence (48000, 2), with ({ { cWarm, 60 } }), 48000);
        double mirrored = -200;                                 // 5th harmonic 35 kHz comes back at 13 kHz, 4th at 20 kHz, 6th at 6 kHz
        for (const auto hz : { 13000.0, 20000.0, 6000.0 }) mirrored = juce::jmax (mirrored, toneAt (o, hz, 48000, 48000, 40000) - toneAt (o, 7000, 48000, 48000, 40000));
        note ("mirrored tones at 7 kHz " + dB (mirrored));
        expect (mirrored < -45, "mirrored tones");
        expect (std::abs (out.getSample (0, 90000)) < 1, "level");
    });

    test ("Uncover: moves the voice to where the beat covers it, no louder. On the beat it makes room", []
    {
        juce::Random r (6); Biquad hp = Biquad::highPass (48000, 2000, 0.7), hp2 = Biquad::highPass (48000, 4500, 0.7);
        const auto v = make (48000, 12, [] (int, double t) { return voiceAt (t); });
        auto b = silence (48000, 12);
        for (int i = 0; i < b.getNumSamples(); ++i) { const auto n = hp.next (r.nextFloat() * 2 - 1); const auto x = (float) (0.35 * (n - hp2.next (n))) + 0.2f * sine (55, i / 48000.0); b.setSample (0, i, x); b.setSample (1, i, x); }
        const auto out = run (v, b, with ({ { cRoom, 80 } }), 48000);
        const auto covered = band (out, 2200, 4200, 48000, 5, 11) - band (v, 2200, 4200, 48000, 5, 11), loud = lufs (out, 48000, 5, 11) - lufs (v, 48000, 5, 11);
        note ("covered band " + dB (covered) + ", loudness " + dB (loud));
        expect (covered > 2 && std::abs (loud) < 0.7, "voice");
        expect (identical (run (v, silence (48000, 12), with ({ { cRoom, 80 } }), 48000), v), "without a beat it must do nothing");

        const auto beat = run (b, v, with ({ { cRole, 1 }, { cRoom, 80 }, { cPress, 90 }, { cWarm, 90 } }), 48000);
        const auto given = band (beat, 2200, 4200, 48000, 5, 7) - band (b, 2200, 4200, 48000, 5, 7), bass = toneAt (beat, 55, 48000, 5 * 48000, 90000) - toneAt (b, 55, 48000, 5 * 48000, 90000);
        note ("beat gives " + dB (given) + ", its bass " + dB (bass));
        expect (given < -2 && std::abs (bass) < 0.5, "beat");
    });

    test ("Space: rings as long as it says, steps aside while singing, never runs away", []
    {
        for (const auto size : { 0.6f, 1.6f, 4.0f })
        {
            juce::Random r (1);
            const auto in = make (48000, size * 2.0 + 1, [&] (int, double t) { return t < 0.4 ? 0.3f * (r.nextFloat() - 0.5f) : 0.0f; });
            const auto out = run (in, silence (48000, size * 2.0 + 1), with ({ { cReverb, 60 }, { cReverbSize, size }, { cDuck, 0 } }), 48000);
            const auto from = 0.5 + 0.1 * size, to = 0.5 + 0.6 * size;
            const auto fall = band (out, 400, 1500, 48000, from, from + 0.1) - band (out, 400, 1500, 48000, to, to + 0.1), seconds = 60 * (to - from) / fall;
            note (String (size, 1) + " s rings " + String (seconds, 2) + " s");
            expect (seconds > 0.65 * size && seconds < 1.35 * size, "ring time");
        }
        const auto v = make (48000, 8, [] (int, double t) { return voiceAt (t); });
        const auto wet = [&] (float duck) { auto o = run (v, silence (48000, 8), with ({ { cReverb, 60 }, { cDuck, duck } }), 48000); for (int c = 0; c < 2; ++c) o.addFrom (c, 0, v, c, 0, o.getNumSamples(), -1.0f); return o; };
        const auto free = wet (0), aside = wet (100);
        const auto sung = rmsDb (aside, 5 * 48000, 90000) - rmsDb (free, 5 * 48000, 90000), gap = rmsDb (aside, (int) (7.45 * 48000), 12000) - rmsDb (free, (int) (7.45 * 48000), 12000);
        note ("stepping aside: " + dB (sung) + " while singing, " + dB (gap) + " in the gap");
        expect (sung < -6 && gap > sung + 5, "stepping aside");
        const auto wild = run (noise (48000, 30, 0.5f, 8), silence (48000, 30), with ({ { cReverb, 100 }, { cReverbSize, 6 }, { cEcho, 100 }, { cEchoRepeat, 90 }, { cDuck, 0 } }), 48000);
        note ("30 s of loud noise at most " + dB (20 * std::log10 (wild.getMagnitude (0, wild.getNumSamples()))));
        expect (wild.getMagnitude (0, wild.getNumSamples()) < 30, "it builds up");
        Chain c; c.prepare (48000);                             // switched off while it rings, and on again much later
        auto s = with ({ { cReverb, 60 }, { cReverbSize, 4 }, { cEcho, 50 } });
        run (c, make (48000, 3, [] (int, double t) { return voiceAt (t); }), silence (48000, 3), s, 48000);
        s[cSpaceOn] = 0; run (c, silence (48000, 10), silence (48000, 10), s, 48000);
        s[cSpaceOn] = 1; const auto old = run (c, silence (48000, 3), silence (48000, 3), s, 48000).getMagnitude (0, 3 * 48000);
        note ("switched on again in silence: " + dB (20 * std::log10 (old + 1e-9f)));
        expect (old < 1e-5f, "what rang when it was switched off comes back");
    });

    test ("one huge sample does not stay in the filters", []
    {
        for (const float x : { 1e6f, 1e25f, -3e38f })
        {
            auto v = make (48000, 6, [] (int, double t) { return voiceAt (t); }), b = noise (48000, 6, 0.1f, 5);
            for (int c = 0; c < 2; ++c) { v.setSample (c, 48000, x); b.setSample (c, 50000, x); }
            const auto out = run (v, b, everything(), 48000);
            bool whole = true; for (int i = 0; i < out.getNumSamples(); ++i) whole = whole && std::isfinite (out.getSample (0, i));
            expect (whole && rmsDb (out, 4 * 48000, 48000) > -40, String (x) + ": the voice is gone");
        }
    });

    test ("Wide: opens the voice, and one speaker plays what it played before", []
    {
        const auto mono = [] (const Buffer& b) { Buffer m (1, b.getNumSamples()); for (int i = 0; i < b.getNumSamples(); ++i) m.setSample (0, i, 0.5f * (b.getSample (0, i) + b.getSample (1, i))); return m; };
        const auto largest = [] (const Buffer& a, const Buffer& b) { float most = 0; for (int i = 0; i < a.getNumSamples(); ++i) most = juce::jmax (most, std::abs (a.getSample (0, i) - b.getSample (0, i))); return most; };
        const auto widthOf = [] (const Buffer& b, int from = 48000) { double m = 1e-20, s = 0; for (int i = from; i < b.getNumSamples(); ++i) { m += juce::square ((double) b.getSample (0, i) + b.getSample (1, i)); s += juce::square ((double) b.getSample (0, i) - b.getSample (1, i)); } return std::sqrt (s / (m + s)); };
        const auto centre = make (48000, 6, [] (int, double t) { return voiceAt (t); }), doubles = make (48000, 6, [] (int c, double t) { return voiceAt (t + 0.013 * c, 180 + 1.5 * c); });
        const auto nobody = silence (48000, 6);
        double before = -1;
        for (const auto w : { 0.0f, 25.0f, 50.0f, 100.0f })
        {
            Chain c; c.prepare (48000);
            const auto out = run (c, centre, nobody, with ({ { cWidth, w } }), 48000);
            const auto wide = widthOf (out);
            note (String (w, 0) + "%: " + String (wide, 2));
            expect (wide > before, "not wider"); before = wide;
            expect (largest (mono (out), mono (centre)) < 1e-6f, "one speaker plays something else");
            expect (std::abs (c.wide[(size_t) Module::wide] - wide) < 0.06 && c.wide[(size_t) Module::room] < 1e-4f, "the picture is wrong");
        }
        expect (before > 0.6 && before < 0.75, "the end of the dial");
        // As loud in every pitch as the voice: nothing about it is coloured
        { const auto out = run (centre, nobody, with ({ { cWidth, 100 } }), 48000); Buffer s (2, out.getNumSamples()); for (int i = 0; i < s.getNumSamples(); ++i) s.setSample (0, i, 0.5f * (out.getSample (0, i) - out.getSample (1, i)));
          double worst = 0; for (const auto hz : { 540.0, 1080.0, 2160.0, 4320.0, 8640.0 }) worst = juce::jmax (worst, std::abs (toneAt (s, hz, 48000, 96000, 40000) - toneAt (centre, hz, 48000, 96000, 40000)));
          note ("sides against middle at most " + dB (worst)); expect (worst < 3, "coloured"); }
        for (const auto w : { -50.0f, -100.0f, 70.0f })
        {
            const auto out = run (doubles, nobody, with ({ { cWidth, w } }), 48000);
            note (String (w, 0) + "% on doubles: " + String (widthOf (doubles), 2) + " to " + String (widthOf (out), 2));
            expect (largest (mono (out), mono (doubles)) < 1e-6f, "one speaker, doubles");
            expect (w > 0 ? widthOf (out) > widthOf (doubles) : w < -99 ? widthOf (out) < 1e-5 : widthOf (out) < widthOf (doubles), "doubles");
        }
        // Centre below: low sides go, high ones stay
        const auto low = make (48000, 3, [] (int c, double t) { return (c ? -1 : 1) * 0.1f * sine (80, t); }), high = make (48000, 3, [] (int c, double t) { return (c ? -1 : 1) * 0.1f * sine (3000, t); });
        const auto lost = [&] (const Buffer& b) { return rmsDb (run (b, silence (48000, 3), with ({ { cWideLow, 250 } }), 48000), 96000, 40000) - rmsDb (b, 96000, 40000); };
        note ("centre below 250 Hz: " + dB (lost (low)) + " at 80 Hz, " + dB (lost (high)) + " at 3 kHz");
        expect (lost (low) < -15 && std::abs (lost (high)) < 0.2, "centre below");
        expect (identical (run (centre, nobody, with ({ { cWidth, 80 }, { cWideLow, 200 } }), 48000, 512, 1), centre), "one channel cannot be opened, and is left alone");
    });

    test ("moving any control makes no click", []
    {
        const auto v = make (48000, 3, [] (int, double t) { return 0.12f * sine (220, t); }), b = make (48000, 3, [] (int, double t) { return 0.1f * sine (3000, t); });
        double worst = 0; String where;
        for (int c = cLowCut; c < kControls; ++c)
        {
            auto s = everything(); s[cEcho] = s[cReverb] = s[cQuiet] = 0;                    // steady sound, so that a jump can only come from the control
            if (kControlInfo[(size_t) c].module == Module::space) s[cReverb] = s[cEcho] = 40;
            auto low = s, high = s; low[(size_t) c] = kControlInfo[(size_t) c].low; high[(size_t) c] = kControlInfo[(size_t) c].high;
            Chain chain; chain.prepare (48000);
            Buffer out (v);
            for (int at = 0; at < out.getNumSamples(); at += 480)
            {
                float* x[] { out.getWritePointer (0, at), out.getWritePointer (1, at) }; const float* y[] { b.getReadPointer (0, at), b.getReadPointer (1, at) };
                chain.process (x, 2, y, 480, (at / 14400) & 1 ? high : low, 120);
            }
            // what a click adds is far above the sound: measure the third difference, which a low tone hardly has
            float most = 0;
            for (int i = 48003; i < out.getNumSamples(); ++i) { const auto* o = out.getReadPointer (0); most = juce::jmax (most, std::abs (o[i] - 3 * o[i - 1] + 3 * o[i - 2] - o[i - 3])); }
            if (most > worst) { worst = most; where = kControlInfo[(size_t) c].name; }
            expect (most < 0.03, String (kControlInfo[(size_t) c].name) + " clicks: " + String (most, 4));
        }
        note ("the worst is " + where + ", " + String (worst, 4));
    });

    test ("bad input: broken samples, +40 dB, silence", []
    {
        auto v = make (48000, 4, [] (int, double t) { return voiceAt (t); });
        v.setSample (0, 30000, std::numeric_limits<float>::quiet_NaN()); v.setSample (1, 30001, std::numeric_limits<float>::infinity());
        auto b = noise (48000, 4, 0.1f, 1); b.setSample (0, 31000, std::numeric_limits<float>::quiet_NaN());
        const auto out = run (v, b, everything(), 48000);
        bool finite = true; for (int i = 0; i < out.getNumSamples(); ++i) finite = finite && std::isfinite (out.getSample (0, i)) && std::isfinite (out.getSample (1, i));
        expect (finite && out.getMagnitude (100000, 40000) > 0.01f, "a broken sample stays in the filters");
        auto hot = make (48000, 4, [] (int, double t) { return 100 * voiceAt (t); });
        const auto h = run (hot, b, everything(), 48000);
        finite = true; for (int i = 0; i < h.getNumSamples(); ++i) finite = finite && std::isfinite (h.getSample (0, i));
        expect (finite, "+40 dB");
        expect (run (silence (48000, 2), silence (48000, 2), everything(), 48000).getMagnitude (0, 96000) < 1e-6f, "silence");
    });

    test ("the untouched voice can be made as loud as the result", []
    {
        const auto v = make (48000, 20, [] (int, double t) { return voiceAt (t); }), b = noise (48000, 20, 0.05f, 2);
        for (const auto& s : { with ({ { cAir, 10 }, { cPresence, 8 } }), with ({ { cPress, 90 }, { cWarm, 80 } }), with ({ { cLowCut, 300 }, { cBody, -12 } }) })
        {
            Chain c; c.prepare (48000);
            const auto out = run (c, v, b, s, 48000);
            const auto real = lufs (out, 48000, 8, 19) - lufs (v, 48000, 8, 19);
            note (dB (c.matchDb) + " for " + dB (real));
            expect (c.matchKnown && std::abs (c.matchDb - real) < 0.7, "not as loud");
        }
    });

    test ("cost", []
    {
        for (const auto rate : { 48000.0, 96000.0 })
            for (const bool all : { false, true })
            {
                const auto v = make (rate, 10, [] (int, double t) { return 0.1f * sine (300, t) + 0.05f * sine (3111, t); }), b = noise (rate, 10, 0.1f, 1);
                Chain c; c.prepare (rate);
                const auto start = juce::Time::getMillisecondCounterHiRes();
                run (c, v, b, all ? everything() : neutral(), rate, 256);
                const auto share = (juce::Time::getMillisecondCounterHiRes() - start) / 100;
                note (String (rate / 1000, 0) + " kHz " + (all ? "everything on " : "at rest ") + String (share, 2) + "% of a core");
                expect (share < (all ? 12 : 3), "too much");
            }
    });

    std::cout << (failures == 0 ? "All chain tests passed" : String (failures) + " chain tests FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
