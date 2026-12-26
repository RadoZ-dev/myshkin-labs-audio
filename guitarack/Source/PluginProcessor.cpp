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
}

GuitaRackProcessor::~GuitaRackProcessor()
{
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

void GuitaRackProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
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
