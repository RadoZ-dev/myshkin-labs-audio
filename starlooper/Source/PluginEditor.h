#pragma once
#include "PluginProcessor.h"

namespace looper
{

class TrackPanel;
// Button that offers MIDI learn on right-click
class StarLooperEditor;
class FootButton final : public TextButton,
                         private Timer
{
public:
    FootButton (const String& text, StarLooperEditor& e, int a) : TextButton (text), editor (e), action (a)
    {
        setTriggeredOnMouseDown (true);     // acts like a footswitch: on press
    }

    std::function<void()> onHold;           // held down for the hold time
    void mouseDown (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;
    void paintOverChildren (Graphics&) override;

private:
    void timerCallback() override;

    StarLooperEditor& editor;
    int action;
};


class StarLooperEditor final : public AudioProcessorEditor,
                               private Timer
{
public:
    explicit StarLooperEditor (StarLooperProcessor&);
    ~StarLooperEditor() override;

    void paint (Graphics&) override;
    void resized() override;

    StarLooperProcessor& proc;

    // right-click any footswitch button: MIDI learn menu
    void showMidiMenu (int action, Component& target);

private:
    void timerCallback() override;
    void refreshPresets();
    void savePresetAs();
    void showExportMenu();
    void updateExportButton();

    using ComboAtt  = AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAtt = AudioProcessorValueTreeState::SliderAttachment;

    ComboBox presetBox;
    FootButton prevPreset { "<", *this, StarLooperProcessor::actPrev }, nextPreset { ">", *this, StarLooperProcessor::actNext };
    TextButton savePreset { "Save" }, saveAs { "Save as" }, deletePreset { "Delete" };
    ComboBox playMode, switchMode, fsMode, tempoSrc;
    ToggleButton sync { "Sync" }, dry { "Dry through" }, autoRec { "Auto rec" }, holdClear { "Hold STOP = clear" };
    Slider holdTime;
    Slider fade, threshold, loopsLevel;
    Label fadeLabel, thresholdLabel, levelLabel, tempoLabel, modeLabel, switchLabel;
    FootButton allButton { "ALL START / STOP", *this, StarLooperProcessor::actAll };

    TextButton exportButton { "EXPORT LOOPS" };
    std::unique_ptr<FileChooser> chooser;
    uint32 lastExport = 0, exportedAt = 0;

    std::vector<std::unique_ptr<ComboAtt>> comboAtts;
    std::vector<std::unique_ptr<ButtonAtt>> buttonAtts;
    std::vector<std::unique_ptr<SliderAtt>> sliderAtts;

    std::array<std::unique_ptr<TrackPanel>, numTracks> panels;
    std::unique_ptr<Component> learnHint;

    uint32 lastPresetChange = 0;
    float inLevel = 0.0f;
    Rectangle<int> headerArea, meterArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StarLooperEditor)
};

} // namespace looper
