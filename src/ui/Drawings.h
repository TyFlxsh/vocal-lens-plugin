#pragma once
// Two small drawings: seconds of singing as lights that come into focus, and the settings on one line against the mix now.

#include "../Coach.h"
#include "Look.h"

namespace vl::ui
{
class Progress : public juce::Component, public Scaled
{
public:
    Progress();
    void set (float seconds, float needed);
    int  widthFor() const;
    void paint (juce::Graphics&) override;

private:
    float seconds = 0, needed = 10;
};

class SettingsLine : public juce::Component, public Scaled
{
public:
    SettingsLine();
    void set (const Result&);
    void paint (juce::Graphics&) override;

private:
    Result result;
};
}
