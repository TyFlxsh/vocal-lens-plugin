// By hand only, never part of the automatic tests: learns a plug-in that is installed here and checks that VocalLens's controls mean the same on it.
//   RealPlugins scan <VocalLensScan.exe> <list.xml>      finds every plug-in here and says which tool it may stand in for
//   RealPlugins window <VocalLens.vst3> <folder for pictures> <step> ...      the finished plug-in in a window at the edge of the screen, worked by mouse and keys as in a DAW.
//        step: click:x,y (on the page of 1280 by 800)  type:text  enter  wait:ms  play:ms  shot:name  save (closes it and opens the project again)
//   RealPlugins own <voice.wav> "<control=value,...>" <seat>=<file> <name=value 0..1,...|program:n>      what is heard while somebody changes things in the plug-in's own window, and after it is shut
//   RealPlugins swap <voice.wav> <folder for the results> "<control=value,...>" <seat>=<file>[|name] ... [then <seat>=<file> ...]     the same settings, first with VocalLens itself, then with each group
//   RealPlugins eq|comp|ess|warm|reverb <file.vst3> <name or ->
#include "engine/Bench.h"
#include "engine/Loudness.h"
#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#include <thread>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
using namespace vl;

static std::unique_ptr<juce::AudioPluginInstance> open (const juce::String& what)
{
    juce::AudioPluginFormatManager formats; juce::addDefaultFormatsToManager (formats);
    juce::OwnedArray<juce::PluginDescription> found; juce::String error;
    juce::VST3PluginFormat().findAllTypesForFile (found, what.upToFirstOccurrenceOf ("|", false, false));
    for (auto* d : found) if (! what.contains ("|") || d->name == what.fromFirstOccurrenceOf ("|", false, false)) return formats.createPluginInstance (*d, 48000, 512, error);
    return {};
}

static int swap (const juce::StringArray& a)
{
    juce::AudioFormatManager files; files.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (files.createReaderFor (juce::File (a[1])));
    const juce::File folder (a[2]); folder.createDirectory();
    const auto n = juce::jmin ((int) (14 * 48000), (int) r->lengthInSamples);
    Bench::Sound voice (2, n); r->read (&voice, 0, n, 0, true, true);
    const auto lufs = [] (const Bench::Sound& b)
    {
        PowerMeter meter; std::vector<Powers> hops; meter.prepare (48000);
        meter.add (b.getArrayOfReadPointers(), b.getArrayOfReadPointers(), b.getNumSamples(), [&] (Powers p, float) { hops.push_back (p); });
        return (float) voiceLoudness (blocks (hops));
    };
    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    Bench::Sound own;
    std::vector<juce::StringArray> groups { {} };
    for (int i = 4; i < a.size(); ++i) { if (groups.size() == 1 || a[i] == "then") groups.push_back ({}); if (a[i] != "then") groups.back().add (a[i]); }
    juce::MemoryBlock saved;
    for (size_t g = 0; g < groups.size(); ++g)
    {
        auto p = std::make_unique<VocalLensProcessor>();
        p->setRateAndBufferSizeDetails (48000, 512); p->prepareToPlay (48000, 512);
        juce::StringArray names;
        auto t = juce::Time::getMillisecondCounterHiRes();
        for (auto& w : groups[g])
        {
            auto guest = open (w.fromFirstOccurrenceOf ("=", false, false));
            if (guest == nullptr) { std::cout << "cannot open " << w << "\n"; continue; }
            names.add (guest->getName());
            p->picker().put (w.getIntValue(), std::move (guest));
        }
        while (! p->picker().settled()) pump (20);
        const auto learned = juce::Time::getMillisecondCounterHiRes() - t;
        auto& studio = p->studio();
        const auto set = [&] (Control c, float v) { studio.beginMove (c); studio.setValue (c, v); studio.endMove (c); };
        set (cVoiceAt, lufs (voice));
        for (auto& kv : juce::StringArray::fromTokens (a[3], ",", "")) for (size_t c = 0; c < kControls; ++c) if (kv.upToFirstOccurrenceOf ("=", false, false) == kControlInfo[c].id) set ((Control) c, kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
        for (int i = 0; i < 130 || ! p->picker().settled(); ++i) { p->keepUp(); pump (10); }           // an EQ follows to other places a second after they stand still
        const auto play = [&] (VocalLensProcessor& q)
        {
            const auto late = q.getLatencySamples();
            Bench::Sound out (2, n); out.clear();
            juce::AudioBuffer<float> block (4, 512); juce::MidiBuffer midi;
            for (int at = 0; at < n + late; at += 512)
            {
                block.clear();
                for (int c = 0; c < 2; ++c) if (at < n) block.copyFrom (c, 0, voice, c, at, juce::jmin (512, n - at));
                q.processBlock (block, midi);
                for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) if (const auto to = at + i - late; to >= 0 && to < n) out.setSample (c, to, block.getSample (c, i));
            }
            return out;
        };
        const auto began = juce::Time::getMillisecondCounterHiRes();
        const auto out = play (*p);
        const auto cost = (juce::Time::getMillisecondCounterHiRes() - began) / (n / 48.0) * 100;
        const auto title = g == 0 ? juce::String ("VocalLens itself") : names.joinIntoString (" + ");
        std::cout << "== " << title << "   latency " << p->getLatencySamples() << ", learned in " << juce::String (learned / 1000, 1) << " s, " << juce::String (cost, 1) << "% of one core\n";
        for (int s = 0; s < kSeats; ++s) { const auto pl = p->picker().place (s); if (pl.state != Place::State::own) { std::cout << "   seat " << s << " " << pl.name << ": " << (pl.state == Place::State::ready ? "ready" : pl.problem); for (auto& [o, h] : pl.holds) std::cout << "; " << o << " -> " << h; std::cout << "\n"; } }
        // Per band: how far the average tone is from what VocalLens itself makes
        if (g == 0) own = out;
        const auto tone = [] (const Bench::Sound& b)
        {
            juce::dsp::FFT fft (12); std::vector<float> w (8192); std::vector<double> sum (2049, 1e-12); juce::dsp::WindowingFunction<float> win (4096, juce::dsp::WindowingFunction<float>::hann);
            for (int at = 0; at + 4096 <= b.getNumSamples(); at += 2048) { std::fill (w.begin(), w.end(), 0.0f); std::copy_n (b.getReadPointer (0, at), 4096, w.data()); win.multiplyWithWindowingTable (w.data(), 4096); fft.performFrequencyOnlyForwardTransform (w.data()); for (size_t i = 0; i < 2049; ++i) sum[i] += w[i] * w[i]; }
            std::array<float, 12> db {}; for (int k = 0; k < 12; ++k) { const auto hz = 100 * std::pow (2.0, k * 0.62); double p2 = 0; for (auto i = (size_t) (hz / 1.24 / 48000 * 4096); i < (size_t) (hz * 1.24 / 48000 * 4096) + 1; ++i) p2 += sum[i]; db[(size_t) k] = (float) (10 * std::log10 (p2)); }
            return db;
        };
        const auto a1 = tone (own), b1 = tone (out), v1 = tone (voice);
        const auto shift = lufs (own) - lufs (out);
        std::cout << "   change of tone";  for (size_t k = 0; k < 12; ++k) std::cout << juce::String (b1[k] - v1[k], 1).paddedLeft (' ', 6);
        double off = 0; for (size_t k = 0; k < 12; ++k) off += juce::square (b1[k] - a1[k] + shift);
        std::cout << "   from VocalLens itself, loudness aside: " << juce::String (std::sqrt (off / 12), 2) << " dB\n";
        Bench::Sound in (2, n), res (2, n); for (int c = 0; c < 2; ++c) { in.copyFrom (c, 0, voice, c, 0, n); res.copyFrom (c, 0, out, c, 0, n); }
        const auto spread = [] (const Bench::Sound& b) { std::vector<float> l; for (int at = 0; at + 4800 <= b.getNumSamples(); at += 4800) l.push_back (20 * std::log10 (b.getRMSLevel (0, at, 4800) + 1e-6f)); const auto top = *std::max_element (l.begin(), l.end()); std::erase_if (l, [top] (float x) { return x < top - 24; }); std::sort (l.begin(), l.end()); return l[l.size() * 9 / 10] - l[l.size() / 10]; };
        float jump = 0; for (int i = 1; i < n; ++i) jump = juce::jmax (jump, std::abs (out.getSample (0, i) - out.getSample (0, i - 1)));
        std::cout << "   loudness " << juce::String (lufs (voice), 1) << " -> " << juce::String (lufs (out), 1) << " LUFS, loud to quiet " << juce::String (spread (voice), 1) << " -> " << juce::String (spread (out), 1) << " dB, matched by " << juce::String (studio.studio().matchDb, 1) << " dB, highest " << juce::String (out.getMagnitude (0, n), 2) << ", largest step " << juce::String (jump, 3) << "\n";
        juce::WavAudioFormat wav; auto file = folder.getChildFile (juce::File::createLegalFileName (title) + ".wav"); file.deleteFile();
        if (std::unique_ptr<juce::OutputStream> stream = file.createOutputStream()) if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (2).withBitsPerSample (24))) w->writeFromAudioSampleBuffer (out, 0, n);
        // Saved and opened again it must sound the same
        if (g > 0)
        {
            p->getStateInformation (saved);
            auto q = std::make_unique<VocalLensProcessor>();
            q->setRateAndBufferSizeDetails (48000, 512); q->prepareToPlay (48000, 512);
            t = juce::Time::getMillisecondCounterHiRes();
            q->setStateInformation (saved.getData(), (int) saved.getSize());
            const auto opened = juce::Time::getMillisecondCounterHiRes() - t;
            const auto again = play (*q);
            double d = 0, e = 1e-12; for (int i = 0; i < n; ++i) { d += juce::square (again.getSample (0, i) - out.getSample (0, i)); e += juce::square (out.getSample (0, i)); }
            std::cout << "   saved in " << (int) saved.getSize() / 1024 << " KB, opened in " << juce::String (opened / 1000, 1) << " s, difference " << juce::String (10 * std::log10 (d / e), 0) << " dB, loudness " << juce::String (lufs (again), 1) << "\n" << std::flush;
            q.reset();
        }
        p.reset(); pump (50);
    }
    return 0;
}

static int own (const juce::StringArray& a)
{
    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    juce::AudioFormatManager files; files.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (files.createReaderFor (juce::File (a[1])));
    const int sung = 6 * 48000, n = 12 * 48000;                 // then silence: the tail is heard alone
    Bench::Sound voice (2, n); voice.clear(); r->read (&voice, 0, sung, 0, true, true);
    voice.applyGainRamp (sung - 480, 480, 1, 0);
    VocalLensProcessor p; p.setRateAndBufferSizeDetails (48000, 512); p.prepareToPlay (48000, 512);
    auto made = open (a[3].fromFirstOccurrenceOf ("=", false, false));
    if (made == nullptr) { std::cout << "cannot open it\n"; return 1; }
    auto* guest = made.get(); const auto seat = a[3].getIntValue();
    p.picker().put (seat, std::move (made));
    const auto settle = [&] { do pump (50); while (! p.picker().settled()); };
    settle();
    const auto set = [&] (Control c, float v) { p.studio().beginMove (c); p.studio().setValue (c, v); p.studio().endMove (c); };
    set (cVoiceAt, -20);
    for (auto& kv : juce::StringArray::fromTokens (a[2], ",", "")) for (size_t c = 0; c < kControls; ++c) if (kv.upToFirstOccurrenceOf ("=", false, false) == kControlInfo[c].id) set ((Control) c, kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
    std::cout << guest->getName() << ", programs " << guest->getNumPrograms() << ", held:";
    for (auto& h : p.picker().place (seat).holds) std::cout << " " << h.first << " -> " << h.second << ";";
    std::cout << std::endl;
    const auto& knobs = guest->getParameters();
    std::vector<int> watched;
    const auto says = [&] (const char* when)
    {
        juce::AudioBuffer<float> block (4, 512); juce::MidiBuffer midi; Bench::Sound out (2, n); out.clear();
        const auto late = p.getLatencySamples();
        for (int at = 0; at < n + late; at += 512)
        {
            block.clear(); for (int c = 0; c < 2; ++c) if (at < n) block.copyFrom (c, 0, voice, c, at, juce::jmin (512, n - at));
            p.processBlock (block, midi);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) if (const auto to = at + i - late; to >= 0 && to < n) out.setSample (c, to, block.getSample (c, i));
        }
        double tail = 1e-14, mid = 1e-14, side = 1e-14, dry = 1e-14, change = 1e-14; std::vector<double> left ((size_t) (n - sung) + 1, 0.0);
        for (int i = n - 1; i >= sung; --i) { const auto l = (double) out.getSample (0, i), q = (double) out.getSample (1, i); left[(size_t) (i - sung)] = left[(size_t) (i - sung) + 1] + l * l + q * q; mid += juce::square (l + q) / 2; side += juce::square (l - q) / 2; }
        tail += left[0];
        for (int i = 0; i < sung; ++i) for (int c = 0; c < 2; ++c) { dry += juce::square ((double) voice.getSample (c, i)); change += juce::square ((double) out.getSample (c, i) - voice.getSample (c, i)); }
        size_t x = 0, z = 0; while (x < left.size() && left[x] > 0.5 * tail) ++x; z = x; while (z < left.size() && left[z] > 0.005 * tail) ++z;
        std::cout << "  " << juce::String (when).paddedRight (' ', 22) << "tail " << juce::String (3.0 * (double) (z - x) / 48000, 2) << " s, " << juce::String (10 * std::log10 (tail / dry), 1) << " dB, side/mid of tail " << juce::String (10 * std::log10 (side / mid), 1) << " dB, whole change " << juce::String (10 * std::log10 (change / dry), 1) << " dB |";
        for (auto k : watched) std::cout << " " << knobs[k]->getName (24) << " " << knobs[k]->getText (knobs[k]->getValue(), 16) << ",";
        std::cout << std::endl;
    };
    std::vector<std::pair<int, float>> wish;
    if (! a[4].startsWith ("program:")) for (auto& kv : juce::StringArray::fromTokens (a[4], ",", "")) for (int k = 0; k < knobs.size(); ++k) if (knobs[k]->getName (60).trim().equalsIgnoreCase (kv.upToFirstOccurrenceOf ("=", false, false))) { wish.push_back ({ k, kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue() }); break; }
    for (auto& w : wish) watched.push_back (w.first);
    for (auto& h : p.picker().place (seat).holds) for (int k = 0; k < knobs.size(); ++k) if (h.second.contains (knobs[k]->getName (40).trim())) { if (std::find (watched.begin(), watched.end(), k) == watched.end()) watched.push_back (k); break; }
    if (a[4] == "list") { for (int k = 0; k < juce::jmin (60, knobs.size()); ++k) std::cout << "  " << knobs[k]->getName (40) << " = " << knobs[k]->getValue() << " (" << knobs[k]->getText (knobs[k]->getValue(), 20) << ")\n"; for (int i = 0; i < juce::jmin (12, guest->getNumPrograms()); ++i) std::cout << "  program " << i << " " << guest->getProgramName (i) << "\n"; return 0; }
    says ("before");
    p.picker().openWindow (seat); pump (600);
    if (a[4].startsWith ("program:")) { guest->setCurrentProgram (a[4].fromFirstOccurrenceOf (":", false, false).getIntValue()); std::cout << "  now " << guest->getProgramName (guest->getCurrentProgram()) << "\n"; }
    else for (auto& [k, v] : wish) knobs[k]->setValueNotifyingHost (v);
    pump (200);
    says ("window open, 1st pass"); says ("window open, 2nd pass");
    for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;) if (auto* d = dynamic_cast<juce::DocumentWindow*> (juce::TopLevelWindow::getTopLevelWindow (i))) d->closeButtonPressed();
    pump (300); settle();
    says ("window shut, learned");
    const auto now = p.picker().place (seat);
    std::cout << "  now: state " << (int) now.state << ", held:"; for (auto& h : now.holds) std::cout << " " << h.first << " -> " << h.second << ";"; std::cout << " " << now.problem << "\n  dials: Warm " << p.studio().value (cWarm) << ", Size " << p.studio().value (cReverbSize) << ", Ride " << p.studio().value (cRide) << ", De-ess " << p.studio().value (cEss) << std::endl;
    Board::presetFolderForTests = juce::File::createTempFile ("presets");
    p.studio().savePreset ("Whole"); const auto last = (int) p.studio().presets().size() - 1; std::cout << "  preset: " << p.studio().presets()[(size_t) last].says << std::endl;
    p.picker().choose (seat, {}); settle(); watched.clear();
    const auto t = juce::Time::getMillisecondCounterHiRes(); p.studio().loadPreset (last); settle();
    std::cout << "  loaded in " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t) / 1000, 1) << " s: state " << (int) p.picker().place (seat).state << " " << p.picker().place (seat).name << " " << p.picker().place (seat).problem << std::endl;
    says ("from the preset");
    Board::presetFolder().deleteRecursively();
    return 0;
}

static int window (const juce::StringArray& a)
{
    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    auto p = open (a[1]);
    if (p == nullptr) { std::cout << "cannot open it\n"; return 1; }
    const juce::File folder (a[2]); folder.createDirectory();
    std::unique_ptr<juce::DocumentWindow> w;
    HWND view = nullptr;
    const auto show = [&]
    {
        p->enableAllBuses(); p->prepareToPlay (48000, 512);
        w = std::make_unique<juce::DocumentWindow> ("VocalLens test", juce::Colours::black, 0);
        w->setUsingNativeTitleBar (true); w->setContentOwned (p->createEditorAndMakeActive(), true);
        // Two pixels at the edge of the screen, behind everything: a window wholly beside it gets no clock for its animation
        w->setTopLeftPosition (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->totalArea.getRight() - 2, 60); w->setVisible (true);
        SetWindowPos ((HWND) w->getWindowHandle(), HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); pump (1500);
        view = nullptr;
        EnumChildWindows ((HWND) w->getWindowHandle(), [] (HWND h, LPARAM out) -> BOOL { wchar_t name[200]; GetClassNameW (h, name, 200); if (juce::String (name).startsWith ("JUCE_")) *(HWND*) out = h; return TRUE; }, (LPARAM) &view);
        RECT size {}; GetClientRect (view, &size); std::cout << "window " << size.right << " x " << size.bottom << std::endl;
    };
    show();
    const auto began = juce::Time::getMillisecondCounterHiRes();
    juce::int64 at = 0; double worst = 0;
    juce::AudioBuffer<float> block (juce::jmax (4, p->getTotalNumInputChannels()), 512); juce::MidiBuffer midi; juce::Random random (4);
    for (int i = 3; i < a.size(); ++i)
    {
        const auto what = a[i].upToFirstOccurrenceOf (":", false, false), with = a[i].fromFirstOccurrenceOf (":", false, false);
        RECT size {}; GetClientRect (view, &size);
        if (what == "click")
        {
            const auto xy = juce::StringArray::fromTokens (with, ",", "");
            const auto at_ = MAKELPARAM ((int) (xy[0].getFloatValue() * size.right / 1280), (int) (xy[1].getFloatValue() * size.bottom / 800));
            SendMessageW (view, WM_MOUSEMOVE, 0, at_); SendMessageW (view, WM_LBUTTONDOWN, MK_LBUTTON, at_); SendMessageW (view, WM_LBUTTONUP, 0, at_); pump (500);      // in one go, or the real mouse comes in between
        }
        else if (what == "type") { for (auto c : with) { PostMessageW (view, WM_CHAR, (WPARAM) c, 0); pump (30); } pump (300); }
        else if (what == "enter") { PostMessageW (view, WM_KEYDOWN, VK_RETURN, 0); pump (30); PostMessageW (view, WM_KEYUP, VK_RETURN, 0); pump (300); }
        else if (what == "wait") pump (with.getIntValue());
        else if (what == "play")                                // like a DAW: a block at a time, in step with the clock
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            for (double t = 0; t < with.getIntValue(); t += 512 / 48.0)
            {
                for (int k = 0; k < 512; ++k, ++at) { const auto x = 0.2f * (0.3f + 0.7f * std::abs (std::sin (0.00012f * (float) (at % 1000000)))) * (float) (std::sin (0.03 * (double) at) + 0.4 * std::sin (0.21 * (double) at) + 0.2 * (random.nextFloat() - 0.5)); for (int c = 0; c < block.getNumChannels(); ++c) block.setSample (c, k, c < 2 ? x : 0); }
                const auto b = juce::Time::getMillisecondCounterHiRes(); p->processBlock (block, midi); worst = juce::jmax (worst, juce::Time::getMillisecondCounterHiRes() - b);
                while (juce::Time::getMillisecondCounterHiRes() - start < t) pump (2);
            }
            std::cout << "slowest block " << juce::String (worst, 2) << " ms of 10.67, latency " << p->getLatencySamples() << std::endl; worst = 0;
        }
        else if (what == "save")
        {
            juce::MemoryBlock state; p->getStateInformation (state);
            w = nullptr; p = nullptr; pump (200);
            const auto t = juce::Time::getMillisecondCounterHiRes();
            p = open (a[1]); p->setStateInformation (state.getData(), (int) state.getSize());
            std::cout << "project of " << state.getSize() / 1024 << " KB opened again in " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t) / 1000, 2) << " s" << std::endl;
            show();
        }
        else if (what == "shot")
        {
            HDC screen = GetDC (nullptr), dc = CreateCompatibleDC (screen); HBITMAP bits = CreateCompatibleBitmap (screen, size.right, size.bottom); SelectObject (dc, bits);
            PrintWindow (view, dc, 2 | PW_CLIENTONLY);
            juce::Image image (juce::Image::RGB, size.right, size.bottom, false);
            BITMAPINFO info {}; info.bmiHeader = { sizeof (BITMAPINFOHEADER), size.right, -size.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
            std::vector<juce::uint32> px ((size_t) (size.right * size.bottom)); GetDIBits (dc, bits, 0, (UINT) size.bottom, px.data(), &info, DIB_RGB_COLORS);
            for (int y = 0; y < size.bottom; ++y) for (int x = 0; x < size.right; ++x) image.setPixelAt (x, y, juce::Colour (px[(size_t) (y * size.right + x)] | 0xff000000));
            DeleteObject (bits); DeleteDC (dc); ReleaseDC (nullptr, screen);
            auto file = folder.getChildFile (with + ".png"); file.deleteFile(); juce::FileOutputStream out (file); juce::PNGImageFormat().writeImageToStream (image, out);
        }
        std::cout << juce::String ((juce::Time::getMillisecondCounterHiRes() - began) / 1000, 1) << " s: " << a[i] << std::endl;
    }
    w = nullptr; p = nullptr; pump (200);
    std::cout << "closed\n";
    return 0;
}

static int scan (const juce::StringArray& a)
{
    PlugInList::scannerForTests = juce::File (a[1]); PlugInList::fileForTests = juce::File (a[2]);
    PlugInList list;
    const auto t = juce::Time::getMillisecondCounter();
    list.look (true);
    while (list.looking().now) { juce::Thread::sleep (5000); const auto l = list.looking(); std::cout << (juce::Time::getMillisecondCounter() - t) / 1000 << " s: " << l.done << " of " << l.all << std::endl; }
    for (auto [role, name] : { std::pair { Role::eq, "EQ" }, { Role::ess, "DE-ESS" }, { Role::comp, "COMPRESSOR" }, { Role::warm, "SATURATOR" }, { Role::reverb, "REVERB" }, { Role::wide, "WIDENER" } })
    {
        const auto f = list.found (role);
        std::cout << "== " << name << " " << f.size() << ": ";
        for (auto& p : f) std::cout << p.name << " (" << p.maker << "), ";
        std::cout << std::endl;
    }
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::StringArray a (argv + 1, argc - 1);
    if (a.size() < 3) return 2;
    if (a[0] == "swap") return swap (a);
    if (a[0] == "scan") return scan (a);
    if (a[0] == "window") return window (a);
    if (a[0] == "own") return own (a);
    juce::AudioPluginFormatManager formats; juce::addDefaultFormatsToManager (formats);
    juce::OwnedArray<juce::PluginDescription> found;
    for (auto* f : formats.getFormats()) if (f->getName() == "VST3") f->findAllTypesForFile (found, a[1]);
    juce::PluginDescription* want = nullptr;
    for (auto* d : found) if (want == nullptr && (a[2] == "-" || d->name == a[2])) want = d;
    if (want == nullptr) { std::cout << "not found\n"; return 3; }
    juce::String error; constexpr double rate = 48000;
    auto p = formats.createPluginInstance (*want, rate, 512, error);
    if (p == nullptr) { std::cout << error << "\n"; return 4; }
    auto stereo = p->getBusesLayout();
    for (int i = 0; i < stereo.inputBuses.size(); ++i)  stereo.inputBuses.getReference (i)  = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
    for (int i = 0; i < stereo.outputBuses.size(); ++i) stereo.outputBuses.getReference (i) = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
    p->setBusesLayout (stereo); p->prepareToPlay (rate, 512);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);

    std::atomic<bool> stop { false }, finished { false };
    if (a.contains ("names")) { for (auto* k : p->getParameters()) std::cout << k->getName (60) << " = " << k->getText (k->getValue(), 20) << " (" << k->getNumSteps() << ")\n"; return 0; }
    std::thread worker ([&]
    {
        Bench bench (*p, rate, stop);
        const auto t = juce::Time::getMillisecondCounterHiRes();
        if (a.contains ("say")) bench.tell = [] (const juce::String& t) { std::cout << "    " << t << "\n"; };
        const auto sung = Bench::singing (rate, -20);
        const auto e = a[0] == "eq" ? bench.learnEq() : a[0] == "comp" ? bench.learnComp ([&] (float) -> const Bench::Sound& { return sung; }, [] (float) { return 0.0f; }, 1)
                     : a[0] == "ess" ? bench.learnEss (-20) : a[0] == "warm" ? bench.learnWarm (-20) : a[0] == "wide" ? bench.learnWide (-20) : bench.learnReverb (-20);
        std::cout << "== " << want->name << ": learned in " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t) / 1000, 1) << " s, " << bench.measured << " measurements\n";
        const auto& knobs = p->getParameters();
        for (auto& [k, v] : e.before) std::cout << "  first: " << knobs[k]->getName (40) << "=" << knobs[k]->getText (v, 20) << "\n";
        if (e.parts.empty()) std::cout << "  stays with VocalLens\n";
        for (auto& part : e.parts)
        {
            const auto c = part.control; const auto& m = part.map;
            std::cout << "  " << kControlInfo[c].name << ": misses " << juce::roundToInt (m.miss * 100) << "%  ";
            for (float at : a[0] != "eq" ? std::vector<float> { m.rows.front().at, m.rows[m.rows.size() / 2].at, m.rows.back().at } : c == cLowCut ? std::vector<float> { 100 } : std::vector<float> { -6, 6 }) { std::cout << " [" << at << "]"; m.look (at, [&] (int k, float v) { std::cout << " " << knobs[k]->getName (40) << "=" << knobs[k]->getText (v, 20).trim(); }); }
            std::cout << "\n";
        }
        if (a[0] == "comp" && a[3].endsWithIgnoreCase (".wav") && ! e.parts.empty())      // learned on a made-up voice: does it hold on a real one?
        {
            juce::AudioFormatManager files; files.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r (files.createReaderFor (juce::File (a[3])));
            const auto quiet = (int) (0.4 * rate), n = juce::jmin ((int) (12 * rate), (int) r->lengthInSamples);
            Bench::Sound song (2, quiet + n);
            r->read (&song, quiet, n, 0, true, true);
            PowerMeter meter; std::vector<Powers> hops; meter.prepare (rate);
            const float* v[] { song.getReadPointer (0, quiet), song.getReadPointer (1, quiet) };
            meter.add (v, v, n, [&] (Powers p, float) { hops.push_back (p); });
            song.applyGain ((float) toGain (-20 - voiceLoudness (blocks (hops))));
            int loud = 0; float top = 0;                        // the quiet start is singing too, only far down
            for (int i = 0; i + quiet < n; i += quiet) if (const auto m = song.getMagnitude (0, quiet + i, quiet); m > top) { top = m; loud = quiet + i; }
            for (int c = 0; c < 2; ++c) song.copyFrom (c, 0, song.getReadPointer (c, loud), quiet, 0.02f);
            std::cout << "  on real singing:";
            for (float at : { 25.0f, 50.0f, 75.0f, 100.0f })
            {
                e.parts[0].map.look (at, [&] (int k, float x) { bench.set (k, x); });
                const auto h = Bench::heldBack (song, bench.render (song), rate);
                std::cout << "  " << at * kHoldsBack << " -> " << juce::String (h.back, 1);
            }
            std::cout << " dB\n";
        }
        if (a[0] != "eq") { finished = true; return; }
        // One setting of VocalLens, on every plug-in the same
        struct Try { const char* name; float cut, body, presence, air; };
        for (auto& [name, cut, body, presence, air] : { Try { "vocal", 100, -4, 3, 5 }, Try { "thick", kNoCut, 5, -3, 2 }, Try { "strong", 150, -8, 6, 9 } })
        {
            const float at[] { cut, body, presence, air };
            const auto rest = [&] { for (auto& p : e.parts) p.map.look (p.control == cLowCut ? kNoCut : 0.0f, [&] (int k, float v) { bench.set (k, v); }); };
            rest();
            const auto flat = bench.response();
            Curve48 said {};
            for (size_t t2 = 0; t2 < 4; ++t2) if (auto* m = e.find (kEqControls[t2])) m->look (at[t2], [&] (int k, float v) { bench.set (k, v); }, &said);
            auto got = bench.response();
            float alone = 0, filled = 0, worst = 0, off = 0; int n = 0; juce::String wants, comes, ends;
            for (int b = 0; b < kShapeBands; ++b)
            {
                float w = 0; for (size_t t2 = 0; t2 < 4; ++t2) w += bench.wanted (kEqControls[t2], at[t2], b);
                const auto g = got[(size_t) b] - flat[(size_t) b], fill = juce::jlimit (-24.0f, 12.0f, w - said[(size_t) b]);
                if (w > -20 && shapeHz (b) < 16500) { alone += juce::square (g - w); filled += juce::square (g + fill - w); worst = juce::jmax (worst, std::abs (g + fill - w)); off = juce::jmax (off, std::abs (g - w)); ++n; }
                if (b % 5 == 3) { wants << juce::String (w, 1).paddedLeft (' ', 7); comes << juce::String (g, 1).paddedLeft (' ', 7); ends << juce::String (g + fill, 1).paddedLeft (' ', 7); }
            }
            std::cout << "  " << name << ": plug-in alone off by " << juce::String (std::sqrt (alone / n), 2) << " dB (worst " << juce::String (off, 1) << "), with the gap filled " << juce::String (std::sqrt (filled / n), 2) << " dB (worst " << juce::String (worst, 1) << ")\n"
                      << "     wanted " << wants << "\n     plug-in" << comes << "\n     filled " << ends << "\n" << std::flush;
        }
        finished = true;
    });
    const auto began = juce::Time::getMillisecondCounter();
    while (! finished && juce::Time::getMillisecondCounter() - began < 100000) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    if (! finished) std::cout << "stopped after 100 s\n";
    stop = true; worker.join();
    p->releaseResources(); p.reset();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    return 0;
}
