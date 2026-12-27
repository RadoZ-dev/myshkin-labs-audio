#pragma once
#include "PresetManager.h"
#include "Brand.h"
#include "ProgramList.h"

namespace looper
{

class StarLooperProcessor final : public AudioProcessor,
                                  private Timer
{
public:
    StarLooperProcessor();
    ~StarLooperProcessor() override;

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
    double getTailLengthSeconds() const override        { return 0.0; }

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

    // Built-in MIDI learn, so the MP-100 works in the standalone app too (no DAW needed).
    // Actions: loop k * 4 + (0 rec/play, 1 stop, 2 clear, 3 undo/redo), then all start/stop, next, previous preset.
    static constexpr int numActions = numTracks * 4 + 3;
    static constexpr int actAll = numTracks * 4, actNext = actAll + 1, actPrev = actAll + 2;
    static String actionName (int a);
    static String describeKey (int key);
    int  getMapping (int action) const          { return midiMap[(size_t) action].load(); }
    void clearMapping (int action)              { midiMap[(size_t) action] = -1; }
    void learn (int action)                     { learnAction = action; }
    int  learning() const                       { return learnAction.load(); }

private:
    void timerCallback() override;
    void readSettings();

    Settings settings;
    struct TrackPtrs { std::atomic<float> *input, *level, *pan, *reverse, *oneShot, *measure, *recAction,
                                          *startMode, *stopMode, *quantize, *repeats; };
    std::array<TrackPtrs, numTracks> tp {};
    std::atomic<float> *playMode, *switchMode, *sync, *dry, *autoRec, *autoRecDb, *fade, *bpm, *loopsLevel, *fsMode, *tempoSrc;

    struct Trigger { std::atomic<float>* value; int action; float last = 0.0f; };
    std::vector<Trigger> triggers;
    std::atomic<float>* nextPreset; std::atomic<float>* prevPreset;
    float lastNext = 0.0f, lastPrev = 0.0f;
    std::atomic<bool> justLoaded { false };        // a project was opened: switches saved as "on" aren't presses
    std::atomic<int> presetSteps { 0 };
    std::array<std::atomic<int>, numActions> midiMap;
    std::atomic<int> learnAction { -1 };
    std::array<bool, 128 * 16> ccHigh {};
    void handleMidi (const MidiBuffer&, bool everyChange);
    void fireAction (int a);
    void switchDown (int a)     { auto& h = holds[(size_t) a]; h.down = true; h.since = clock; h.done = false; }
    void switchUp (int a)       { holds[(size_t) a].down = false; }
    void checkHolds();

    // hold detection (needs switches that report release: "Press only" mode, or notes)
    struct Hold { bool down = false, done = false; int64 since = 0; };
    std::array<Hold, numTracks * 4 + 3> holds {};
    int64 clock = 0;
    std::atomic<float> *holdClear = nullptr, *holdTime = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StarLooperProcessor)
};

} // namespace looper
