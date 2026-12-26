#pragma once
#include "PluginProcessor.h"

namespace frz
{

class WhiteNightsEditor;

// Text button with a right-click MIDI learn menu
class LearnButton final : public TextButton
{
public:
    LearnButton (const String& text, WhiteNightsEditor& e, int t) : TextButton (text), editor (e), target (t) {}
    void mouseDown (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;
    void paintOverChildren (Graphics&) override;

private:
    WhiteNightsEditor& editor;
    int target;
};

class FreezePad;
class SpectrumView;
class Knob;

class WhiteNightsEditor final : public AudioProcessorEditor,
                                private Timer
{
public:
    explicit WhiteNightsEditor (WhiteNightsProcessor&);
    ~WhiteNightsEditor() override;

    void paint (Graphics&) override;
    void resized() override;

    void showLearnMenu (int target, Component& where);

    WhiteNightsProcessor& proc;

private:
    void timerCallback() override;
    void refreshPresets();
    void savePresetAs();

    TooltipWindow tooltips { this, 600 };

    ComboBox presetBox;
    LearnButton prevPreset { "<", *this, WhiteNightsProcessor::actPrev }, nextPreset { ">", *this, WhiteNightsProcessor::actNext };
    TextButton savePreset { "Save" }, saveAs { "Save as" }, deletePreset { "Delete" };

    std::array<TextButton, 3> modeButtons;
    ComboBox latchTap, fsMode;
    Label latchTapLabel, statusLabel;

    std::unique_ptr<SpectrumView> spectrum;
    std::unique_ptr<FreezePad> pad;
    LearnButton releaseButton { "RELEASE", *this, WhiteNightsProcessor::actRelease };
    std::vector<std::unique_ptr<Knob>> knobs;

    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment>> comboAtts;

    uint32 lastPresetChange = 0;
    int learnTargetShown = -1;
    float inLevel = 0.0f;
    Rectangle<int> headerArea, meterArea, knobArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WhiteNightsEditor)
};

} // namespace frz
