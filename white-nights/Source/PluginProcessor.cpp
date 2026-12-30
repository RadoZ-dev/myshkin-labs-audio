#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace frz
{

WhiteNightsProcessor::WhiteNightsProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  AudioChannelSet::stereo(), true)
                        .withOutput ("Output", AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "WhiteNights", createLayout()),
      presets (params)
{
    auto raw = [this] (const char* pid) { return params.getRawParameterValue (pid); };
    mode = raw (id::mode);        latchTap = raw (id::latchTap); speed = raw (id::speed);     gliss = raw (id::gliss);
    layers = raw (id::layers);    decay = raw (id::decay);       capture = raw (id::capture); pitch = raw (id::pitch);
    octDown = raw (id::octDown);  octUp = raw (id::octUp);       tone = raw (id::tone);       drift = raw (id::drift);
    width = raw (id::width);      texture = raw (id::texture);   autoDb = raw (id::autoDb);   dry = raw (id::dry);
    wet = raw (id::wet);          fsMode = raw (id::fsMode);     freezeP = raw (id::freeze);  releaseP = raw (id::release);

    nextPreset = raw (id::presetNext);
    prevPreset = raw (id::presetPrev);

    for (auto& m : switchMap)   m = -1;
    for (auto& m : knobMap)     m = -1;
    for (auto& p : knobPending) p = -1.0f;

    programs.refresh (presets.names(), presets.current());
    startTimerHz (60);
}

WhiteNightsProcessor::~WhiteNightsProcessor()
{
    stopTimer();
}

bool WhiteNightsProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return (in == AudioChannelSet::mono() || in == AudioChannelSet::stereo())
        && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo());
}

void WhiteNightsProcessor::prepareToPlay (double sampleRate, int maxBlockSize)
{
    engine.prepare (sampleRate, maxBlockSize);
}

void WhiteNightsProcessor::readSettings()
{
    auto i = [] (std::atomic<float>* p) { return (int) std::lround (p->load()); };

    settings.mode = i (mode);               settings.latchTap = i (latchTap);
    settings.speed = speed->load();         settings.gliss = gliss->load();
    settings.layers = i (layers);           settings.decay = decay->load();
    settings.captureMs = capture->load();   settings.pitch = pitch->load();
    settings.octDown = octDown->load();     settings.octUp = octUp->load();
    settings.tone = tone->load();           settings.drift = drift->load();
    settings.width = width->load();         settings.texture = texture->load();
    settings.autoDb = autoDb->load();       settings.dry = fxLoop.wetOnly() ? 0.0f : dry->load();
    settings.wet = wet->load();
}

//==============================================================================
String WhiteNightsProcessor::actionName (int t)
{
    if (t >= knobBase)
        if (auto idx = t - knobBase; idx < (int) knobIds.size())
            return String (knobIds[(size_t) idx]).toUpperCase() + " knob";

    switch (t)
    {
        case actFreeze:  return "FREEZE";
        case actRelease: return "RELEASE";
        case actNext:    return "Next preset";
        case actPrev:    return "Previous preset";
        default:         return {};
    }
}

// key = type << 16 | channel << 8 | number; type 1 CC, 2 program change, 3 note
String WhiteNightsProcessor::describeKey (int key)
{
    if (key < 0)
        return "not mapped";

    const int type = key >> 16, ch = ((key >> 8) & 0xff) + 1, num = key & 0xff;
    return (type == 1 ? "CC " : type == 2 ? "PC " : "Note ") + String (num) + " (ch " + String (ch) + ")";
}

int WhiteNightsProcessor::getMapping (int t) const
{
    if (t >= knobBase)
        return t - knobBase < (int) knobMap.size() ? knobMap[(size_t) (t - knobBase)].load() : -1;

    return isPositiveAndBelow (t, numActions) ? switchMap[(size_t) t].load() : -1;
}

void WhiteNightsProcessor::clearMapping (int t)
{
    if (t >= knobBase && t - knobBase < (int) knobMap.size())   knobMap[(size_t) (t - knobBase)] = -1;
    else if (isPositiveAndBelow (t, numActions))                switchMap[(size_t) t] = -1;
}

void WhiteNightsProcessor::fireSwitch (int a, bool on, bool isPress, bool momentary)
{
    if (a == actFreeze && momentary)
    {
        engine.postFromAudioThread (on ? cmdHoldOn : cmdHoldOff);
        return;
    }

    if (! isPress)
        return;

    if (a == actFreeze)        engine.postFromAudioThread (cmdFreeze);
    else if (a == actRelease)  engine.postFromAudioThread (cmdRelease);
    else if (a == actNext)     ++presetSteps;
    else if (a == actPrev)     --presetSteps;
}

void WhiteNightsProcessor::handleMidi (const MidiBuffer& midi, bool everyChange, bool momentary)
{
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int ch = m.getChannel() - 1;
        int key = -1;
        bool on = true, press = true;

        if (m.isController())
        {
            const int idx = ch * 128 + m.getControllerNumber();
            on = m.getControllerValue() >= 64;
            press = everyChange ? true : (on && ! ccHigh[(size_t) idx]);
            ccHigh[(size_t) idx] = on;
            key = (1 << 16) | (ch << 8) | m.getControllerNumber();
        }
        else if (m.isProgramChange())
        {
            on = ! engine.held.load();          // momentary: a program change flips hold
            key = (2 << 16) | (ch << 8) | m.getProgramChangeNumber();
        }
        else if (m.isNoteOn() || m.isNoteOff())
        {
            on = m.isNoteOn();
            press = on;
            key = (3 << 16) | (ch << 8) | m.getNoteNumber();
        }

        if (key < 0)
            continue;

        if (switchLearn.isRelease (m, key))
        {
            everyChange = false;
            continue;
        }

        if (const int t = learnTarget.load(); t >= 0)
        {
            if (t >= knobBase)
            {
                if ((key >> 16) == 1)           // knobs follow a CC (expression pedal)
                {
                    knobMap[(size_t) (t - knobBase)] = key;
                    learnTarget = -1;
                }
            }
            else if (! (m.isNoteOff()))
            {
                for (auto& sm : switchMap)
                    if (sm.load() == key) sm = -1;

                switchMap[(size_t) t] = key;
                switchLearn.learned (m, key, getSampleRate());
                learnTarget = -1;
            }
            continue;
        }

        // a Program Change that isn't anybody's footswitch selects a preset
        if (m.isProgramChange() && std::none_of (switchMap.begin(), switchMap.end(), [key] (auto& x) { return x.load() == key; }))
            programs.select (m.getProgramChangeNumber());

        for (int a = 0; a < numActions; ++a)
            if (switchMap[(size_t) a].load() == key)
                fireSwitch (a, on, press, momentary);

        if ((key >> 16) == 1)
            for (size_t k = 0; k < knobMap.size(); ++k)
                if (knobMap[k].load() == key)
                    knobPending[k] = (float) m.getControllerValue() / 127.0f;
    }
}

void WhiteNightsProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    readSettings();

    const bool everyChange = fsMode->load() < 0.5f && ! switchLearn.foundMomentary();
    const bool momentary = settings.mode == modeMomentary;

    // footswitch parameters (Ableton MIDI Map / GuitaRack MIDI learn)
    const float fv = freezeP->load(), rv = releaseP->load();

    if (! stepsArmed)           // just loaded: switches saved as "on" aren't presses
    {
        lastFreeze = fv;
        lastRelease = rv;
    }

    if ((fv > 0.5f) != (lastFreeze > 0.5f))
        fireSwitch (actFreeze, fv > 0.5f, everyChange || fv > 0.5f, momentary);

    if ((rv > 0.5f) != (lastRelease > 0.5f))
        fireSwitch (actRelease, rv > 0.5f, everyChange || rv > 0.5f, false);

    lastFreeze = fv;
    lastRelease = rv;

    // next / previous preset as parameters, for DAWs that map controllers to parameters.
    // (The first block only looks: a project saved with one held down mustn't step on loading.)
    auto stepParam = [this, everyChange] (std::atomic<float>* p, bool& last, int delta)
    {
        const bool is = p->load() > 0.5f;

        if (is != last && (is || everyChange))
            presetSteps += delta;

        last = is;
    };

    if (! stepsArmed)
    {
        stepsArmed = true;
        lastNextParam = nextPreset->load() > 0.5f;
        lastPrevParam = prevPreset->load() > 0.5f;
    }

    stepParam (nextPreset, lastNextParam, 1);
    stepParam (prevPreset, lastPrevParam, -1);

    handleMidi (midi, everyChange, momentary);
    switchLearn.advance (buffer.getNumSamples());
    midi.clear();

    auto main = getBusBuffer (buffer, false, 0);
    engine.process (main, getMainBusNumInputChannels(), settings);

    for (int ch = getMainBusNumOutputChannels(); ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
}

void WhiteNightsProcessor::timerCallback()
{
    switchLearn.apply (fsMode->load() < 0.5f, [this] { if (auto* p = params.getParameter (id::fsMode)) p->setValueNotifyingHost (p->convertTo0to1 (1.0f)); });

    const int steps = presetSteps.exchange (0);

    if (steps != 0)
    {
        presets.step (steps);
        ++presetChanged;
    }

    if (programs.poll (presets, *this))
        ++presetChanged;

    for (size_t k = 0; k < knobPending.size(); ++k)
    {
        const float v = knobPending[k].exchange (-1.0f);

        if (v >= 0.0f)
            if (auto* p = params.getParameter (knobIds[k]))
                p->setValueNotifyingHost (v);
    }
}

AudioProcessorEditor* WhiteNightsProcessor::createEditor()
{
    return new WhiteNightsEditor (*this);
}

void WhiteNightsProcessor::getStateInformation (MemoryBlock& dest)
{
    auto state = params.copyState();
    state.setProperty ("preset", presets.current(), nullptr);

    String sw, kn;
    for (auto& m : switchMap) sw << m.load() << " ";
    for (auto& m : knobMap)   kn << m.load() << " ";
    state.setProperty ("switchMap", sw.trim(), nullptr);
    state.setProperty ("knobMap", kn.trim(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void WhiteNightsProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (params.state.getType()))
        {
            auto tree = ValueTree::fromXml (*xml);
            presets.setCurrentNameOnly (tree.getProperty ("preset").toString());

            const auto sw = StringArray::fromTokens (tree.getProperty ("switchMap").toString(), " ", {});
            const auto kn = StringArray::fromTokens (tree.getProperty ("knobMap").toString(), " ", {});

            for (int a = 0; a < numActions; ++a)
                switchMap[(size_t) a] = a < sw.size() ? sw[a].getIntValue() : -1;

            for (int k = 0; k < (int) knobMap.size(); ++k)
                knobMap[(size_t) k] = k < kn.size() ? kn[k].getIntValue() : -1;

            params.replaceState (tree);
            stepsArmed = false;
            programs.restored (presets.names(), presets.current());
            ++presetChanged;
        }
}

} // namespace frz

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new frz::WhiteNightsProcessor();
}
