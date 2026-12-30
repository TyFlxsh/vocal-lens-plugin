// Checks the sound engine as a DAW would use it. One line per test; returns 1 when one fails.
#include "PluginProcessor.h"
#include "engine/Faults.h"
#include "engine/ReferenceFile.h"
#include "Guests.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdlib>
#include <iostream>
#include <map>
#include <thread>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

using namespace vl;
using juce::AudioBuffer;
using juce::String;

// The audio thread may not ask for memory. The C library is part of this program and gets its memory from Windows, so those three functions are
// swapped in the import table; `new`, malloc, the standard library and JUCE's HeapBlock all end there.
namespace memory
{
thread_local bool onAudioThread = false;
std::atomic<int>  forbidden { 0 };
std::atomic<bool> usedUp { false };                             // as if the computer had nothing left for anything large

void* (WINAPI* realAlloc)   (HANDLE, DWORD, SIZE_T);
void* (WINAPI* realReAlloc) (HANDLE, DWORD, void*, SIZE_T);
BOOL  (WINAPI* realFree)    (HANDLE, DWORD, void*);
bool  refuse (size_t n)                                                     { forbidden += onAudioThread; return usedUp && n > 100000; }
void* WINAPI countedAlloc (HANDLE h, DWORD flags, SIZE_T n)                 { return refuse (n) ? nullptr : realAlloc (h, flags, n); }
void* WINAPI countedReAlloc (HANDLE h, DWORD flags, void* p, SIZE_T n)      { return refuse (n) ? nullptr : realReAlloc (h, flags, p, n); }
BOOL  WINAPI countedFree (HANDLE h, DWORD flags, void* p)                   { forbidden += onAudioThread && p != nullptr; return realFree (h, flags, p); }

template <typename Function>
bool swap (const char* name, Function*& real, Function* counted)
{
    auto* base = (char*) GetModuleHandleW (nullptr);
    const auto& imports = ((IMAGE_NT_HEADERS*) (base + ((IMAGE_DOS_HEADER*) base)->e_lfanew))->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* dll = (IMAGE_IMPORT_DESCRIPTOR*) (base + imports.VirtualAddress); dll->Name != 0; ++dll)
    {
        auto* to = (IMAGE_THUNK_DATA*) (base + dll->FirstThunk);
        for (auto* from = (IMAGE_THUNK_DATA*) (base + dll->OriginalFirstThunk); from->u1.AddressOfData != 0; ++from, ++to)
            if (! IMAGE_SNAP_BY_ORDINAL (from->u1.Ordinal) && std::strcmp (((IMAGE_IMPORT_BY_NAME*) (base + from->u1.AddressOfData))->Name, name) == 0)
            {
                DWORD before;
                real = (Function*) to->u1.Function;
                VirtualProtect (to, sizeof (*to), PAGE_READWRITE, &before);
                to->u1.Function = (ULONGLONG) counted;
                VirtualProtect (to, sizeof (*to), before, &before);
                return true;
            }
    }
    return false;
}

bool watch() { return swap ("HeapAlloc", realAlloc, countedAlloc) && swap ("HeapReAlloc", realReAlloc, countedReAlloc) && swap ("HeapFree", realFree, countedFree); }
}
using memory::onAudioThread, memory::forbidden;

namespace
{
int failures = 0;
String only;                                                    // run the tests with this in their name
bool fine = true;
String notes;

void expect (bool ok, const String& what)       { if (! ok) { fine = false; notes << "\n    WRONG: " << what; } }
void note (const String& what)                  { notes << (notes.isEmpty() ? "" : ", ") << what; }
String dB (double x, int places = 2)            { return String (x, places) + " dB"; }

void test (const char* name, const std::function<void()>& body)
{
    static int count = 0;
    if (only.startsWithChar ('#'))                              // "#2/5": every fifth test, so that five programs share the work. What measures the PC runs alone
    {
        const bool always = String (name).contains ("never asked for memory");
        if (String (name).startsWith ("cost") || (! always && count++ % only.fromLastOccurrenceOf ("/", false, false).getIntValue() != only.substring (1).getIntValue())) return;
    }
    else if (! String (name).contains (only)) return;
    fine = true;
    notes.clear();
    const auto start = juce::Time::getMillisecondCounterHiRes();
    body();
    const auto seconds = (juce::Time::getMillisecondCounterHiRes() - start) * 0.001;
    std::cout << (fine ? "ok    " : "FAIL  ") << name << (notes.isEmpty() ? "" : ": ") << notes << " [" << String (seconds, 1) << " s]" << std::endl;
    failures += ! fine;
}

//============================================================================== sounds
struct Song { double rate; AudioBuffer<float> voice, beat; };

using Wave = std::function<float (int side, double t)>;

Song makeSong (double rate, double seconds, const Wave& voice, const Wave& beat)
{
    Song s { rate, { 2, (int) (rate * seconds) }, { 2, (int) (rate * seconds) } };
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < s.voice.getNumSamples(); ++i)
        {
            s.voice.setSample (c, i, voice (c, i / rate));
            s.beat.setSample (c, i, beat (c, i / rate));
        }
    return s;
}

float sine (double hz, double t)                { return (float) std::sin (juce::MathConstants<double>::twoPi * hz * t); }

// Pure tones, so that a listener can tell voice (1000 Hz) and beat (100 Hz) apart in the mix. Sung 1.6 s out of every 2, with soft edges.
Song toneSong (double rate, double seconds = 60, double voiceLevel = 0.1)
{
    return makeSong (rate, seconds, [=] (int, double t)
    {
        const auto in = std::fmod (t, 2.0), edge = juce::jlimit (0.0, 1.0, juce::jmin (in, 1.6 - in) / 0.02);
        return (float) (voiceLevel * edge) * sine (1000, t);
    }, [] (int, double t) { return 0.12f * sine (100, t); });
}

// Closer to music: a verse and a louder chorus every 20 s, syllables, breath, drums with sharp starts, something different on both sides
Song busySong (double rate, double seconds = 80)
{
    auto random = std::make_shared<juce::Random> (7);
    return makeSong (rate, seconds, [random] (int side, double t)
    {
        const bool chorus = std::fmod (t, 40.0) >= 20.0;
        const auto phrase = std::fmod (t, 4.0) < 3.2 ? 1.0 : 0.0;
        const auto syllable = 0.15 + 0.85 * std::pow (std::abs (std::sin (juce::MathConstants<double>::pi * 3.0 * t)), 0.7);
        const auto f = (chorus ? 330.0 : 220.0) * (1 + 0.004 * std::sin (30 * t));
        float x = 0;
        for (int h = 1; h <= 8; ++h) x += sine (f * h, t + 0.0002 * side) / (float) h;
        return (float) ((chorus ? 0.16 : 0.08) * phrase * syllable) * (x + 0.2f * (random->nextFloat() - 0.5f));
    }, [random] (int side, double t)
    {
        const bool chorus = std::fmod (t, 40.0) >= 20.0;
        const auto kick = std::fmod (t, 0.5), hat = std::fmod (t + 0.125 * side, 0.25);
        return (chorus ? 1.3f : 0.9f) * (0.5f * (float) std::exp (-9 * kick) * sine (55, kick) + 0.05f * (float) std::exp (-60 * hat) * (random->nextFloat() * 2 - 1)
                                         + 0.06f * (sine (110, t) + sine (164.8, t) + sine (277.2 + side, t)));
    });
}

// Raw vocals and their beats from the listening test of phase 13, 14 s each, one after the other. Empty unless
// VOCALLENS_BLIND_TEST names the folder that holds them.
Song realSong (int first, int last)
{
    Song all { 44100, {}, {} };
    const auto folder = juce::SystemStats::getEnvironmentVariable ("VOCALLENS_BLIND_TEST", {});
    if (folder.isEmpty()) return all;
    for (int number = first; number <= last; ++number)
    {
        const auto text = juce::File (folder).getChildFile ("song" + String (number) + ".js").loadFileAsString();
        const auto pair = juce::JSON::parse (text.fromFirstOccurrenceOf ("= ", false, false).upToLastOccurrenceOf ("]", true, false));
        if (pair.size() != 2) return { 44100, {}, {} };
        for (int i = 0; i < 2; ++i)
        {
            juce::MemoryOutputStream bytes;
            juce::Base64::convertFromBase64 (bytes, pair[i].toString());
            const std::unique_ptr<juce::AudioFormatReader> reader (juce::FlacAudioFormat().createReaderFor (new juce::MemoryInputStream (bytes.getMemoryBlock(), true), true));
            if (reader == nullptr) return { 44100, {}, {} };
            const auto n = (int) reader->lengthInSamples;
            AudioBuffer<float> sound (2, n);
            reader->read (&sound, 0, n, 0, true, true);
            auto& to = i == 0 ? all.voice : all.beat;
            const auto at = to.getNumSamples();
            to.setSize (2, at + n, true);
            for (int c = 0; c < 2; ++c) to.copyFrom (c, at, sound, c, 0, n);
        }
    }
    return all;
}

//============================================================================== a DAW
struct Transport : juce::AudioPlayHead
{
    enum Kind { honest, never, unknown } kind = honest;         // never: always says "not playing". unknown: has nothing to say
    bool playing = false;
    std::function<juce::Optional<juce::int64> (juce::int64)> says = [] (juce::int64 at) { return at; };       // what the host makes of the place in the song
    juce::int64 at = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        if (kind == unknown) return {};
        PositionInfo p;
        p.setTimeInSamples (says (at));
        p.setIsPlaying (kind == honest && playing);
        return p;
    }
};

// What opening a project does once the plug-in is loaded. These ones are in no file, so the way through a file is closed to them
void reopen (Cast&, int seat, std::unique_ptr<juce::AudioPluginInstance>, const juce::MemoryBlock& settings, const juce::var& learned);
template <auto Seated, auto Chairs> struct Reopen
{
    friend void reopen (Cast& c, int seat, std::unique_ptr<juce::AudioPluginInstance> plugin, const juce::MemoryBlock& settings, const juce::var& learned)
    {
        auto& chair = (c.*Chairs)[(size_t) seat];
        chair.what = plugin->getPluginDescription(); chair.base = settings; chair.learned = learned;
        (c.*Seated) (seat, std::move (plugin));
    }
};
template struct Reopen<&Cast::seated, &Cast::chairs>;

struct Daw
{
    explicit Daw (const Song& s, bool sideChain = true, int channels = 2, int seed = 1) : song (s), random (seed)
    {
        auto layout = p.getBusesLayout();
        const auto set = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        layout.inputBuses.getReference (0) = layout.outputBuses.getReference (0) = set;
        layout.inputBuses.getReference (1) = sideChain ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
        if (! p.setBusesLayout (layout)) std::cout << "the layout was refused" << std::endl;
        p.setPlayHead (&transport);
        p.random.setSeed (seed * 7919LL * 1000003LL);            // small seeds next to each other begin alike
        prepare (s.rate);
    }

    void prepare (double rate)  { p.setRateAndBufferSizeDetails (rate, 4096); p.prepareToPlay (rate, 4096); }

    // Runs the DAW and returns what came out. While it stands still the inputs are silent.
    AudioBuffer<float> run (double seconds, bool plays, int block = 0)
    {
        transport.playing = plays && ! standsStill;
        const auto outs = p.getMainBusNumOutputChannels(), all = juce::jmax (p.getTotalNumInputChannels(), outs), total = (int) (seconds * song.rate);
        AudioBuffer<float> result (outs, total);
        juce::MidiBuffer midi;
        int sinceRest = 0;
        for (int done = 0; done < total;)
        {
            const auto n = juce::jmin (total - done, block > 0 ? block : random.nextInt (1500) * random.nextInt (2) + random.nextInt (70));
            AudioBuffer<float> buffer (all, n);
            buffer.clear();
            transport.at = position;
            if (plays)
                for (int i = 0; i < n; ++i)
                {
                    const auto at = (int) (position % song.voice.getNumSamples());
                    for (int c = 0; c < all; ++c)
                        buffer.setSample (c, i, c < outs ? song.voice.getSample (c, at) : song.beat.getSample (c - outs, at));
                    if (++position == loopEnd) position = loopStart;            // in the middle of a block
                }
            onAudioThread = true;
            if (bypassed) p.processBlockBypassed (buffer, midi); else p.processBlock (buffer, midi);
            onAudioThread = false;
            for (int c = 0; c < outs; ++c) result.copyFrom (c, done, buffer, c, 0, n);
            done += n;
            if (plays && (sinceRest += n) > song.rate / 2)      // faster than real time, but the helper thread must keep up
            {
                rest();
                sinceRest = 0;
            }
        }
        if (! hurry) { rest(); juce::Thread::sleep (60); }      // time for the helper to see what happened
        return result;
    }

    void rest() const { for (int i = 0; i < 2000 && p.waiting() > 0; ++i) juce::Thread::sleep (2); }

    const Song& song;
    Transport transport;                                        // before the plug-in, which holds on to it
    VocalLensProcessor p;
    juce::Random random;
    juce::int64 position = 0, loopStart = 0, loopEnd = -1;
    bool bypassed = false, hurry = false;
    bool standsStill = false;                                   // the sound comes from a microphone, not from a song that plays
};

//============================================================================== measuring
std::vector<Powers> hopsOf (const float* const* voice, const float* const* beat, int n, double rate, bool above = false)
{
    PowerMeter m;
    m.prepare (rate, above);
    std::vector<Powers> hops;
    m.add (voice, beat, n, [&] (const Powers& p, float) { hops.push_back (p); });
    return hops;
}

double lufs (const AudioBuffer<float>& b, double rate, int from = 0)
{
    const float* x[] { b.getReadPointer (0, from), b.getReadPointer (b.getNumChannels() - 1, from) };
    return voiceLoudness (blocks (hopsOf (x, x, b.getNumSamples() - from, rate)));
}

double peakDb (const AudioBuffer<float>& b)      { return juce::Decibels::gainToDecibels ((double) b.getMagnitude (0, b.getNumSamples())); }

double strength (const float* x, int n, double hz, double rate)
{
    double a = 0, b = 0;
    for (int i = 0; i < n; ++i) { const auto w = juce::MathConstants<double>::twoPi * hz * i / rate; a += x[i] * std::cos (w); b += x[i] * std::sin (w); }
    return 2 * std::sqrt (a * a + b * b) / n;
}

// How loud the voice of toneSong is against its beat, in dB, as an ear would find out: from the sound alone
double heardLevel (const AudioBuffer<float>& b, double rate)
{
    std::vector<double> ratios;
    const auto n = (int) (rate / 20);
    for (int i = (int) (rate / 10); i + n <= b.getNumSamples(); i += n)
        if (const auto beat = strength (b.getReadPointer (0, i), n, 100, rate); beat > 1e-5)
            ratios.push_back (strength (b.getReadPointer (0, i), n, 1000, rate) / beat);
    if (ratios.empty()) return -200;
    std::sort (ratios.begin(), ratios.end());
    return 20 * std::log10 (juce::jmax (1e-9, ratios[ratios.size() * 3 / 4]));
}

// A click is a jump between two samples. `before` holds the last ones of the piece before, so that a jump between two pieces counts too
float steepest (const AudioBuffer<float>& b, std::array<float, 2>& before)
{
    float most = 0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            most = juce::jmax (most, std::abs (b.getSample (c, i) - std::exchange (before[(size_t) c], b.getSample (c, i))));
    return most;
}

bool same (const AudioBuffer<float>& out, const Song& s, juce::int64 from, float gain = 1.0f, float tolerance = 0.0f, int skip = 0)
{
    for (int c = 0; c < out.getNumChannels(); ++c)
        for (int i = skip; i < out.getNumSamples(); ++i)
        {
            const auto want = s.voice.getSample (c, (int) ((from + i) % s.voice.getNumSamples())) * gain, got = out.getSample (c, i);
            if (tolerance > 0 ? ! (std::abs (want - got) <= tolerance) : std::memcmp (&want, &got, sizeof (float)) != 0) return false;
        }
    return true;
}

const double nowInToneSong = 20 * std::log10 (0.1 / 0.12);

double finishMs = 0;                                            // how long the window stands still when listening ends

// Listens until the plug-in has enough, then stops the song
bool toSet (Daw& d, double seconds = 50)
{
    d.p.startListening();
    d.run (seconds, true);
    d.run (0.05, false);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    d.p.finishListening();
    finishMs = juce::Time::getMillisecondCounterHiRes() - start;
    return d.p.check().step == Step::set;
}

// What the plug-in remembers after the first `seconds` of a song
std::unique_ptr<Recording> takeOf (const Song& s, double seconds)
{
    auto take = std::make_unique<Recording> (s.rate, 2);
    const float* v[] { s.voice.getReadPointer (0), s.voice.getReadPointer (1) };
    const float* b[] { s.beat.getReadPointer (0), s.beat.getReadPointer (1) };
    take->write (v, b, juce::jmin (s.voice.getNumSamples(), (int) (seconds * s.rate)));
    take->measure();
    return take;
}

std::vector<Stretch> partsOf (const Song& s, double seconds) { return takeOf (s, seconds)->parts(); }

// Plays exactly one turn of the loop at each slider position and measures what came out
void equallyLoud (Daw& d, Stretch part, int stepOfSlider)
{
    const juce::ScopedValueSetter<bool> quick (d.hurry, true);
    double quietest = 0, loudest = -100, highest = -100;
    for (int i = 0; i <= 48; i += stepOfSlider)
    {
        d.p.setSlider ((float) i / 48.0f);
        highest = juce::jmax (highest, peakDb (d.run (0.1, false)));
        const auto out = d.run ((part.last - part.first) * kHopSeconds + 0.3, false, 1024);     // every block of the loop once
        const auto l = lufs (out, d.song.rate);
        quietest = juce::jmin (quietest, l);
        loudest  = juce::jmax (loudest, l);
        highest  = juce::jmax (highest, peakDb (out));
    }
    note (String (quietest, 2) + " to " + String (loudest, 2) + " LUFS, peak " + String (highest, 2) + " dBFS");
    expect (loudest <= -15.95, "louder than -16 LUFS");
    expect (loudest - quietest <= 0.1, "the loudness moves by " + dB (loudest - quietest, 3));
    expect (highest <= -1.0, "peak");
    expect (quietest > -45, "too quiet to hear");
}

// Somebody who wants the voice `wanted` dB against the mix now, and hears only what the plug-in plays
void setAllRounds (Daw& d, const std::function<double (int)>& wanted, double now = nowInToneSong)
{
    const juce::ScopedValueSetter<bool> quick (d.hurry, true);
    d.p.setPlaying (true);
    for (int round = 1; d.p.check().step == Step::set && d.p.check().round == round; ++round)
    {
        float low = 0, high = 1;
        for (int i = 0; i < 7; ++i)
        {
            const auto middle = 0.5f * (low + high);
            d.p.setSlider (middle);
            d.run (0.1, false);
            (heardLevel (d.run (2.5, false), d.song.rate) - now < wanted (round) ? low : high) = middle;
        }
        d.p.keep();
    }
}

// Which side sounds like the mix now, by ear
char sideOfTheMix (Daw& d, double now = nowInToneSong)
{
    const juce::ScopedValueSetter<bool> quick (d.hurry, true);
    double off[2];
    for (int i = 0; i < 2; ++i)
    {
        d.p.hear (i == 0 ? 'A' : 'B');
        d.run (0.1, false);
        off[i] = std::abs (heardLevel (d.run (2.5, false), d.song.rate) - now);
    }
    return off[0] < off[1] ? 'A' : 'B';
}

// Voice over beat while the voice sounds, for comparing songs (voice_over_beat in Core)
double overWithoutDeepBass (const Song& s)
{
    const float* v[] { s.voice.getReadPointer (0), s.voice.getReadPointer (1) };
    const float* b[] { s.beat.getReadPointer (0), s.beat.getReadPointer (1) };
    const auto list = blocks (hopsOf (v, b, s.voice.getNumSamples(), s.rate, true));
    const auto floor = sungFloor (list, [] (const Powers& p) { return p.vv; });
    std::vector<Powers> sung;
    for (auto& p : list) if (p.vv > floor) sung.push_back (p);
    return voiceLoudness (sung) - beatLoudness (sung);
}

juce::var golden() { return juce::JSON::parse (juce::File (VL_SOURCE_DIR "/tests/golden_ear_check.json")); }

void compareGolden (const char* name, const Song& s)
{
    const auto all = golden();
    const auto want = all[name];
    expect (want.isObject(), "tests/golden_ear_check.json has no " + String (name));
    const float* v[] { s.voice.getReadPointer (0), s.voice.getReadPointer (1) };
    const float* b[] { s.beat.getReadPointer (0), s.beat.getReadPointer (1) };
    const auto list = blocks (hopsOf (v, b, s.voice.getNumSamples(), s.rate));
    double worst = 0;
    const auto compare = [&] (const String& what, double got, const juce::var& wanted)
    {
        expect (wanted.isDouble() || wanted.isInt(), what + " is missing in the golden file");
        worst = juce::jmax (worst, std::abs (got - (double) wanted));
        expect (std::abs (got - (double) wanted) <= 0.05, what + " is " + String (got, 4) + ", should be " + wanted.toString());
    };
    compare ("voice", voiceLoudness (list), want["voice_lufs"]);
    compare ("beat", beatLoudness (list), want["beat_lufs"]);
    compare ("now", voiceLoudness (list) - beatLoudness (list), want["now_db"]);
    compare ("without the deep bass", overWithoutDeepBass (s), want["voice_over_beat_above_100_hz"]);
    for (int g : { -12, -6, 0, 6, 12 })
        compare ("mix at " + String (g), mixLoudness (list, toGain (g)), want["mix_lufs_at_voice_gain_db"][juce::Identifier (String (g))]);
    note ("largest difference " + String (worst, 4) + " dB");
}
}

//==============================================================================
// EngineTests <text>                          only the tests with this text in their name
// EngineTests play <voice> <beat>              plays both completely and says which warnings came and went
// EngineTests render <voice> <beat> <folder>  plays both through every preset, writes voice and mix, and says what each did
// EngineTests <a song> <another file of the same song, for instance Core's .json>   compares how the two are read
int main (int argc, char** argv)
{
    const bool watched = memory::watch();
    const juce::ScopedJuceInitialiser_GUI juce;
    const juce::ScopedNoDenormals noDenormals;
    if (argc == 3)
    {
        const auto a = readReference (juce::File (argv[1]), [] { return false; }), b = readReference (juce::File (argv[2]), [] { return false; });
        double worst = 0, sum = 0;
        size_t where = 0;
        for (size_t i = 0; i < (size_t) kBands; ++i)
        {
            const auto d = std::abs (a.tone[i] - b.tone[i]);
            if (d > worst) { worst = d; where = i; }
            sum += d / kBands;
        }
        std::cout << a.problem << b.problem << "largest difference " << dB (worst) << " at point " << where << ", average " << dB (sum) << std::endl;
        return a.loaded && b.loaded ? 0 : 1;
    }
    if (argc == 4 || argc == 5)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        Song s;
        for (int i = 0; i < 2; ++i)
        {
            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (juce::File (argv[2 + i])));
            if (reader == nullptr) return 1;
            s.rate = reader->sampleRate;
            auto& to = i == 0 ? s.voice : s.beat;
            to.setSize (2, i == 0 ? (int) reader->lengthInSamples : s.voice.getNumSamples());
            to.clear();
            reader->read (&to, 0, juce::jmin (to.getNumSamples(), (int) reader->lengthInSamples), 0, true, true);
        }
        if (argc == 5)
        {
            const juce::File folder (argv[4]);
            Board::presetFolderForTests = folder.getChildFile ("presets");      // with presets in there only those are played
            auto names = Daw (s).p.studio().presets();
            const bool own = names.back().yours;
            folder.createDirectory();
            const auto save = [&] (const AudioBuffer<float>& b, const String& name)
            {
                std::unique_ptr<juce::OutputStream> out = folder.getChildFile (name + ".wav").createOutputStream();
                if (auto* file = dynamic_cast<juce::FileOutputStream*> (out.get())) { file->setPosition (0); file->truncate(); }
                const auto writer = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (s.rate).withNumChannels (2).withBitsPerSample (24));
                if (writer != nullptr) writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            };
            const auto seconds = s.voice.getNumSamples() / s.rate;
            const auto crest = [&] (const AudioBuffer<float>& b) { return peakDb (b) - lufs (b, s.rate); };
            // Learned as the window asks: on the loudest part
            juce::int64 loudest = 0;
            const auto window = juce::jmin (s.voice.getNumSamples(), (int) (15 * s.rate));
            for (double top = 0, at = 0; (int) at + window <= s.voice.getNumSamples(); at += s.rate)
                if (const auto p = s.voice.getRMSLevel (0, (int) at, window); p > top) { top = p; loudest = (juce::int64) at; }
            std::cout << "in: " << dB (lufs (s.voice, s.rate), 1) << " LUFS, crest " << dB (crest (s.voice), 1) << ", beat " << dB (lufs (s.beat, s.rate), 1) << std::endl;
            for (int i = 0; i < (int) names.size(); ++i)
            {
                if (own && ! names[(size_t) i].yours) continue;
                Daw d (s);
                d.p.studio().presets();
                d.p.studio().learn (true);
                d.position = loudest;
                d.run (window / s.rate, true, 512);
                d.p.studio().studio();
                d.p.studio().loadPreset (i);
                d.position = 0;
                d.p.reset();
                std::array<float, kModules> most {};
                AudioBuffer<float> out (2, s.voice.getNumSamples());
                const auto start = juce::Time::getMillisecondCounterHiRes();
                for (int at = 0; at + (int) (s.rate / 10) <= out.getNumSamples(); at += (int) (s.rate / 10))
                {
                    const auto part = d.run (0.1, true, 512);
                    for (int c = 0; c < 2; ++c) out.copyFrom (c, at, part, c, 0, juce::jmin (part.getNumSamples(), out.getNumSamples() - at));
                    const auto l = d.p.studio().studio();
                    for (size_t m = 0; m < most.size(); ++m) most[m] += std::abs (l.doing[m]) * (float) (0.1 / seconds);
                }
                juce::ignoreUnused (start);
                std::cout << names[(size_t) i].name << ": voice at " << String (d.p.studio().value (cVoiceAt), 1) << ", loudness " << dB (lufs (out, s.rate) - lufs (s.voice, s.rate), 1) << ", crest " << dB (crest (out), 1) << ", peak " << dB (peakDb (out), 1) << ", at work on average:";
                for (size_t m = 0; m < most.size(); ++m) std::cout << " " << String (most[m], 1);
                std::cout << std::endl;
                save (out, String (i) + " " + names[(size_t) i].name + " voice");
                for (int c = 0; c < 2; ++c) out.addFrom (c, 0, s.beat, c, 0, out.getNumSamples());
                if (const auto top = out.getMagnitude (0, out.getNumSamples()); top > 0.98f) out.applyGain (0.98f / top);
                save (out, String (i) + " " + names[(size_t) i].name + " mix");
            }
            return 0;
        }
        Daw d (s);
        d.hurry = true;
        String before;
        const auto look = [&] (int second)
        {
            String now;
            for (auto& w : d.p.live().warnings) now << " " << std::array { "clipping", "noise", "hum", "voiceInBeat" }[(size_t) w.fault];
            if (now != before) std::cout << second << ":" << (now.isEmpty() ? " none" : now) << "  ";
            before = now;
        };
        const auto seconds = (int) (s.voice.getNumSamples() / s.rate);
        for (int i = 1; i <= seconds; ++i) { d.run (1, true, 512); look (i); }
        d.hurry = false;
        d.run (0.1, false);
        look (seconds);
        std::cout << "end" << std::endl;
        return 0;
    }
    if (argc == 2) only = argv[1];
    const auto tones = toneSong (48000);
    const auto busy = busySong (48000);

    test ("the voice passes bit for bit", [&]
    {
        for (const auto [channels, side] : { std::pair { 2, true }, { 2, false }, { 1, true }, { 1, false } })
        {
            Daw d (busy, side, channels, channels * 2 + side);
            expect (same (d.run (5, true), busy, 0), String (channels) + " channels, side-chain " + String ((int) side));
        }
        Daw d (busy);
        for (int block : { 1, 3, 64, 511, 512, 513, 4096 })
        {
            const auto from = d.position;
            expect (same (d.run (0.5, true, block), busy, from), "blocks of " + String (block));
        }
        expect (d.p.getLatencySamples() == 0, "latency");
    });

    test ("golden numbers G1", [&]
    {
        compareGolden ("G1", makeSong (48000, 12, [] (int, double t) { return std::fmod (t, 2.0) < 1.5 ? 0.1f * sine (330, t) : 0.0f; },
                                       [] (int side, double t) { return 0.1f * sine (110, t) + (side == 0 ? 0.05f * sine (3000, t) : 0.0f); }));
    });
    test ("golden numbers G2", [&]
    {
        compareGolden ("G2", makeSong (44100, 12, [] (int side, double t) { return (side == 0 ? 0.2f : 0.1f) * sine (1000, t); },
                                       [] (int, double t) { return 0.1f * sine (1000, t); }));
    });

    for (const auto* song : { &tones, &busy })
        test (song == &tones ? "always equally loud (tones)" : "always equally loud (drums and syllables)", [&]
        {
            Daw d (*song);
            expect (toSet (d, 75), "the check did not start: " + d.p.check().problem);
            d.p.setPlaying (true);
            for (int round = 0; round < 2; ++round)
            {
                equallyLoud (d, partsOf (*song, 75)[(size_t) round], 1);
                d.p.keep();
            }
        });

    for (const auto [first, last] : { std::pair { 0, 4 }, { 4, 8 } })
        if (const auto real = realSong (first, last); real.voice.getNumSamples() == 0)
            std::cout << "skip  real voices and beats: the files of phase 13 are not here" << std::endl;
        else
            test (("real voices and beats, songs " + String (first) + " to " + String (last)).toRawUTF8(), [&]
            {
                const auto take = takeOf (real, 1000);
                const auto parts = take->parts();
                expect (parts.size() == 2, "two parts");
                for (auto& p : parts)
                {
                    note ("part " + String (p.first * kHopSeconds, 2) + " to " + String (p.last * kHopSeconds, 2) + " s, now " + String (take->cut (p, 1.0)->now, 2) + " LU");
                    expect (p.last - p.first >= 220 && p.last - p.first <= 280, "11 to 14 seconds");
                }

                Daw d (real);
                expect (toSet (d, real.voice.getNumSamples() / real.rate), "the check did not start: " + d.p.check().problem);
                d.p.setPlaying (true);
                for (int round = 0; round < 2; ++round)
                {
                    equallyLoud (d, parts[(size_t) round], 3);
                    d.p.keep();
                }
            });

    test ("a full check lands where the listener wants it", [&]
    {
        for (const double wanted : { 3.0, -4.0, 0.3 })
        {
            Daw d (tones, true, 2, 10 + (int) wanted);
            expect (toSet (d), "the check did not start: " + d.p.check().problem);
            setAllRounds (d, [=] (int) { return wanted; });
            const bool compares = std::abs (wanted) > 1.5;
            expect (d.p.check().step == (compares ? Step::compare : Step::result), "step after the settings");
            for (int i = 0; i < 2 && d.p.check().step == Step::compare; ++i)
            {
                expect (! d.p.check().heardBoth, "heardBoth before anything was heard");
                d.p.answer ('A');
                expect (d.p.check().round == i + 1, "an answer counted before both sides were heard");
                const auto mix = sideOfTheMix (d);
                expect (d.p.check().heardBoth, "heardBoth after hearing both");
                d.p.answer (mix == 'A' ? 'B' : 'A');
            }
            const auto r = d.p.check().result;
            note ("wanted " + dB (wanted, 1) + ", got " + dB (r.changeDb) + ", spread " + dB (r.spreadDb));
            expect (d.p.check().step == Step::result && std::abs (r.changeDb - wanted) <= 0.5, "the change");
            expect (r.steady && r.spreadDb <= 1.0, "the spread");
            expect (r.parts.size() == 2, "two parts");
            expect (r.forCheck == (compares ? 2 : 0) && r.forNow == 0 && r.same == 0, "the blind answers");

            // Use it, check again from there, take it off
            d.p.useResult (true);
            expect (d.p.check().result.inUse && std::abs (d.p.live().gainDb - r.changeDb) < 0.01f, "in use");
            d.run (0.1, true);
            const auto from = d.position;
            expect (same (d.run (0.5, true), tones, from, juce::Decibels::decibelsToGain (r.changeDb), 1e-5f), "the gain on the voice");
            d.p.useResult (false);
            expect (! d.p.check().result.inUse && std::abs (d.p.live().gainDb) < 1e-6f, "taken off");
            d.run (0.1, true);
            const auto then = d.position;
            expect (same (d.run (0.5, true), tones, then), "bit for bit again");
        }
    });

    test ("a second check starts from the gain in use", [&]
    {
        Daw d (tones);
        d.p.setGain (6);
        expect (toSet (d), "start");
        setAllRounds (d, [] (int) { return -2.0; }, nowInToneSong + 6);
        for (int i = 0; i < 2; ++i) { sideOfTheMix (d); d.p.answer ('='); }
        const auto r = d.p.check().result;
        note ("6 dB in use, wanted 2 less, got " + dB (r.changeDb));
        expect (std::abs (r.changeDb + 2) <= 0.5 && r.same == 2, "the change and two times no difference");
        d.p.useResult (true);
        expect (std::abs (d.p.live().gainDb - (6 + r.changeDb)) < 0.01f, "the gain is now + change");
        d.p.useResult (false);
        expect (std::abs (d.p.live().gainDb - 6) < 0.01f, "and back to 6 dB");
    });

    test ("blind sides: once A, once B, and counted on the right side", [&]
    {
        int aFirst = 0;
        for (int seed = 1; seed <= 8; ++seed)
        {
            Daw d (tones, true, 2, seed);
            toSet (d, 40);
            for (int i = 0; i < 4; ++i) { d.p.setSlider (1); d.p.keep(); }
            expect (d.p.check().step == Step::compare && d.p.check().rounds == 2, "two comparisons");
            char mix[2];
            for (int i = 0; i < 2; ++i) { mix[i] = sideOfTheMix (d); d.p.answer (seed % 2 == 0 ? 'A' : mix[i]); }
            expect (mix[0] != mix[1], "the sides are not balanced");
            aFirst += mix[0] == 'A';
            const auto r = d.p.check().result;
            if (seed % 2 == 0) expect (r.forCheck == 1 && r.forNow == 1, "always A must come out 1 to 1");
            else               expect (r.forCheck == 0 && r.forNow == 2, "two answers for the mix now");
        }
        note ("mix first on A in " + String (aFirst) + " of 8");
        expect (aFirst > 0 && aFirst < 8, "both orders must happen");
    });

    test ("the first start is random, and each part comes once from each side", [&]
    {
        int lowFirst = 0;
        for (int seed = 1; seed <= 8; ++seed)
        {
            Daw d (tones, true, 2, seed);
            toSet (d, 40);
            std::vector<float> starts;
            for (int i = 0; i < 4; ++i)
            {
                expect (! d.p.check().moved, "moved before it was touched");
                d.p.keep();
                expect (d.p.check().round == i + 1, "kept without a touch");
                starts.push_back (d.p.check().slider);
                d.p.setSlider (0.5f);
                d.p.keep();
            }
            expect (starts[0] != starts[2] && starts[1] != starts[3], "each part from both sides");
            lowFirst += starts[0] < 0.5f;
        }
        expect (lowFirst > 0 && lowFirst < 8, "always the same first start");
    });

    test ("the comparison plays one change in both parts, in half dB", [&]
    {
        Daw d (tones, true, 2, 3);
        toSet (d);
        setAllRounds (d, [] (int round) { return round % 2 == 1 ? 2.2 : 5.1; });     // the parts take turns
        const auto mix = sideOfTheMix (d);
        double plays[2];
        for (int i = 0; i < 2; ++i)
        {
            double heard[2];
            for (int s = 0; s < 2; ++s) { d.p.hear (s == 0 ? 'A' : 'B'); d.run (0.1, false); heard[s] = heardLevel (d.run (2.5, false), 48000); }
            plays[i] = std::abs (heard[0] - heard[1]);
            d.p.answer ('=');
        }
        const auto r = d.p.check().result;
        note ("change " + dB (r.changeDb) + ", played " + dB (plays[0]) + " and " + dB (plays[1]) + ", mix on " + String::charToString (mix) + " first");
        expect (r.parts.size() == 2 && std::abs (r.parts[0][0] - r.parts[1][0]) > 2, "the two parts were set apart");
        for (auto x : plays) expect (std::abs (x - 0.5 * std::round (2 * r.changeDb)) < 0.05, "not the overall change");
    });

    test ("a voice far under the beat: the mix now lies outside the slider", [&]
    {
        const auto raw = toneSong (48000, 60, 0.01);
        const auto now = 20 * std::log10 (0.01 / 0.12);
        const auto parts = partsOf (raw, 50);
        Daw d (raw);
        expect (toSet (d) && parts.size() == 2, "start: " + d.p.check().problem);
        d.p.setPlaying (true);
        d.p.setSlider (0);
        d.run (0.1, false);
        const auto lowest = heardLevel (d.run (2.5, false), 48000) - now;
        expect (lowest > 1, "the mix now is on the slider after all");
        setAllRounds (d, [] (int) { return 16.0; }, now);
        for (int i = 0; i < 2 && d.p.check().step == Step::compare; ++i)
        {
            const auto mix = sideOfTheMix (d, now);
            double loud[2];
            for (int s = 0; s < 2; ++s)
            {
                d.p.hear (s == 0 ? 'A' : 'B');
                d.run (0.1, false);
                loud[s] = lufs (d.run ((parts[(size_t) i].last - parts[(size_t) i].first) * kHopSeconds + 0.3, false), 48000);
            }
            expect (std::abs (loud[0] - loud[1]) <= 0.1, "A and B are not equally loud: " + dB (loud[0] - loud[1]));
            d.p.answer (mix == 'A' ? 'B' : 'A');
        }
        const auto r = d.p.check().result;
        note ("lowest setting " + dB (lowest) + " over the mix now, wanted 16.0 dB, got " + dB (r.changeDb));
        expect (d.p.check().step == Step::result && std::abs (r.changeDb - 16) <= 0.5 && r.forCheck == 2, "the result");
        d.p.useResult (true);
        expect (std::abs (d.p.live().gainDb - r.changeDb) < 0.01f && d.p.check().problem.isEmpty(), "in use");

        Daw deep (raw);                                         // more than the level knob can do: it says so and still can be taken off
        deep.p.setGain (-12);
        toSet (deep);
        for (int i = 0; i < 4; ++i) { deep.p.setSlider (1); deep.p.keep(); }
        for (int i = 0; i < 2; ++i) { sideOfTheMix (deep, now - 12); deep.p.answer ('='); }
        deep.p.useResult (true);
        note ("then +" + String (deep.p.check().result.changeDb, 1) + " from -12 dB: " + deep.p.check().problem);
        expect (deep.p.check().result.inUse, "in use as far as it goes");
        expect (-12 + deep.p.check().result.changeDb > 24.05f == deep.p.check().problem.isNotEmpty(), "a word about the limit");
        deep.p.useResult (false);
        expect (std::abs (deep.p.live().gainDb + 12) < 0.01f && deep.p.check().problem.isEmpty(), "taken off");
    });

    test ("clicks far above the rest: refused, with a reason", [&]
    {
        const auto clicks = makeSong (48000, 60, [&] (int side, double t) { return juce::roundToInt (t * 48000) % 48000 == 24000 ? 1.0f : 0.1f * tones.voice.getSample (side, juce::roundToInt (t * 48000)); },
                                      [&] (int side, double t) { return 0.1f * tones.beat.getSample (side, juce::roundToInt (t * 48000)); });
        Daw d (clicks);
        expect (! toSet (d) && d.p.check().step == Step::live && d.p.check().problem.contains ("clicks"), "not refused: " + d.p.check().problem);
        d.run (0.1, true);
        const auto from = d.position;
        expect (same (d.run (0.5, true), clicks, from), "normal sound");
    });

    test ("undo goes back one round and keeps the setting", [&]
    {
        Daw d (tones);
        toSet (d, 40);
        expect (! d.p.check().canUndo, "nothing to undo yet");
        d.p.setSlider (0.9f); d.p.keep();
        d.p.undo();
        expect (d.p.check().round == 1 && std::abs (d.p.check().slider - 0.9f) < 1e-6f && d.p.check().moved, "round 1 as it was");
        for (int i = 0; i < 4; ++i) { d.p.setSlider (1); d.p.keep(); }
        expect (d.p.check().step == Step::compare, "compare");
        d.p.undo();
        expect (d.p.check().step == Step::set && d.p.check().round == 4, "from the comparison to setting 4");
        d.p.keep();
        for (int i = 0; i < 2; ++i) { sideOfTheMix (d); d.p.answer ('A'); }
        expect (d.p.check().step == Step::result && d.p.check().canUndo, "result");
        d.p.undo();
        expect (d.p.check().step == Step::compare && d.p.check().round == 2, "from the result to the last comparison");
        const auto mix = sideOfTheMix (d);
        d.p.answer (mix);
        const auto r = d.p.check().result;
        expect (r.forCheck + r.forNow == 2, "the new answer replaces the old one");
    });

    test ("the song starts in the middle of a check", [&]
    {
        for (const auto kind : { Transport::honest, Transport::never, Transport::unknown })
        {
            Daw d (tones);
            d.transport.kind = kind;
            expect (toSet (d), "listening works with any kind of host");
            d.run (1.2, false);                                 // a host that does not know: silent for a second means stopped
            d.p.setPlaying (true);
            const auto loop = d.run (2, false);
            expect (d.p.check().playing && ! d.p.check().songRunning && peakDb (loop) > -40, "the check sounds");
            auto from = d.position;
            const auto first = d.run (1, true);
            expect (d.p.check().songRunning && ! d.p.check().playing, "songRunning");
            expect (same (first, tones, from, 1, 0, 2400), "the voice passes untouched");
            from = d.position;
            expect (same (d.run (2, true), tones, from), "and goes on so");
            d.run (1.2, false);
            expect (peakDb (d.run (1, false)) > -40 && d.p.check().playing, "the check goes on after the stop");
            d.p.cancel();
            d.run (0.1, false);
            expect (d.run (0.5, false).getMagnitude (0, 24000) == 0.0f, "silent after leaving");
        }
    });

    test ("silence, no beat, the same sound twice", [&]
    {
        const auto silent = makeSong (48000, 10, [] (int, double) { return 0.0f; }, [] (int, double) { return 0.0f; });
        Daw quiet (silent);
        expect (! toSet (quiet, 20) && quiet.p.check().problem.contains ("voice"), "silence: " + quiet.p.check().problem);
        const auto l = quiet.p.live();
        expect (! l.voiceHeard && ! l.beatArrived && ! l.overKnown && ! l.singing && l.voiceLufs <= -99 && l.voicePeakDb <= -99, "silence on the meters");

        Daw alone (tones, false);
        expect (! toSet (alone, 20) && alone.p.check().problem.contains ("beat"), "no beat: " + alone.p.check().problem);
        expect (alone.p.live().voiceHeard && ! alone.p.live().beatArrived && ! alone.p.live().overKnown, "no beat on the meters");
        const auto from = alone.position;
        expect (same (alone.run (1, true), tones, from), "the voice still passes");
        alone.p.cancel();

        auto twice = tones;
        twice.beat.makeCopyOf (twice.voice);
        Daw echo (twice);
        expect (! toSet (echo, 30) && echo.p.check().problem.contains ("same sound"), "voice on both inputs: " + echo.p.check().problem);

        auto leaking = tones;                                   // the whole mix on the beat input, with the voice 8 dB over the beat in it
        for (int c = 0; c < 2; ++c) { leaking.beat.applyGain (c, 0, leaking.beat.getNumSamples(), 0.33f); leaking.beat.addFrom (c, 0, tones.voice, c, 0, tones.voice.getNumSamples()); }
        Daw mixed (leaking);
        expect (! toSet (mixed, 30) && mixed.p.check().problem.contains ("same sound"), "nearly the voice on the beat input: " + mixed.p.check().problem);
    });

    for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        test (("everything at " + String ((int) rate) + " Hz").toRawUTF8(), [&]
        {
            const auto s = toneSong (rate, 40);
            Daw d (s);
            d.run (15, true);
            const auto l = d.p.live();
            note ("voice " + String (l.voiceLufs, 1) + " LUFS, beat " + String (l.beatLufs, 1) + ", voice over beat " + dB (l.voiceOverBeatDb));
            // 1000 Hz at 0.1 on both sides: -20 dBFS, -20.0 LUFS while it sounds. 100 Hz at 0.12: 1.1 dB under full weighting, then 3 dB under the high-pass
            expect (l.voiceHeard && l.beatArrived && l.overKnown, "heard");
            expect (std::abs (l.voicePeakDb + 20.0f) < 0.1f, "peak " + dB (l.voicePeakDb));
            expect (std::abs (l.voiceOverBeatDb - overWithoutDeepBass (s)) < 0.3, "voice over beat");
            expect (std::abs (*std::max_element (l.voice.begin(), l.voice.end()) + 20.0f) < 2.5f, "the picture of the voice");
            expect (toSet (d, 30), "start: " + d.p.check().problem);
            setAllRounds (d, [] (int) { return 0.0; });
            const auto r = d.p.check().result;
            note ("check " + dB (r.changeDb) + ", ready after " + String (finishMs, 0) + " ms");
            expect (finishMs < 1000, "the window stands still too long");
            expect (d.p.check().step == Step::result && std::abs (r.changeDb) <= 0.5, "the check");
        });

    test ("never a piece of the song across a stop, and the last 90 seconds count", [&]
    {
        Daw d (tones);
        d.p.startListening();
        for (int i = 0; i < 6; ++i) { d.run (5, true); d.run (0.2, false); }
        expect (d.p.check().sungSeconds >= 10 && ! d.p.check().canFinish, "six short bits are not ten seconds in one go");
        d.run (13, true);
        expect (d.p.check().canFinish, "now they are");

        auto late = tones;                                      // a long intro: voice only in the last bit, after more than 90 s
        late.voice.setSize (2, 48000 * 130, false, true);
        late.beat.setSize (2, 48000 * 130, false, true);
        for (int i = 0; i < late.voice.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
            {
                late.voice.setSample (c, i, i < 48000 * 100 ? 0.0f : tones.voice.getSample (c, i % tones.voice.getNumSamples()));
                late.beat.setSample (c, i, tones.beat.getSample (c, i % tones.beat.getNumSamples()));
            }
        Daw e (late);
        expect (toSet (e, 125), "a long intro: " + e.p.check().problem);
    });

    test ("a loop region, a jump, and hosts that do not say where they are", [&]
    {
        // Both places cut the 100 and 1000 Hz tones in the middle of a wave, so a splice inside a part is a jump that can be measured
        const auto place = [] (double seconds) { return (juce::int64) std::llround (seconds * 48000); };
        const auto finish = [&] (Daw& d, const char* what)
        {
            d.run (0.05, false);
            d.p.finishListening();
            expect (d.p.check().step == Step::set, String (what) + ": " + d.p.check().problem);
            const juce::ScopedValueSetter<bool> quick (d.hurry, true);
            float most = 0;
            d.p.setPlaying (true);
            for (int i = 0; i < 4 && d.p.check().step == Step::set; ++i)
            {
                d.p.setSlider (0.5f);
                std::array<float, 2> before {};
                d.run (0.1, false);
                steepest (d.run (0.01, false), before);
                most = juce::jmax (most, steepest (d.run (i < 2 ? 14.5 : 0.1, false), before));
                d.p.keep();
            }
            for (int i = 0; i < 2 && d.p.check().step == Step::compare; ++i)
            {
                for (char side : { 'A', 'B' }) { d.p.hear (side); d.run (1.2, false); }
                d.p.answer ('=');
            }
            expect (d.p.check().step == Step::result, String (what) + ": no result");
            const auto count = (int) d.p.check().result.parts.size();
            note (String (what) + ": " + String (count) + (count == 1 ? " part" : " parts") + ", steepest step " + String (most, 3));
            expect (most < 0.03f, String (what) + ": a part goes across the splice");
            return count;
        };
        {
            Daw d (tones);                                      // 8 bars again and again
            d.loopStart = d.position = place (10);
            d.loopEnd = place (23.40025);
            d.p.startListening();
            d.run (60, true);
            expect (finish (d, "8 bars in a loop") == 1, "the same bars were compared with themselves");
        }
        {
            Daw d (tones);
            d.p.startListening();
            d.run (20.40025, true);
            d.position = place (36);
            d.run (18, true);
            expect (finish (d, "a jump to another place") == 2, "two places are two parts");
        }
        {
            Daw d (tones);
            d.p.startListening();
            for (int i = 0; i < 3; ++i) { d.position = 0; d.run (18.40025, true); d.run (0.3, false); }
            expect (finish (d, "the same place three times") == 1, "the same bars were compared with themselves");
        }
        {
            Daw d (tones);
            d.transport.says = [] (juce::int64) { return juce::Optional<juce::int64>(); };
            d.p.startListening();
            d.run (45, true);
            expect (finish (d, "a host without places") == 2, "two parts");
        }
        {
            Daw d (tones);
            d.transport.says = [] (juce::int64) { return juce::Optional<juce::int64> (0); };
            d.p.startListening();
            d.run (45, true);
            expect (finish (d, "a host that always says 0") == 2, "two parts");
        }
        {
            Daw d (tones);
            d.transport.says = [] (juce::int64 at) { return juce::Optional<juce::int64> (at / 4096 * 4096); };
            d.p.startListening();
            d.run (45, true);
            expect (finish (d, "a host that rounds") == 2, "two parts");
        }
        Daw d (tones);                                          // too short to say anything about: in words
        d.loopEnd = place (5);
        d.p.startListening();
        d.run (30, true);
        expect (! d.p.check().canFinish && d.p.check().problem.contains ("loop"), "a loop of 5 seconds");
    });

    test ("no clicks: starting, stopping, sliding, switching, the seam", [&]
    {
        Daw d (tones);
        toSet (d);
        const juce::ScopedValueSetter<bool> quick (d.hurry, true);
        float most = 0;
        std::array<float, 2> before {};
        const auto hear = [&] (double seconds) { const auto out = d.run (seconds, false); most = juce::jmax (most, steepest (out, before)); expect (peakDb (out) <= -1, "peak"); };
        d.p.setPlaying (true);  hear (0.5);
        for (int i = 0; i < 200; ++i) { d.p.setSlider (d.random.nextFloat()); hear (0.01); }
        d.p.setPlaying (false); hear (0.3);
        d.p.setPlaying (true);  hear (15);
        for (int i = 0; i < 4; ++i) { d.p.setSlider (1); hear (0.05); d.p.keep(); hear (0.2); }
        for (int i = 0; i < 40; ++i) { d.p.hear (i % 2 == 0 ? 'B' : 'A'); hear (0.03); }
        d.p.cancel(); hear (0.3);
        note ("steepest step " + String (most, 3) + " (the tones themselves need up to 0.02)");
        expect (most > 0.005f && most < 0.03f, "a jump");

        d.run (0.5, true);
        steepest (d.run (0.5, true), before);
        most = 0;
        for (int i = 0; i < 20; ++i)
        {
            d.p.setGain (i % 2 == 0 ? 12.0f : -12.0f);
            most = juce::jmax (most, steepest (d.run (0.05325, true), before));     // a quarter of a wave more each time: at a zero crossing no jump can be seen
        }
        note ("while the voice level moves by 24 dB " + String (most, 3) + " (the tone needs 0.052)");
        expect (most < 0.06f, "a jump when the voice level changes");
    });

    test ("nothing gets stuck: bypass, closed window, prepare, render, a host that stops calling", [&]
    {
        Daw d (tones);
        toSet (d);
        const auto start = [&] { d.p.setPlaying (true); expect (peakDb (d.run (1, false)) > -40, "the check sounds"); };
        const auto passes = [&] (const char* what)
        {
            const auto from = d.position;
            expect (same (d.run (0.5, true), tones, from, 1, 0, 1000), String (what) + ": the voice must pass");
            d.run (0.05, false);
        };

        start();
        d.bypassed = true;
        expect (d.run (0.5, false).getMagnitude (0, 24000) == 0.0f, "bypass: nothing of the check");
        auto from = d.position;
        expect (same (d.run (0.5, true), tones, from), "bypass: untouched");
        d.bypassed = false;
        d.run (0.1, false);
        expect (d.run (0.5, false).getMagnitude (0, 24000) == 0.0f && ! d.p.check().playing, "after bypass it stays silent until Play");
        passes ("after bypass");

        start();
        d.p.windowClosed();
        d.run (0.05, false);
        expect (d.run (0.5, false).getMagnitude (0, 24000) == 0.0f && d.p.check().step == Step::set, "closed window: silent, and the round is still there");
        passes ("after closing the window");

        start();
        d.prepare (48000);
        expect (peakDb (d.run (1, false)) > -40 && d.p.check().playing, "prepared again: the check goes on");
        d.p.setPlaying (false);
        d.run (0.05, false);

        start();
        d.p.setNonRealtime (true);
        from = d.position;
        expect (same (d.run (1, true), tones, from), "render: bit for bit from the first sample, although the check was sounding");
        d.transport.playing = false;
        d.p.setNonRealtime (false);
        d.run (0.05, false);
        d.p.setPlaying (false);

        d.p.setPlaying (true);
        juce::Thread::sleep (2000);
        expect (! d.p.check().playing && d.p.check().problem.isNotEmpty(), "a host that does not call: said in words");
        d.run (0.1, false);
        expect (d.run (0.5, false).getMagnitude (0, 24000) == 0.0f, "and it does not start by surprise later");
        start();
        expect (d.p.check().problem.isEmpty(), "Play again clears the message");

        expect (std::isinf (d.p.getTailLengthSeconds()), "tail during a check");
        d.prepare (44100);
        juce::Thread::sleep (100);
        expect (d.p.check().step == Step::live && d.p.check().problem.contains ("sample rate"), "another sample rate ends the check");
        expect (juce::exactlyEqual (d.p.getTailLengthSeconds(), 0.0), "tail afterwards");
        passes ("after another sample rate");
    });

    test ("the window opens, keeps its size and may close at any moment", [&]
    {
        Daw d (tones);
        toSet (d, 30);
        std::unique_ptr<juce::AudioProcessorEditor> editor (d.p.createEditorAndMakeActive());
        expect (editor != nullptr && editor->getWidth() > 0, "no window");
       #if VL_WITH_WINDOW
        expect (editor->getWidth() == 1120 && editor->getHeight() == 700, "the first size");
        editor->setSize (1280, 800);
        d.p.setPlaying (true);

        // A host that hides its window instead of closing it. The window stands outside the screen.
        const auto host = CreateWindowExW (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP | WS_VISIBLE, -4000, -4000, 1280, 800, nullptr, nullptr, nullptr, nullptr);
        editor->setVisible (true);
        editor->addToDesktop (0, host);
        const auto wait = [&]
        {
            for (int i = 0; i < 60; ++i)
            {
                for (MSG m; PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW (&m);
                d.run (0.01, false);
            }
        };
        wait();
        expect (d.p.check().playing, "an open window does not stop the check");
        ShowWindow (host, SW_HIDE);
        wait();
        expect (! d.p.check().playing && d.run (0.5, false).getMagnitude (0, 24000) == 0.0f, "a hidden window stops it");
        ShowWindow (host, SW_SHOWNOACTIVATE);
        d.p.setPlaying (true);
        wait();
        expect (d.p.check().playing, "and Play works again");
        editor->removeFromDesktop();
        DestroyWindow (host);
        d.run (0.5, false);
        editor.reset();
        d.run (0.1, false);
        expect (d.run (0.5, false).getMagnitude (0, 24000) == 0.0f && d.p.check().step == Step::set, "the check must stop with the window");
        juce::MemoryBlock state;
        d.p.getStateInformation (state);
        VocalLensProcessor again;
        again.setStateInformation (state.getData(), (int) state.getSize());
        editor.reset (again.createEditorAndMakeActive());
        expect (editor->getWidth() == 1280 && editor->getHeight() == 800, "the size after opening the project again");
        editor.reset();
       #endif
    });

    test ("the live voice is not doubled while the check plays", [&]
    {
        Daw d (tones);
        toSet (d);
        d.p.setPlaying (true);
        d.run (0.5, false);
        auto mic = tones;                                       // a microphone that stays open while the song stands still
        mic.voice.clear();
        for (int i = 0; i < mic.voice.getNumSamples(); ++i) for (int c = 0; c < 2; ++c) mic.voice.setSample (c, i, 0.1f * sine (3000, i / 48000.0));
        AudioBuffer<float> b (4, 4800);
        juce::MidiBuffer midi;
        b.clear();
        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, mic.voice, c, 0, 4800);
        d.p.processBlock (b, midi);
        expect (strength (b.getReadPointer (0), 4800, 3000, 48000) < 1e-3, "the microphone is heard");
        expect (strength (b.getReadPointer (0), 4800, 100, 48000) > 1e-2, "the check is not heard");
    });

    test ("a mono track, and a side-chain that comes and goes", [&]
    {
        Daw mono (tones, true, 1);
        expect (toSet (mono), "mono: " + mono.p.check().problem);
        setAllRounds (mono, [] (int) { return 0.0; });
        note ("mono " + dB (mono.p.check().result.changeDb));
        expect (mono.p.check().step == Step::result && std::abs (mono.p.check().result.changeDb) <= 0.5, "the check on a mono track");

        Daw d (tones);
        for (int i = 0; i < 6; ++i)
        {
            auto layout = d.p.getBusesLayout();
            layout.inputBuses.getReference (1) = i % 3 == 0 ? juce::AudioChannelSet::disabled() : i % 3 == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
            expect (d.p.setBusesLayout (layout), "the layout");
            d.prepare (48000);
            const auto from = d.position;
            expect (same (d.run (4, true), tones, from), "the voice passes");
            expect (d.p.live().beatArrived == (i % 3 != 0), "beatArrived " + String (i));
        }
        AudioBuffer<float> two (2, 256);                        // a host that promises a side-chain and does not deliver
        two.clear();
        juce::MidiBuffer midi;
        d.p.processBlock (two, midi);
        auto none = d.p.getBusesLayout();
        none.inputBuses.getReference (0) = juce::AudioChannelSet::disabled();
        expect (! d.p.checkBusesLayoutSupported (none), "a plug-in without a voice input must be refused");
    });

    test ("damaged sound: NaN and infinity pass, the meters stay whole", [&]
    {
        auto bad = tones;
        for (int i = 0; i < 48000 * 20; i += 4801)
        {
            bad.voice.setSample (0, i, std::numeric_limits<float>::quiet_NaN());
            bad.voice.setSample (1, i, std::numeric_limits<float>::infinity());
            bad.beat.setSample (0, i, -std::numeric_limits<float>::infinity());
        }
        Daw d (bad);
        expect (same (d.run (10, true), bad, 0), "bit for bit");
        const auto l = d.p.live();
        const auto whole = [] (const Curve& c) { return std::all_of (c.begin(), c.end(), [] (float x) { return std::isfinite (x); }); };
        expect (std::isfinite (l.voiceLufs) && std::isfinite (l.beatLufs) && std::isfinite (l.voiceOverBeatDb) && whole (l.voice) && whole (l.beat), "the meters");
        d.position = 0;
        toSet (d);
        d.p.setPlaying (true);
        const auto out = d.run (15, false);
        bool good = true;
        for (int i = 0; i < out.getNumSamples(); ++i) good = good && std::isfinite (out.getSample (0, i)) && std::isfinite (out.getSample (1, i));
        expect (good && peakDb (out) <= -1, "the check");
        d.p.cancel();
        d.run (0.1, false);
        const auto from = d.position = 48000 * 30;
        expect (same (d.run (1, true), bad, from), "clean sound afterwards");
    });

    test ("the project keeps the gain, the reference and the window, and survives a damaged state", [&]
    {
        Daw d (tones);
        d.p.setGain (3.3f);
        d.p.windowWidth = 1234;
        const auto file = juce::File::createTempFile (".vocallens-reference.json");
        Reference r;
        r.name = "A song";
        for (int i = 0; i < kBands; ++i) r.tone[(size_t) i] = 10.0f - 20.0f * (float) i / (kBands - 1);
        r.voiceKnown = true;
        r.voiceOverBeatDb = -1.5f;
        file.replaceWithText (juce::JSON::toString (toJson (r)));
        d.p.loadReference (file);
        for (int i = 0; i < 100 && d.p.reference().busy; ++i) juce::Thread::sleep (20);
        file.deleteFile();
        juce::MemoryBlock state;
        d.p.getStateInformation (state);
        note (String (state.getSize()) + " bytes");
        expect (state.getSize() < 4000, "small");

        for (const bool prepared : { false, true })             // some hosts hand the state over before they prepare, some after
        {
            Daw e (tones, true, 2, 3);
            if (! prepared)
            {
                VocalLensProcessor fresh;
                fresh.setStateInformation (state.getData(), (int) state.getSize());
                fresh.setRateAndBufferSizeDetails (48000, 512);
                fresh.prepareToPlay (48000, 512);
                AudioBuffer<float> b (2, 512);
                juce::MidiBuffer midi;
                for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, tones.voice, c, 2400, 512);
                fresh.processBlock (b, midi);
                expect (std::abs (b.getSample (0, 5) - tones.voice.getSample (0, 2405) * juce::Decibels::decibelsToGain (3.3f)) < 1e-6f, "the gain is there from the first sample");
            }
            e.p.setStateInformation (state.getData(), (int) state.getSize());
            const auto back = e.p.reference();
            expect (std::abs (e.p.live().gainDb - 3.3f) < 1e-4f && e.p.windowWidth == 1234, "gain and window");
            expect (back.loaded && back.name == "A song" && back.voiceKnown && std::abs (back.voiceOverBeatDb + 1.5f) < 1e-4f && std::abs (back.tone[0] - 10) < 0.02f, "reference");

            juce::Random random (5);
            for (int i = 0; i < 400; ++i)
            {
                auto broken = state;
                const auto size = i % 3 == 0 ? (size_t) random.nextInt ((int) state.getSize()) : state.getSize();
                broken.setSize (size);
                for (int k = 0; k < i % 7; ++k) if (size > 0) broken[random.nextInt ((int) size)] = (char) random.nextInt (256);
                e.p.setStateInformation (broken.getData(), (int) broken.getSize());
                expect (std::abs (e.p.live().gainDb) <= 24.0f, "gain out of range");
            }
            e.p.setStateInformation ("VST3 something else", 19);
            e.p.setStateInformation (nullptr, 0);
            const String hostile = "{\"format\":\"vocallens-plugin\",\"version\":99,\"voice_level_db\":1e999,\"window_width\":-5,\"reference\":{\"format\":\"vocallens-reference\",\"version\":1,\"tone_db\":[1,2]}}";
            e.p.setStateInformation (hostile.toRawUTF8(), (int) hostile.getNumBytesAsUTF8());
            expect (std::abs (e.p.live().gainDb) <= 24 && e.p.windowWidth >= 760 && ! e.p.reference().loaded, "hostile numbers");
            e.run (0.5, true);
        }
    });

    test ("a project that loads at the very moment of \"use this\" keeps its own level", [&]
    {
        struct Loads : juce::AudioProcessorListener             // stands in for a host that loads on another thread, at the worst moment
        {
            Loads (VocalLensProcessor& x, const juce::MemoryBlock& s) : p (x), state (s) { p.addListener (this); }
            ~Loads() override { p.removeListener (this); }
            void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
            void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { p.setStateInformation (state.getData(), (int) state.getSize()); }
            VocalLensProcessor& p;
            const juce::MemoryBlock& state;
        };
        juce::MemoryBlock state;
        {
            VocalLensProcessor other;
            other.setGain (7);
            other.getStateInformation (state);
        }
        Daw d (tones);
        toSet (d, 40);
        for (int i = 0; i < 4; ++i) { d.p.setSlider (1); d.p.keep(); }
        for (int i = 0; i < 2; ++i) { sideOfTheMix (d); d.p.answer ('='); }
        expect (d.p.check().step == Step::result, "result");
        {
            const Loads host (d.p, state);
            d.p.useResult (true);
        }
        expect (std::abs (d.p.live().gainDb - 7) < 0.01f, "the level is " + dB (d.p.live().gainDb) + ", the project said 7");
    });

    test ("no memory left: said in words, and the voice passes", [&]
    {
        Daw d (tones);
        memory::usedUp = true;
        d.p.startListening();
        memory::usedUp = false;
        expect (d.p.check().step == Step::live && d.p.check().problem.contains ("memory"), "listening");
        d.p.startListening();
        d.run (45, true);
        memory::usedUp = true;
        d.p.finishListening();
        memory::usedUp = false;
        expect (d.p.check().step == Step::live && d.p.check().problem.contains ("memory"), "the check");
        const auto from = d.position;
        expect (same (d.run (0.5, true), tones, from), "the voice");
    });

    test ("damaged files of every kind", [&]
    {
        juce::Random r (5);
        AudioBuffer<float> music (2, 44100 * 6);
        for (int c = 0; c < 2; ++c) music.copyFrom (c, 0, busy.voice, c, 0, music.getNumSamples());
        const auto file = juce::File::createTempFile (".x");
        juce::WavAudioFormat wav; juce::AiffAudioFormat aiff; juce::FlacAudioFormat flac; juce::OggVorbisAudioFormat ogg;
        int read = 0, refused = 0;
        for (juce::AudioFormat* format : std::initializer_list<juce::AudioFormat*> { &wav, &aiff, &flac, &ogg })
        {
            juce::MemoryBlock good;
            {
                std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (good, false);
                const auto writer = format->createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100).withNumChannels (2).withBitsPerSample (16));
                expect (writer != nullptr && writer->writeFromAudioSampleBuffer (music, 0, music.getNumSamples()), "writing " + format->getFormatName());
            }
            const auto path = file.withFileExtension (format->getFileExtensions()[0]);
            for (int i = 0; i < 60; ++i)
            {
                auto bad = good;
                for (int k = r.nextInt (6); k >= 0 && i > 0; --k)
                    bad[(size_t) r.nextInt (i % 3 == 0 ? 60 : 400)] = (char) (r.nextBool() ? -1 : r.nextInt (256));
                if (i % 5 == 4) bad.setSize ((size_t) r.nextInt ((int) bad.getSize()));
                path.replaceWithData (bad.getData(), bad.getSize());
                const auto got = readReference (path, [] { return false; });
                expect (i > 0 || got.loaded, format->getFormatName() + " undamaged: " + got.problem);
                expect (got.loaded != got.problem.isNotEmpty(), "neither read nor refused");
                for (auto x : got.tone) expect (std::isfinite (x), "a picture that is not a number");
                ++(got.loaded ? read : refused);
            }
            path.deleteFile();
        }
        note (String (read) + " read, " + String (refused) + " refused");
    });

    test ("golden faults: the same answers as Core", [&]
    {
        constexpr int n = 960000;
        using Sound = std::function<double (int)>;
        const auto kept = [] (const Sound& f) { auto x = std::make_shared<std::vector<double>>(); for (int i = 0; i < n; ++i) x->push_back (f (i)); return Sound ([x] (int i) { return i < 0 ? 0.0 : (*x)[(size_t) i]; }); };
        const auto env  = [] (int i) { const auto u = std::fmod (i / 48000.0, 2.0); return juce::jlimit (0.0, 1.0, juce::jmin (u, 1.5 - u) / 0.02); };
        const auto wave = [] (double hz, int i) { return std::sin (juce::MathConstants<double>::twoPi * hz * i / 48000.0); };
        const auto lcg  = [&] (juce::uint32 seed) { return kept ([state = seed] (int) mutable { state = 1664525u * state + 1013904223u; return state / 2147483648.0 - 1.0; }); };
        const auto breath = [&] (juce::uint32 seed) { return kept ([&, noise = lcg (seed), y = 0.0] (int i) mutable { y = 0.9 * y + noise (i); return env (i) * 0.05 * y; }); };
        const auto tone = kept ([&] (int i) { double x = 0; for (int h = 1; h <= 10; ++h) x += wave (220 * h, i) / h; return env (i) * 0.1 * x; });
        const auto n1 = lcg (1), n2 = lcg (2), b1 = breath (1), b3 = breath (3);
        const std::map<String, std::pair<Sound, Sound>> recipes {
            { "clipping_1", { [&] (int i) { return juce::jlimit (-0.12, 0.12, tone (i)) * 0.5; }, {} } },
            { "clipping_2", { tone, {} } },
            { "noise_1",    { [&] (int i) { return tone (i) + 0.004 * n1 (i); }, {} } },
            { "noise_2",    { [&] (int i) { return tone (i) + 0.0004 * n1 (i); }, {} } },
            { "noise_3",    { tone, {} } },
            { "hum_1",      { [&] (int i) { return tone (i) + 0.0004 * n1 (i) + 0.004 * wave (50, i) + 0.002 * wave (150, i); }, {} } },
            { "hum_2",      { [&] (int i) { return tone (i) + 0.0004 * n1 (i) + 0.004 * wave (120, i); }, {} } },
            { "hum_3",      { [&] (int i) { return tone (i) + 0.0004 * n1 (i) + 0.004 * wave (55, i); }, {} } },
            { "voice_in_beat_1", { b1, [&] (int i) { return 0.1 * n2 (i) + 0.5 * b1 (i - 1440); } } },
            { "voice_in_beat_2", { b1, [&] (int i) { return 0.1 * n2 (i) + b3 (i); } } },
            { "voice_in_beat_3", { [&] (int i) { return b1 (i) + 0.05 * 0.1 * n2 (i - 480); }, [&] (int i) { return 0.1 * n2 (i); } } },
            { "voice_in_beat_4", { b1, [&] (int i) { return 0.1 * n2 (i) + 0.1 * b1 (i); } } } };

        const auto file = juce::JSON::parse (juce::File (VL_SOURCE_DIR "/tests/golden_faults.json"));
        const auto* signals = file["signals"].getArray();
        expect (signals != nullptr && signals->size() == (int) recipes.size(), "tests/golden_faults.json has other signals");
        if (signals == nullptr) return;
        double worstDb = 0, worstShare = 0;
        for (auto& signal : *signals)
        {
            const auto name = signal["name"].toString();
            const auto recipe = recipes.find (name);
            if (recipe == recipes.end()) { expect (false, "no recipe for " + name); continue; }
            std::vector<float> voice, beat;
            for (int i = 0; i < n; ++i) voice.push_back ((float) recipe->second.first (i));
            for (int i = 0; recipe->second.second && i < n; ++i) beat.push_back ((float) recipe->second.second (i));
            const auto f = findFaults (voice.data(), voice.data(), beat.empty() ? nullptr : beat.data(), n, 48000);

            const auto want = signal["result"];
            const auto exactly = [&] (const char* what, int got) { expect (got == (int) want[what], name + ": " + what + " is " + String (got) + ", Core says " + want[what].toString()); };
            const auto about = [&] (const char* what, double got, double limit) { const auto off = std::abs (got - (double) want[what]); expect (off <= limit, name + ": " + what + " is " + String (got, 2) + ", Core says " + want[what].toString()); return off; };
            const auto answered = [&] (const auto& x) { exactly ("measured", x.measured); exactly ("found", x.found); return x.measured; };
            const auto fault = signal["fault"].toString();
            if (fault == "clipping" && answered (f.clipping))
                worstShare = juce::jmax (worstShare, about ("flat_tops", f.clipping.flatTops, 0.05 * (double) want["flat_tops"]) / juce::jmax (1.0, (double) want["flat_tops"]));
            if (fault == "noise" && answered (f.noise))
                worstDb = juce::jmax (worstDb, about ("noise_dbfs", f.noise.dbfs, 0.2), about ("under_voice_db", f.noise.underVoiceDb, 0.2));
            if (fault == "hum" && answered (f.hum))
            {
                exactly ("lines", f.hum.lines);
                exactly ("mains_hz", f.hum.mainsHz);
                if (f.hum.lines > 0) worstDb = juce::jmax (worstDb, about ("under_voice_db", f.hum.underVoiceDb, 0.2));
            }
            if (fault == "voice_in_beat" && answered (f.voiceInBeat))
            {
                worstShare = juce::jmax (worstShare, about ("match", f.voiceInBeat.match, 0.05 * (double) want["match"]) / (double) want["match"]);
                about ("offset_ms", f.voiceInBeat.offsetMs, 1.0 / 48 + 0.05);          // one sample, and Core's rounding
                exactly ("bleed", f.voiceInBeat.bleed);
                exactly ("separator_leftover", f.voiceInBeat.separatorLeftover);
            }
        }
        std::vector<float> whole, clipped;
        for (int i = 0; i < n; ++i) { whole.push_back ((float) recipes.at ("clipping_2").first (i)); clipped.push_back ((float) recipes.at ("clipping_1").first (i)); }
        const auto both = findFaults (clipped.data(), clipped.data(), nullptr, n, 48000).clipping.flatTops;
        expect (both > 0 && findFaults (whole.data(), clipped.data(), nullptr, n, 48000).clipping.flatTops == both, "clipping in the right channel only");
        expect (findFaults (clipped.data(), whole.data(), nullptr, n, 48000).clipping.flatTops == both, "clipping in the left channel only");
        note (String (signals->size()) + " signals, at most " + String (worstDb, 3) + " dB and " + String (100 * worstShare, 2) + "% apart");
    });

    // Every phrase has its own level, as people sing. Hundreds of notes at exactly one level under hiss do look clipped, here and in Core.
    const auto phrase = [] (double t) { const auto in = std::fmod (t, 2.0), nth = std::floor (t / 2) * 0.618; return juce::jlimit (0.0, 1.0, juce::jmin (in, 1.5 - in) / 0.02) * (0.6 + 0.4 * (nth - std::floor (nth))); };
    const auto sung = [] (double t) { float x = 0; for (int h = 1; h <= 10; ++h) x += 0.1f * sine (220.0 * h, t) / (float) h; return x; };

    for (const double rate : { 96000.0, 192000.0 })
        test (("the voice in the beat, 40 ms late, at " + String ((int) rate) + " Hz").toRawUTF8(), [&]
        {
            juce::Random random (3);
            const auto n = (int) (20 * rate), late = (int) (0.04 * rate);
            std::vector<float> voice, beat;
            float y = 0;
            for (int i = 0; i < n; ++i)
            {
                y = 0.9f * y + 2 * random.nextFloat() - 1;
                voice.push_back ((float) phrase (i / rate) * 0.05f * y);
                beat.push_back (0.1f * (2 * random.nextFloat() - 1) + (i < late ? 0.0f : 0.5f * voice[(size_t) (i - late)]));
            }
            const auto f = findFaults (voice.data(), voice.data(), beat.data(), n, rate).voiceInBeat;
            note ("match " + String (f.match, 1) + " at " + String (f.offsetMs, 2) + " ms");
            expect (f.found && std::abs (f.offsetMs - 40) < 0.1, "not found, or in the wrong place");
        });

    test ("warnings: after a repair, another take, a short stop", [&]
    {
        struct Take { float hiss = 0.0001f, ceiling = 1, hum = 0; double mains = 50; bool gated = false; };
        constexpr double rate = 48000;
        constexpr int block = 4800;
        juce::Random random (5);
        const auto judged = [] (FaultWatch& w) { while (w.judging()) juce::Thread::sleep (2); };
        const auto stop   = [&] (FaultWatch& w) { w.tick (false); judged (w); };
        const auto play   = [&] (FaultWatch& w, double seconds, const Take& take)      // says when the first warning came or went
        {
            String history;
            AudioBuffer<float> b (4, block);
            for (int k = 0; k * block < seconds * rate; ++k)
            {
                for (int i = 0; i < block; ++i)
                {
                    const auto t = (k * block + i) / rate;
                    const auto loud = (float) phrase (t);
                    for (int c = 0; c < 2; ++c)
                    {
                        const auto x = juce::jlimit (-take.ceiling, take.ceiling, loud * sung (t)) + take.hiss * (2 * random.nextFloat() - 1) + take.hum * sine (take.mains, t);
                        b.setSample (c, i, take.gated && loud <= 0 ? 0.0f : x);
                        b.setSample (2 + c, i, 0.1f * sine (110, t));
                    }
                }
                const bool before = ! w.warnings().empty();
                const float* voice[] { b.getReadPointer (0), b.getReadPointer (1) };
                const float* beat[]  { b.getReadPointer (2), b.getReadPointer (3) };
                w.add (voice, beat, block, rate);
                w.tick (true);
                judged (w);
                if (before == w.warnings().empty()) history << (before ? "off " : "on ") << juce::roundToInt ((k + 1) * block / rate) << " ";
            }
            return history.trim();
        };
        const auto alone = [] (const FaultWatch& w, Fault fault) { const auto x = w.warnings(); return x.size() == 1 && x[0].fault == fault ? x[0] : Warning {}; };
        const Take clean, hiss { 0.004f }, loudHiss { 0.014f }, clipped { 0.0001f, 0.07f };
        Take gated, hum50, hum60;
        gated.gated = true;
        hum50.hum = 0.0086f;
        hum60.hum = 0.0022f;
        hum60.mains = 60;
        {
            FaultWatch w;
            const auto on = play (w, 20, hiss), off = play (w, 125, gated);
            note ("hiss, then a gate from 20 s in the same run: " + on + ", " + off + " s after the gate");
            expect (on == "on 10" && off.startsWith ("off ") && off.getTrailingIntValue() >= 90 && off.getTrailingIntValue() <= 120, "a gate must take the hiss warning away, 9 judgements after the last that found it");
        }
        {
            FaultWatch w;
            play (w, 11, loudHiss);
            stop (w);
            const auto first = alone (w, Fault::noise).amount;
            play (w, 11, hiss);
            const auto second = alone (w, Fault::noise).amount;
            note ("hiss " + String (first, 1) + " dB under the voice, in the next take " + String (second, 1));
            expect (std::abs (first - 20) < 2 && std::abs (second - 31) < 2, "the number must be the new recording's");
        }
        {
            FaultWatch w;
            play (w, 20, hum50);
            const auto first = alone (w, Fault::hum);
            play (w, 45, hum60);
            const auto second = alone (w, Fault::hum);
            note ("hum " + String (first.hz, 0) + " Hz " + String (first.amount, 1) + " dB, then " + String (second.hz, 0) + " Hz " + String (second.amount, 1));
            expect (first.hz == 50 && std::abs (first.amount - 20) < 2 && second.hz == 60 && std::abs (second.amount - 32) < 2, "60 Hz must not take over the number of 50 Hz");
        }
        {
            FaultWatch w;
            play (w, 15, clipped);
            stop (w);
            for (int i = 0; i < 2; ++i) { play (w, 10.2, clean); stop (w); }
            expect (alone (w, Fault::clipping).amount > 0, "a stop after 0.2 s of new sound must not count as a judgement without the fault");
            expect (play (w, 10.2, clean) == "off 10", "the third take without the fault must take the warning away");
        }
        {
            FaultWatch w;
            play (w, 15, clipped);
            stop (w);
            w.tick (true);                                      // the song has started, its first sound is not here yet
            const auto history = play (w, 35, clean);
            note ("a clean take after a clipped one: " + history);
            expect (history == "off 30", "the old take must not be judged together with the new one");
        }
    });

    for (const double rate : { 48000.0, 44100.0, 96000.0 })
        test (("warnings: they come, stay and go calmly, at " + String ((int) rate) + " Hz").toRawUTF8(), [&]
        {
            juce::Random random (9);
            const auto song = [&] (double seconds, const std::function<double (double)>& loud, double hissEnds) { return makeSong (rate, seconds, [&] (int side, double t)
                { return (float) loud (t) * sung (t + 0.0001 * side) + (t < hissEnds ? 0.004f : 0.0001f) * (2 * random.nextFloat() - 1); }, [] (int, double t) { return 0.1f * sine (110, t); }); };

            // Second by second. Anything else than the hiss, about 31 dB under this voice, is wrong
            const auto play = [&] (Daw& d, int seconds)
            {
                String history;
                bool there = ! d.p.live().warnings.empty(), other = false;
                for (int i = 1; i <= seconds; ++i)
                {
                    d.run (1, true, 512);
                    const auto w = d.p.live().warnings;
                    if (! w.empty() && ! other && (w.size() > 1 || w[0].fault != Fault::noise || w[0].amount < 28.5f || w[0].amount > 33.0f))
                    {
                        other = true;
                        expect (false, "after " + String (i) + " s: " + String (w.size()) + " warnings, the first is number " + String ((int) w[0].fault) + " with " + String (w[0].amount, 1));
                    }
                    if (w.empty() == there) { there = ! there; history << (there ? "on " : "off ") << i << " "; }
                }
                return history.trim();
            };
            const auto hiss = song (30, phrase, 30), clean = song (30, phrase, 0);
            Daw c (clean);
            c.hurry = true;
            expect (play (c, 35).isEmpty(), "a clean voice has no warning");
            {
                Daw d (hiss);
                d.hurry = true;
                const auto history = play (d, 25);
                note ("hiss: " + history);
                expect (history == "on 10" || history == "on 11", "it must come after 10 s");
            }
            if (rate != 48000) return;

            const auto chorus = song (90, [&] (double t) { return t < 20 ? phrase (t) : 0.6 + 0.4 * std::sin (t * 9); }, 90);
            const auto ends   = song (90, phrase, 45);
            {
                Daw d (chorus);
                d.hurry = true;
                const auto history = play (d, 90);
                note ("a chorus without a pause from 20 s: " + history);
                expect (history == "on 10" || history == "on 11", "it must stay, although the chorus cannot be judged");
            }
            {
                Daw d (ends);
                d.hurry = true;
                const auto history = play (d, 90);
                note ("hiss that ends at 45 s: " + history);
                expect (history.startsWith ("on 1") && history.endsWith (" off " + history.fromLastOccurrenceOf (" ", false, false)) && history.getTrailingIntValue() >= 65 && history.getTrailingIntValue() <= 85, "it must come and go once");
            }
            {
                // another recording in the same place: hiss, then a stop, then a chorus that cannot be judged and has no hiss
                const auto other = song (60, [&] (double t) { return t < 15 ? phrase (t) : 0.6 + 0.4 * std::sin (t * 9); }, 15);
                Daw d (other);
                d.hurry = true;
                expect (play (d, 15).startsWith ("on 1"), "the hiss before the stop");
                d.hurry = false;                                // a stop lasts long enough for the helper to see it
                d.run (1, false);
                d.hurry = true;
                const auto history = play (d, 45);
                note ("another recording after a stop at 15 s: " + history + " s after it");
                expect (history.startsWith ("off ") && history.getTrailingIntValue() <= 35, "the old warning must go");
            }
            {
                const auto late = makeSong (rate, 20, [&] (int, double t) { const auto x = (float) phrase (t) * sung (t); return t < 11 ? x : juce::jlimit (-0.07f, 0.07f, x); }, [] (int, double t) { return 0.1f * sine (110, t); });
                Daw d (late);
                d.run (18, true, 512);
                expect (d.p.live().warnings.empty(), "nothing in the first 10 s");
                d.run (0.5, false);
                const auto w = d.p.live().warnings;
                expect (w.size() == 1 && w[0].fault == Fault::clipping && w[0].amount > 10, "a stop must judge what was heard since");
            }
            Daw d (hiss);                                       // none of these is the song playing
            d.run (0.2, true);
            const auto none = [&] (const char* what) { d.run (25, true, 512); expect (d.p.live().warnings.empty(), what); };
            d.p.setNonRealtime (true);   none ("an export must not be judged");        d.p.setNonRealtime (false);
            d.bypassed = true;           none ("bypassed must not be judged");         d.bypassed = false;
            d.standsStill = true;        none ("a microphone while the song stands still must not be judged");   d.standsStill = false;
            d.run (25, true, 512);
            expect (! d.p.live().warnings.empty(), "and then the song must be judged");
        });

    test ("references: a song, Core's file, and files that are neither", [&]
    {
        Daw d (busy);
        const auto load = [&] (const juce::File& f)
        {
            d.p.loadReference (f);
            for (int i = 0; i < 500 && d.p.reference().busy; ++i) juce::Thread::sleep (20);
            return d.p.reference();
        };
        const auto folder = juce::File::createTempFile ("vl");
        folder.createDirectory();
        const auto wav = folder.getChildFile ("My song.wav");
        {
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream = wav.createOutputStream();
            const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (2).withBitsPerSample (24));
            AudioBuffer<float> mix (2, 48000 * 40);
            for (int c = 0; c < 2; ++c) { mix.copyFrom (c, 0, busy.voice, c, 0, mix.getNumSamples()); mix.addFrom (c, 0, busy.beat, c, 0, mix.getNumSamples()); }
            writer->writeFromAudioSampleBuffer (mix, 0, mix.getNumSamples());
        }
        d.run (40, true);
        const auto r = load (wav);
        expect (r.loaded && r.name == "My song" && r.problem.isEmpty() && ! r.voiceKnown, "a WAV: " + r.problem);
        expect (r.yourToneKnown, "your tone");
        float worst = 0, mean = 0;
        for (size_t i = 0; i < (size_t) kBands; ++i) { worst = juce::jmax (worst, std::abs (r.tone[i] - r.yourTone[i])); mean += r.tone[i] / kBands; }
        note ("the same music live and as a file: at most " + dB (worst) + " apart");
        expect (worst < 1.0f && std::abs (mean) < 0.01f, "the two tone pictures");

        const auto refused = [&] (const char* name, const String& text)
        {
            const auto f = folder.getChildFile (name);
            f.replaceWithText (text);
            const auto now = load (f);
            expect (now.problem.isNotEmpty() && now.loaded && now.name == "My song", String (name) + ": refused in words, the old one stays");
        };
        refused ("noise.mp3", String::repeatedString ("this is not music ", 2000));
        refused ("empty.wav", "");
        {
            juce::MemoryBlock huge;                             // a small file that says it holds 4 GB of sound
            wav.loadFileAsData (huge);
            for (size_t i = 12; i + 8 < huge.getSize(); ++i)
                if (std::memcmp ((const char*) huge.getData() + i, "data", 4) == 0) { for (size_t k = 4; k < 8; ++k) huge[i + k] = -1; break; }
            const auto f = folder.getChildFile ("huge.wav");
            f.replaceWithData (huge.getData(), huge.getSize());
            const auto now = load (f);
            note ("4 GB in the header: " + (now.problem.isEmpty() ? now.name + " was read as far as it goes" : now.problem));
            expect (! now.busy && now.loaded, "a header that claims 4 GB");

            memory::usedUp = true;
            const auto none = load (wav);
            memory::usedUp = false;
            expect (! none.busy && none.problem.contains ("memory") && none.loaded, "no memory for the file: " + none.problem);
            expect (load (wav).problem.isEmpty(), "and then it works again");
        }
        refused ("deep.vocallens-reference.json", String::repeatedString ("[", 200000));
        refused ("other.json", "{\"format\":\"something\"}");
        refused ("short.vocallens-reference.json", "{\"format\":\"vocallens-reference\",\"version\":1,\"tone_db\":[0,1,2]}");
        String nan = "{\"format\":\"vocallens-reference\",\"version\":1,\"tone_db\":[1e999";
        for (int i = 1; i < kBands; ++i) nan << ",0";
        refused ("infinite.vocallens-reference.json", nan + "]}");
        expect (load (folder.getChildFile ("not there.wav")).problem.isNotEmpty(), "a missing file");

        String full = "{\"format\":\"vocallens-reference\",\"version\":1,\"name\":\"X\",\"voice_over_beat_db\":-2.5,\"tone_db\":[0";
        for (int i = 1; i < kBands; ++i) full << ",0";
        const auto core = folder.getChildFile ("core.vocallens-reference.json");
        core.replaceWithText (full + "]}");
        expect (load (core).loaded && ! d.p.reference().voiceKnown, "a number with the deep bass in it is not compared");
        core.replaceWithText (full + "],\"above_hz\":100}");
        expect (load (core).voiceKnown && std::abs (d.p.reference().voiceOverBeatDb + 2.5f) < 1e-6f, "a file from Core");
        d.p.clearReference();
        expect (! d.p.reference().loaded, "cleared");
        folder.deleteRecursively();
    });

    test ("two threads at once for six seconds", [&]
    {
        Daw d (tones);
        std::atomic<bool> stop { false };
        std::atomic<int> count { 0 }, wrong { 0 };
        std::thread audio ([&]
        {
            juce::Random r (11);
            juce::MidiBuffer midi;
            AudioBuffer<float> storage (4, 2048);
            juce::int64 at = 0;
            for (int i = 0; ! stop; ++i)
            {
                if (i % 200 == 0) d.transport.playing = r.nextBool();
                const auto n = r.nextInt (2049);
                AudioBuffer<float> b (storage.getArrayOfWritePointers(), 4, n);
                for (int c = 0; c < 4; ++c)
                {
                    const auto start = (int) (at % (tones.voice.getNumSamples() - 2048));
                    if (d.transport.playing) b.copyFrom (c, 0, c < 2 ? tones.voice : tones.beat, c % 2, start, n); else b.clear (c, 0, n);
                }
                at += n;
                onAudioThread = true;
                if (i % 997 == 0) d.p.processBlockBypassed (b, midi); else d.p.processBlock (b, midi);
                onAudioThread = false;
                if (! (b.getMagnitude (0, 0, n) < 20.0f)) ++wrong;
                ++count;
                if (i % 16 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (1));
            }
        });
        juce::Random r (12);
        const auto file = juce::File::createTempFile (".json");
        Reference ref;
        file.replaceWithText (juce::JSON::toString (toJson (ref)));
        const auto end = juce::Time::getMillisecondCounter() + 6000;
        std::array<int, 5> visited {};
        const auto missing = [&] { return std::find (visited.begin(), visited.end(), 0) != visited.end(); };
        while (juce::Time::getMillisecondCounter() < end + (missing() ? 14000u : 0u))          // on a busy computer six seconds are not always enough to see every step
        {
            const auto c = d.p.check();
            ++visited[(size_t) c.step];
            switch (r.nextInt (16))
            {
                case 0: if (r.nextInt (20) == 0) d.p.cancel(); break;
                case 1: d.p.setGain (r.nextFloat() * 48 - 24); break;
                case 2: { juce::MemoryBlock m; d.p.getStateInformation (m); if (r.nextInt (200) == 0) d.p.setStateInformation (m.getData(), (int) m.getSize()); break; }
                case 3: d.p.loadReference (file); break;
                case 4: d.p.useResult (r.nextBool()); break;
                case 5: if (r.nextInt (12) == 0) d.p.undo(); break;
                case 6: if (r.nextInt (12) == 0) d.p.windowClosed(); break;
                case 7: d.p.setPlaying (true); break;
                case 8: d.p.live(); d.p.reference(); break;
                default: break;
            }
            if (c.step == Step::live || (c.step == Step::result && r.nextInt (50) == 0)) d.p.startListening();
            if (c.step == Step::listen && c.canFinish) d.p.finishListening();
            if (c.step == Step::set) { d.p.setSlider (r.nextFloat()); if (r.nextInt (10) == 0) d.p.keep(); }
            if (c.step == Step::compare) { d.p.hear (r.nextBool() ? 'A' : 'B'); d.p.answer ("AB="[r.nextInt (3)]); }
            if (r.nextInt (4) == 0) std::this_thread::sleep_for (std::chrono::microseconds (300));
        }
        stop = true;
        audio.join();
        file.deleteFile();
        note (String (count.load()) + " blocks; the window saw live/listen/set/compare/result " + String (visited[0]) + "/" + String (visited[1]) + "/" + String (visited[2])
              + "/" + String (visited[3]) + "/" + String (visited[4]) + " times");
        expect (wrong == 0, String (wrong.load()) + " blocks were not sound");
        expect (visited[2] > 0 && visited[3] > 0 && visited[4] > 0, "not every step was reached");
    });

    //---------------------------------------------------------- the voice chain inside the plug-in
    const auto turnUp = [] (VocalLensProcessor& p)
    {
        auto& s = p.studio();
        for (const auto& [c, v] : std::vector<std::pair<Control, float>> { { cLowCut, 100.0f }, { cQuiet, 40.0f }, { cSmooth, 50.0f }, { cEss, 50.0f }, { cRide, 50.0f }, { cPress, 60.0f }, { cBody, 2.0f }, { cPresence, 3.0f },
                                                                           { cAir, 4.0f }, { cWarm, 40.0f }, { cRoom, 50.0f }, { cReverb, 40.0f }, { cEcho, 30.0f } })
        { s.beginMove (c); s.setValue (c, v); s.endMove (c); }
    };

    test ("studio: everything on, in a DAW", [&]
    {
        Daw d (busy);
        turnUp (d.p);
        const auto out = d.run (8, true);                       // blocks of every size, with the watch on memory
        expect (! same (out, busy, 0, 1, 1e-4f, 4800) && out.getMagnitude (0, out.getNumSamples()) < 2, "nothing happens, or too much");
        expect (d.p.getTailLengthSeconds() > 1 && d.p.getLatencySamples() == 0, "tail or latency");
        d.bypassed = true;
        const auto at = d.position;
        expect (same (d.run (1, true), busy, at), "a bypassed plug-in must not touch the voice");
        d.bypassed = false;
        Daw mono (busy, true, 1), alone (busy, false);
        turnUp (mono.p); turnUp (alone.p);
        expect (mono.run (3, true).getMagnitude (0, 100000) > 0.01f && alone.run (3, true).getMagnitude (0, 100000) > 0.01f, "mono, or without a beat");
    });

    test ("studio: undo, redo, A and B, copy", [&]
    {
        Daw d (busy);
        auto& s = d.p.studio();
        const auto turn = [&s] (Control c, float v) { s.beginMove (c); s.setValue (c, v * 0.5f); s.setValue (c, v); s.endMove (c); };
        expect (! s.studio().canUndo && ! s.studio().sidesDiffer, "a fresh plug-in");
        turn (cPress, 40); turn (cPress, 70); turn (cAir, 5);
        s.beginMove (cAir); s.endMove (cAir);                   // touched, not moved
        s.undoMove();
        expect (s.value (cAir) == 0 && std::abs (s.value (cPress) - 70) < 0.1, "one step takes back one move");
        s.undoMove(); expect (std::abs (s.value (cPress) - 40) < 0.1, "second step");
        s.redoMove(); s.redoMove(); expect (std::abs (s.value (cAir) - 5) < 0.1 && ! s.studio().canRedo, "redo");
        s.chooseSide ('B');
        expect (s.value (cPress) == 0 && s.studio().side == 'B' && s.studio().sidesDiffer, "B starts at rest");
        turn (cWarm, 30);
        s.chooseSide ('A'); expect (std::abs (s.value (cPress) - 70) < 0.1 && s.value (cWarm) == 0, "back to A");
        s.copySide(); expect (! s.studio().sidesDiffer, "copy");
        s.chooseSide ('B'); expect (std::abs (s.value (cPress) - 70) < 0.1, "B holds the copy");
        s.setValue (cAir, std::numeric_limits<float>::quiet_NaN()); s.setValue (cAir, 999); expect (std::abs (s.value (cAir) - 12) < 0.01, "a value outside");
    });

    test ("studio: presets", [&]
    {
        Board::presetFolderForTests = juce::File::createTempFile ("presets");
        Daw d (busy);
        auto& s = d.p.studio();
        const auto arrives = (float) lufs (busy.voice, 48000);  // what learning would find
        s.setValue (cVoiceAt, arrives); s.setValue (cRole, 0);
        const auto count = (int) s.presets().size();
        std::vector<Settings> seen;
        for (int i = 0; i < count; ++i)
        {
            s.loadPreset (i);
            Settings now; for (int c = 0; c < kControls; ++c) now[(size_t) c] = s.value ((Control) c);
            for (const auto& other : seen) { float most = 0; for (int c = cLowCut; c < kControls; ++c) most = juce::jmax (most, std::abs (now[(size_t) c] - other[(size_t) c])); expect (most > 1, s.presets()[(size_t) i].name + " is like another one"); }
            seen.push_back (now);
            expect (s.studio().preset == s.presets()[(size_t) i].name, "name after loading: " + s.studio().preset);
            d.position = 0;                                     // the same stretch of the song every time
            const auto out = d.run (12, true);
            AudioBuffer<float> plain (2, out.getNumSamples());
            for (int c = 0; c < 2; ++c) plain.copyFrom (c, 0, busy.voice, c, 0, plain.getNumSamples());
            const auto loud = lufs (out, 48000, 24000) - lufs (plain, 48000, 24000);
            expect (std::isfinite (loud) && std::abs (loud) < 4, s.presets()[(size_t) i].name + " changes the loudness by " + dB (loud));
        }
        expect (std::abs (s.value (cVoiceAt) - arrives) < 0.05, "a preset must not touch how loud the voice arrives");
        s.setValue (cAir, 3.3f);
        expect (s.studio().preset.endsWith ("*"), "changed");
        s.savePreset ("My: own/one"); s.loadPreset (0);
        expect ((int) s.presets().size() == count + 1, "saved");
        s.loadPreset (count);
        expect (std::abs (s.value (cAir) - 3.3f) < 0.05 && s.studio().problem.isEmpty(), "loaded again");
        s.setValue (cAir, 1); expect (! s.savePreset ("My own:one"), "one of the same name is replaced without a word");
        s.loadPreset (count); expect (std::abs (s.value (cAir) - 3.3f) < 0.05, "it was replaced before anybody agreed");
        s.setValue (cAir, 1); expect (s.savePreset ("My: own/one", true), "it cannot be replaced");
        s.setValue (cAir, 2); s.loadPreset (count); expect (std::abs (s.value (cAir) - 1) < 0.05 && (int) s.presets().size() == count + 1, "agreed, and not replaced");
        s.setValue (cAir, 3.3f); s.savePreset ("My: own/one", true);
        s.savePreset ("  "); expect (s.studio().problem.isNotEmpty(), "a preset without a name");
        Board::presetFolder().getChildFile ("Broken.json").replaceWithText ("{ not json");
        const auto broken = s.presets(); s.loadPreset (count);
        expect (broken[(size_t) count].name == "Broken" && s.studio().problem.isNotEmpty() && std::abs (s.value (cAir) - 3.3f) < 0.05, "a broken file is refused, and nothing moves");
        Board::presetFolder().deleteRecursively();
        Board::presetFolderForTests = juce::File();
        note (String (count) + " to start from");
    });

    test ("studio: the project brings everything back, and an old project sounds as it did", [&]
    {
        Daw d (busy);
        turnUp (d.p);
        d.p.studio().setValue (cVoiceAt, -24.5f); d.p.studio().chooseSide ('B'); d.p.studio().setValue (cEchoTime, 2); d.p.studio().setValue (cPressOn, 0);
        juce::MemoryBlock state; d.p.getStateInformation (state);
        Daw e (busy); e.p.setStateInformation (state.getData(), (int) state.getSize());
        for (int c = 0; c < kControls; ++c) expect (std::abs (d.p.studio().value ((Control) c) - e.p.studio().value ((Control) c)) < 0.002f * (kControlInfo[(size_t) c].high - kControlInfo[(size_t) c].low), kControlInfo[(size_t) c].name);
        expect (e.p.studio().studio().side == 'B', "side");
        e.p.studio().chooseSide ('A'); expect (std::abs (e.p.studio().value (cPress) - 60) < 0.2, "the other side");
        const auto a = d.run (2, true, 512), b = [&] { Daw f (busy); f.p.setStateInformation (state.getData(), (int) state.getSize()); return f.run (2, true, 512); }();
        juce::ignoreUnused (a);
        expect (b.getMagnitude (0, b.getNumSamples()) > 0.01f, "sounds");
        const String old = "{\"format\":\"vocallens-plugin\",\"version\":1,\"voice_level_db\":0.0,\"window_width\":1000,\"window_height\":640}";
        e.p.setStateInformation (old.toRawUTF8(), (int) old.getNumBytesAsUTF8());
        expect (same (e.run (1, true), busy, 0), "a project from version 0.1 must pass the voice bit for bit");
        const String wild = "{\"format\":\"vocallens-plugin\",\"version\":2,\"studio\":{\"now\":{\"press\":1e999,\"air\":\"x\",\"reverb\":-5,\"low_cut\":[1]},\"side\":7,\"other\":3}}";
        e.p.setStateInformation (wild.toRawUTF8(), (int) wild.getNumBytesAsUTF8());
        expect (same (e.run (1, true), busy, e.position - 48000), "a damaged one too");
        note (String ((int) state.getSize()) + " bytes");
    });

    test ("studio: comparing is fair, and never gets into an export", [&]
    {
        Daw d (busy), twin (busy);                              // the twin plays the same stretch of the song as the result
        auto& s = d.p.studio();
        for (auto* p : { &d, &twin }) { p->p.studio().setValue (cAir, 8); p->p.studio().setValue (cPresence, 8); p->run (15, true); }
        const auto from = d.position;
        s.hearAs (Hearing::before);
        const auto before = d.run (15, true), result = twin.run (15, true);
        AudioBuffer<float> plain (2, before.getNumSamples());
        for (int c = 0; c < 2; ++c) for (int i = 0; i < plain.getNumSamples(); ++i) plain.setSample (c, i, busy.voice.getSample (c, (int) ((from + i) % busy.voice.getNumSamples())));
        const auto apart = lufs (before, 48000, 48000) - lufs (result, 48000, 48000), without = lufs (plain, 48000, 48000) - lufs (result, 48000, 48000);
        note ("untouched voice " + dB (without) + " against the result, compared at " + dB (apart));
        expect (std::abs (without) > 2 && std::abs (apart) < 0.7, "not as loud");
        s.setValue (cAir, 0); s.setValue (cPresence, 0); d.run (1, true);
        s.hearAs (Hearing::change);
        d.run (0.5, true);
        expect (d.run (1, true).getMagnitude (0, 48000) < 1e-6f, "nothing changed, so there is nothing to hear");
        s.setValue (cAir, 8);
        Daw e (busy); e.p.studio().setValue (cAir, 8);
        d.p.setNonRealtime (true); e.p.setNonRealtime (true);
        d.p.prepareToPlay (48000, 4096); e.p.prepareToPlay (48000, 4096); d.position = 0;
        const auto x = d.run (2, true, 512), y = e.run (2, true, 512);
        bool equal = true; for (int i = 0; i < x.getNumSamples(); ++i) equal = equal && juce::exactlyEqual (x.getSample (0, i), y.getSample (0, i));
        expect (equal, "an export while comparing must be the result");
        d.p.setNonRealtime (false);
        d.p.windowClosed();
        expect (s.studio().hearing == Hearing::result, "closing the window ends the comparison");
    });

    test ("studio: one speaker plays both sides, and never gets into an export", [&]
    {
        Daw d (busy); auto& s = d.p.studio(); s.setValue (cWidth, 80); d.run (2, true);
        const auto apart = [] (const AudioBuffer<float>& b, int from) { float most = 0; for (int i = from; i < b.getNumSamples(); ++i) most = juce::jmax (most, std::abs (b.getSample (0, i) - b.getSample (1, i))); return most; };
        const auto open = d.run (1, true);
        const auto width = s.studio().wide[(size_t) Module::wide];
        expect (apart (open, 0) > 0.01f && width > 0.3f, "Width opens nothing");
        s.hearAs (Hearing::oneSpeaker); d.run (0.5, true);
        const auto from = d.position; const auto one = d.run (1, true);
        expect (apart (one, 0) < 1e-6f, "two sides: " + String (apart (one, 0), 7));
        Daw twin (busy); twin.run ((double) from / 48000, true); const auto plain = twin.run (1, true);      // Width 0: what the middle was all along
        float off = 0; for (int i = 0; i < one.getNumSamples(); ++i) off = juce::jmax (off, std::abs (one.getSample (0, i) - 0.5f * (plain.getSample (0, i) + plain.getSample (1, i))));
        note ("width " + String (width, 2) + ", and one speaker differs from the untouched voice by at most " + String (off, 7));
        expect (off < 2e-6f, "one speaker does not play the voice as it was");
        d.p.setNonRealtime (true); d.p.prepareToPlay (48000, 4096); d.position = 0; d.run (0.5, true);
        expect (apart (d.run (1, true), 0) > 0.01f, "an export while listening on one speaker must be the result");
        d.p.setNonRealtime (false); s.hearAs (Hearing::oneSpeaker); d.p.windowClosed();
        expect (s.studio().hearing == Hearing::result, "closing the window ends it");
    });

    test ("studio: learns how loud voice and beat arrive", [&]
    {
        Daw d (tones);
        auto& s = d.p.studio();
        s.learn (true);
        d.run (3, true);
        const auto half = s.studio();
        expect (half.learning > 0 && half.learning < 1 && ! half.learned, "in between");
        d.run (12, true);
        const auto on = s.studio();
        expect (on.learned && on.learning >= 1, "known, and still listening while the song plays");
        d.run (0.5, false);
        const auto done = s.studio();
        AudioBuffer<float> v (tones.voice);
        const auto real = [&] { const float* x[] { v.getReadPointer (0), v.getReadPointer (1) }; return voiceLoudness (blocks (hopsOf (x, x, 48000 * 12, 48000, true))); }();
        note ("voice " + String (s.value (cVoiceAt), 1) + " LUFS, really " + String (real, 1));
        expect (done.learning < 0 && done.learned && std::abs (s.value (cVoiceAt) - real) < 0.8, "learned");
        expect (same (d.run (1, true), tones, d.position - 48000), "learning changes no sound while every control rests");
    });

    test ("studio: notices a voice that gets much louder than what was learned", [&]
    {
        Song verseAndHook (busy);
        const auto half = verseAndHook.voice.getNumSamples() / 2;
        verseAndHook.voice.applyGain (0, half, 0.35f);
        verseAndHook.voice.applyGain (half, half, 1.0f);
        Daw d (verseAndHook);
        auto& s = d.p.studio();
        s.learn (true);
        const auto part = half / verseAndHook.rate;
        d.run (part * 0.95, true);
        const auto verse = s.studio();
        s.learn (false);
        expect (verse.learned && std::abs (verse.arrivesAt - s.value (cVoiceAt)) < kMuchLouder - 2, "the same part must not count as louder: " + dB (verse.arrivesAt - s.value (cVoiceAt)));
        d.position = half;
        d.run (part * 0.95, true);
        const auto more = s.studio().arrivesAt - s.value (cVoiceAt);
        note ("9 dB louder is seen as " + dB (more));
        expect (more > kMuchLouder, "the louder part");
    });

    test ("studio: a copy on the beat makes room, and does no ear check", [&]
    {
        Daw d (busy);
        auto& s = d.p.studio();
        s.setValue (cRole, 1); s.setValue (cPress, 90); s.setValue (cReverb, 80);
        expect (same (d.run (1, true), busy, 0), "voice modules stay out of the beat");
        s.setValue (cRoom, 80);
        d.run (6, true);
        expect (s.studio().doing[(size_t) Module::room] < -1, "makes room");
        d.p.startListening();
        expect (d.p.check().step == Step::live && d.p.check().problem.contains ("beat"), "no ear check here");
    });

    //============================================================================== the user's own plug-ins behind the tools
    const auto pump = [] (int ms) { for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < end; juce::Thread::sleep (2)) for (MSG m; PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW (&m); };
    const auto settle = [&] (VocalLensProcessor& p) { for (int i = 0; i < 3000 && ! p.picker().settled(); ++i) pump (10); expect (p.picker().settled(), "it never comes to rest"); };
    const auto seat = [&] (Daw& d, int where, int kind) { auto g = std::make_unique<Guest> (kind); auto* raw = g.get(); d.p.picker().put (where, std::move (g)); settle (d.p); return raw; };
    // Noise with words and pauses: every pitch at once, so a curve can be read from the result
    const auto noise = [] { auto random = std::make_shared<juce::Random> (3); return makeSong (48000, 12, [random] (int, double t) { const auto in = std::fmod (t, 2.0); return (float) (in < 1.7 ? 0.25 * (0.35 + 0.65 * std::abs (std::sin (9 * t))) : 0.0) * (random->nextFloat() * 2 - 1); }, [] (int, double) { return 0.0f; }); }();
    const auto bandsOf = [] (const AudioBuffer<float>& b, int from)
    {
        juce::dsp::FFT fft (12); std::vector<float> x (8192); std::vector<double> sum (2049, 1e-9);
        juce::dsp::WindowingFunction<float> win (4096, juce::dsp::WindowingFunction<float>::hann);
        for (int at = from; at + 4096 <= b.getNumSamples(); at += 2048) { std::fill (x.begin(), x.end(), 0.0f); std::copy_n (b.getReadPointer (0, at), 4096, x.data()); win.multiplyWithWindowingTable (x.data(), 4096); fft.performFrequencyOnlyForwardTransform (x.data()); for (size_t i = 0; i < 2049; ++i) sum[i] += x[i] * x[i]; }
        std::vector<double> out;
        for (double hz = 80; hz < 16000; hz *= 1.5) { double p = 0; for (auto i = (size_t) (hz / 1.22 / 48000 * 4096); i <= (size_t) (hz * 1.22 / 48000 * 4096) + 1; ++i) p += sum[i]; out.push_back (10 * std::log10 (p)); }
        return out;
    };
    const auto tone = [] (VocalLensProcessor& p) { auto& s = p.studio(); s.setValue (cVoiceAt, -20); s.setValue (cLowCut, 110); s.setValue (cBody, -4); s.setValue (cPresence, 3); s.setValue (cAir, 5); };

    test ("plug-ins: the EQ is swapped and the change stays", [&]
    {
        Daw own (noise); tone (own.p); own.run (2, true);
        const auto wanted = bandsOf (own.run (8, true), 0);
        for (const int kind : { 0, 1 })
        {
            Daw d (noise); tone (d.p);
            auto* g = seat (d, seatEq, kind);
            const auto place = d.p.picker().place (seatEq);
            expect (place.state == Place::State::ready && place.holds.size() == (kind == 0 ? 4u : 2u), String (g->getName()) + " holds " + String ((int) place.holds.size()) + " controls. " + place.problem);
            expect (d.p.getLatencySamples() == g->late(), "latency " + String (d.p.getLatencySamples()));
            d.run (2, true);
            const auto got = bandsOf (d.run (8, true), 0);
            double sum = 0, worst = 0;
            for (size_t i = 0; i < got.size(); ++i) { const auto off = std::abs (got[i] - wanted[i]); sum += off * off; worst = juce::jmax (worst, off); }
            note (String (g->getName()) + " " + dB (std::sqrt (sum / (double) got.size())) + ", at worst " + dB (worst));
            expect (std::sqrt (sum / (double) got.size()) < 0.5 && worst < 1.2, "the change is another one");
            d.p.studio().setValue (cBody, 5); const auto moves = g->knobs[kind == 0 ? 1 : 0]->moves.load(); d.run (1, true);
            expect (g->knobs[kind == 0 ? 1 : 0]->moves > moves && g->knobs[kind == 0 ? 1 : 0]->now > 0.55f, "Body turned up does not turn theirs up");
        }
    });

    test ("plug-ins: the EQ follows to other places and steepnesses, or VocalLens does it itself", [&]
    {
        const auto place = [] (VocalLensProcessor& p) { auto& s = p.studio(); s.setValue (cPresenceHz, 1300); s.setValue (cPresenceQ, 2.2f); s.setValue (cCutSlope, 3); };
        const auto only = [] (VocalLensProcessor& p) { auto& s = p.studio(); s.setValue (cVoiceAt, -20); s.setValue (cLowCut, 180); s.setValue (cPresence, 7); };
        Daw own (noise); only (own.p); place (own.p); own.run (2, true);
        const auto wanted = bandsOf (own.run (8, true), 0);
        const auto off = [&] (Daw& d) { d.run (1, true); const auto got = bandsOf (d.run (8, true), 0); double worst = 0; for (size_t i = 0; i < got.size(); ++i) worst = juce::jmax (worst, std::abs (got[i] - wanted[i])); return worst; };
        for (const int kind : { 10, 0 })
        {
            Daw d (noise); only (d.p);
            auto* g = seat (d, seatEq, kind);
            expect (d.p.picker().place (seatEq).state == Place::State::ready, "not learned: " + d.p.picker().place (seatEq).problem);
            d.run (1, true);
            const auto before = g->knobs[2]->now.load();
            place (d.p);
            const auto meanwhile = off (d);
            expect (std::abs (g->knobs[2]->now - 0.5f) < 0.02f, "before it has learned the new place it must rest, not sit at the old one");
            for (int i = 0; i < 130; ++i) { d.p.keepUp(); pump (10); }
            settle (d.p);
            const auto after = off (d);
            note (String (g->getName()) + ": meanwhile " + dB (meanwhile) + ", then " + dB (after) + ", its gain " + String (before, 2) + " to " + String (g->knobs[2]->now.load(), 2));
            expect (meanwhile < 1.2 && after < 1.5, "the change is another one");
            if (kind == 10) expect (g->knobs[2]->now > 0.6f && std::abs (800 * std::pow (10.0f, g->knobs[3]->now.load()) - 1300) < 200 && juce::roundToInt (g->knobs[1]->now * 3) == 3, "it does not follow: " + g->knobs[3]->getText (g->knobs[3]->now, 20) + ", " + g->knobs[1]->getText (g->knobs[1]->now, 20));
            else            expect (std::abs (g->knobs[2]->now - 0.5f) < 0.02f, "its band cannot go there, so it must rest");
            for (int i = 0; i < 130; ++i) { d.p.keepUp(); pump (10); }
            expect (d.p.picker().settled(), "it learns the same place again and again");
        }
    });

    test ("plug-ins: one, two or no compressors hold the voice back as far", [&]
    {
        const auto held = [&] (std::vector<std::pair<int, int>> who, float ride)
        {
            Daw d (noise); d.p.studio().setValue (cVoiceAt, -20); d.p.studio().setValue (cRide, ride); d.p.studio().setValue (cRideBeat, 0);
            for (auto [where, kind] : who) seat (d, where, kind);
            d.run (2, true);
            const auto out = d.run (8, true);
            const auto late = d.p.getLatencySamples();
            // the loudest tenth of 50 ms pieces against the middle ones, before and after
            std::vector<std::pair<double, double>> l;
            for (int at = late; at + 2400 <= out.getNumSamples(); at += 2400) l.push_back ({ juce::Decibels::gainToDecibels ((double) noise.voice.getRMSLevel (0, (int) ((d.position - out.getNumSamples() + at - late) % noise.voice.getNumSamples()), 2400) + 1e-6), juce::Decibels::gainToDecibels ((double) out.getRMSLevel (0, at, 2400) + 1e-6) });
            std::sort (l.begin(), l.end());
            double sum = 0; int n = 0; for (size_t i = l.size() * 85 / 100; i < l.size(); ++i, ++n) sum += l[i].second - l[i].first;
            for (int s : { seatComp1, seatComp2 }) if (d.p.picker().place (s).state != Place::State::own) expect (d.p.picker().place (s).state == Place::State::ready, d.p.picker().place (s).problem);
            return sum / n;
        };
        const auto one = held ({ { seatComp1, 2 } }, 50), other = held ({ { seatComp1, 3 } }, 50), both = held ({ { seatComp1, 2 }, { seatComp2, 3 } }, 50), none = held ({ { seatComp1, 2 } }, 0);
        note ("fast " + dB (one) + ", slow " + dB (other) + ", in a row " + dB (both) + ", at 0% " + dB (none));
        expect (std::abs (none) < 0.05, "at 0% nothing may happen");
        expect (std::abs (one - other) < 1.2 && std::abs (one - both) < 1.2, "the same Ride, and not the same amount");
    });

    test ("plug-ins: everything that is compared waits as long as they do", [&]
    {
        Daw d (busy); seat (d, seatEq, 1); seat (d, seatComp1, 3);
        const auto late = d.p.getLatencySamples();
        expect (late == 364, "latency " + String (late));
        const auto delayed = [&] (const AudioBuffer<float>& out, juce::int64 from) { double off = 0; for (int i = 2000; i < out.getNumSamples(); ++i) off = juce::jmax (off, (double) std::abs (out.getSample (0, i) - busy.voice.getSample (0, (int) (from + i - late)))); return off; };
        d.run (1, true);
        auto from = d.position;
        auto off = delayed (d.run (1, true), from); expect (off < 0.02, "everything at rest is not the same voice: " + String (off, 4));
        d.p.studio().hearAs (Hearing::before); d.run (0.5, true); from = d.position;
        off = delayed (d.run (1, true), from); expect (off < 0.1, "before is not the same voice: " + String (off, 4));
        d.p.studio().hearAs (Hearing::result); d.run (0.5, true); d.bypassed = true; d.run (0.2, true); from = d.position;
        off = delayed (d.run (1, true), from); expect (off < 1e-6, "bypassed it is late by another amount: " + String (off, 6));
    });

    test ("plug-ins: they come, go and break while the song plays", [&]
    {
        Daw d (tones); d.p.studio().setValue (cVoiceAt, -23); d.p.studio().setValue (cRide, 40); d.p.studio().setValue (cBody, 3); d.hurry = true;
        std::array<float, 2> before {};
        float most = 0; int silent = 0;
        const auto play = [&] (int times) { for (int i = 0; i < times; ++i) { const auto x = d.run (0.02, true, 256); most = juce::jmax (most, steepest (x, before)); silent += x.getMagnitude (0, x.getNumSamples()) < 1e-4f; pump (3); } };
        play (50); const auto usual = most; most = 0;
        for (const auto& [where, kind] : std::vector<std::pair<int, int>> { { seatEq, 0 }, { seatComp1, 2 }, { seatEq, 1 }, { seatComp2, 3 }, { seatWarm, 4 } })
        {
            d.p.picker().put (where, std::make_unique<Guest> (kind));
            for (int i = 0; i < 2000 && ! d.p.picker().settled(); ++i) play (1);
            play (20);
        }
        expect (d.p.picker().place (seatWarm).state == Place::State::failed && d.p.picker().place (seatWarm).problem.isNotEmpty(), "a lamp is no saturator");
        for (const int where : { seatComp1, seatEq, seatComp2, seatWarm }) { d.p.picker().choose (where, {}); play (30); }
        expect (d.p.getLatencySamples() == 0, "latency stays behind");
        note ("largest step " + String (most, 4) + ", usual " + String (usual, 4));
        expect (most < usual * 1.6f, "a click");
        auto* g = seat (d, seatEq, 0); g->broken = true;
        const auto x = d.run (1, true, 256); bool whole = true; for (int i = 0; i < x.getNumSamples(); ++i) whole = whole && std::isfinite (x.getSample (0, i));
        expect (whole, "its broken numbers come through");
    });

    test ("plug-ins: somebody clicks through the list faster than anything is learned", [&]
    {
        Daw d (tones); tone (d.p); d.p.studio().setValue (cRide, 60); d.p.studio().setValue (cEss, 50); d.p.studio().setValue (cWarm, 50); d.p.studio().setValue (cReverb, 40); d.hurry = true;
        juce::Random random (11);
        for (int i = 0; i < 90; ++i)
        {
            const auto where = random.nextInt (kSeats);
            if (random.nextInt (4) == 0) d.p.picker().choose (where, {}); else d.p.picker().put (where, std::make_unique<Guest> (random.nextInt (5)));
            if (i % 15 == 7) { juce::MemoryBlock state; d.p.getStateInformation (state); d.p.setStateInformation (state.getData(), (int) state.getSize()); }
            if (i % 30 == 20) d.prepare (i % 60 == 20 ? 44100 : 48000);
            pump (random.nextInt (60)); d.run (0.02, true, 512);
        }
        settle (d.p); d.run (0.5, true);
        { Daw e (tones); e.p.picker().put (seatEq, std::make_unique<Guest> (0)); pump (40); }          // and closed in the middle of it
    });

    const auto shut = [&] (Daw& d) { for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;) if (auto* w = dynamic_cast<juce::DocumentWindow*> (juce::TopLevelWindow::getTopLevelWindow (i))) w->closeButtonPressed(); pump (60); settle (d.p); };
    test ("plug-ins: in its own window the plug-in leads, and VocalLens's dial follows", [&]
    {
        Daw d (noise); auto& s = d.p.studio(); s.setValue (cVoiceAt, -20);
        const auto dial = [&] (Control c, float v) { s.beginMove (c); s.setValue (c, v); s.endMove (c); d.run (0.5, true); pump (40); };
        auto* g = seat (d, seatWarm, 5);
        expect (d.p.picker().place (seatWarm).state == Place::State::ready, "the saturator: " + d.p.picker().place (seatWarm).problem);
        dial (cWarm, 70); const auto deep = g->knobs[0]->now.load();
        dial (cWarm, 30); const auto light = g->knobs[0]->now.load();
        d.run (6, true); const auto usual = lufs (d.run (4, true), 48000);
        expect (deep > light + 0.05f, "Warm does not turn its Drive");

        d.p.picker().openWindow (seatWarm); pump (40);
        g->knobs[0]->setValueNotifyingHost (deep); pump (80); d.run (12, true);
        expect (std::abs (g->knobs[0]->now - deep) < 0.001f, "Drive is put back while its window is open");
        expect (std::abs (s.value (cWarm) - 30) < 0.1f, "the dial moves too early");
        g->knobs[2]->setValueNotifyingHost (0.75f); pump (80); d.run (6, true);      // 12 dB more
        const auto open = lufs (d.run (4, true), 48000);
        note ("12 dB louder in its window: " + dB (open - usual) + " come out");
        expect (std::abs (open - usual) < 3, "a preset that is louder comes out louder");
        g->knobs[2]->setValueNotifyingHost (0.5f); pump (80); shut (d);
        note ("Drive moved to where Warm 70% has it: Warm " + String (s.value (cWarm), 1) + "%");
        expect (std::abs (s.value (cWarm) - 70) < 4, "Warm does not go where Drive was left");
        d.run (6, true); expect (std::abs (g->knobs[0]->now - deep) < 0.03f, "and Drive moves after all");
        s.undoMove(); expect (std::abs (s.value (cWarm) - 30) < 0.1f, "it is not one step to undo");
        d.run (6, true); expect (std::abs (g->knobs[0]->now - light) < 0.01f, "Drive does not go back with it");

        d.p.picker().openWindow (seatWarm); pump (40);          // another tube: the same Drive is dirtier now
        g->knobs[1]->setValueNotifyingHost (1); pump (80); d.run (1, true); shut (d);
        note ("another tube, the same Drive: Warm " + String (s.value (cWarm), 1) + "%, Drive " + String (light, 2) + " -> " + String (g->knobs[0]->now.load(), 2));
        d.run (1, true);
        expect (s.value (cWarm) > 40 && std::abs (g->knobs[0]->now - light) < 0.06f && g->knobs[1]->now > 0.5f, "the tube or the Drive that was chosen is not what stays");

        dial (cWarm, 0); d.p.picker().openWindow (seatWarm); pump (40);
        const auto still = d.run (1, true); g->knobs[0]->setValueNotifyingHost (0.9f); pump (80); d.run (1, true);
        const auto at = d.position; const auto x = d.run (1, true); double moved = 0; for (int i = 0; i < x.getNumSamples(); ++i) moved = juce::jmax (moved, (double) std::abs (x.getSample (0, i) - noise.voice.getSample (0, (int) ((at + i) % noise.voice.getNumSamples()))));
        expect (moved > 0.02, "at 0% nobody hears what is changed in its window");
        shut (d);

        auto* r = seat (d, seatReverb, 6);
        expect (d.p.picker().place (seatReverb).state == Place::State::ready, "the reverb: " + d.p.picker().place (seatReverb).problem);
        dial (cReverbSize, 1.2f); dial (cReverb, 40); const auto decay = r->knobs[0]->now.load();
        d.p.picker().openWindow (seatReverb); pump (40);
        r->knobs[0]->setValueNotifyingHost (decay + 0.2f); r->knobs[1]->setValueNotifyingHost (0.3f); r->knobs[2]->setValueNotifyingHost (0.9f);      // a preset: longer, another colour, and its own mix
        pump (80); d.run (2, true);
        expect (r->knobs[1]->now > 0.99f, "the voice comes twice: its own Mix stays");
        expect (std::abs (r->knobs[0]->now - decay - 0.2f) < 0.001f && r->knobs[2]->now > 0.89f, "the preset does not stay while its window is open");
        shut (d); d.run (1, true);
        note ("a longer room: Size 1.2 -> " + String (s.value (cReverbSize), 2) + " s, Decay " + String (decay + 0.2f, 2) + " -> " + String (r->knobs[0]->now.load(), 2));
        expect (s.value (cReverbSize) > 1.6f && std::abs (r->knobs[0]->now - decay - 0.2f) < 0.05f && r->knobs[2]->now > 0.89f, "the room that was chosen is not the one that stays");
    });

    const auto peak = [] (const AudioBuffer<float>& b) { return 20 * std::log10 (b.getMagnitude (0, b.getNumSamples()) + 1e-9); };
    test ("plug-ins: a trial version that falls silent while it is learned is not made loud", [&]
    {
        double most = -200; int ready = 0;
        for (int first = 5; first < 45; first += 4)             // the silence comes at another moment of the learning each time
        {
            Daw d (noise); auto& s = d.p.studio(); s.setValue (cVoiceAt, -20);
            auto g = std::make_unique<Guest> (5); g->trial = true; g->clock = (juce::int64) first * 48000; auto* raw = g.get();
            d.p.picker().put (seatWarm, std::move (g)); settle (d.p); raw->trial = false;
            ready += d.p.picker().place (seatWarm).state == Place::State::ready;
            for (int v = 0; v <= 100; v += 20) { s.setValue (cWarm, (float) v); most = juce::jmax (most, peak (d.run (0.3, true))); }
        }
        note ("loudest sample " + dB (most) + ", learned " + String (ready) + " times of 10");
        expect (most < -5, "it was measured while it was silent, and turned up"); expect (ready > 7, "it gives up too easily");
    });

    test ("plug-ins: turned down and up again in its own window, nothing bursts", [&]
    {
        Daw d (noise); auto& s = d.p.studio(); s.setValue (cVoiceAt, -20); auto* g = seat (d, seatWarm, 5); s.setValue (cWarm, 30);
        d.run (8, true); const auto usual = peak (d.run (4, true));
        d.p.picker().openWindow (seatWarm); pump (60);
        g->knobs[2]->setValueNotifyingHost (0); pump (80); d.run (4, true);
        const auto held = peak (d.run (1, true));
        while (d.position % 96000 > 20000) d.run (0.05, true, 256);
        g->knobs[2]->setValueNotifyingHost (0.5f);
        const auto back = peak (d.run (1, true, 256));
        note ("usual " + dB (usual) + ", 24 dB down it is held at " + dB (held) + ", and back up it reaches " + dB (back));
        expect (held > usual - 6, "it is not held"); expect (back < usual + 8, "a burst");
        shut (d);
    });

    test ("plug-ins: saved while its window is open, it is learned again", [&]
    {
        Daw d (noise); auto& s = d.p.studio(); s.setValue (cVoiceAt, -20); auto* g = seat (d, seatWarm, 5); s.setValue (cWarm, 30); d.run (1, true);
        const auto learned = [&] { juce::MemoryBlock m; d.p.getStateInformation (m); return juce::JSON::parse (m.toString())["plugins"][0]["learned"]; };
        d.p.picker().openWindow (seatWarm); pump (60);
        expect (! learned()["again"], "nothing was changed");
        g->knobs[2]->setValueNotifyingHost (0.75f); pump (80);
        expect (learned()["again"], "what was learned before its output was turned up counts as true: the project comes back 12 dB louder");
        juce::MemoryBlock settings; d.p.getStateInformation (settings); settings.fromBase64Encoding (String (juce::JSON::parse (settings.toString())["plugins"][0]["settings"].toString()));
        Daw e (noise), before (noise); for (auto* x : { &e, &before }) { x->p.studio().setValue (cVoiceAt, -20); x->p.studio().setValue (cWarm, 30); }
        seat (before, seatWarm, 5); reopen (e.p.picker(), seatWarm, std::make_unique<Guest> (5), settings, learned()); e.prepare (48000); settle (e.p);
        e.run (6, true); before.run (6, true); const auto louder = lufs (e.run (4, true), 48000) - lufs (before.run (4, true), 48000);
        note ("opened again " + dB (louder) + " louder"); expect (std::abs (louder) < 1.5, "opened again it is not as loud as it was");
        shut (d); expect (! learned()["again"], "learned, and still marked");
    });

    test ("plug-ins: what is no control stays when its window is closed, and a big one does not cost the project", [&]
    {
        Daw d (noise); auto* g = seat (d, seatReverb, 6);
        const auto state = [&] { juce::MemoryBlock m; d.p.getStateInformation (m); return m; };
        d.p.picker().openWindow (seatReverb); pump (60); g->extra.append ("room 7", 6); shut (d);
        juce::MemoryBlock kept; kept.fromBase64Encoding (juce::JSON::parse (state().toString())["plugins"][0]["settings"].toString());
        expect (kept.getSize() > 6 && std::memcmp (static_cast<const char*> (kept.getData()) + kept.getSize() - 6, "room 7", 6) == 0, "the room that was loaded is not in the project");
        d.p.studio().setValue (cWarm, 33); d.p.setGain (-7);
        auto large = std::make_unique<Guest> (6); large->extra.setSize (26 << 20, true); d.p.picker().put (seatReverb, std::move (large)); settle (d.p);
        const auto big = state();
        Daw e (noise); e.p.setStateInformation (big.getData(), (int) big.getSize()); settle (e.p);
        note (String (big.getSize() / 1048576.0, 1) + " MB");
        expect (std::abs (e.p.live().gainDb + 7) < 0.01f && std::abs (e.p.studio().value (cWarm) - 33) < 0.1f && e.p.picker().place (seatReverb).name == "Big Hall", "the whole project is lost");
    });

    test ("plug-ins: nothing is exchanged during an export", [&]
    {
        Daw d (noise); auto& s = d.p.studio(); s.setValue (cVoiceAt, -20); s.setValue (cBody, 5); seat (d, seatEq, 10); d.run (1, true); d.p.keepUp();
        s.setValue (cPresenceHz, 1500); s.setValue (cPresence, 4); d.p.keepUp();
        d.hurry = true; d.p.setNonRealtime (true);
        int silent = 0;
        for (const auto end = juce::Time::getMillisecondCounter() + 2500; juce::Time::getMillisecondCounter() < end;)
        {
            while (d.position % 96000 > 70000) d.position += 1000;                      // a voice without a pause
            const auto x = d.run (0.01, true, 480); silent += x.getMagnitude (0, x.getNumSamples()) < 1e-5f;
            d.p.keepUp(); pump (1);
        }
        d.p.setNonRealtime (false);
        note (String (silent * 10) + " ms of silence");
        expect (silent == 0, "a hole in the exported song");
        for (int i = 0; i < 130; ++i) { d.p.keepUp(); pump (10); }
        settle (d.p); expect (d.p.picker().place (seatEq).state == Place::State::ready, "and afterwards it does not follow");
    });

    test ("plug-ins: one that breaks down leaves the voice, and says so", [&]
    {
        Daw d (noise), own (noise); for (auto* x : { &d, &own }) { x->p.studio().setValue (cVoiceAt, -20); x->p.studio().setValue (cBody, 5); }
        auto* g = seat (d, seatEq, 0); d.run (1, true); own.run (1, true);
        g->broken = true; const auto x = d.run (0.5, true), y = own.run (0.5, true);
        expect (x.getMagnitude (12000, 12000) > 0.3f * y.getMagnitude (12000, 12000), "silence");
        const auto off = lufs (d.run (4, true), 48000) - lufs (own.run (4, true), 48000);
        const auto place = d.p.picker().place (seatEq);
        note (dB (off) + " from VocalLens's own: " + place.problem);
        expect (std::abs (off) < 0.5, "VocalLens does not do its work"); expect (place.state == Place::State::failed && place.problem.isNotEmpty(), "nobody is told");
        seat (d, seatEq, 0); expect (d.p.picker().place (seatEq).state == Place::State::ready, "it cannot be chosen again");
    });

    test ("plug-ins: no old tail comes back from a reverb that was off or bypassed", [&]
    {
        for (const bool bypass : { false, true })
        {
            Daw d (busy); auto& s = d.p.studio(); s.setValue (cVoiceAt, -20); s.setValue (cReverb, 60); s.setValue (cReverbSize, 5); s.setValue (cDuck, 0); seat (d, seatReverb, 6);
            d.run (3, true);
            if (bypass) d.bypassed = true; else s.setValue (cSpaceOn, 0);
            d.run (25, false);
            d.bypassed = false; s.setValue (cSpaceOn, 1);
            const auto old = peak (d.run (1, false));
            note ((bypass ? "bypassed " : "off ") + dB (old));
            expect (old < -80, "its old tail");
        }
    });

    test ("plug-ins: a project that says impossible things about one is learned anew", [&]
    {
        const auto made = [] (const String& control, int rows, double trim)
        {
            String r; for (int i = 0; i < rows; ++i) r << (i > 0 ? "," : "") << R"({"at":)" << i * 50 << R"(,"to":[0.5],"share":1,"trim":)" << trim << "}";
            return juce::JSON::parse (R"({"before":[],"trim":0,"parts":[{"control":")" + control + R"(","knobs":[1],"steps":[false],"miss":0,"rows":[)" + r + "]}]}");
        };
        const auto taken = [&] (int where, int kind, const juce::var& learned) { Daw d (busy); reopen (d.p.picker(), where, std::make_unique<Guest> (kind), {}, learned); const bool known = d.p.picker().place (where).state == Place::State::ready; if (! known) { d.p.picker().choose (where, {}); settle (d.p); } return known; };
        expect (taken (seatWide, 7, made ("width", 3, 0)), "a good one is refused");
        expect (! taken (seatWide, 7, made ("width", 1, 0)), "one row, and the audio thread reads the second");
        expect (! taken (seatWide, 7, made ("width", 3, 172)), "172 dB louder");
        expect (! taken (seatEq, 0, made ("width", 3, 0)), "Width in the EQ's place");
    });

    test ("plug-ins: a widener opens the voice as far as Width says, and only when it can", [&]
    {
        auto centre = busySong (48000);                          // a voice in the middle, without held tones: how wide late copies make those hangs on the note
        const auto sung = Bench::singing (48000, -20); const int from = 24000, long_ = sung.getNumSamples() - from;
        for (int c = 0; c < 2; ++c) for (int at = 0; at < centre.voice.getNumSamples(); at += long_) centre.voice.copyFrom (c, at, sung, 0, from, juce::jmin (long_, centre.voice.getNumSamples() - at));
        Daw d (centre), own (centre);
        const auto turn = [&] (float v) { for (auto* x : { &d, &own }) { auto& s = x->p.studio(); s.beginMove (cWidth); s.setValue (cWidth, v); s.endMove (cWidth); x->run (1.5, true); } pump (40); };
        for (auto* x : { &d, &own }) x->p.studio().setValue (cVoiceAt, -20);
        const auto widthOf = [] (const AudioBuffer<float>& b) { double m = 1e-20, s = 0; for (int i = 0; i < b.getNumSamples(); ++i) { m += juce::square ((double) b.getSample (0, i) + b.getSample (1, i)); s += juce::square ((double) b.getSample (0, i) - b.getSample (1, i)); } return std::sqrt (s / (m + s)); };
        auto* g = seat (d, seatWide, 7);
        expect (d.p.picker().place (seatWide).state == Place::State::ready, "the widener: " + d.p.picker().place (seatWide).problem);
        for (const auto v : { 30.0f, 60.0f, 100.0f })
        {
            turn (v);
            const auto a = d.run (4, true), b = own.run (4, true);
            const auto x = widthOf (a), y = widthOf (b), louder = lufs (a, 48000) - lufs (b, 48000);
            note (String (v, 0) + "%: width " + String (x, 2) + " and VocalLens's own " + String (y, 2) + ", " + dB (louder));
            expect (std::abs (x - y) < 0.1, "not the same width"); expect (std::abs (louder) < 1.0, "not as loud");
            pump (40); const auto l = d.p.studio().studio();
            expect (std::abs (l.wide[(size_t) Module::wide] - x) < 0.08f && l.wide[(size_t) Module::room] < l.wide[(size_t) Module::wide] - 0.05f && std::abs (l.doing[(size_t) Module::wide] - 20 * std::log10 (x / std::sqrt (1 - x * x))) < 1.5, "the picture does not show who opened it: " + String (l.wide[(size_t) Module::room], 2) + " to " + String (l.wide[(size_t) Module::wide], 2) + ", " + dB (l.doing[(size_t) Module::wide]));
        }
        const auto spread = g->knobs[1]->now.load();
        turn (0); const auto rests = widthOf (d.run (4, true)), came = widthOf (own.run (4, true)); note ("at 0% " + String (rests, 3) + ", as it came " + String (came, 3)); expect (std::abs (rests - came) < 0.02, "0% is not the voice as it came");
        turn (-100); expect (widthOf (d.run (2, true)) < 1e-4, "folding together is lost");
        d.p.picker().openWindow (seatWide); pump (40); g->knobs[1]->setValueNotifyingHost (spread * 0.7f); pump (80); d.run (1, true); shut (d);
        note ("Spread turned in its window: Width " + String (d.p.studio().value (cWidth), 0) + "%"); expect (d.p.studio().value (cWidth) > 20 && d.p.studio().value (cWidth) < 95, "Width does not follow");
        juce::MemoryBlock state; d.p.getStateInformation (state);
        expect (juce::JSON::parse (state.toString())["plugins"][0]["seat"].toString() == "6", "saved in another place: " + juce::JSON::toString (juce::JSON::parse (state.toString())["plugins"][0]["seat"]));
        auto* two = seat (d, seatWide, 9);                      // no control for the width: Width says how much of it is heard
        expect (d.p.picker().place (seatWide).state == Place::State::ready && d.p.picker().place (seatWide).holds.size() == 1, "the doubler: " + d.p.picker().place (seatWide).problem);
        for (const auto v : { 100.0f, 20.0f, 50.0f })
        {
            own.position = d.position; turn (v); const auto a = d.run (4, true), b = own.run (4, true);
            note ("two voices at " + String (v, 0) + "%: " + String (widthOf (a), 2) + " and " + String (widthOf (b), 2) + ", " + dB (lufs (a, 48000) - lufs (b, 48000)));
            expect (std::abs (widthOf (a) - widthOf (b)) < 0.08 && std::abs (lufs (a, 48000) - lufs (b, 48000)) < 1.2, "not the same change");
        }
        d.p.picker().openWindow (seatWide); pump (40); two->knobs[0]->setValueNotifyingHost (0.12f); pump (80); d.run (1, true); shut (d);
        note ("fewer voices in its window: Width " + String (d.p.studio().value (cWidth), 0) + "%");
        expect (std::abs (two->knobs[0]->now - 0.12f) < 0.001f && std::abs (d.p.studio().value (cWidth) - 50) > 2, "what was chosen in its window does not stay");
        seat (d, seatWide, 8);
        expect (d.p.picker().place (seatWide).state == Place::State::failed && d.p.picker().place (seatWide).problem.contains ("stereo already"), "one that only scales the sides cannot open a voice in the middle");
    });

    test ("plug-ins: a preset brings the whole chain, and undo the one before", [&]
    {
        Board::presetFolderForTests = juce::File::createTempFile ("presets");
        Daw d (busy); auto& s = d.p.studio(); tone (d.p); s.setValue (cWarm, 40);
        const auto built = (int) s.presets().size();
        s.savePreset ("Bare");
        seat (d, seatWarm, 5); seat (d, seatReverb, 6);
        const auto chain = [&] { juce::MemoryBlock state; d.p.getStateInformation (state); return juce::JSON::toString (juce::JSON::parse (state.toString())["plugins"], true); };
        const auto with = chain();
        s.savePreset ("Whole");
        expect (s.presets()[(size_t) built + 1].says.contains ("Tube Thing") && s.presets()[(size_t) built + 1].says.contains ("Big Hall"), "the list does not name them: " + s.presets()[(size_t) built + 1].says);
        s.loadPreset (0); settle (d.p);
        expect (d.p.picker().place (seatWarm).name == "Tube Thing" && chain() == with, "a preset that comes with VocalLens takes the plug-ins away");
        s.loadPreset (built); settle (d.p);
        expect (d.p.picker().place (seatWarm).state == Place::State::own && std::abs (s.value (cWarm) - 40) < 0.1f, "a preset without plug-ins leaves them there");
        s.undoMove(); settle (d.p); expect (chain() == with, "undo does not bring them back");
        s.redoMove(); settle (d.p); expect (d.p.picker().place (seatWarm).state == Place::State::own, "redo");
        s.setValue (cWarm, 5); s.loadPreset (built + 1); settle (d.p);
        expect (chain() == with && std::abs (s.value (cWarm) - 40) < 0.1f, "the whole chain does not come back");
        auto old = Board::presetFolder().getChildFile ("Whole.json"); auto v = juce::JSON::parse (old.loadFileAsString()); v.getDynamicObject()->removeProperty ("plugins"); old.replaceWithText (juce::JSON::toString (v));
        s.loadPreset (built + 1); settle (d.p); expect (chain() == with, "a preset from before takes them away");
        Board::presetFolder().deleteRecursively(); Board::presetFolderForTests = juce::File();
    });

    test ("plug-ins: the project keeps them, even where they are not installed", [&]
    {
        Daw d (busy); tone (d.p); d.p.studio().setValue (cRide, 50);
        auto* g = seat (d, seatEq, 1); seat (d, seatComp1, 2);
        juce::ignoreUnused (g);
        juce::MemoryBlock state; d.p.getStateInformation (state);
        Daw e (busy); e.p.setStateInformation (state.getData(), (int) state.getSize()); settle (e.p);
        const auto p = e.p.picker().place (seatEq);
        expect (p.state == Place::State::missing && p.name == "Old EQ" && p.problem.isNotEmpty() && e.p.getLatencySamples() == 0, "a missing one is not named");
        Daw own (busy); tone (own.p); own.p.studio().setValue (cRide, 50); own.run (1, true, 512); e.run (1, true, 512);
        const auto x = own.run (2, true, 512), y = e.run (2, true, 512); bool equal = true; for (int i = 0; i < x.getNumSamples(); ++i) equal = equal && std::abs (x.getSample (0, i) - y.getSample (0, i)) < 1e-6f;
        expect (equal, "VocalLens does not do its work meanwhile");
        juce::MemoryBlock again; e.p.getStateInformation (again);
        const auto a = juce::JSON::parse (state.toString())["plugins"], b = juce::JSON::parse (again.toString())["plugins"];
        expect (a.size() == 2 && juce::JSON::toString (a) == juce::JSON::toString (b), "its settings and what was learned are lost on a computer without it");
        note (String ((int) state.getSize() / 1024) + " KB");
        juce::Random random (5);                                // and a project that is damaged anywhere
        const auto text = state.toString();
        for (int i = 0; i < 60; ++i)
        {
            auto bad = text.substring (0, i % 3 == 0 ? random.nextInt (text.length()) : text.length());
            if (i % 3 != 0) { const auto at = text.indexOf ("\"plugins\"") + random.nextInt (juce::jmax (1, text.length() - text.indexOf ("\"plugins\""))); bad = bad.replaceSection (at, 1 + random.nextInt (4), i % 3 == 1 ? "9" : "\""); }
            e.p.setStateInformation (bad.toRawUTF8(), (int) bad.getNumBytesAsUTF8());
        }
        settle (e.p); e.run (0.2, true);
        const String old = "{\"format\":\"vocallens-plugin\",\"version\":2}";
        d.p.setStateInformation (old.toRawUTF8(), (int) old.getNumBytesAsUTF8()); settle (d.p);
        expect (d.p.picker().place (seatEq).state == Place::State::own && d.p.getLatencySamples() == 0, "an older project keeps the plug-ins of the one before");
    });

    test ("the audio thread never asked for memory", [&]
    {
        const auto times = forbidden.load();
        expect (times == 0, String (times) + " times");
        onAudioThread = true;                                   // and would it have been noticed?
        { const juce::HeapBlock<char> a (1000), b (1000, true); operator delete (operator new (1000)); }
        onAudioThread = false;
        expect (watched && forbidden - times == 6, "the counter counts " + String (forbidden - times) + " of 6");
    });

    test ("cost per block", [&]
    {
        const auto cost = [&] (Daw& d, bool plays, int block)
        {
            AudioBuffer<float> b (4, block);
            juce::MidiBuffer midi;
            std::vector<double> times;
            d.transport.playing = plays;
            for (int i = 0; i < 3000; ++i)
            {
                for (int c = 0; c < 4; ++c)
                    if (plays) b.copyFrom (c, 0, c < 2 ? busy.voice : busy.beat, c % 2, i * block % (busy.voice.getNumSamples() - block), block); else b.clear();
                const auto start = juce::Time::getHighResolutionTicks();
                d.p.processBlock (b, midi);
                times.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start) * 1e6);
                if (i % 100 == 0) juce::Thread::sleep (2);
            }
            std::sort (times.begin(), times.end());
            return times[times.size() / 2];
        };
        for (const int block : { 64, 512 })
        {
            Daw d (busy);
            const auto limit = block / 48000.0 * 1e6;
            const auto passing = cost (d, true, block);
            d.p.setGain (3);
            const auto gain = cost (d, true, block);
            d.p.startListening();
            const auto listening = cost (d, true, block);
            d.run (40, true);
            d.run (0.1, false);
            d.p.finishListening();
            d.p.setPlaying (true);
            const auto checkCost = cost (d, false, block);
            note (String (block) + " samples: passing " + String (passing, 1) + ", gain " + String (gain, 1) + ", listening " + String (listening, 1) + ", check "
                  + String (checkCost, 1) + " of " + String (limit, 0) + " us");
            expect (d.p.check().step == Step::set && juce::jmax (passing, gain, listening, checkCost) < 0.05 * limit, "more than 5% of the time there is");
        }
        ToneMeter tone;
        tone.prepare (48000, true);
        const float* v[] { busy.voice.getReadPointer (0), busy.voice.getReadPointer (1) };
        const float* b[] { busy.beat.getReadPointer (0), busy.beat.getReadPointer (1) };
        const auto shareOf = [] (auto&& work)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            work();
            return (juce::Time::getMillisecondCounterHiRes() - start) / 20000 * 100;
        };
        LiveMeter meter;
        meter.prepare (48000);
        const auto share = shareOf ([&] { meter.add (v, b, 48000 * 20); }), tones20 = shareOf ([&] { tone.add (v, b, 48000 * 20); });
        const auto start = juce::Time::getMillisecondCounterHiRes();
        findFaults (v[0], v[1], b[0], 48000 * 30, 48000);
        note ("judging the faults of 30 s " + String (juce::Time::getMillisecondCounterHiRes() - start, 0) + " ms every 10 s");
        note ("meters " + String (share, 2) + "% of one core on the helper thread, " + String (tones20, 2) + "% of it the spectrum");
        expect (share < 5, "the meters cost too much");
    });

    test ("two copies: only the check that was started last is heard", [&]
    {
        Daw a (tones), b (tones);
        toSet (a); toSet (b);
        a.p.setPlaying (true);
        expect (peakDb (a.run (0.5, false)) > -40, "the first");
        b.p.setPlaying (true);
        expect (peakDb (b.run (0.5, false)) > -40, "the second");
        a.run (0.1, false);
        expect (a.run (0.5, false).getMagnitude (0, 24000) == 0.0f && ! a.p.check().playing && b.p.check().playing, "the first stops for the second");
    });

    //---------------------------------------------------------- no wiring: one copy on the voice, one on the beat
    const Song beatTrack { busy.rate, busy.beat, busy.voice };
    // Runs several copies as a host does: every block, each copy in turn. Returns what the first one plays
    const auto together = [] (const std::vector<Daw*>& all, double seconds, int block, bool turned = false, juce::Random* random = nullptr)
    {
        const auto rate = all[0]->song.rate; const auto total = (int) (seconds * rate);
        AudioBuffer<float> out (2, total);
        for (auto* d : all) d->hurry = true;
        for (int at = 0, sinceRest = 0; at < total;)
        {
            const auto n = juce::jmin (total - at, random != nullptr ? 1 + random->nextInt (block) : block);
            for (size_t i = 0; i < all.size(); ++i)
            {
                const auto k = turned ? all.size() - 1 - i : i;
                const auto x = all[k]->run ((n + 0.5) / rate, true, n);
                if (k == 0) for (int c = 0; c < 2; ++c) out.copyFrom (c, at, x, c, 0, n);
            }
            at += n;
            if ((sinceRest += n) > rate / 2) { for (auto* d : all) d->rest(); sinceRest = 0; }
        }
        for (auto* d : all) d->hurry = false;
        juce::Thread::sleep (60);
        return out;
    };
    const auto hearsBeat = [&] (VocalLensProcessor& p)          // the settings of rule 1
    {
        auto& s = p.studio();
        s.setValue (cVoiceAt, (float) lufs (busy.voice, 48000)); s.setValue (cBeatAt, (float) lufs (busy.beat, 48000));
        s.setValue (cRoom, 80); s.setValue (cRide, 80); s.setValue (cRideBeat, 100);
    };
    const auto thirds = [] (const AudioBuffer<float>& b, int from)      // dB of every third-octave band from 100 Hz to 12.5 kHz
    {
        constexpr int order = 13, size = 1 << order;
        juce::dsp::FFT fft (order); juce::dsp::WindowingFunction<float> window (size, juce::dsp::WindowingFunction<float>::hann, false);
        std::vector<double> power (22, 0); std::vector<float> x ((size_t) size * 2);
        for (int at = from; at + size <= b.getNumSamples(); at += size / 2)
        {
            std::fill (x.begin(), x.end(), 0.0f); std::copy_n (b.getReadPointer (0, at), size, x.data());
            window.multiplyWithWindowingTable (x.data(), size); fft.performFrequencyOnlyForwardTransform (x.data());
            for (int k = 1; k < size / 2; ++k) if (const auto band = juce::roundToInt (3 * std::log2 (k * 48000.0 / size / 100)); band >= 0 && band < 22) power[(size_t) band] += juce::square ((double) x[(size_t) k]);
        }
        for (auto& p : power) p = 10 * std::log10 (p + 1e-20);
        return power;
    };

    test ("no wiring: the same result as with the side-chain", [&]
    {
        const auto cabled = [&] { Daw d (busy); hearsBeat (d.p); return together ({ &d }, 40, 512); }();
        for (const bool turned : { false, true })
        {
            Daw voice (busy, false), beat (beatTrack, false);
            hearsBeat (voice.p); beat.p.studio().setValue (cRole, 1);
            const auto out = together ({ &voice, &beat }, 40, 512, turned);
            expect (voice.p.live().beatByCopy, "the copy on the beat is not found");
            const auto a = thirds (cabled, 48000), b = thirds (out, 48000);
            double worst = 0; for (size_t i = 0; i < a.size(); ++i) worst = juce::jmax (worst, std::abs (a[i] - b[i]));
            const auto loud = lufs (out, 48000, 48000) - lufs (cabled, 48000, 48000);
            note (String (turned ? "beat first" : "voice first") + ": loudness " + dB (loud) + ", worst third octave " + dB (worst));
            expect (std::abs (loud) < 0.3 && worst < 0.5, "too far from the side-chain");
        }
        Daw alone (busy, false); hearsBeat (alone.p);           // and it does matter: without any beat the result is another one
        const auto a = thirds (cabled, 48000), b = thirds (together ({ &alone }, 40, 512), 48000);
        double most = 0; for (size_t i = 0; i < a.size(); ++i) most = juce::jmax (most, std::abs (a[i] - b[i]));
        note ("without a beat " + dB (most)); expect (most > 1, "this test could not tell a beat from none");
    });

    test ("no wiring: the beat is late by one fixed amount", [&]
    {
        juce::Random r (17); int wrong = 0, missing = 0, unsaid = 0; juce::int64 heard = 0;
        for (int round = 0; round < 24; ++round)
        {
            auto wires = std::make_unique<Wires>(); auto& w = (*wires)[3]; w.taken = true; w.open (48000);
            WireListener listener; const int largest = round % 3 == 0 ? 64 : round % 3 == 1 ? 1024 : 4096; listener.lag = 2 * juce::jmax (512, largest);
            const bool knows = round % 4 != 3;                  // every fourth host does not say where the song is
            int late = knows ? listener.lag : -1;               // where the host names no place, the first block sets the amount. It must stay all the same
            std::vector<float> all; juce::int64 place = r.nextInt (480000), begins = 0; bool plays = true, wasPlaying = false;
            for (int turn = 0; turn < 1200; ++turn)
            {
                if (r.nextInt (60) == 0) plays = ! plays;
                if (r.nextInt (50) == 0) place = r.nextInt (4800000);                       // a loop, or a click in the playlist
                const auto n = 1 + r.nextInt (largest); const auto at = (juce::int64) all.size();
                if (plays && ! wasPlaying) begins = at;
                wasPlaying = plays;
                for (int i = 0; i < n; ++i) all.push_back (plays ? r.nextFloat() - 0.5f : 0.0f);
                const auto in = [&] { for (int k = 0; k < n;) { const auto m = juce::jmin (n - k, 1 + r.nextInt (n)); const float* x[] { all.data() + at + k, all.data() + at + k }; w.write (x, m, plays && knows ? place + k : kNowhere, 1); k += m; } };
                std::vector<float> left ((size_t) n), right ((size_t) n);
                const auto out = [&] { for (int k = 0; k < n;) { const auto m = juce::jmin (n - k, 256); float* x[] { left.data() + k, right.data() + k }; missing += ! listener.read (*wires, nullptr, 1, 48000, plays && knows ? place + k : kNowhere, x, m); k += m; } };
                if (r.nextBool()) { in(); out(); } else { out(); in(); }
                const auto fits = [&] (int by) { for (int i = 0; i < n; ++i) if (at + i < by || ! juce::exactlyEqual (left[(size_t) i], all[(size_t) (at + i - by)])) return false; return true; };
                if (late < 0 && turn > 8 && plays && n > 4 && at > 2 * listener.lag && ! juce::exactlyEqual (left[0], 0.0f))
                {
                    for (int by = listener.lag - largest; by <= listener.lag + largest && late < 0; ++by) if (fits (by)) late = by;
                    expect (late >= 0, "a host without a place: the beat is not found again"); if (late < 0) late = 0;
                }
                if (late >= 0) for (int i = 0; i < n; ++i)
                {
                    const auto from = at + i - late; const auto should = from < 0 ? 0.0f : all[(size_t) from];
                    // after a start, what sounded before it may be left out
                    const bool no = turn > 8 && ! juce::exactlyEqual (left[(size_t) i], should) && ! (from < begins && juce::exactlyEqual (left[(size_t) i], 0.0f));     (knows ? wrong : unsaid) += no; heard += should != 0.0f;
                }
                if (plays) place += n;
            }
        }
        note (String (heard) + " samples in 24 hosts, " + String (wrong) + " not at their place, " + String (unsaid) + " where the host names no place");
        expect (wrong + unsaid == 0 && heard > 1000000, "the beat moves"); expect (missing < 24 * 200, "the copy is lost " + String (missing) + " times");
    });

    test ("no wiring: the voice in the second input is no beat, a real side-chain wins", [&]
    {
        const Song twice { busy.rate, busy.voice, busy.voice }, other { busy.rate, tones.voice, busy.voice };
        const auto withCopy = [&] (const Song& s, bool second, const Song* copy)
        {
            Daw voice (s, second); hearsBeat (voice.p);
            std::unique_ptr<Daw> beat; std::vector<Daw*> all { &voice };
            if (copy != nullptr) { beat = std::make_unique<Daw> (*copy, false); beat->p.studio().setValue (cRole, 1); all.push_back (beat.get()); }
            for (auto* x : all) x->run (0.2, false, 512);       // a DAW runs its plug-ins before the song starts
            auto out = together (all, 12, 512);
            return std::pair { std::move (out), voice.p.live().beatByCopy };
        };
        const auto equal = [] (const AudioBuffer<float>& a, const AudioBuffer<float>& b) { return std::memcmp (a.getReadPointer (0), b.getReadPointer (0), sizeof (float) * (size_t) a.getNumSamples()) == 0; };
        const auto [wrongCable, a] = withCopy (twice, true, &beatTrack); const auto [noCable, b] = withCopy (busy, false, &beatTrack);
        expect (a && b && equal (wrongCable, noCable), "the voice in the second input is taken for a beat");
        const auto [cable, c] = withCopy (busy, true, nullptr); const auto [both, d] = withCopy (busy, true, &other);
        expect (! c && ! d && equal (cable, both), "a copy is heard beside the side-chain");
    });

    test ("no wiring: exporting twice gives the same file", [&]
    {
        Daw voice (busy, false), beat (beatTrack, false);
        hearsBeat (voice.p); beat.p.studio().setValue (cRole, 1);
        const auto once = [&] (bool turned, juce::Random* random)
        {
            for (auto* d : { &voice, &beat }) { d->p.setNonRealtime (true); d->p.prepareToPlay (48000, 4096); d->position = 0; }
            auto out = together ({ &voice, &beat }, 15, 512, turned, random);
            for (auto* d : { &voice, &beat }) d->p.setNonRealtime (false);
            return out;
        };
        const auto equal = [] (const AudioBuffer<float>& a, const AudioBuffer<float>& b) { for (int c = 0; c < 2; ++c) if (std::memcmp (a.getReadPointer (c), b.getReadPointer (c), sizeof (float) * (size_t) a.getNumSamples()) != 0) return false; return true; };
        const auto first = once (false, nullptr);
        together ({ &voice, &beat }, 3.3, 700);                 // listened to in between
        juce::Random r (2);
        expect (equal (first, once (false, nullptr)), "the second export");
        expect (equal (first, once (true, nullptr)), "the copies in the other order");
        expect (equal (first, once (false, &r)), "blocks of other sizes");
    });

    test ("no wiring: copies come, go, change sides and are bypassed while the song plays", [&]
    {
        Daw voice (busy, false), beat (beatTrack, false);
        hearsBeat (voice.p); beat.p.studio().setValue (cRole, 1);
        std::atomic<bool> stop { false }; std::atomic<int> bad { 0 }, blocks { 0 };
        std::thread audio ([&]                                  // counts what it asks for as every other run does
        {
            while (! stop)
            {
                const auto x = together ({ &voice, &beat }, 0.05, 256);
                for (int i = 0; i < x.getNumSamples(); ++i) bad += ! std::isfinite (x.getSample (0, i)) || std::abs (x.getSample (0, i)) > 4;
                ++blocks;
            }
        });
        std::thread second ([&]                                 // hosts run tracks on several threads
        {
            for (int i = 0; ! stop; ++i) { Daw more (beatTrack, false, 2, i + 9); more.hurry = true; more.p.studio().setValue (cRole, (float) (i % 2)); more.bypassed = i % 3 == 2; more.run (0.2, true, 128); }
        });
        for (int i = 0; i < 40; ++i)
        {
            juce::Thread::sleep (70);
            if (i % 4 == 1) beat.p.studio().setValue (cRole, 0);
            if (i % 4 == 3) beat.p.studio().setValue (cRole, 1);
        }
        stop = true; audio.join(); second.join();
        together ({ &voice, &beat }, 1, 256);
        expect (bad == 0 && blocks > 10, String (bad) + " broken samples"); expect (voice.p.live().beatByCopy, "the copy is not found again");
        beat.bypassed = true; together ({ &voice, &beat }, 1, 256); expect (! voice.p.live().beatByCopy, "a bypassed copy still counts");
        note (String (blocks) + " rounds");
    });

    test ("the level: Match puts the voice where it is wanted, Undo brings it back, and typed faders count", [&]
    {
        Daw d (busy); hearsBeat (d.p);
        together ({ &d }, 12, 512);
        const auto was = d.p.live();
        expect (was.overKnown && ! was.wantedDb && ! was.matched, "at the start");
        d.p.match (true); expect (std::abs (d.p.live().gainDb) < 1e-6f, "it moves the voice although nobody said where to");
        d.p.setGain (1.5f); d.p.want (-2.5f); d.p.match (true);
        auto now = d.p.live();
        note ("voice " + dB (was.voiceOverBeatDb) + " over the beat, wanted -2.50 dB, now " + dB (now.voiceOverBeatDb));
        expect (std::abs (now.voiceOverBeatDb + 2.5f) < 0.02f && now.matched, "not where it is wanted");
        d.run (4, true);
        expect (std::abs (d.p.live().voiceOverBeatDb + 2.5f) < 1.5f, "and it does not stay there");
        d.p.want (-4); d.p.match (true); d.p.match (false);
        expect (std::abs (d.p.live().gainDb - 1.5f) < 0.01f && ! d.p.live().matched, "Undo goes back to where the hand had it: " + dB (d.p.live().gainDb));
        const auto plain = d.p.live().voiceOverBeatDb;
        d.p.setFaders (-3.0f, {}); expect (std::abs (d.p.live().voiceOverBeatDb - plain + 3) < 0.02f, "the voice's fader");
        d.p.setFaders (-3.0f, -8.0f); expect (std::abs (d.p.live().voiceOverBeatDb - plain + 3) < 0.02f, "a second input comes after the beat's fader");
        juce::MemoryBlock state; d.p.getStateInformation (state);
        Daw e (busy); e.p.setStateInformation (state.getData(), (int) state.getSize());
        const auto back = e.p.live();
        expect (back.wantedDb && std::abs (*back.wantedDb + 4) < 0.01f && back.voiceFader && std::abs (*back.voiceFader + 3) < 0.01f && back.beatFader && std::abs (*back.beatFader + 8) < 0.01f && ! back.matched, "the project forgets them");
        d.p.want (24); d.p.setFaders (-60.0f, {}); d.p.match (true);
        expect (std::abs (d.p.live().gainDb - 24) < 0.01f && d.p.check().problem.isNotEmpty(), "out of reach, and nobody says so");

        Daw voice (busy, false), beat (beatTrack, false);       // the beat from the other copy: only once its fader is known
        hearsBeat (voice.p); beat.p.studio().setValue (cRole, 1);
        together ({ &voice, &beat }, 12, 512);
        expect (voice.p.live().beatByCopy && ! voice.p.live().overKnown, "a level before the fader must not be shown");
        voice.p.setFaders ({}, 0.0f); const auto level = voice.p.live(); voice.p.setFaders (-2.0f, -6.0f); const auto moved = voice.p.live();
        note ("by the copy " + dB (level.voiceOverBeatDb));
        expect (level.overKnown && std::abs (level.voiceOverBeatDb - was.voiceOverBeatDb) < 0.5f && std::abs (moved.voiceOverBeatDb - level.voiceOverBeatDb - 4) < 0.3f, "the two faders: " + dB (level.voiceOverBeatDb) + " and " + dB (moved.voiceOverBeatDb));
    });

    test ("ten copies at once", [&]
    {
        std::vector<std::unique_ptr<Daw>> all;
        for (int i = 0; i < 10; ++i) all.push_back (std::make_unique<Daw> (tones, true, 2, i + 1));
        for (int i = 0; i < 10; ++i) all[(size_t) i]->p.setGain ((float) i);
        for (auto& d : all) d->hurry = true;
        for (int i = 0; i < 14 * 20; ++i)
        {
            for (auto& d : all) d->run (0.05, true, 512);
            for (auto& d : all) d->rest();                      // as in a DAW: no copy waits long for its next block
        }
        juce::Thread::sleep (100);
        double over = 0;
        for (int i = 0; i < 10; ++i)
        {
            const auto l = all[(size_t) i]->p.live();
            if (i == 0) over = l.voiceOverBeatDb;
            expect (l.overKnown && std::abs (l.voiceOverBeatDb - over - i) < 0.1, "copy " + String (i) + " measures " + dB (l.voiceOverBeatDb, 3) + (l.overKnown ? "" : " and does not know it") + (l.beatByCopy ? ", by a copy" : "") + ", the first one " + dB (over, 3));
        }
        all.erase (all.begin() + 2, all.begin() + 5);
        for (auto& d : all) d->run (0.2, true, 512);
    });

    std::cout << (failures == 0 ? "All engine tests passed" : String (failures) + " engine tests FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
