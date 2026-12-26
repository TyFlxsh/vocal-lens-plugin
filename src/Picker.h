#pragma once
// What the window needs to know about the plug-ins that stand in for VocalLens's own sound. VocalLens's controls keep their meaning whatever is chosen here.

#include <juce_core/juce_core.h>

namespace vl
{
enum class Role { eq, ess, comp, warm, reverb, wide };          // Clean and Tone, De-ess, Ride, Warm, Space, Wide
enum Seat { seatEq, seatEss, seatComp1, seatComp2, seatWarm, seatReverb, seatWide, kSeats };      // projects save these numbers: add new ones at the end only. Wide runs after Warm and before the reverb
inline Role roleOf (int seat)                   { return seat < seatComp2 ? (Role) seat : (Role) (seat - 1); }

struct PlugIn { juce::String name, maker, id; };
struct Place
{
    enum class State { own, loading, learning, ready, missing, failed };
    State state = State::own;                                   // own: VocalLens itself
    juce::String name, id, problem;
    bool helped = false;                                        // it does not reach all of it, and VocalLens adds the rest
    float progress = 0;                                         // of the learning, 0 to 1
    std::vector<std::pair<juce::String, juce::String>> holds;   // VocalLens's control, and the plug-in's own controls it moves
    bool open = false;                                          // its own window
};

class Picker
{
public:
    virtual ~Picker() = default;
    struct Looking { bool now = false; int done = 0, all = 0; };
    virtual void look (bool again) = 0;                         // searches this computer for plug-ins, in the background. What is known already is not opened again; what failed only with `again`
    virtual Looking looking() = 0;
    virtual std::vector<PlugIn> found (Role) = 0;
    virtual Place place (int seat) = 0;
    virtual void choose (int seat, const juce::String& id) = 0; // empty: back to VocalLens itself
    virtual void openWindow (int seat) = 0;
};
}
