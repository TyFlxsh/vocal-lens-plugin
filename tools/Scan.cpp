// Opens one plug-in file and writes down what is in it. A program of its own, so that a plug-in that crashes or hangs takes nothing else with it.
//   VocalLensScan <file.vst3> <list.xml>
#include <juce_audio_processors/juce_audio_processors.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

int main (int argc, char** argv)
{
    if (argc < 3) return 2;
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);      // a plug-in that crashes just ends this program, without a message that waits for somebody
    juce::ScopedJuceInitialiser_GUI gui;
    juce::VST3PluginFormat vst3;
    juce::OwnedArray<juce::PluginDescription> found;
    vst3.findAllTypesForFile (found, juce::String::fromUTF8 (argv[1]));
    juce::XmlElement list ("PLUGINS");
    for (auto* d : found) if (! d->isInstrument) list.addChildElement (d->createXml().release());
    return list.writeTo (juce::File (juce::String::fromUTF8 (argv[2]))) ? 0 : 3;
}
