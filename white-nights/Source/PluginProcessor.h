#pragma once
#include "PresetManager.h"
#include "Brand.h"
#include "ProgramList.h"
#include "SwitchLearn.h"
#include "FxLoopLink.h"

namespace frz
{

class WhiteNightsProcessor final : public AudioProcessor,
                                   private VST3ClientExtensions,
                                   private Timer
{
public:
    WhiteNightsProcessor();
    ~WhiteNightsProcessor() override;

    void prepareToPlay (double sampleRate, int maxBlockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;
    using AudioProcessor::processBlock;

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }
    const String getName() const override               { return brand::productName; }
    bool acceptsMidi() const override                   { return true; }
    bool producesMidi() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 8.0; }

    int getNumPrograms() override                       { return mysh::ProgramList::size; }
    int getCurrentProgram() override                    { return programs.current(); }
    void setCurrentProgram (int i) override             { programs.select (i); }
    const String getProgramName (int i) override        { return programs.name (i); }
    void changeProgramName (int, const String&) override {}
    VST3ClientExtensions* getVST3ClientExtensions() override    { return this; }

    void getStateInformation (MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    SharedResourcePointer<brand::LookAndFeel> lookAndFeel;
    AudioProcessorValueTreeState params;
    Engine engine;
    PresetManager presets;
    std::atomic<uint32> presetChanged { 0 };
    mysh::ProgramList programs;                     // Program Change n = preset n + 1

    // Built-in MIDI learn (so the MP-100 / an expression pedal works in the standalone app too).
    // Switch actions: 0 FREEZE, 1 RELEASE, 2 next preset, 3 previous preset. Knobs: 100 + index in knobIds.
    static constexpr int numActions = 4, actFreeze = 0, actRelease = 1, actNext = 2, actPrev = 3, knobBase = 100;
    static String actionName (int target);
    static String describeKey (int key);
    int  getMapping (int target) const;
    void clearMapping (int target);
    void learn (int target)                     { learnTarget = target; }
    int  learning() const                       { return learnTarget.load(); }

private:
    int32_t queryIAudioProcessor (const Steinberg::TUID id, void** obj) override    { return fxLoop.queryInterface (id, obj); }
    fxloop::Link fxLoop;                        // GuitaRack's FX loop: the freeze without the guitar

    void timerCallback() override;
    void readSettings();
    void handleMidi (const MidiBuffer&, bool everyChange, bool momentary);
    void fireSwitch (int action, bool on, bool isPress, bool momentary);

    Settings settings;
    std::atomic<float> *mode, *latchTap, *speed, *gliss, *layers, *decay, *capture, *pitch, *octDown, *octUp,
                       *tone, *drift, *width, *texture, *autoDb, *dry, *wet, *fsMode, *freezeP, *releaseP;
    float lastFreeze = 0.0f, lastRelease = 0.0f;
    std::atomic<int> presetSteps { 0 };
    std::atomic<float> *nextPreset = nullptr, *prevPreset = nullptr;
    bool lastNextParam = false, lastPrevParam = false;
    std::atomic<bool> stepsArmed { false };

    std::array<std::atomic<int>, numActions> switchMap;
    std::array<std::atomic<int>, knobIds.size()> knobMap;           // CC key per knob
    std::array<std::atomic<float>, knobIds.size()> knobPending;     // value from MIDI, applied on the message thread
    std::atomic<int> learnTarget { -1 };
    std::array<bool, 128 * 16> ccHigh {};
    mysh::SwitchLearn switchLearn;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WhiteNightsProcessor)
};

} // namespace frz
