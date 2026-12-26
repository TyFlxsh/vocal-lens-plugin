#include "PlugInList.h"

namespace vl
{
PlugInList::PlugInList() : Thread ("VocalLens plug-in list")    { load(); }
PlugInList::~PlugInList()                                       { stopThread (5000); }

juce::File PlugInList::store()
{
    return fileForTests != juce::File() ? fileForTests : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("VocalLens").getChildFile ("plug-ins.xml");
}
juce::File PlugInList::scanner()                                // lies in the plug-in's own folder: Contents/x86_64-win/VocalLens.vst3 and Contents/Resources
{
    return scannerForTests != juce::File() ? scannerForTests
         : juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getSiblingFile ("Resources").getChildFile ("VocalLensScan.exe");
}

void PlugInList::load()
{
    const auto xml = juce::parseXML (store());
    if (xml == nullptr) return;
    for (auto* f : xml->getChildIterator())
    {
        Item i { f->getStringAttribute ("file"), f->getStringAttribute ("changed").getLargeIntValue(), {}, f->getBoolAttribute ("failed") };
        for (auto* p : f->getChildIterator()) if (juce::PluginDescription d; d.loadFromXml (*p)) i.holds.push_back (d);
        items.push_back (std::move (i));
    }
}

void PlugInList::save() const
{
    juce::XmlElement xml ("VOCALLENS_PLUGINS");
    for (auto& i : items)
    {
        auto* f = xml.createNewChildElement ("FILE");
        f->setAttribute ("file", i.file);
        f->setAttribute ("changed", juce::String (i.changed));
        if (i.failed) f->setAttribute ("failed", 1);
        for (auto& d : i.holds) f->addChildElement (d.createXml().release());
    }
    store().getParentDirectory().createDirectory();
    xml.writeTo (store());
}

void PlugInList::look (bool again)              { if (! isThreadRunning()) { retry = again; done = all = 0; startThread (juce::Thread::Priority::low); } }
Picker::Looking PlugInList::looking() const     { return { isThreadRunning(), done, all }; }

void PlugInList::run()
{
    struct Work { juce::String file; juce::int64 changed; juce::File out; std::unique_ptr<juce::ChildProcess> runs; juce::uint32 since = 0; };
    std::vector<Work> todo;
    juce::VST3PluginFormat vst3;
    juce::StringArray here;
    for (auto& f : vst3.searchPathsForPlugins (vst3.getDefaultLocationsToSearch(), true, false))
    {
        const juce::File file (f);
        if (file.getFileName().startsWithIgnoreCase ("VocalLens")) continue;        // not itself
        here.add (f);
        const auto changed = file.getLastModificationTime().toMilliseconds();
        const juce::ScopedLock sl (lock);
        if (std::none_of (items.begin(), items.end(), [&] (auto& i) { return i.file == f && i.changed == changed && ! (i.failed && retry); })) todo.push_back ({ f, changed, {}, {} });
    }
    {
        const juce::ScopedLock sl (lock);
        std::erase_if (items, [&] (auto& i) { return ! here.contains (i.file); });
    }
    all = (int) todo.size();
    size_t next = 0;
    std::vector<Work> busy;
    int unsaved = 0;
    while ((next < todo.size() || ! busy.empty()) && ! threadShouldExit())
    {
        while (busy.size() < 3 && next < todo.size())
        {
            auto w = std::move (todo[next++]);
            w.out = juce::File::createTempFile (".xml");
            w.runs = std::make_unique<juce::ChildProcess>();
            w.since = juce::Time::getMillisecondCounter();
            if (w.runs->start (juce::StringArray { scanner().getFullPathName(), w.file, w.out.getFullPathName() }, 0)) busy.push_back (std::move (w));
            else ++done;
        }
        for (size_t i = 0; i < busy.size();)
        {
            auto& w = busy[i];
            const bool late = juce::Time::getMillisecondCounter() - w.since > 120000;       // one file with 184 plug-ins in it needed 80 s here
            if (w.runs->isRunning() && ! late) { ++i; continue; }
            if (late) w.runs->kill();
            Item item { w.file, w.changed, {} };                // one that fails is remembered too, and tried again only when somebody asks for it
            const auto xml = juce::parseXML (w.out);
            item.failed = xml == nullptr;
            if (xml != nullptr) for (auto* p : xml->getChildIterator()) if (juce::PluginDescription d; d.loadFromXml (*p)) item.holds.push_back (d);
            w.out.deleteFile();
            {
                const juce::ScopedLock sl (lock);
                std::erase_if (items, [&] (auto& o) { return o.file == item.file; });
                items.push_back (std::move (item));
                if (++unsaved >= 8) { save(); unsaved = 0; }
            }
            ++done;
            busy.erase (busy.begin() + (std::ptrdiff_t) i);
        }
        wait (40);
    }
    for (auto& w : busy) { w.runs->kill(); w.out.deleteFile(); }
    const juce::ScopedLock sl (lock);
    save();
}

bool PlugInList::fits (const juce::PluginDescription& d, Role role)
{
    const auto kind = d.category.toLowerCase(), name = " " + d.name.toLowerCase();
    const auto called = [&] (std::initializer_list<const char*> words) { return std::any_of (words.begin(), words.end(), [&] (auto* w) { return name.contains (w); }); };
    if (d.isInstrument || kind.contains ("instrument") || kind.contains ("analyzer")) return false;
    const bool strip = kind.contains ("strip") || called ({ "channel", "strip" }), ess = called ({ "de-ess", "deess", "de ess", "pro-ds", "sibil" });
    switch (role)
    {
        case Role::eq:     return ! ess && (kind.contains ("eq") || strip || called ({ " eq", "eq ", "eq-", "eqp", "equal", "pultec", "maag", "pro-q" })) && ! called ({ "match", "clarity", "stabil", "low end", "microphone", "auto-tune", "mixer" });
        case Role::ess:    return ess;
        case Role::comp:   return ! ess && (kind.contains ("dynamics") || strip || called ({ "comp", "1176", "la-2a", "la2a", " 76", "-76", " 2a", "3a", "160", "670" })) && ! called ({ "gate", "expander", "limiter", "maximi", "multi", "transient", " mb", "-mb", "linmb", " c4", "quad", "pro-g", "pro-l", " l1", " l2", " l3", "clip", "dynamic eq", "spectral", "spiff", " tape", "vitamin", "particles", "impact", "punch", "auto-tune", "mixer", "shaper", "redd" });
        case Role::warm:   return (kind.contains ("distortion") || kind.contains ("satur") || called ({ "satur", "tape", "tube", "warm", "drive", "exciter", "preamp", "j37", "oxide", "decapitator", "nls" })) && ! called ({ "comp", "la-2a", "cl 1b", "dyna", "delay", "echo", "tape stop", "bitcrush", "phase" });
        case Role::wide:   return (kind.contains ("spatial") || called ({ "imager", "doubler", " adt", "haas", "widen", "dimension", "microshift" })) && ! called ({ "matrix", "surround", "binaural", "panner", "shuffler", "delay", "echo", "resonator" });
        case Role::reverb: return kind.contains ("reverb") || called ({ "verb", " hall", " plate", " room", "pro-r", "chamber" });
    }
    return false;
}

juce::String PlugInList::nameOf (const juce::PluginDescription& d)
{
    auto name = d.name;
    const auto drop = [&] (const char* end) { if (name.endsWith (end)) name = name.dropLastCharacters ((int) juce::String (end).length()); };
    drop (" Stereo");
    if (name.startsWith ("UADx ")) { name = name.substring (5); drop (" Compressor"); drop (" EQ"); drop (" Recorder"); }
    return name;
}

std::vector<PlugIn> PlugInList::found (Role role) const
{
    std::vector<PlugIn> list;
    {
        const juce::ScopedLock sl (lock);
        for (auto& i : items) for (auto& d : i.holds) if (fits (d, role)) list.push_back ({ nameOf (d), d.manufacturerName, d.createIdentifierString() });
    }
    std::sort (list.begin(), list.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });
    // The same one in several versions of a shell, or as mono and stereo: one is enough
    std::erase_if (list, [] (auto& p) { return p.name.endsWith (" Mono") || p.name.endsWith (" Mono/Stereo") || p.name.contains ("/5.") || p.name.contains (" 5."); });
    list.erase (std::unique (list.begin(), list.end(), [&] (auto& a, auto& b) { return a.name == b.name && a.maker == b.maker; }), list.end());
    return list;
}

bool PlugInList::find (const juce::String& id, juce::PluginDescription& out) const
{
    const juce::ScopedLock sl (lock);
    for (auto& i : items) for (auto& d : i.holds) if (d.createIdentifierString() == id) { out = d; return true; }
    return false;
}
}
