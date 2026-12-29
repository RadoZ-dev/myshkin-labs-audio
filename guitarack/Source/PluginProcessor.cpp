#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace rack
{

GuitaRackProcessor::GuitaRackProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  AudioChannelSet::stereo(), true)    // guitar on 1, mic on 2
                        .withOutput ("Output", AudioChannelSet::stereo(), true))
{
    engine.runningAsPlugin = ! JUCEApplicationBase::isStandaloneApp();
    addParameter (nextParam = new AudioParameterBool (ParameterID { "presetNext", 1 }, "Next preset", false));
    addParameter (prevParam = new AudioParameterBool (ParameterID { "presetPrev", 1 }, "Previous preset", false));
    startTimer (50);
}

GuitaRackProcessor::~GuitaRackProcessor()
{
    stopTimer();
    engine.closeAllPluginWindows();
}

bool GuitaRackProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return (in == AudioChannelSet::mono() || in == AudioChannelSet::stereo())
        && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo());
}

void GuitaRackProcessor::prepareToPlay (double sampleRate, int maxBlockSize)
{
    loadMeasurer.reset (sampleRate, maxBlockSize);
    engine.prepare (sampleRate, maxBlockSize);
}

void GuitaRackProcessor::releaseResources()
{
    engine.release();
}

//==============================================================================
int GuitaRackProcessor::getCurrentProgram()
{
    return jlimit (0, getNumPrograms() - 1, engine.pendingPreset.load());
}

void GuitaRackProcessor::setCurrentProgram (int index)
{
    engine.programChangeFromHost (index);
}

const String GuitaRackProcessor::getProgramName (int index)
{
    if (isPositiveAndBelow (index, (int) engine.presets.size()))
        return engine.presets[(size_t) index]->name;

    return "(no preset " + String (index + 1) + ")";
}

void GuitaRackProcessor::timerCallback()
{
    engine.recorder.service (engine.getSampleRate());       // also while the window is closed

    const int now = getCurrentProgram();

    if (now != reportedProgram)
    {
        reportedProgram = now;
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
    }
}

//==============================================================================
void GuitaRackProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    auto pressed = [] (AudioParameterBool& p, bool& last)
    {
        const bool on = p.get(), hit = on && ! last;
        last = on;
        return hit;
    };

    if (pressed (*nextParam, lastNext))  engine.stepPreset (1);
    if (pressed (*prevParam, lastPrev))  engine.stepPreset (-1);

    {
        AudioProcessLoadMeasurer::ScopedTimer timer (loadMeasurer, buffer.getNumSamples());
        engine.process (buffer, getTotalNumInputChannels(), getTotalNumOutputChannels(), midi, getPlayHead());
    }

    engine.cpuLoad = (float) loadMeasurer.getLoadAsProportion();
    midi.clear();
}

AudioProcessorEditor* GuitaRackProcessor::createEditor()
{
    return new GuitaRackEditor (*this);
}

void GuitaRackProcessor::getStateInformation (MemoryBlock& dest)
{
    if (auto xml = engine.toXml())
        copyXmlToBinary (*xml, dest);
}

void GuitaRackProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        restoreWarnings = engine.restore (*xml);
}

} // namespace rack

// JUCE's entry point for every plugin format
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new rack::GuitaRackProcessor();
}
