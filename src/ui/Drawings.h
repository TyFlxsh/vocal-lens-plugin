#pragma once
// The settings on one line against the mix now.

#include "../Coach.h"
#include "Look.h"

namespace vl::ui
{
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
