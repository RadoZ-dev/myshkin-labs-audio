#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Brand.h"
#include "ProgramList.h"
#include "SwitchLearn.h"
#include "FxLoopLink.h"

// What Myshkin Labs effects have in common: parameters, presets, footswitch / pedal learn, saved
// state, the header and the knobs. A product describes itself with a Spec, renders audio, and lays
// out its own controls.
namespace mysh
{
using namespace juce;

struct Switch
{
    const char* name;
    const char* param;          // a bool parameter
    bool state;                 // true: on/off (kept). false: a tap, like TUNE or TAP TEMPO
    bool inPresets = false;     // part of the sound, so presets set it
    bool momentary = false;     // on only while it's held, in every footswitch mode
};

struct FactoryPreset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values;      // everything else at its default
};

struct Spec
{
    String folder, extension;               // presets live in Myshkin Labs/<folder>/Presets/*.<extension>
    std::vector<Switch> switches;           // "Next preset" and "Previous preset" are added
    std::vector<const char*> knobs;         // parameters a pedal can learn
    std::vector<const char*> notInPresets;
    std::vector<FactoryPreset> factory;
    bool sidechain = false;                 // a second input, e.g. for a voice
};

inline constexpr const char* fsModeId = "fsMode";
inline constexpr const char* nextId = "presetNext";
inline constexpr const char* prevId = "presetPrev";

// ---- short ways to write a parameter layout ----
struct Layout
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    using Text = std::function<String (float, int)>;

    void choice (const char* pid, const String& name, const StringArray& items, int def);
    void toggle (const char* pid, const String& name, bool def);
    void number (const char* pid, const String& name, NormalisableRange<float>, float def, Text);
    void whole  (const char* pid, const String& name, int lo, int hi, int def, std::function<String (int, int)>);

    static String percent (float x, int)    { return String (roundToInt (x * 100.0f)) + "%"; }
    static String seconds (float x, int)    { return x < 1.0f ? String (roundToInt (x * 1000.0f)) + " ms" : String (x, 2) + " s"; }
    static String hertz   (float x, int)    { return x < 10.0f ? String (x, 2) + " Hz" : x < 100.0f ? String (x, 1) + " Hz" : x < 1000.0f ? String (roundToInt (x)) + " Hz" : String (x / 1000.0f, 2) + " kHz"; }
};

//==============================================================================
class Presets
{
public:
    Presets (AudioProcessorValueTreeState&, const Spec&);

    File folder() const;
    StringArray names() const;
    String current() const                          { return currentName; }
    void setCurrentNameOnly (const String& n)       { currentName = n; }
    bool save (const String&);
    bool load (const String&);
    bool remove (const String&);
    void step (int delta);

private:
    std::vector<RangedAudioParameter*> stored() const;
    File fileFor (const String& n) const            { return folder().getChildFile (File::createLegalFileName (n) + "." + spec.extension); }

    AudioProcessorValueTreeState& state;
    const Spec& spec;
    String currentName;
};

//==============================================================================
class PluginBase : public AudioProcessor,
                   private VST3ClientExtensions,
                   private Timer
{
public:
    PluginBase (Spec, Layout&&);
    ~PluginBase() override;

    // ---- the product ----
    virtual void prepareEngine (double sampleRate, int maxBlockSize) = 0;
    virtual void render (AudioBuffer<float>& io, int numInputChannels) = 0;
    virtual void tapped (int /*switchIndex*/) {}        // audio thread: a non-state switch was pressed
    virtual void onTimer() {}                           // message thread, 60 Hz
    virtual void noteReceived (const MidiMessage&) {}   // audio thread: a note that isn't anybody's footswitch

    // The knob for the guitar itself, in plugins that add their own sound to it: these can leave the guitar
    // out when GuitaRack has given them an FX loop. render() must then do so, also when switched off.
    virtual const char* guitarKnob() const { return nullptr; }
    bool wetOnly() const                                { return fxLoop.wetOnly(); }

    const AudioBuffer<float>* side = nullptr;           // in render(): the sidechain, if it's connected

    float value (const char* pid) const                 { return params.getRawParameterValue (pid)->load(); }
    bool switchOn (int index) const;                    // footswitches count at once, before the screen follows
    void setParameter (const char* pid, float plainValue);

    SharedResourcePointer<brand::LookAndFeel> lookAndFeel;
    const Spec spec;
    AudioProcessorValueTreeState params;
    Presets presets;
    ProgramList programs;                               // Program Change n = preset n + 1
    std::atomic<uint32> presetChanged { 0 };
    std::atomic<float> inputLevel { 0.0f };

    // ---- learn: targets are switches, then next / previous preset, then 100 + knob index ----
    static constexpr int maxSwitches = 8, knobBase = 100;
    int nextTarget() const                              { return (int) spec.switches.size(); }
    int prevTarget() const                              { return nextTarget() + 1; }
    int knobTarget (const String& pid) const;
    String targetName (int target) const;
    static String describeKey (int key);
    int  getMapping (int target) const;
    void clearMapping (int target);
    void learn (int target)                             { learnTarget = target; }
    int  learning() const                               { return learnTarget.load(); }

    // ---- AudioProcessor ----
    void prepareToPlay (double sampleRate, int maxBlockSize) override   { prepareEngine (sampleRate, maxBlockSize); }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;
    using AudioProcessor::processBlock;
    bool hasEditor() const override                     { return true; }
    const String getName() const override               { return brand::productName; }
    bool acceptsMidi() const override                   { return true; }
    bool producesMidi() const override                  { return false; }
    int getNumPrograms() override                       { return mysh::ProgramList::size; }
    int getCurrentProgram() override                    { return programs.current(); }
    void setCurrentProgram (int i) override             { programs.select (i); }
    VST3ClientExtensions* getVST3ClientExtensions() override    { return this; }
    const String getProgramName (int i) override        { return programs.name (i); }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    int32_t queryIAudioProcessor (const Steinberg::TUID id, void** obj) override
    {
        if (guitarKnob() != nullptr)
            return fxLoop.queryInterface (id, obj);

        *obj = nullptr;
        return Steinberg::kNoInterface;
    }

    fxloop::Link fxLoop;

protected:
    // audio thread: press a switch from somewhere else (e.g. a pad). The button follows
    void setSwitch (int index, bool on)                 { wanted[(size_t) index] = on ? 1 : 0; }

private:
    static BusesProperties buses (bool sidechain);
    enum SwitchMode { everyMessage = 0, pressFlips, whileHeld };

    void timerCallback() override;
    void handleMidi (const MidiBuffer&);
    void press (int target, bool on, bool isPress, bool canHold, int mode);
    std::atomic<int>* slotFor (int target);

    std::array<std::atomic<int>, maxSwitches> wanted;               // -1 = nothing, 0 / 1 = new state
    std::array<float, maxSwitches> lastTap {};
    std::array<std::atomic<int>, maxSwitches + 2> switchMap;
    std::vector<std::unique_ptr<std::atomic<int>>> knobMap;
    std::vector<std::unique_ptr<std::atomic<float>>> knobPending;
    std::atomic<int> learnTarget { -1 }, presetSteps { 0 };
    std::array<bool, 128 * 16> ccHigh {};
    SwitchLearn switchLearn;
    std::vector<std::atomic<float>*> switchValues;
    std::atomic<float>* fsMode = nullptr;
    std::array<std::atomic<float>*, 2> stepValues {};               // next / previous preset as parameters
    std::array<bool, 2> lastStep {};
    std::atomic<bool> stepsArmed { false };         // false: look at the switches first, act on changes only

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginBase)
};

//==============================================================================
class EditorBase;

// Right-click = learn a footswitch or pedal. Shows an amber frame while learning, a green dot when mapped.
class LearnButton final : public TextButton
{
public:
    LearnButton (const String& t, EditorBase& e, int tgt) : TextButton (t), editor (e), target (tgt) {}
    void mouseDown (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;
    void paintOverChildren (Graphics&) override;
    bool wasDown = false;

private:
    EditorBase& editor;
    int target;
};

class Knob final : public Component
{
public:
    Knob (EditorBase&, const char* pid, const String& title, Colour, const String& tip, bool bipolar);
    void resized() override;
    void paintOverChildren (Graphics&) override;
    void setTitle (const String& t)                     { name.setText (t, dontSendNotification); }

private:
    struct RightClickSlider final : public Slider
    {
        std::function<void()> onRightClick;
        void mouseDown (const MouseEvent& m) override   { if (m.mods.isPopupMenu() && onRightClick) onRightClick(); else Slider::mouseDown (m); }
        void mouseDrag (const MouseEvent& m) override   { if (! m.mods.isPopupMenu()) Slider::mouseDrag (m); }
        void mouseUp (const MouseEvent& m) override     { if (! m.mods.isPopupMenu()) Slider::mouseUp (m); }
    };

    EditorBase& editor;
    int target;
    RightClickSlider slider;
    Label name;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att;
};

// A choice parameter as a row (or grid) of buttons.
class ChoiceButtons final : public Component,
                            private Timer
{
public:
    ChoiceButtons (PluginBase&, const char* pid, const StringArray& labels, const StringArray& tips, Colour, int columns = 0);
    void resized() override;

private:
    void timerCallback() override;
    PluginBase& proc;
    const char* pid;
    Colour colour;
    int columns, shown = -1;
    OwnedArray<TextButton> buttons;
};

class LabelledCombo final : public Component
{
public:
    LabelledCombo (PluginBase&, const char* pid, const String& title, const String& tip);
    void resized() override;
    ComboBox box;

private:
    Label label;
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

//==============================================================================
class EditorBase : public AudioProcessorEditor,
                   private Timer
{
public:
    explicit EditorBase (PluginBase&);
    ~EditorBase() override;

    void paint (Graphics&) override;
    void resized() override;
    void showLearnMenu (int target, Component& where);

    PluginBase& base;

protected:
    // the product places its things in here; `row` is the line under the header, `content` the rest
    virtual void layout (Rectangle<int> row, Rectangle<int> content) = 0;
    virtual void tick (float inputLevel) = 0;           // 30 Hz

    Knob& addKnob (const char* pid, const String& title, Colour, const String& tip, bool bipolar = false);
    LearnButton& addSwitch (int index, const String& text, const String& tip, Colour);
    LabelledCombo& addCombo (const char* pid, const String& title, const String& tip);
    ChoiceButtons& addChoices (const char* pid, const StringArray& labels, const StringArray& tips, Colour, int columns = 0);

    std::vector<Rectangle<int>> panels;                 // drawn behind the controls
    static void spread (Rectangle<int> area, const std::vector<Component*>&, int gap = 3);

private:
    void timerCallback() override;
    void refreshPresets();
    void savePresetAs();

    TooltipWindow tooltips { this, 600 };
    ComboBox presetBox;
    LearnButton prevPreset, nextPreset;
    TextButton savePreset { "Save" }, saveAs { "Save as" }, deletePreset { "Delete" };
    ComboBox fsMode;
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> fsAtt;
    Label statusLabel;
    Knob* guitar = nullptr;
    OwnedArray<Component> owned;
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment>> buttonAtts;

    uint32 lastPresetChange = 0;
    float inLevel = 0.0f;
    Rectangle<int> headerArea, meterArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EditorBase)
};

} // namespace mysh
