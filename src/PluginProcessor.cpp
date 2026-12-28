#include "PluginProcessor.h"
#include "engine/ReferenceFile.h"

using namespace vl;
using juce::ScopedLock;

namespace
{
constexpr float  kMostGain = 24.0f;
constexpr double kGlide = 0.015;                                // seconds. Gains never jump
constexpr int    kPiece = 512;                                  // a block is worked through in pieces of at most this
constexpr float  kSoundHere = 0.001f;                           // -60 dBFS: under it the input counts as silent
constexpr int    kLongAgo = 1 << 30;
const std::array<float, kPiece> kNothing {};
juce::String stopsAt (float to)                                 // empty: the level reaches it
{
    return std::abs (to) <= kMostGain + 0.05f ? juce::String()
         : "The level here stops at " + juce::String (to > 0 ? "+24" : "-24") + " dB, and this is " + juce::String (std::abs (to) - kMostGain, 1)
           + " dB more. Turn the voice " + (to > 0 ? "up" : "down") + " by that much before it gets here.";
}
constexpr auto kOnTheBeat = "This copy sits on the beat. Do the ear check in the copy on your voice.";
constexpr auto kBeforeFader = "The copy on the beat's track hears it before that track's fader, so the check would be wrong by that much. For the check, send the beat to the second input.";
}

struct VocalLensProcessor::Loader : juce::Thread
{
    Loader (VocalLensProcessor& p, juce::File f, int n) : Thread ("VocalLens reference"), owner (p), file (std::move (f)), number (n) { startThread(); }
    ~Loader() override { stopThread (-1); }

    void run() override
    {
        auto found = readReference (file, [this] { return threadShouldExit(); });
        const ScopedLock sl (owner.lock);
        if (number != owner.loadNumber) return;                 // another song, or another project, came in the meantime
        if (found.loaded) owner.song = std::move (found);
        else              owner.song.problem = found.problem;   // the song that was there stays
        owner.song.busy = false;
    }

    VocalLensProcessor& owner;
    const juce::File file;
    const int number;
};

//==============================================================================
VocalLensProcessor::VocalLensProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Voice",  juce::AudioChannelSet::stereo(), true)
          .withInput  ("Beat",   juce::AudioChannelSet::stereo(), true)      // on from the start: FL Studio skips inputs that a plug-in calls inactive (its manual, "Process inactive inputs")
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    addParameter (level = new juce::AudioParameterFloat ({ "level", 1 }, "Voice level", { -kMostGain, kMostGain }, 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); })));
    cast.dial = [this] (Control c) { return board.value (c); };
    cast.turn = [this] (Control c, float v) { board.beginMove (c); board.setValue (c, v); board.endMove (c); };
    board.guests = [this] { return cast.toVar(); };
    board.bring = [this] (const juce::var& v) { cast.fromVar (v); };
    for (auto& w : helper->wires) if (wire == nullptr && ! w.taken.exchange (true)) wire = &w;
    helper->addTimeSliceClient (this);
}

VocalLensProcessor::~VocalLensProcessor()
{
    helper->removeTimeSliceClient (this);
    loader.reset();
    if (wire != nullptr) wire->close();
}

bool VocalLensProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto fits = [] (const juce::AudioChannelSet& s) { return s == juce::AudioChannelSet::mono() || s == juce::AudioChannelSet::stereo(); };
    const auto main = l.getMainOutputChannelSet();
    if (! fits (main) || l.getMainInputChannelSet() != main) return false;      // the input too: FL Studio may ask for a voice with no channels
    return l.inputBuses.size() < 2 || l.inputBuses[1].isDisabled() || fits (l.inputBuses[1]);
}

double VocalLensProcessor::getTailLengthSeconds() const
{
    // During a check there is sound without input. Without this, "Smart disable" in FL Studio may switch the plug-in off in the middle of it
    return checking ? std::numeric_limits<double>::infinity() : Chain::tailSeconds (board.read());
}

void VocalLensProcessor::prepareToPlay (double sampleRate, int largestBlock)
{
    const ScopedLock sl (lock);
    if (sampleRate > 0 && ! juce::exactlyEqual (rate.load(), sampleRate))
    {
        const auto twoSeconds = (int) (2 * sampleRate);
        queue.setSize (6, twoSeconds + 1);
        fifo.setTotalSize (twoSeconds + 1);
        meter.prepare (sampleRate);
        board.prepare (sampleRate);
        chain.prepare (sampleRate);
        rate = sampleRate;                                      // a check at the old rate is stopped by useTimeSlice(), and is silent until then
    }
    chain.reset();
    cast.prepare (rate.load());
    if (wire != nullptr) wire->open (rate.load());
    others.reset();
    others.lag = 2 * juce::jlimit (512, 16384, largestBlock);
    late.setSize (4, others.lag + kPiece);
    late.clear();
    lateAt = sideSounds = 0;
    sumVoice = sumSide = sumBoth = 0;
    for (auto* r : { &voiceGain, &gate, &loopVoice, &loopBeat, &asBefore, &asChange, &asOne }) r->reset (rate.load(), kGlide);
    asBefore.setCurrentAndTargetValue (0.0f);
    asChange.setCurrentAndTargetValue (0.0f);
    asOne.setCurrentAndTargetValue (0.0f);
    voiceGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (gainNow()));
    gate.setCurrentAndTargetValue (1.0f);
    loopVoice.setCurrentAndTargetValue (0.0f);
    loopBeat.setCurrentAndTargetValue (0.0f);
    playing = nullptr;
    sound.keep (nullptr);
    position = 0;
    silentFor = kLongAgo;
    wasRecording = false;
}

//============================================================================== audio thread
void VocalLensProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)          { process (buffer, false); }
void VocalLensProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)  { process (buffer, true); }

void VocalLensProcessor::process (juce::AudioBuffer<float>& buffer, bool bypassed) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    lastBlock = juce::Time::getMillisecondCounter();
    bypassing = bypassed;
    if (bypassed) bypassSeen = true;
    const auto numSamples = buffer.getNumSamples(), outs = juce::jmin (2, getMainBusNumInputChannels(), buffer.getNumChannels());
    if (numSamples == 0 || outs == 0 || rate.load() <= 0) return;

    const auto beats = juce::jmin (2, getChannelCountOfBus (true, 1), buffer.getNumChannels() - outs);      // 0 without a side-chain
    hearTransport (buffer, outs + juce::jmax (0, beats));
    settings = board.read();
    if (wasBypassed && ! bypassed) chain.reset();               // no old echo comes back
    wasBypassed = bypassed;

    for (int start = 0; start < numSamples; start += kPiece)
    {
        float* out[] { buffer.getWritePointer (0, start), buffer.getWritePointer (outs - 1, start) };
        const float* beat[] { kNothing.data(), kNothing.data() };
        if (beats > 0)
            for (int c = 0; c < 2; ++c) beat[c] = buffer.getReadPointer (outs + juce::jmin (c, beats - 1), start);
        piece (out, outs, beat, juce::jmin (kPiece, numSamples - start), bypassed);
    }
    lastLength = numSamples;
}

void VocalLensProcessor::hearTransport (const juce::AudioBuffer<float>& buffer, int channels) noexcept
{
    bool told = false, hostPlays = false;
    auto place = kNowhere;
    if (auto* head = getPlayHead())
        if (const auto where = head->getPosition())
        {
            told = true;
            hostPlays = where->getIsPlaying();
            if (const auto t = where->getBpm()) bpm = *t;
            if (const auto t = where->getTimeInSamples()) place = juce::jlimit (-(1LL << 40), 1LL << 40, (juce::int64) *t);
        }
    // A loop region or a click in the playlist: the song is not where the last block left it. Under 0.2 s it is a host that rounds, or that
    // names one place for several short blocks
    jumped = place != kNowhere && songAt != kNowhere && std::abs (place - songAt) > (juce::int64) (0.2 * rate.load());
    if (place != kNowhere) songAt = place;

    transportKnown = transportKnown || hostPlays;               // a host that never says "playing" may simply not know

    bool here = false;
    for (int c = 0; c < channels; ++c)
        here = here || buffer.getMagnitude (c, 0, buffer.getNumSamples()) > kSoundHere;
    silentFor = here ? 0 : juce::jmin (kLongAgo, silentFor + buffer.getNumSamples());

    pass = (told && transportKnown ? hostPlays : silentFor < (int) rate.load()) || isNonRealtime();
    songRuns = pass;
}

void VocalLensProcessor::toMeters (const float* const* voice, const float* const* beat, const float* const* raw, int numSamples) noexcept
{
    int start1, size1, start2, size2;
    fifo.prepareToWrite (numSamples, start1, size1, start2, size2);
    if (size1 + size2 < numSamples) return;                     // the helper is late: the meters miss a moment, the sound never does
    const float* from[] { voice[0], voice[1], beat[0], beat[1], raw[0], raw[1] };
    for (int c = 0; c < 6; ++c)
    {
        const auto copy = [&] (int to, int first, int count)
        {
            auto* d = queue.getWritePointer (c, to);
            for (int i = 0; i < count; ++i)
            {
                const auto x = from[c][first + i];
                d[i] = std::isfinite (x) ? juce::jlimit (-100.0f, 100.0f, x) : 0.0f;
            }
        };
        if (size1 > 0) copy (start1, 0, size1);
        if (size2 > 0) copy (start2, size1, size2);
    }
    fifo.finishedWrite (numSamples);
}

// In a new project FL Studio sent the voice into the second input as well, where nobody had connected anything
bool VocalLensProcessor::sideIsBeat (const float* const* voice, const float* const* side, int numSamples) noexcept
{
    const auto fades = std::exp (-numSamples / (0.3 * rate.load()));
    sumVoice *= fades; sumSide *= fades; sumBoth *= fades;
    for (int i = 0; i < numSamples; ++i)
    {
        const double v = voice[0][i] + voice[1][i], s = side[0][i] + side[1][i];
        sumVoice += v * v; sumSide += s * s; sumBoth += v * s;
    }
    if (! std::isfinite (sumVoice + sumSide + sumBoth)) sumVoice = sumSide = sumBoth = 0;
    const bool beat = sumSide > 0.3 * rate.load() * 1e-7 && (sumVoice <= 0 || sumBoth * sumBoth < 0.998 * sumVoice * sumSide);
    sideSounds = beat ? (int) (3 * rate.load()) : juce::jmax (0, sideSounds - numSamples);
    return sideSounds > 0;
}

// The untouched voice, as loud as the result, or only what the chain changed. Never in an export: nobody may bounce the wrong one by accident.
void VocalLensProcessor::listenAs (float* const* out, int outs, const float* const* raw, int numSamples) noexcept
{
    const auto how = isNonRealtime() || checking ? Hearing::result : board.hearing();
    if (isNonRealtime()) { asBefore.setCurrentAndTargetValue (0.0f); asChange.setCurrentAndTargetValue (0.0f); asOne.setCurrentAndTargetValue (0.0f); }
    asBefore.setTargetValue (how == Hearing::before ? 1.0f : 0.0f);
    asChange.setTargetValue (how == Hearing::change ? 1.0f : 0.0f);
    asOne.setTargetValue (how == Hearing::oneSpeaker ? 1.0f : 0.0f);
    if (! asBefore.isSmoothing() && ! asChange.isSmoothing() && ! asOne.isSmoothing() && how == Hearing::result) return;
    const auto match = chain.matchGain();
    for (int i = 0; i < numSamples; ++i)
    {
        const auto b = asBefore.getNextValue(), d = asChange.getNextValue();
        for (int c = 0; c < outs; ++c) out[c][i] = (1 - b) * out[c][i] + (b * match - d) * raw[c][i];
        if (const auto one = asOne.getNextValue(); outs > 1 && one > 0)
        {
            const auto side = 0.5f * one * (out[0][i] - out[1][i]);
            out[0][i] -= side; out[1][i] += side;
        }
    }
}

void VocalLensProcessor::piece (float* const* out, int outs, const float* const* beat, int numSamples, bool bypassed) noexcept
{
    std::array<std::array<float, kPiece>, 2> before;            // what came in: for the fault watch, and to compare with
    for (size_t c = 0; c < 2; ++c) std::copy_n (out[c], numSamples, before[c].data());
    const float* raw[] { before[0].data(), before[1].data() };
    const float *beatLate[2], *cabledLate[2];
    const bool onBeat = settings[cRole] > 0.5f;
    const auto place = pass && ! bypassed ? songAt : kNowhere;

    std::array<std::array<float, kPiece>, 2> heardByOthers;
    float* const copies[] { heardByOthers[0].data(), heardByOthers[1].data() };
    if (wire != nullptr && ! bypassed) wire->write (raw, numSamples, place, onBeat ? 1 : 0);
    else if (wire != nullptr) wire->side = -1;
    const bool any = others.read (helper->wires, wire, onBeat ? 0 : 1, rate.load(), place, copies, numSamples), cable = sideIsBeat (raw, beat, numSamples);
    const auto* const* cabled = beat;                             // what the second input says, for the ear check
    if (any && ! cable) beat = copies;
    byCopy = any && ! cable;

    // Plug-ins that stand in for some of the chain. They may be late, and then everything the voice is compared with waits as long
    std::array<std::array<float, kPiece>, 6> waits;
    if (! bypassed)
    {
        auto left = settings;
        cast.before (out, outs, numSamples, left, chain.help);
        chain.extraDb = cast.runs() ? chain.extraDb : 0;
        const float* from[] { raw[0], raw[1], beat[0], beat[1], cabled[0], cabled[1] };
        float* to[6];
        for (size_t c = 0; c < 6; ++c) { std::copy_n (from[c], numSamples, waits[c].data()); to[c] = waits[c].data(); }
        cast.wait (to, 6, numSamples);
        if (cast.late() > 0)
        {
            for (size_t c = 0; c < 2; ++c) std::copy_n (waits[c].data(), numSamples, before[c].data());
            for (size_t c = 0; c < 2; ++c) { beatLate[c] = waits[c + 2].data(); cabledLate[c] = waits[c + 4].data(); }
            beat = beatLate; cabled = cabledLate;
        }
        chain.process (out, outs, beat, numSamples, left, bpm);
        cast.after (out, outs, numSamples, chain);
    }
    else cast.rest (numSamples);
    if (bypassed && getLatencySamples() > 0)                     // the host has told everybody else to wait for this voice
    {
        float* to[6];
        for (size_t c = 0; c < 6; ++c) { std::copy_n (raw[c % 2], numSamples, waits[c].data()); to[c] = waits[c].data(); }
        cast.wait (to, 6, numSamples);
        for (size_t c = 0; c < 2; ++c) std::copy_n (waits[c].data(), numSamples, before[c].data());
        for (int c = 0; c < outs; ++c) std::copy_n (waits[(size_t) c].data(), numSamples, out[c]);
    }

    if (! isNonRealtime())                                      // an export runs many times faster: it does not need a picture, only the processor
    {
        const float* now[] { out[0], out[1], raw[0], raw[1] };
        std::array<std::array<float, kPiece>, 4> then;
        for (int i = 0; i < numSamples; ++i, lateAt = lateAt + 1 == late.getNumSamples() ? 0 : lateAt + 1)
            for (int c = 0; c < 4; ++c)
            {
                late.setSample (c, lateAt, now[c][i]);
                const auto from = lateAt - others.lag;
                then[(size_t) c][(size_t) i] = late.getSample (c, from < 0 ? from + late.getNumSamples() : from);
            }
        if (any && ! cable) for (int c = 0; c < 4; ++c) now[c] = then[(size_t) c].data();
        std::array<float, kPiece> one;
        if (board.hearing() == Hearing::oneSpeaker)             // the picture follows the ear: this is where something gets lost
        {
            for (int i = 0; i < numSamples; ++i) one[(size_t) i] = 0.5f * (now[0][i] + now[1][i]);
            now[0] = now[1] = one.data();
        }
        if (onBeat) toMeters (beat, now, beat, numSamples);     // here the voice is the other input
        else        toMeters (now, beat, now + 2, numSamples);
    }

    auto* const take = recording.look();
    const bool record = take != nullptr && pass && ! bypassed && ! isNonRealtime() && juce::exactlyEqual (take->sampleRate, rate.load());
    if (record)
    {
        if (! wasRecording || jumped) take->markCut (songAt, lastLength);
        take->write (out, cabled, numSamples);
    }
    wasRecording = record;
    jumped = false;
    listenAs (out, outs, raw, numSamples);
    if (! bypassed) cast.fade (out, outs, numSamples);
    if (songAt != kNowhere) songAt += numSamples;

    const auto* next = sound.look();
    if (pass || bypassed || (next != nullptr && ! juce::exactlyEqual (next->part->sampleRate, rate.load()))) next = nullptr;

    if (bypassed || isNonRealtime())                            // no fade-out here: nothing of the check may reach an exported sample, or a bypassed one
    {
        gate.setCurrentAndTargetValue (1.0f);
        loopVoice.setCurrentAndTargetValue (0.0f);
        loopBeat.setCurrentAndTargetValue (0.0f);
        playing = nullptr;
        sound.keep (nullptr);
        if (bypassed) return;                                   // not a sample is touched
    }

    // Another level of the same part glides. Another part, or none, first fades out what is playing.
    const auto silent = [this] { return ! loopVoice.isSmoothing() && ! loopBeat.isSmoothing() && juce::exactlyEqual (loopVoice.getCurrentValue(), 0.0f)
                                        && juce::exactlyEqual (loopBeat.getCurrentValue(), 0.0f); };
    if (next != playing)
    {
        const bool samePart = playing != nullptr && next != nullptr && next->part == playing->part;
        if (samePart || playing == nullptr || silent())
        {
            if (! samePart) position = 0;
            playing = next;
            sound.keep (playing);
        }
    }
    const bool on = next != nullptr && playing == next;
    loopVoice.setTargetValue (on ? next->voice : 0.0f);
    loopBeat.setTargetValue (on ? next->beat : 0.0f);
    if (pass) gate.setCurrentAndTargetValue (1.0f);             // the song starts with its first sample
    else      gate.setTargetValue (next != nullptr ? 0.0f : 1.0f);

    const auto db = level->get();
    voiceGain.setTargetValue (std::abs (db) < 0.005f ? 1.0f : juce::Decibels::decibelsToGain (db));   // a host may hand 0 dB back as 0.0000001

    if (gate.isSmoothing() || voiceGain.isSmoothing())
        for (int i = 0; i < numSamples; ++i)
        {
            const auto g = gate.getNextValue() * voiceGain.getNextValue();
            for (int c = 0; c < outs; ++c) out[c][i] *= g;
        }
    else if (const auto g = gate.getCurrentValue() * voiceGain.getCurrentValue(); ! juce::exactlyEqual (g, 1.0f))
        for (int c = 0; c < outs; ++c)
        {
            if (juce::exactlyEqual (g, 0.0f)) juce::FloatVectorOperations::clear (out[c], numSamples);
            else                              juce::FloatVectorOperations::multiply (out[c], g, numSamples);
        }

    if (playing == nullptr || (! on && silent())) return;
    const auto& part = *playing->part;
    const auto* const* from = part.sound.getArrayOfReadPointers();
    for (int i = 0; i < numSamples; ++i)
    {
        const auto v = loopVoice.getNextValue(), b = loopBeat.getNextValue();
        for (int c = 0; c < outs; ++c)
        {
            const auto side = juce::jmin (c, part.channels - 1);
            out[c][i] += v * from[side][position] + b * from[part.channels + side][position];
        }
        if (++position == part.length) position = 0;
    }
    if (on) heard[playing->side == 'B' ? 1 : 0] += numSamples;
}

//============================================================================== the helper thread, about 50 times a second
int VocalLensProcessor::useTimeSlice()
{
    const juce::ScopedNoDenormals noDenormals;
    const ScopedLock sl (lock);
    const auto now = juce::Time::getMillisecondCounter();
    const auto sinceLast = juce::jmin ((juce::uint32) 100, now - lastSlice);
    lastSlice = now;
    if (rate.load() <= 0) return 50;

    const bool songPlays = songRuns && ! bypassing && alive();  // not while the check plays: then the song stands still
    const bool onBeat = board.value (cRole) > 0.5f;
    constexpr int most = 8192;
    int start1, size1, start2, size2;
    fifo.prepareToRead (most, start1, size1, start2, size2);
    for (const auto& [start, size] : { std::pair { start1, size1 }, std::pair { start2, size2 } })
        if (size > 0)
        {
            const float* voice[] { queue.getReadPointer (0, start), queue.getReadPointer (1, start) };
            const float* beat[]  { queue.getReadPointer (2, start), queue.getReadPointer (3, start) };
            const float* raw[]   { queue.getReadPointer (4, start), queue.getReadPointer (5, start) };
            meter.add (voice, beat, size, raw);
            board.add (raw, beat, size);
            if (songPlays && ! onBeat) faults.add (raw, beat, size, rate.load());
        }
    board.songRuns = songPlays;
    faults.tick (songPlays);
    fifo.finishedRead (size1 + size2);
    if (size1 + size2 == 0 && lastBlock != 0 && sinceLastBlock() > 300)     // the host has stopped calling, and not: has never called. The meters fall instead of standing still
    {
        const float* nothing[] { kNothing.data(), kNothing.data() };
        for (auto left = (int) (rate.load() * sinceLast * 0.001); left > 0; left -= kPiece)
            meter.add (nothing, nothing, juce::jmin (left, kPiece), nothing);
    }

    const auto take = recording.current();
    if (take != nullptr) take->measure();

    if ((bypassSeen.exchange (false) || helper->plays != this) && wantsPlay)     // or another copy started its check: never two at once
    {
        wantsPlay = false;
        publish();
    }
    if (wantsPlay && ! alive() && now - playSince > 1500)
    {
        wantsPlay = false;
        publish();
        problem = "Your DAW is not running this plug-in, so the check cannot play. Is it switched on in its slot? In FL Studio, also turn off \"Smart disable\" for it.";
    }
    if ((step == Step::listen && take != nullptr && ! juce::exactlyEqual (take->sampleRate, rate.load()))
        || (checking && ear != nullptr && ! juce::exactlyEqual (ear->sampleRate(), rate.load())))
        backToLive ("The sample rate of the project changed. Please start the check again.");

    recording.collect();
    sound.collect();
    return fifo.getNumReady() >= most ? 0 : 20;
}

int VocalLensProcessor::sinceLastBlock() const                  // signed: a block may arrive between the two readings, and that is 0 ms ago, not 49 days
{
    const auto last = lastBlock.load();
    return (int) (juce::Time::getMillisecondCounter() - last);
}

bool VocalLensProcessor::alive() const { return sinceLastBlock() < 1000; }

void VocalLensProcessor::publish()
{
    sound.give (wantsPlay && ear != nullptr ? ear->sound (hearing) : nullptr);
}

void VocalLensProcessor::setStep (Step s)
{
    step = s;
    checking = s == Step::set || s == Step::compare;
}

void VocalLensProcessor::backToLive (const juce::String& why)
{
    setStep (Step::live);
    wantsPlay = false;
    ear.reset();
    publish();
    recording.give (nullptr);
    problem = why;
}

//============================================================================== the contract with the window
Live VocalLensProcessor::live()
{
    Live l;
    const ScopedLock sl (lock);
    l.gainDb = gainNow();
    const bool onBeat = board.value (cRole) > 0.5f;             // there the level moves the beat, and the voice is only listened to
    if (rate.load() > 0) meter.read (l, onBeat ? 0.0f : l.gainDb);
    if (onBeat && l.overKnown) l.voiceOverBeatDb -= l.gainDb;
    if (onBeat && l.overKnown) l.sungBeatLufs += l.gainDb;
    if (onBeat) { l.beatLufs += l.gainDb; for (auto& b : l.beat) b += l.gainDb; }
    else l.warnings = faults.warnings();
    l.hostPlaying = songRuns && alive();
    l.beatByCopy = byCopy && alive();
    if (l.beatByCopy && ! beatFader) l.overKnown = false;       // before a fader that nobody here can see
    if (l.overKnown)                                            // this copy hears its own track before the fader, and the other copy its track as well. A second input comes after it
    {
        const auto beatsFader = l.beatByCopy || onBeat ? beatFader.value_or (0.0f) : 0.0f;
        l.sungBeatLufs    += beatsFader;
        l.voiceOverBeatDb += (l.beatByCopy || ! onBeat ? voiceFader.value_or (0.0f) : 0.0f) - beatsFader;
    }
    l.voiceFader = voiceFader; l.beatFader = beatFader; l.wantedDb = wanted;
    l.matched = beforeMatch && std::abs (l.gainDb - matchedAt) < 0.05f;
    return l;
}

Check VocalLensProcessor::check()
{
    Check c;
    const ScopedLock sl (lock);
    c.step = step;
    c.problem = problem;
    if (const auto& take = recording.current(); step == Step::listen && take != nullptr)
    {
        c.sungSeconds = take->sungSeconds;
        c.canFinish   = take->canFinish;
        if (problem.isEmpty() && take->sameSound)
            c.problem = "The beat input carries the same sound as the voice. Click the gear icon, then Processing, and set the second input to the beat's track.";
        else if (problem.isEmpty() && c.sungSeconds >= c.sungNeeded + 5 && ! c.canFinish)
            c.problem = "Play about 12 seconds in one go where you sing over the beat, without a long break. If a loop is on, make it longer.";
    }
    if (checking && ear != nullptr)
    {
        c.round  = ear->round();
        c.rounds = ear->rounds();
        c.slider = ear->slider();
        c.moved  = ear->moved();
        c.songRunning = songRuns && alive();
        c.playing     = wantsPlay && ! c.songRunning && alive();
        c.hearing     = hearing;
        c.heardBoth   = step == Step::compare && juce::jmin (heard[0].load(), heard[1].load()) >= (int) rate.load();     // a second of each
        c.canUndo     = step == Step::compare || c.round > 1;
    }
    if (step == Step::result)
    {
        c.result = result;
        c.result.inUse = used && std::abs (gainNow() - juce::jlimit (-kMostGain, kMostGain, gainListened + result.changeDb)) < 0.05f;
        c.canUndo = ! c.result.inUse;
    }
    return c;
}

Reference VocalLensProcessor::reference()
{
    const ScopedLock sl (lock);
    auto r = song;
    r.yourToneKnown = rate.load() > 0 && meter.yourTone (r.yourTone, board.value (cRole) > 0.5f ? 0.0f : gainNow());
    return r;
}

void VocalLensProcessor::startListening()
{
    const ScopedLock sl (lock);
    if (step != Step::live && step != Step::result) return;
    backToLive ({});
    if (board.value (cRole) > 0.5f) { problem = kOnTheBeat; return; }
    if (byCopy) { problem = kBeforeFader; return; }
    if (rate.load() <= 0) { problem = "Your DAW has not started this plug-in yet. Press play once and try again."; return; }
    try
    {
        recording.give (std::make_shared<Recording> (rate.load(), juce::jmax (1, getMainBusNumInputChannels())));
        setStep (Step::listen);
    }
    catch (const std::bad_alloc&) { problem = "There is not enough free memory to listen."; }
}

void VocalLensProcessor::finishListening()
{
    const ScopedLock sl (lock);
    const auto take = recording.current();
    if (step != Step::listen || take == nullptr) return;
    try
    {
        take->measure();
        if (! take->canFinish)
        {
            problem = ! take->voiceHeard ? "No voice has arrived yet. Play a part of the song where you sing."
                    : ! take->beatHeard  ? "No beat has arrived yet. Send the beat to this plug-in as a side-chain."
                    : take->sameSound    ? "The beat input carries the same sound as the voice. Click the gear icon, then Processing, and set the second input to the beat's track."
                                         : "Not enough yet. Play about 12 seconds in one go where you sing over the beat, without a long break. If a loop is on, make it longer.";
            return;
        }
        gainListened = gainNow();
        std::vector<std::shared_ptr<const Part>> parts;
        for (auto& stretch : take->parts()) parts.push_back (take->cut (stretch, toGain (gainListened)));
        ear = std::make_unique<EarCheck> (std::move (parts), random);
    }
    catch (const std::bad_alloc&) { return backToLive ("There is not enough free memory for the check."); }
    if (! ear->loudEnough())
        return backToLive ("The voice or the beat has clicks far louder than the rest, so the check would be too quiet to hear. Take them out and try again.");
    recording.give (nullptr);
    problem = {};
    used = false;
    hearing = 'A';
    setStep (Step::set);
}

void VocalLensProcessor::cancel()
{
    const ScopedLock sl (lock);
    backToLive ({});
}

void VocalLensProcessor::setSlider (float position01)
{
    const ScopedLock sl (lock);
    if (step != Step::set) return;
    ear->setSlider (position01);
    publish();
}

void VocalLensProcessor::setPlaying (bool shouldPlay)
{
    const ScopedLock sl (lock);
    if (! checking) return;
    if (shouldPlay && ! wantsPlay)
    {
        playSince = juce::Time::getMillisecondCounter();
        helper->plays = this;
        problem = {};
    }
    wantsPlay = shouldPlay;
    publish();
}

void VocalLensProcessor::keep()
{
    const ScopedLock sl (lock);
    if (step != Step::set || ! ear->moved()) return;
    if (ear->keep())
    {
        result = ear->result();
        wantsPlay = false;
        setStep (Step::result);
    }
    else if (ear->comparing()) setStep (Step::compare);
    hearing = 'A';
    publish();
    heard[0] = heard[1] = 0;
}

void VocalLensProcessor::hear (char side)
{
    const ScopedLock sl (lock);
    if (step != Step::compare || (side != 'A' && side != 'B')) return;
    hearing = side;
    setPlaying (true);
}

void VocalLensProcessor::answer (char side)
{
    const ScopedLock sl (lock);
    if (step != Step::compare || (side != 'A' && side != 'B' && side != '=') || ! check().heardBoth) return;
    if (ear->answer (side))
    {
        result = ear->result();
        wantsPlay = false;
        setStep (Step::result);
    }
    hearing = 'A';
    publish();
    heard[0] = heard[1] = 0;
}

void VocalLensProcessor::undo()
{
    const ScopedLock sl (lock);
    if (! check().canUndo) return;
    if (step != Step::result) ear->undo();
    setStep (ear->comparing() ? Step::compare : Step::set);     // from the result: back to the last question
    hearing = 'A';
    publish();
    heard[0] = heard[1] = 0;
}

void VocalLensProcessor::useResult (bool use)
{
    float to = 0;
    int before;
    {
        const ScopedLock sl (lock);
        if (step != Step::result || (! use && ! used)) return;
        before = stateNumber;
        if (use && ! used) gainBefore = gainNow();
        used = use;
        to = use ? gainListened + result.changeDb : gainBefore;
        problem = stopsAt (to);
    }
    setGain (to);
    {
        const ScopedLock sl (lock);
        if (stateNumber == before) return;
        to = stateGain;
    }
    *level = to;                                                // a project was loaded at this very moment, and its level counts
}

void VocalLensProcessor::want (float db)
{
    const ScopedLock sl (lock);
    if (std::isfinite (db)) wanted = juce::jlimit (-24.0f, 24.0f, db);
}

void VocalLensProcessor::setFaders (std::optional<float> voice, std::optional<float> beat)
{
    const ScopedLock sl (lock);
    const auto kept = [] (std::optional<float> x) { return x && std::isfinite (*x) ? std::optional<float> (juce::jlimit (-60.0f, 24.0f, *x)) : std::nullopt; };
    voiceFader = kept (voice); beatFader = kept (beat);
}

void VocalLensProcessor::match (bool use)
{
    const auto now = live();
    float to = 0;
    {
        const ScopedLock sl (lock);
        if (use ? step != Step::live || ! wanted || ! now.overKnown : ! now.matched) return;
        to = use ? now.gainDb + (board.value (cRole) > 0.5f ? -1.0f : 1.0f) * (*wanted - now.voiceOverBeatDb) : *beforeMatch;       // in the copy on the beat the level moves the beat
        problem = stopsAt (to);
        to = juce::jlimit (-kMostGain, kMostGain, to);
        if (use) { if (! now.matched) beforeMatch = now.gainDb; matchedAt = to; }
        else beforeMatch.reset();
    }
    setGain (to);
}

void VocalLensProcessor::setGain (float db)                     // without the lock: the host may answer from another thread
{
    if (! std::isfinite (db)) return;
    level->beginChangeGesture();
    *level = juce::jlimit (-kMostGain, kMostGain, db);
    level->endChangeGesture();
}

void VocalLensProcessor::loadReference (const juce::File& file)
{
    int number;
    {
        const ScopedLock sl (lock);
        song.busy = true;
        song.problem = {};
        number = ++loadNumber;
    }
    loader.reset();                                             // waits for the one before, which looks up after every bit of the file
    loader = std::make_unique<Loader> (*this, file, number);
}

void VocalLensProcessor::clearReference()
{
    const ScopedLock sl (lock);
    ++loadNumber;
    song = {};
}

void VocalLensProcessor::windowClosed()
{
    setPlaying (false);
    board.hearAs (Hearing::result);                             // nobody would remember that the untouched voice was playing
}

//============================================================================== the project
void VocalLensProcessor::getStateInformation (juce::MemoryBlock& out)
{
    auto* o = new juce::DynamicObject();
    const juce::var state (o);
    o->setProperty ("format", "vocallens-plugin");
    o->setProperty ("version", 2);
    o->setProperty ("voice_level_db", gainNow());
    o->setProperty ("studio", board.toVar());
    if (const auto guests = cast.toVar(); guests.size() > 0) o->setProperty ("plugins", guests);
    o->setProperty ("window_width", windowWidth.load());
    o->setProperty ("window_height", windowHeight.load());
    {
        const ScopedLock sl (lock);
        if (song.loaded) o->setProperty ("reference", toJson (song));
        for (const auto& [name, x] : { std::pair { "wanted_over_beat_db", wanted }, std::pair { "voice_fader_db", voiceFader }, std::pair { "beat_fader_db", beatFader } })
            if (x) o->setProperty (name, *x);
    }
    const auto text = juce::JSON::toString (state, true);
    out.replaceAll (text.toRawUTF8(), text.getNumBytesAsUTF8());
}

void VocalLensProcessor::setStateInformation (const void* data, int size)
{
    if (data == nullptr || size <= 0 || size > Board::kMostState) return;
    juce::var state;
    if (juce::JSON::parse (juce::String::createStringFromData (data, size), state).failed() || state["format"] != "vocallens-plugin") return;

    const auto number = [&state] (const char* name, double low, double high, double otherwise)
    {
        const auto& v = state[name];
        const auto x = v.isDouble() || v.isInt() || v.isInt64() ? (double) v : otherwise;
        return std::isfinite (x) ? juce::jlimit (low, high, x) : otherwise;
    };
    const auto gain = (float) number ("voice_level_db", -kMostGain, kMostGain, 0.0);
    windowWidth  = (int) number ("window_width", 900, 2000, 1120);
    windowHeight = (int) number ("window_height", 560, 1280, 700);
    {
        const ScopedLock sl (lock);
        backToLive ({});                                        // a check belongs to the mix that was there before
        ++loadNumber;
        song = {};
        fromJson (state["reference"], song);
        for (auto [name, x] : { std::pair { "wanted_over_beat_db", &wanted }, std::pair { "voice_fader_db", &voiceFader }, std::pair { "beat_fader_db", &beatFader } })
        {
            x->reset();
            if (const auto db = number (name, -60, 24, -1000); db > -999) *x = (float) db;
        }
        beforeMatch.reset();
        ++stateNumber;
        stateGain = gain;
    }
    cast.fromVar (state["plugins"]);
    board.fromVar (state["studio"]);                          // a project from version 0.1 has none, and sounds as it did
    *level = gain;                                              // after the lock and the count: see useResult()
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VocalLensProcessor(); }
