#pragma once
// "Choose the compressor for Ride": the floor rises like a curtain and carries the user's own plug-ins. The knobs above it stay in reach,
// so a tool can be turned while what runs it is swapped.

#include "../Picker.h"
#include "../Studio.h"
#include "Page.h"

namespace vl::ui
{
// Names to choose from: all presets with the way to keep your own, or plug-ins
class PresetList : private juce::ListBoxModel, public juce::ListBox, public Scaled
{
public:
    PresetList();
    void show (std::vector<PresetInfo>, int chosen);
    std::function<void (int)> pick;                         // -1: save these settings
    std::function<void()> leave;
    std::function<bool (const juce::KeyPress&)> typed;
    juce::String last { "Save these settings" };           // the row under the names. Empty: none
private:
    int getNumRows() override                               { return (int) list.size() + (last.isEmpty() ? 0 : 1); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool chosen) override;
    juce::String getNameForRow (int row) override           { return row < (int) list.size() ? list[(size_t) row].name : last; }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override { returnKeyPressed (row); }
    void returnKeyPressed (int row) override                { if (pick) pick (row < (int) list.size() ? row : -1); }
    bool keyPressed (const juce::KeyPress&) override;
    void mouseMove (const juce::MouseEvent& e) override     { selectRow (getRowContainingPosition (e.x, e.y)); }
    std::vector<PresetInfo> list;
    int now = 0;
};

class PickerView : public juce::Component, public Scaled
{
public:
    PickerView (Picker&, Studio&);

    static int  roleFor (int module);                       // -1: nothing can stand in for this tool
    juce::String runsOn (int role);                         // "VocalLens", or "1176 + LA-2A"
    void show (int role);
    void shut();
    bool isUp() const                                       { return up; }
    void sit (const Place&);                                // where the page is
    std::function<void()> left;

    bool tick (float seconds) override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;
    static constexpr float kTop = 322, kFoot = 636;         // on the page

private:
    struct Tie { juce::String from, to, by; Control control; float shown = 0, was = 0; bool learns = false; };       // one of VocalLens's controls and what it moves
    struct Slot : Button                                    // the plug-in's name, set like the names of the tools
    {
        Slot() : Button ("", Kind::quiet) { mayShorten(); onFloor = true; }
        void paintButton (juce::Graphics&, bool, bool) override;
    };
    struct Search : juce::TextEditor { bool keyPressed (const juce::KeyPress&) override; juce::ListBox* rows = nullptr; };
    void refresh();                                         // what the plug-ins are doing
    void fill();                                            // the list
    void pick (int row);
    juce::String says() const;
    int seat() const                                        { return shown <= (int) Role::comp ? shown + slot : shown + 1; }

    Picker& picker;
    Studio& studio;
    Place page;
    int shown = 0, slot = 0;
    bool up = false, wasLooking = false;
    float rise = 0, wait = 0;
    std::vector<Tie> ties;
    std::array<vl::Place, kSeats> places;
    std::vector<juce::String> ids;                          // of the rows
    const Skin* worn = nullptr;
    juce::String runs;

    Slot first, second;
    Button window { "Open its own window", Button::Kind::quiet },
           again { "Look for new ones", Button::Kind::quiet }, close { "Close", Button::Kind::quiet };
    Text words { 15, 400 }, looks { 13, 400, juce::Justification::centredLeft };
    PresetList rows;
    Search search;
};
}
