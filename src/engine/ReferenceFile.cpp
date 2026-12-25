#include "ReferenceFile.h"
#include "LiveMeter.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace vl
{
namespace
{
constexpr juce::int64 kLargestJson = 1 << 20, kLargestSong = 1LL << 30;
constexpr int kAboveHz = 100;
constexpr double kShortestSeconds = 5.0, kLongestSeconds = 20.0 * 60.0;

Reference problem (juce::String words)
{
    Reference r;
    r.problem = std::move (words);
    return r;
}

bool number (const juce::var& v, double limit, float& out)
{
    if (! (v.isDouble() || v.isInt() || v.isInt64())) return false;
    const double x = v;
    if (! std::isfinite (x) || std::abs (x) > limit) return false;
    out = (float) x;
    return true;
}

Reference readSong (const juce::File& file, const std::function<bool()>& shouldStop)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return problem ("This file could not be read. A WAV, MP3, FLAC, OGG or AIFF of the finished song works.");
    const auto rate = reader->sampleRate;
    const auto channels = (int) reader->numChannels;
    if (! (rate >= 8000.0 && rate <= 384000.0) || channels < 1 || channels > 64 || reader->lengthInSamples <= 0)
        return problem ("This file is damaged or not a song.");
    const auto seconds = (double) reader->lengthInSamples / rate;
    if (seconds < kShortestSeconds) return problem ("This file is too short. Choose a whole song.");
    if (seconds > kLongestSeconds)  return problem ("This file is longer than 20 minutes. Choose a single song.");

    ToneMeter tone;
    tone.prepare (rate, false);
    constexpr int size = 32768;
    juce::AudioBuffer<float> buffer (2, size);
    const std::vector<float> nothing (size, 0.0f);
    const float* beat[] { nothing.data(), nothing.data() };
    for (juce::int64 at = 0; at < reader->lengthInSamples; at += size)
    {
        if (shouldStop()) return {};
        const auto n = (int) juce::jmin ((juce::int64) size, reader->lengthInSamples - at);
        buffer.clear();
        if (! reader->read (&buffer, 0, n, at, true, true)) break;       // a file that breaks off: use what there was
        for (int c = 0; c < 2; ++c)
            for (auto* x = buffer.getWritePointer (c); x != buffer.getReadPointer (c) + n; ++x)
                *x = std::isfinite (*x) ? juce::jlimit (-100.0f, 100.0f, *x) : 0.0f;
        const float* song[] { buffer.getReadPointer (0), buffer.getReadPointer (channels > 1 ? 1 : 0) };
        tone.add (song, beat, n);
    }
    if (tone.seconds < 0.5 * kShortestSeconds)
        return problem ("This file is silent, or almost.");

    Reference r;
    r.loaded = true;
    r.name = file.getFileNameWithoutExtension().substring (0, 200);
    r.tone = ToneMeter::levelled (ToneMeter::toDb (tone.soFar, 1.0, true, false));
    return r;
}
}

juce::var toJson (const Reference& r)
{
    juce::Array<juce::var> tone;
    for (auto x : r.tone) tone.add (std::round (x * 100.0) / 100.0);
    auto* o = new juce::DynamicObject();
    o->setProperty ("format", "vocallens-reference");
    o->setProperty ("version", 1);
    o->setProperty ("name", r.name);
    o->setProperty ("tone_db", tone);
    if (r.voiceKnown)
    {
        o->setProperty ("voice_over_beat_db", r.voiceOverBeatDb);
        o->setProperty ("above_hz", kAboveHz);
    }
    return o;
}

bool fromJson (const juce::var& v, Reference& out)
{
    if (v["format"] != "vocallens-reference" || (int) v["version"] != 1) return false;
    const auto* tone = v["tone_db"].getArray();
    if (tone == nullptr || tone->size() != kBands) return false;
    if (const auto* hz = v["tone_hz"].getArray())               // written by Core. A curve at other points would be drawn wrongly
        if (float low, high; hz->size() != kBands || ! number (hz->getFirst(), 1e5, low) || ! number (hz->getLast(), 1e5, high)
                             || std::abs (low - kLowHz) > 1.0f || std::abs (high - kHighHz) > 100.0f)
            return false;

    Reference r;
    for (int i = 0; i < kBands; ++i)
        if (! number (tone->getReference (i), 200.0, r.tone[(size_t) i])) return false;
    r.tone = ToneMeter::levelled (r.tone);
    r.name = v["name"].toString().removeCharacters ("\r\n\t").substring (0, 200);
    // A number with the deep bass in it cannot be compared with ours, so it counts as not known
    r.voiceKnown = (int) v["above_hz"] == kAboveHz && number (v["voice_over_beat_db"], 60.0, r.voiceOverBeatDb);
    r.loaded = true;
    out = r;
    return true;
}

Reference readReference (const juce::File& file, const std::function<bool()>& shouldStop)
try
{
    if (! file.existsAsFile()) return problem ("This file is not there any more.");
    if (file.hasFileExtension ("json"))
    {
        Reference r;
        juce::var v;
        if (file.getSize() > kLargestJson || juce::JSON::parse (file.loadFileAsString(), v).failed() || ! fromJson (v, r))
            return problem ("This is not a VocalLens reference file, or it is damaged.");
        if (r.name.isEmpty()) r.name = file.getFileNameWithoutExtension().upToFirstOccurrenceOf (".vocallens-reference", false, true).substring (0, 200);
        return r;
    }
    if (file.getSize() > kLargestSong) return problem ("This file is too large. Choose a single song.");
    return readSong (file, shouldStop);
}
catch (const std::exception&) { return problem ("This file could not be read: it is damaged, or there is not enough free memory."); }
}
