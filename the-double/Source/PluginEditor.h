#pragma once
#include "PluginProcessor.h"

namespace dbl
{

class TheDoubleEditor;

// Text button with a right-click MIDI learn menu
class LearnButton final : public TextButton
{
public:
    LearnButton (const String& text, TheDoubleEditor& e, int t) : TextButton (text), editor (e), target (t) {}
    void mouseDown (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;
    void paintOverChildren (Graphics&) override;

private:
    TheDoubleEditor& editor;
    int target;
};

class DoubleView;
class Knob;

class TheDoubleEditor final : public AudioProcessorEditor,
                                private Timer
{
public:
    explicit TheDoubleEditor (TheDoubleProcessor&);
    ~TheDoubleEditor() override;

    void paint (Graphics&) override;
    void resized() override;

    void showLearnMenu (int target, Component& where);

    TheDoubleProcessor& proc;

private:
    void timerCallback() override;
    void refreshPresets();
    void savePresetAs();

    TooltipWindow tooltips { this, 600 };

    ComboBox presetBox;
    LearnButton prevPreset { "<", *this, TheDoubleProcessor::actPrev }, nextPreset { ">", *this, TheDoubleProcessor::actNext };
    TextButton savePreset { "Save" }, saveAs { "Save as" }, deletePreset { "Delete" };

    LearnButton activeButton { "TRACKING", *this, TheDoubleProcessor::actActive },
                holdButton   { "HOLD NOTE", *this, TheDoubleProcessor::actHold };
    std::array<TextButton, 3> speedButtons;
    ComboBox fsMode, input, pitchMode, bendRange, dynamics, lowest, channel;
    ToggleButton legato { "Legato" };
    std::array<Label, 6> labels;
    Label statusLabel;

    std::unique_ptr<DoubleView> view;
    std::vector<std::unique_ptr<Knob>> knobs;

    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment>> comboAtts;

    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment>> buttonAtts;

    uint32 lastPresetChange = 0;
    float inLevel = 0.0f;
    Rectangle<int> headerArea, meterArea, knobArea, optionArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TheDoubleEditor)
};

} // namespace dbl
