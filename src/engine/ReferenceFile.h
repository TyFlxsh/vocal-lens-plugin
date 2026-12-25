#pragma once
// Reads a finished song, or a .vocallens-reference.json made by Core, into a Reference. Nothing in a file is trusted.

#include "../Coach.h"
#include <functional>

namespace vl
{
// `problem` holds a sentence for the user when it did not work. Takes about a second per song: call it on a background thread.
Reference readReference (const juce::File&, const std::function<bool()>& shouldStop);

// The part that a reference file and a saved project share
juce::var toJson (const Reference&);
bool fromJson (const juce::var&, Reference&);                   // false, and nothing changed, when anything in it is not as it should be
}
