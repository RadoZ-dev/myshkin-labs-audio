#pragma once
#include "PresetManager.h"
#include "Brand.h"
#include "ProgramList.h"
#include "SwitchLearn.h"

namespace dbl
{

class TheDoubleProcessor final : public AudioProcessor,
                                 private Timer
{
public:
    TheDoubleProcessor();
    ~TheDoubleProcessor() override;

    void prepareToPlay (double sampleRate, int maxBlockSize) override;
    void releaseResources() override {}
    void reset() override                               { resetRequested = true; }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;
    void processBlockBypassed (AudioBuffer<float>&, MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }
    const String getName() const override               { return brand::productName; }
    bool acceptsMidi() const override                   { return true; }
    bool producesMidi() const override                  { return true; }
    double getTailLengthSeconds() const override        { return 0.5; }

    int getNumPrograms() override                       { return mysh::ProgramList::size; }
    int getCurrentProgram() override                    { return programs.current(); }
    void setCurrentProgram (int i) override             { programs.select (i); }
    const String getProgramName (int i) override        { return programs.name (i); }
    void changeProgramName (int, const String&) override {}

    void getStateInformation (MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    SharedResourcePointer<brand::LookAndFeel> lookAndFeel;
    AudioProcessorValueTreeState params;
    Engine engine;
    PresetManager presets;
    std::atomic<uint32> presetChanged { 0 };
    mysh::ProgramList programs;                     // Program Change n = preset n + 1

    // Built-in MIDI learn. Switches: tracking on/off, hold, next / previous preset. Knobs: 100 + index in knobIds.
    static constexpr int numActions = 4, actActive = 0, actHold = 1, actNext = 2, actPrev = 3, knobBase = 100;
    static String actionName (int target);
    static String describeKey (int key);
    int  getMapping (int target) const;
    void clearMapping (int target);
    void learn (int target)                     { learnTarget = target; }
    int  learning() const                       { return learnTarget.load(); }

private:
    enum SwitchMode { everyMessage = 0, pressFlips, whileHeld };

    void timerCallback() override;
    void readSettings();
    void handleMidi (const MidiBuffer&);
    void setSwitch (int action, bool on);

    Settings settings;
    std::atomic<float> *active, *hold, *input, *speed, *pitchMode, *bendRange, *legato, *gate, *pick, *velSens,
                       *transpose, *lowest, *channel, *tuning, *dynamics, *dry, *preview, *fsMode;

    // A footswitch acts on the sound at once; the parameter (and the screen) follow on the message thread.
    std::array<std::atomic<int>, 2> wanted;                         // -1 = nothing, 0 / 1 = new state
    std::atomic<int> presetSteps { 0 };
    std::atomic<float> *nextPreset = nullptr, *prevPreset = nullptr;
    bool lastNextParam = false, lastPrevParam = false;
    std::atomic<bool> stepsArmed { false };
    std::atomic<bool> resetRequested { false };

    std::array<std::atomic<int>, numActions> switchMap;
    std::array<std::atomic<int>, knobIds.size()> knobMap;
    std::array<std::atomic<float>, knobIds.size()> knobPending;
    std::atomic<int> learnTarget { -1 };
    std::array<bool, 128 * 16> ccHigh {};
    mysh::SwitchLearn switchLearn;
    MidiBuffer output;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TheDoubleProcessor)
};

} // namespace dbl
