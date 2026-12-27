#pragma once
#include "Engine.h"
#include "Brand.h"

namespace rack
{

// GuitaRack as an audio plugin. The same class runs inside Ableton (VST3)
// and inside the standalone app (JUCE's standalone wrapper owns the audio device).
class GuitaRackProcessor final : public AudioProcessor,
                                 private Timer
{
public:
    GuitaRackProcessor();
    ~GuitaRackProcessor() override;

    void prepareToPlay (double sampleRate, int maxBlockSize) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;
    using AudioProcessor::processBlock;

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }

    const String getName() const override               { return brand::productName; }
    bool acceptsMidi() const override                   { return true; }    // MP-100 via the DAW / standalone MIDI inputs
    bool producesMidi() const override                  { return false; }
    bool isMidiEffect() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 0.0; }

    // VST3 has no Program Change message: a DAW can only deliver one through the plugin's program
    // list, and only if there's more than one program. The list's length has to stay fixed, so it
    // always covers PC 0-127, whatever the number of presets.
    int getNumPrograms() override                       { return 128; }
    int getCurrentProgram() override;
    void setCurrentProgram (int) override;
    const String getProgramName (int) override;
    void changeProgramName (int, const String&) override {}

    void getStateInformation (MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void setStateInformationFromXml (const XmlElement& xml)  { restoreWarnings = engine.restore (xml); }
    StringArray takeRestoreWarnings()                   { auto w = restoreWarnings; restoreWarnings.clear(); return w; }

    // declared before the engine so it outlives every window the engine owns
    SharedResourcePointer<brand::LookAndFeel> lookAndFeel;
    Engine engine;

private:
    void timerCallback() override;                      // tells the DAW when the preset changed in here

    // triggers a DAW can MIDI-learn or put on a macro, for controllers it won't pass on
    AudioParameterBool* nextParam = nullptr;
    AudioParameterBool* prevParam = nullptr;
    bool lastNext = true, lastPrev = true;               // a project saved with one held down mustn't step on loading
    int reportedProgram = 0;

    AudioProcessLoadMeasurer loadMeasurer;
    StringArray restoreWarnings;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitaRackProcessor)
};

} // namespace rack
