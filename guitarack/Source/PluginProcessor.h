#pragma once
#include "Engine.h"
#include "Brand.h"

namespace rack
{

// GuitaRack as an audio plugin. The same class runs inside Ableton (VST3)
// and inside the standalone app (JUCE's standalone wrapper owns the audio device).
class GuitaRackProcessor final : public AudioProcessor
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

    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const String getProgramName (int) override          { return {}; }
    void changeProgramName (int, const String&) override {}

    void getStateInformation (MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void setStateInformationFromXml (const XmlElement& xml)  { restoreWarnings = engine.restore (xml); }
    StringArray takeRestoreWarnings()                   { auto w = restoreWarnings; restoreWarnings.clear(); return w; }

    // declared before the engine so it outlives every window the engine owns
    SharedResourcePointer<brand::LookAndFeel> lookAndFeel;
    Engine engine;

private:
    AudioProcessLoadMeasurer loadMeasurer;
    StringArray restoreWarnings;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitaRackProcessor)
};

} // namespace rack
