#pragma once
#include "Engine.h"
#include "Brand.h"
#include "SequencerPanel.h"

namespace rack
{

// Set by the standalone app; empty inside a DAW (the DAW owns the audio device there).
inline std::function<void()> showStandaloneAudioSettings;

//==============================================================================
// One vertical plugin chain: rows of [on/off] [name -> editor] [menu], plus "Add".
class ChainView final : public Component
{
public:
    ChainView (Engine&, int section, std::function<void (const String&)> status);

    void refresh();
    void setTitle (const String& t)     { title = t; repaint(); }
    void setAccent (Colour c);
    void paint (Graphics&) override;
    void resized() override;

private:
    struct Row;
    void showAddMenu();
    void handleMenu (int index, Slot*, int result);
    void addToLoop (int index, Slot*, const PluginDescription&);
    Array<PluginDescription> effects() const;           // the scanned plugins that can process the guitar

    Engine& engine;
    const int section;
    String title;
    Colour accent { brand::colours::neon };
    std::function<void (const String&)> setStatus;
    TextButton addButton { "+ Add plugin" };
    OwnedArray<Row> rows;
    std::vector<std::pair<Slot*, bool>> cached;     // and whether it's in an FX loop
};

//==============================================================================
class MainComponent final : public Component,
                            private Timer
{
public:
    explicit MainComponent (Engine&);
    ~MainComponent() override;

    void paint (Graphics&) override;
    void resized() override;
    void showWarnings (const StringArray&);

private:
    void timerCallback() override;
    void launchDialog (Component* content, const String& title);
    void showSessionMenu();
    void refreshAll();
    void setStatus (const String&);
    void showAudioSettings();
    void showPluginList();
    void showMidiMap();
    void renameCurrentPreset();

    Engine& engine;
    uint32 lastChange = 0xffffffff;
    float inMeter = 0.0f, outMeter = 0.0f;
    Rectangle<int> inMeterArea, outMeterArea, headerArea;
    std::vector<Component::SafePointer<DialogWindow>> dialogs;
    std::unique_ptr<FileChooser> chooser;

    TextButton audioBtn { "Audio / MIDI" }, pluginsBtn { "Plugins" }, midiBtn { "MIDI map" }, sessionBtn { "Session" };
    TextButton recBtn { "Record" };
    uint32 lastRecMessage = 0;
    TextButton micBtn { "Mic out" };
    Slider micGain;
    float micMeter = 0.0f;
    Rectangle<int> micMeterArea;
    TextButton seqBtn { "Sequencers" }, tapBtn { "Tap" };
    Slider bpmSlider;
    Label tempoLabel { {}, "Tempo" };
    Rectangle<int> beatArea;
    int lastBeatShown = -1;
    double lastBeatValue = 0.0;
    int beatStillTicks = 100;     // timer ticks since the beat clock last moved
    TapTempo uiTapper;
    Slider inGain, master;
    Label inLabel { {}, "In" }, masterLabel { {}, "Master" }, cpuLabel, latencyLabel, status;

    ComboBox presetBox, modeBox;
    TextButton newBtn { "New" }, dupBtn { "Copy" }, renBtn { "Rename" }, delBtn { "Delete" }, upBtn { "Up" }, downBtn { "Down" };
    TextButton abBtn { "A" };
    Slider mixSlider;
    Label mixLabel { {}, "A / B mix" };
    StringArray presetNames;

    ChainView inputView, aView, bView, outputView, micView;
    int micRows = 1;
    SequencerPanel seqPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace rack
