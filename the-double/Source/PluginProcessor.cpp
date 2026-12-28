#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace dbl
{

TheDoubleProcessor::TheDoubleProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  AudioChannelSet::stereo(), true)
                        .withOutput ("Output", AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "TheDouble", createLayout()),
      presets (params)
{
    auto raw = [this] (const char* pid) { return params.getRawParameterValue (pid); };
    active = raw (id::active);        hold = raw (id::hold);            input = raw (id::input);
    speed = raw (id::speed);          pitchMode = raw (id::pitchMode);  bendRange = raw (id::bendRange);
    legato = raw (id::legato);        gate = raw (id::gate);            pick = raw (id::pick);
    velSens = raw (id::velSens);      transpose = raw (id::transpose);  lowest = raw (id::lowest);
    channel = raw (id::channel);      tuning = raw (id::tuning);        dynamics = raw (id::dynamics);
    dry = raw (id::dry);              preview = raw (id::preview);      fsMode = raw (id::fsMode);

    for (auto& w : wanted)      w = -1;
    nextPreset = raw (id::presetNext);
    prevPreset = raw (id::presetPrev);

    for (auto& m : switchMap)   m = -1;
    for (auto& m : knobMap)     m = -1;
    for (auto& p : knobPending) p = -1.0f;

    programs.refresh (presets.names(), presets.current());
    startTimerHz (60);
}

TheDoubleProcessor::~TheDoubleProcessor()
{
    stopTimer();
}

bool TheDoubleProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return (in == AudioChannelSet::mono() || in == AudioChannelSet::stereo())
        && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo());
}

void TheDoubleProcessor::prepareToPlay (double sampleRate, int maxBlockSize)
{
    output.ensureSize (4096);
    engine.prepare (sampleRate, maxBlockSize);
}

void TheDoubleProcessor::readSettings()
{
    auto i = [] (std::atomic<float>* p) { return (int) std::lround (p->load()); };
    auto on = [this] (std::atomic<float>* p, size_t w) { const int now = wanted[w].load(); return now >= 0 ? now > 0 : p->load() > 0.5f; };

    settings.active = on (active, 0);           settings.hold = on (hold, 1);
    settings.input = i (input);                 settings.speed = i (speed);
    settings.pitchMode = i (pitchMode);         settings.bendRange = bendRanges[(size_t) jlimit (0, (int) std::size (bendRanges) - 1, i (bendRange))];
    settings.legato = legato->load() > 0.5f;    settings.gateDb = gate->load();
    settings.pick = pick->load();               settings.velSens = velSens->load();
    settings.transpose = i (transpose);         settings.lowestNote = i (lowest);
    settings.channel = jlimit (1, 16, i (channel));
    settings.tuning = tuning->load();           settings.dynamics = i (dynamics);
    settings.dry = dry->load();                 settings.preview = preview->load();
}

//==============================================================================
String TheDoubleProcessor::actionName (int t)
{
    if (t >= knobBase)
        if (auto idx = t - knobBase; idx < (int) knobIds.size())
            return String (knobIds[(size_t) idx]).toUpperCase() + " knob";

    switch (t)
    {
        case actActive:  return "Tracking on/off";
        case actHold:    return "HOLD";
        case actNext:    return "Next preset";
        case actPrev:    return "Previous preset";
        default:         return {};
    }
}

// key = type << 16 | channel << 8 | number; type 1 CC, 2 program change, 3 note
String TheDoubleProcessor::describeKey (int key)
{
    if (key < 0)
        return "not mapped";

    const int type = key >> 16, ch = ((key >> 8) & 0xff) + 1, num = key & 0xff;
    return (type == 1 ? "CC " : type == 2 ? "PC " : "Note ") + String (num) + " (ch " + String (ch) + ")";
}

int TheDoubleProcessor::getMapping (int t) const
{
    if (t >= knobBase)
        return isPositiveAndBelow (t - knobBase, (int) knobMap.size()) ? knobMap[(size_t) (t - knobBase)].load() : -1;

    return isPositiveAndBelow (t, numActions) ? switchMap[(size_t) t].load() : -1;
}

void TheDoubleProcessor::clearMapping (int t)
{
    if (t >= knobBase && t - knobBase < (int) knobMap.size())   knobMap[(size_t) (t - knobBase)] = -1;
    else if (isPositiveAndBelow (t, numActions))                switchMap[(size_t) t] = -1;
}

void TheDoubleProcessor::setSwitch (int a, bool on)
{
    if (a == actActive || a == actHold)
        wanted[(size_t) a] = on ? 1 : 0;
}

void TheDoubleProcessor::handleMidi (const MidiBuffer& midi)
{
    int mode = (int) std::lround (fsMode->load());

    if (mode == everyMessage && switchLearn.foundMomentary())
        mode = pressFlips;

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
            press = mode == everyMessage || (on && ! ccHigh[(size_t) idx]);
            ccHigh[(size_t) idx] = on;
            key = (1 << 16) | (ch << 8) | m.getControllerNumber();
        }
        else if (m.isProgramChange())
        {
            key = (2 << 16) | (ch << 8) | m.getProgramChangeNumber();
        }
        else if (m.isNoteOn() || m.isNoteOff())
        {
            on = press = m.isNoteOn();
            key = (3 << 16) | (ch << 8) | m.getNoteNumber();
        }

        if (key < 0)
            continue;

        if (switchLearn.isRelease (m, key))
        {
            if (mode == everyMessage) mode = pressFlips;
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
            else if (! m.isNoteOff())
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
        {
            if (switchMap[(size_t) a].load() != key)
                continue;

            if (a <= actHold)
            {
                const int pendingState = wanted[(size_t) a].load();
                const bool now = pendingState >= 0 ? pendingState > 0 : (a == actActive ? active : hold)->load() > 0.5f;

                if (mode == whileHeld && ! m.isProgramChange())   setSwitch (a, on);
                else if (press)                                    setSwitch (a, ! now);
            }
            else if (press)
            {
                presetSteps += a == actNext ? 1 : -1;
            }
        }

        if ((key >> 16) == 1)
            for (size_t k = 0; k < knobMap.size(); ++k)
                if (knobMap[k].load() == key)
                    knobPending[k] = (float) m.getControllerValue() / 127.0f;
    }
}

void TheDoubleProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;

    if (resetRequested.exchange (false))
        engine.reset();

    const bool everyChange = fsMode->load() < 0.5f;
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

    handleMidi (midi);
    switchLearn.advance (buffer.getNumSamples());
    readSettings();
    output.clear();

    auto main = getBusBuffer (buffer, false, 0);
    engine.process (main, getMainBusNumInputChannels(), settings, output);

    for (int ch = getMainBusNumOutputChannels(); ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    // our notes replace the incoming MIDI: the footswitches were for us, not for the synth
    midi.clear();
    midi.addEvents (output, 0, buffer.getNumSamples(), 0);
}

void TheDoubleProcessor::processBlockBypassed (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    AudioProcessor::processBlockBypassed (buffer, midi);
    midi.clear();
    engine.flush (midi);        // don't leave the synth hanging
}

void TheDoubleProcessor::timerCallback()
{
    switchLearn.apply (fsMode->load() < 0.5f, [this] { if (auto* p = params.getParameter (id::fsMode)) p->setValueNotifyingHost (p->convertTo0to1 (1.0f)); });

    for (size_t w = 0; w < wanted.size(); ++w)
        if (int now = wanted[w].load(); now >= 0)
        {
            if (auto* p = params.getParameter (w == 0 ? id::active : id::hold))
                p->setValueNotifyingHost ((float) now);

            wanted[w].compare_exchange_strong (now, -1);        // unless the switch moved again meanwhile
        }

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

AudioProcessorEditor* TheDoubleProcessor::createEditor()
{
    return new TheDoubleEditor (*this);
}

void TheDoubleProcessor::getStateInformation (MemoryBlock& dest)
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

void TheDoubleProcessor::setStateInformation (const void* data, int size)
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

} // namespace dbl

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new dbl::TheDoubleProcessor();
}
