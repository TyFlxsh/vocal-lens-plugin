#pragma once
// The window. It knows nothing but Coach.h: one timer asks the Coach how things stand, and every press goes back to it.

#include "../Coach.h"
#include "Drawings.h"
#include "Page.h"
#include "Say.h"

namespace vl
{
class CoachView : public ui::Page,
                  public juce::FileDragAndDropTarget
{
public:
    explicit CoachView (vl::Coach&);
    ~CoachView() override;

    void paintOverChildren (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    struct Notice { ui::Words words; bool isProblem = false; };

    bool frame (float seconds) override;
    void paintPage (juce::Graphics&) override;
    void layOut() override;
    void paintLive (juce::Graphics&);
    void paintReference (juce::Graphics&);
    bool stage (float seconds);                             // which word stands there, in which colours, and how high
    void watch (float seconds);                             // what is still missing: song, voice or beat
    bool words();
    bool controls();
    bool levels();                                          // voice and beat on one scale, and the level that is wanted
    void paintLevels (juce::Graphics&);
    void takeFaders();
    bool notices();
    void hear (char side);
    void chooseReference();
    bool inCheck() const                                    { return check.step != Step::live; }

    Coach& coach;
    Live live;
    Check check;
    Reference reference;

    ui::Missing missing = ui::Missing::song;
    bool voiceSeen = false, beatSeen = false;
    float voiceWait = 0, beatWait = 0, beatGone = 0, nothingFor = 0;
    float shownOver = 0;                                    // moves in half dB, so the sentence does not flicker
    bool overShown = false, toneView = false, dropping = false, cardSkipped = false;
    size_t noticeAt = 0;
    juce::String dismissed;
    float tall = ui::kTall, rise = 1;                       // how high the graph may stand under the words, and the word coming up
    Curve pose {}, mine {}, theirs {};                      // the ground, and both songs beside each other as heights
    std::array<float, ui::kZones.size()> clear {};          // 1: the voice is over the beat there
    juce::Point<float> pressed { 640, 700 };                // where the next colours start

    ui::Text headline, detail;
    std::array<ui::Text, 3> help;                           // the steps of beatHelp()
    ui::Text stepName, noticeTitle, noticeLook, gainName, gainValue, quieter, louder, note, cardTitle, cardIdea, cardTask;
    ui::Button addReference, viewLive, viewTone, removeReference, leave;
    ui::Button nextNotice, dismissNotice;
    ui::Button start, goOn, play, keep, back, sideA, sideB, preferA, same, preferB, useIt, keepMix, done, takeOff, again, gainReset, skipCard;
    ui::Fader ear { true }, gain { false };
    ui::SettingsLine settings;
    juce::Point<float> warnSign;
    ui::Text wantName, wantValue, faderVoice, faderBeat, faderUnit;
    ui::Fader want { false };
    ui::Button match, unmatch, asReference;
    juce::TextEditor voiceFader, beatFader;
    bool levelsShown = false;
    float levelsAt = 0, voiceBar = 0, beatBar = 0;          // where they stand on the page, and how long the bars are, 0 to 1
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CoachView)
};
}
