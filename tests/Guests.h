#pragma once
// Made-up plug-ins that behave like the ones people own: other names, other ranges, other places for zero, late, tidy or wild.
#include <juce_audio_processors/juce_audio_processors.h>

struct Guest : juce::AudioPluginInstance
{
    struct Knob : HostedParameter
    {
        Knob (juce::String n, float usual, std::function<juce::String (float)> t) : name (std::move (n)), now (usual), rest (usual), text (std::move (t)) {}
        float getValue() const override                                 { return now; }
        void setValue (float v) override                                { now = v; ++moves; }
        float getDefaultValue() const override                          { return rest; }
        juce::String getName (int) const override                       { return name; }
        juce::String getLabel() const override                          { return {}; }
        juce::String getText (float v, int) const override              { return text (v); }
        float getValueForText (const juce::String& s) const override    { return s.getFloatValue(); }
        juce::String getParameterID() const override                    { return name; }
        const juce::String name;
        std::atomic<float> now; float rest;
        std::atomic<int> moves { 0 };
        std::function<juce::String (float)> text;
    };

    // kind 0: an EQ with three bands and a low cut. 1: an old EQ, two bands, other ranges, late. 2: a compressor. 3: late compressor with its threshold upside down. 4: does nothing at all. 5: a saturator with a choice of tube. 6: a reverb. 7: opens a voice with a late copy, and is louder. 8: scales the sides that are there. 9: a doubler without a control for the width
    explicit Guest (int k) : kind (k)
    {
        const auto db = [] (float range) { return [range] (float v) { return juce::String ((v - 0.5f) * 2 * range, 1) + " dB"; }; };
        const auto plain = [] (float v) { return juce::String (v, 2); };
        if (kind == 0) { add ("Low Cut Freq", 0, [] (float v) { return juce::String (20 * std::pow (25.0f, v), 0) + " Hz"; }); add ("Low Gain", 0.5f, db (15)); add ("Mid Gain", 0.5f, db (15)); add ("High Gain", 0.5f, db (15)); }
        if (kind == 1) { add ("Bass", 0.5f, db (10)); add ("Treble", 0.5f, db (18)); add ("Colour", 0.3f, plain); }
        if (kind == 2) { add ("Threshold", 1, [] (float v) { return juce::String (-60 + 60 * v, 1) + " dB"; }); add ("Output", 0.5f, db (24)); }
        if (kind == 3) { add ("Peak Reduction", 0, plain); add ("Gain", 0.5f, db (24)); }
        if (kind == 4) add ("Hue", 0.5f, plain);
        if (kind == 5) { add ("Drive", 0.1f, plain); add ("Tube", 0, plain); add ("Output", 0.5f, db (24)); }
        if (kind == 6) { add ("Decay", 0.4f, plain); add ("Mix", 0.3f, plain); add ("Colour", 0.5f, plain); }
        if (kind == 7) { add ("Colour", 0.5f, plain); add ("Spread", 0, plain); }
        if (kind == 9) { add ("Voices", 0.5f, plain); add ("Pitch", 0.5f, plain); }
        if (kind == 8) add ("Width", 0.5f, plain);
        if (kind == 10)
        {
            const auto hz = [] (float v) { return juce::String (800 * std::pow (10.0f, v), 0) + " Hz"; };
            add ("Low Cut Freq", 0, [] (float v) { return juce::String (20 * std::pow (25.0f, v), 0) + " Hz"; }); add ("Low Cut Slope", 0, [] (float v) { return juce::String (12 * (1 + juce::roundToInt (v * 3))) + " dB/oct"; });
            add ("Band Gain", 0.5f, db (15)); add ("Band Freq", 0.5f, hz); add ("Band Q", 0.3f, [] (float v) { return juce::String (0.3f * std::pow (20.0f, v), 2); });
        }
        setLatencySamples (late());
    }
    int late() const                                                    { return kind == 1 ? 300 : kind == 3 ? 64 : kind == 7 ? 100 : 0; }
    void add (juce::String n, float usual, std::function<juce::String (float)> t)      { auto k = std::make_unique<Knob> (std::move (n), usual, std::move (t)); knobs.push_back (k.get()); addHostedParameter (std::move (k)); }

    const juce::String getName() const override                         { return names[kind]; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = getName(); d.manufacturerName = "Nobody"; d.pluginFormatName = "VST3"; d.fileOrIdentifier = "C:/nowhere/" + getName() + ".vst3"; d.uniqueId = 100 + kind; d.category = kind < 2 || kind == 10 ? "Fx|EQ" : "Fx|Dynamics";
    }
    void prepareToPlay (double r, int) override                         { rate = r; waits.setSize (2, late() + 1); waits.clear(); at = 0; loud = 0; for (auto& c : echo) for (auto& e : c) e.assign ((size_t) (0.05 * r) + 1, 0.0f); ring = {}; for (auto& c : f) for (auto& x : c) x.reset(); }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        using C = juce::IIRCoefficients;
        const auto gain = [this] (size_t k, float range) { return std::pow (10.0f, (knobs[k]->now - 0.5f) * 2 * range / 20); };
        const auto n = b.getNumSamples();
        if (kind < 2)
            for (size_t c = 0; c < 2; ++c)
            {
                if (kind == 0)
                {
                    f[c][0].setCoefficients (C::makeHighPass (rate, 20 * std::pow (25.0, (double) knobs[0]->now), 0.707)); f[c][1].setCoefficients (C::makeLowShelf (rate, 250, 0.7, gain (1, 15)));
                    f[c][2].setCoefficients (C::makePeakFilter (rate, 3500, 0.8, gain (2, 15))); f[c][3].setCoefficients (C::makeHighShelf (rate, 9000, 0.7, gain (3, 15)));
                }
                else { f[c][0].setCoefficients (C::makeLowShelf (rate, 180, 0.5, gain (0, 10))); f[c][1].setCoefficients (C::makeHighShelf (rate, 7000, 0.5, gain (1, 18))); }
                for (size_t i = 0; i < (kind == 0 ? 4u : 2u); ++i) f[c][i].processSamples (b.getWritePointer ((int) c), n);
            }
        if (kind == 10)                                         // one band that goes anywhere, and a low cut in four steps
            for (size_t c = 0; c < 2; ++c)
            {
                static constexpr double q[4][4] { { 0.7071 }, { 0.5412, 1.3066 }, { 0.5176, 0.7071, 1.9319 }, { 0.5098, 0.6013, 0.9, 2.5629 } };
                const auto stages = 1 + juce::roundToInt (knobs[1]->now * 3);
                for (int s = 0; s < stages; ++s) { cuts[c][(size_t) s].setCoefficients (C::makeHighPass (rate, 20 * std::pow (25.0, (double) knobs[0]->now), q[stages - 1][s])); cuts[c][(size_t) s].processSamples (b.getWritePointer ((int) c), n); }
                f[c][0].setCoefficients (C::makePeakFilter (rate, 800 * std::pow (10.0, (double) knobs[3]->now), 0.3 * std::pow (20.0, (double) knobs[4]->now), gain (2, 15)));
                f[c][0].processSamples (b.getWritePointer ((int) c), n);
            }
        if (kind == 2 || kind == 3)
            for (int i = 0; i < n; ++i)
            {
                const auto x = juce::jmax (std::abs (b.getSample (0, i)), std::abs (b.getSample (1, i)));
                loud += (x > loud ? 1 - std::exp (-1 / (0.003f * (float) rate)) : 1 - std::exp (-1 / (0.08f * (float) rate))) * (x - loud);
                const auto over = 20 * std::log10 (loud + 1e-6f) - (kind == 2 ? -60 + 60 * knobs[0]->now : -50 * knobs[0]->now);
                const auto g = std::pow (10.0f, (juce::jmin (0.0f, -over * (kind == 2 ? 0.75f : 0.66f)) + (knobs[1]->now - 0.5f) * 48) / 20);
                for (int c = 0; c < 2; ++c) b.setSample (c, i, b.getSample (c, i) * g);
            }
        if (kind == 5)
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i)
            {
                const auto g = std::pow (10.0f, 1.5f * knobs[0]->now) * (knobs[1]->now > 0.5f ? 2.0f : 1.0f), x = b.getSample (c, i);
                b.setSample (c, i, std::tanh (g * x) / std::pow (g, 0.7f) * gain (2, 24));
            }
        if (kind == 6)
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i)      // four echoes that feed themselves
            {
                const auto x = b.getSample (c, i); float wet = 0;
                for (size_t e = 0; e < 4; ++e)
                {
                    const auto size = (size_t) ((0.0297 + 0.0041 * (double) e + 0.001 * c) * rate);
                    auto& line = echo[(size_t) c][e]; auto& p = ring[(size_t) c][e]; if (p >= size) p = 0;
                    const auto y = line[p]; wet += y; line[p] = x + y * std::pow (10.0f, -3 * (float) ((double) size / rate) / (0.3f + 6 * knobs[0]->now)); p = (p + 1) % size;
                }
                b.setSample (c, i, x * (1 - knobs[1]->now) + 0.2f * wet * knobs[1]->now * (0.5f + knobs[2]->now));
            }
        if (kind == 7)
            for (int i = 0; i < n; ++i)
            {
                const auto l = b.getSample (0, i), r = b.getSample (1, i); auto& line = echo[0][0]; auto& p = ring[0][0]; const auto size = (size_t) (0.012 * rate); if (p >= size) p = 0;
                const auto copy = 2 * knobs[1]->now * knobs[1]->now * line[p]; line[p] = 0.5f * (l + r); p = (p + 1) % size;
                b.setSample (0, i, 1.6f * l); b.setSample (1, i, 1.6f * (r - copy));
            }
        if (kind == 9)                                          // two late copies, one on each side
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c)
                {
                    const auto x = b.getSample (c, i); auto& line = echo[(size_t) c][1]; auto& p = ring[(size_t) c][1]; const auto size = (size_t) ((c == 0 ? 0.017 : 0.026) * rate); if (p >= size) p = 0;
                    b.setSample (c, i, 0.7f * (x + 2 * knobs[0]->now * line[p])); line[p] = x; p = (p + 1) % size;
                }
        if (kind == 8)
            for (int i = 0; i < n; ++i) { const auto m = 0.5f * (b.getSample (0, i) + b.getSample (1, i)), s = 0.5f * (b.getSample (0, i) - b.getSample (1, i)) * 2 * knobs[0]->now; b.setSample (0, i, m + s); b.setSample (1, i, m - s); }
        if (late() > 0)
            for (int i = 0; i < n; ++i)
            {
                for (int c = 0; c < 2; ++c) { waits.setSample (c, at, b.getSample (c, i)); b.setSample (c, i, waits.getSample (c, (at + 1) % waits.getNumSamples())); }
                at = (at + 1) % waits.getNumSamples();
            }
        if (broken) for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (b.getWritePointer (c), std::numeric_limits<float>::quiet_NaN(), n);
        if (trial) { if (clock % (45 * 48000) < 5 * 48000) b.clear(); clock += n; }
    }
    using AudioPluginInstance::processBlock;
    double getTailLengthSeconds() const override                        { return 0; }
    bool acceptsMidi() const override                                   { return false; }
    bool producesMidi() const override                                  { return false; }
    juce::AudioProcessorEditor* createEditor() override                 { return nullptr; }
    bool hasEditor() const override                                     { return false; }
    int getNumPrograms() override                                       { return 1; }
    int getCurrentProgram() override                                    { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override                    { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& m) override            { for (auto* k : knobs) { const float v = k->now; m.append (&v, sizeof (v)); } if (extra.getSize() > 0) m.append (extra.getData(), extra.getSize()); }
    void setStateInformation (const void* d, int size) override         { for (size_t i = 0; i < knobs.size() && (i + 1) * 4 <= (size_t) size; ++i) knobs[i]->now = static_cast<const float*> (d)[i]; }

    static constexpr const char* names[] { "Clear EQ", "Old EQ", "Fast Comp", "Slow Comp", "Lamp", "Tube Thing", "Big Hall", "Side Opener", "Side Scaler", "Two Voices", "Moving EQ" };
    const int kind;
    std::atomic<bool> broken { false };
    bool trial = false; juce::int64 clock = 0;                  // silent for 5 s in every 45 s
    juce::MemoryBlock extra;                                    // what it keeps besides its controls: a room, a sample
    std::vector<Knob*> knobs;
    double rate = 48000;
    std::array<std::array<juce::IIRFilter, 4>, 2> f, cuts;
    juce::AudioBuffer<float> waits; int at = 0; float loud = 0;
    std::array<std::array<std::vector<float>, 4>, 2> echo; std::array<std::array<size_t, 4>, 2> ring {};
};
