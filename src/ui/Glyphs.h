#pragma once
// VocalLens's own typeface, drawn by formulas: capitals and figures whose width, height, weight, corners and teeth can slide while they are on the screen.
// The same letters as the web app's (ai-os/ai/mockups/type.js).

#include <juce_graphics/juce_graphics.h>
#include <vector>

namespace vl::ui
{
using Contour = std::vector<juce::Point<float>>;

struct Corners { float jag = 0, soft = 0; };                // jag: teeth on every curve and corner. soft: how far corners are rounded

// One letter in a box w wide and h high, from the top left. X: width of an upright stroke, Y: height of a level one. Unknown letters are empty.
std::vector<Contour> glyph (juce::juce_wchar letter, float w, float h, float X, float Y, Corners = {});

struct Letter { juce::juce_wchar c; float x, w; };
struct Line   { std::vector<Letter> letters; float unit = 0, end = 0; };

Line setLine (const juce::String&, float x, float width, float stem = 0.3f, float gap = 0.09f, float unit = 0);     // unit 0: fills the width
}
