#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace looper
{

StarLooperProcessor::StarLooperProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",     AudioChannelSet::stereo(), true)
                        .withOutput ("Output",    AudioChannelSet::stereo(), true)
                        .withInput  ("Sidechain", AudioChannelSet::stereo(), false)),
      params (*this, nullptr, "StarLooper", createLayout()),
      presets (params)
{
    auto raw = [this] (const String& pid) { return params.getRawParameterValue (pid); };

    for (int k = 0; k < numTracks; ++k)
    {
        tp[(size_t) k] = { raw (id::track (k, "input")), raw (id::track (k, "level")), raw (id::track (k, "pan")),
                           raw (id::track (k, "reverse")), raw (id::track (k, "oneShot")), raw (id::track (k, "measure")),
                           raw (id::track (k, "recAction")), raw (id::track (k, "startMode")), raw (id::track (k, "stopMode")),
                           raw (id::track (k, "quantize")), raw (id::track (k, "repeats")) };

        triggers.push_back ({ raw (id::track (k, id::trigRecPlay)), k * 4 + 0 });
        triggers.push_back ({ raw (id::track (k, id::trigStop)),    k * 4 + 1 });
        triggers.push_back ({ raw (id::track (k, id::trigClear)),   k * 4 + 2 });
        triggers.push_back ({ raw (id::track (k, id::trigUndo)),    k * 4 + 3 });
    }

    triggers.push_back ({ raw (id::allStartStop), actAll });

    playMode = raw (id::playMode);   switchMode = raw (id::switchMode);  sync = raw (id::sync);
    dry = raw (id::dry);             autoRec = raw (id::autoRec);        autoRecDb = raw (id::autoRecDb);
    fade = raw (id::fade);           bpm = raw (id::bpm);                loopsLevel = raw (id::loopsLevel);
    fsMode = raw (id::fsMode);
    tempoSrc = raw (id::tempoSrc);
    holdClear = raw (id::holdClear);
    holdTime = raw (id::holdTime);
    nextPreset = raw (id::presetNext);
    prevPreset = raw (id::presetPrev);

    for (auto& m : midiMap)
        m = -1;

    programs.refresh (presets.names(), presets.current());
    startTimerHz (20);
}

String StarLooperProcessor::actionName (int a)
{
    if (a == actAll)   return "ALL START/STOP";
    if (a == actNext)  return "Next preset";
    if (a == actPrev)  return "Previous preset";
    static const char* names[] = { "REC/PLAY", "STOP", "CLEAR", "UNDO/REDO" };
    return "Loop " + String (a / 4 + 1) + " " + names[a % 4];
}

// key = type << 16 | channel << 8 | number; type 1 CC, 2 program change, 3 note
String StarLooperProcessor::describeKey (int key)
{
    if (key < 0)
        return "not mapped";

    const int type = key >> 16, ch = ((key >> 8) & 0xff) + 1, num = key & 0xff;
    const String what = type == 1 ? "CC " : type == 2 ? "PC " : "Note ";
    return what + String (num) + " (ch " + String (ch) + ")";
}

void StarLooperProcessor::fireAction (int a)
{
    if (a == actAll)        engine.postFromAudioThread (-1, cmdAllStartStop);
    else if (a == actNext)  ++presetSteps;
    else if (a == actPrev)  --presetSteps;
    else
    {
        static const Command cmds[] = { cmdRecPlay, cmdStop, cmdClear, cmdUndoRedo };
        engine.postFromAudioThread (a / 4, cmds[a % 4]);
    }
}

// Holding a loop's STOP clears that loop; holding ALL START/STOP clears every loop.
void StarLooperProcessor::checkHolds()
{
    const auto holdSamples = (int64) (holdTime->load() * getSampleRate());
    const bool enabled = holdClear->load() > 0.5f;

    for (int a = 0; a < (int) holds.size(); ++a)
    {
        auto& h = holds[(size_t) a];

        if (! h.down || h.done || clock - h.since < holdSamples)
            continue;

        h.done = true;

        if (! enabled)
            continue;

        if (a == actAll)
            for (int k = 0; k < numTracks; ++k)
                engine.postFromAudioThread (k, cmdClear);
        else if (a < actAll && a % 4 == 1)
            engine.postFromAudioThread (a / 4, cmdClear);
    }
}

void StarLooperProcessor::handleMidi (const MidiBuffer& midi, bool everyChange)
{
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int ch = m.getChannel() - 1;
        int key = -1;
        bool press = false, down = false, up = false;

        if (m.isController())
        {
            const int idx = ch * 128 + m.getControllerNumber();
            const bool high = m.getControllerValue() >= 64;
            const bool wasHigh = ccHigh[(size_t) idx];
            press = everyChange ? true : (high && ! wasHigh);
            down = ! everyChange && high && ! wasHigh;      // momentary switches: 127 = pressed, 0 = released
            up   = ! everyChange && ! high && wasHigh;
            ccHigh[(size_t) idx] = high;
            key = (1 << 16) | (ch << 8) | m.getControllerNumber();
        }
        else if (m.isProgramChange())
        {
            press = true;
            key = (2 << 16) | (ch << 8) | m.getProgramChangeNumber();
        }
        else if (m.isNoteOn())
        {
            press = down = true;
            key = (3 << 16) | (ch << 8) | m.getNoteNumber();
        }
        else if (m.isNoteOff())
        {
            up = true;
            key = (3 << 16) | (ch << 8) | m.getNoteNumber();
        }

        if (key < 0)
            continue;

        if (switchLearn.isRelease (m, key))
        {
            everyChange = false;
            continue;
        }

        if (const int a = learnAction.load(); a >= 0 && ! m.isNoteOff() && ! (m.isController() && up))
        {
            for (auto& mm : midiMap)            // one switch = one action
                if (mm.load() == key)
                    mm = -1;

            midiMap[(size_t) a] = key;
            switchLearn.learned (m, key, getSampleRate());
            learnAction = -1;
            continue;
        }

        // a Program Change that isn't anybody's footswitch selects a preset
        if (m.isProgramChange() && std::none_of (midiMap.begin(), midiMap.end(), [key] (auto& x) { return x.load() == key; }))
            programs.select (m.getProgramChangeNumber());

        for (int a = 0; a < numActions; ++a)
            if (midiMap[(size_t) a].load() == key)
            {
                if (press) fireAction (a);
                if (down)  switchDown (a);
                if (up)    switchUp (a);
            }
    }
}

StarLooperProcessor::~StarLooperProcessor()
{
    stopTimer();
}

bool StarLooperProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    const auto sc = l.getChannelSet (true, 1);

    return (in == AudioChannelSet::mono() || in == AudioChannelSet::stereo())
        && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo())
        && (sc.isDisabled() || sc == AudioChannelSet::mono() || sc == AudioChannelSet::stereo());
}

void StarLooperProcessor::prepareToPlay (double sampleRate, int maxBlockSize)
{
    engine.prepare (sampleRate, maxBlockSize);
}

void StarLooperProcessor::readSettings()
{
    auto i = [] (std::atomic<float>* p) { return (int) std::lround (p->load()); };
    auto b = [] (std::atomic<float>* p) { return p->load() > 0.5f; };

    for (int k = 0; k < numTracks; ++k)
    {
        auto& t = settings.track[(size_t) k];
        const auto& p = tp[(size_t) k];
        t.input = i (p.input);          t.level = p.level->load();      t.pan = p.pan->load();
        t.reverse = b (p.reverse);      t.oneShot = b (p.oneShot);      t.measure = i (p.measure);
        t.recAction = i (p.recAction);  t.startMode = i (p.startMode);  t.stopMode = i (p.stopMode);
        t.quantize = b (p.quantize);    t.repeats = i (p.repeats);
    }

    settings.playMode = i (playMode);      settings.switchMode = i (switchMode);
    settings.sync = b (sync);              settings.dryThrough = b (dry) && ! fxLoop.wetOnly();
    settings.autoRecord = b (autoRec);     settings.autoRecordDb = autoRecDb->load();
    settings.fadeSeconds = fade->load();   settings.manualBpm = bpm->load();
    settings.loopsLevel = loopsLevel->load();
}

void StarLooperProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    readSettings();

    // footswitches: parameters flipped by Ableton's MIDI Map or GuitaRack's MIDI learn
    const bool everyChange = fsMode->load() < 0.5f && ! switchLearn.foundMomentary();

    auto fired = [everyChange] (float v, float& last)
    {
        const bool f = everyChange ? (v > 0.5f) != (last > 0.5f) : (v > 0.5f && last <= 0.5f);
        last = v;
        return f;
    };

    if (justLoaded.exchange (false))
    {
        for (auto& t : triggers) t.last = t.value->load();
        lastNext = nextPreset->load();
        lastPrev = prevPreset->load();
    }

    for (auto& t : triggers)
    {
        const float v = t.value->load();
        const bool wasOn = t.last > 0.5f, on = v > 0.5f;

        if (fired (v, t.last))
            fireAction (t.action);

        if (! everyChange && on && ! wasOn)  switchDown (t.action);
        if (! everyChange && ! on && wasOn)  switchUp (t.action);
    }

    if (fired (nextPreset->load(), lastNext))  ++presetSteps;
    if (fired (prevPreset->load(), lastPrev))  --presetSteps;

    handleMidi (midi, everyChange);
    switchLearn.advance (buffer.getNumSamples());
    midi.clear();
    clock += buffer.getNumSamples();
    checkHolds();

    // host tempo / position
    double hostBpm = 0.0, ppq = 0.0;
    bool playing = false;

    // Follow the DAW, also through GuitaRack. But GuitaRack on its own follows us, and its clock, which
    // is always running, isn't one to wait for. "First loop always sets it": ignore the DAW too.
    if (tempoSrc->load() < 0.5f && rigClock != tempolink::ownClock)
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            hostBpm = pos->getBpm().orFallback (0.0);
            ppq = pos->getPpqPosition().orFallback (0.0);
            playing = pos->getIsPlaying() && pos->getPpqPosition().hasValue() && rigClock != tempolink::dawStopped;
        }

    std::optional<AudioBuffer<float>> side;

    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled() && getBus (true, 1)->getNumberOfChannels() > 0)
        side.emplace (getBusBuffer (buffer, true, 1));

    // the main output shares its channels with the main input
    auto main = getBusBuffer (buffer, false, 0);
    engine.process (main, getMainBusNumInputChannels(), side.has_value() ? &*side : nullptr,
                    settings, hostBpm, ppq, playing);

    for (int ch = getMainBusNumOutputChannels(); ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
}

int32_t StarLooperProcessor::queryIAudioProcessor (const Steinberg::TUID id, void** obj)
{
    if (tempolink::isInterfaceId (id))
    {
        *obj = static_cast<tempolink::ITempoLink*> (&link);
        return Steinberg::kResultOk;
    }

    return fxLoop.queryInterface (id, obj);
}

Steinberg::tresult PLUGIN_API StarLooperProcessor::Link::queryInterface (const Steinberg::TUID id, void** obj)
{
    return owner.queryIAudioProcessor (id, obj);
}

void StarLooperProcessor::timerCallback()
{
    switchLearn.apply (fsMode->load() < 0.5f, [this] { if (auto* p = params.getParameter (id::fsMode)) p->setValueNotifyingHost (p->convertTo0to1 (1.0f)); });

    // preset footswitches are applied on the message thread
    const int steps = presetSteps.exchange (0);

    if (steps != 0)
    {
        presets.step (steps);
        ++presetChanged;
    }

    if (programs.poll (presets, *this))
        ++presetChanged;
}

File StarLooperProcessor::exportFolder() const
{
    const auto path = params.state.getProperty ("exportFolder").toString();
    return File::isAbsolutePath (path) ? File (path) : LoopExporter::defaultFolder();
}

void StarLooperProcessor::setExportFolder (const File& f)
{
    params.state.setProperty ("exportFolder", f.getFullPathName(), nullptr);
}

AudioProcessorEditor* StarLooperProcessor::createEditor()
{
    return new StarLooperEditor (*this);
}

void StarLooperProcessor::getStateInformation (MemoryBlock& dest)
{
    auto state = params.copyState();
    state.setProperty ("preset", presets.current(), nullptr);

    String map;
    for (auto& m : midiMap)
        map << m.load() << " ";
    state.setProperty ("midiMap", map.trim(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void StarLooperProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (params.state.getType()))
        {
            auto tree = ValueTree::fromXml (*xml);
            presets.setCurrentNameOnly (tree.getProperty ("preset").toString());

            const auto map = StringArray::fromTokens (tree.getProperty ("midiMap").toString(), " ", {});
            for (int a = 0; a < numActions; ++a)
                midiMap[(size_t) a] = a < map.size() ? map[a].getIntValue() : -1;
            params.replaceState (tree);
            justLoaded = true;
            programs.restored (presets.names(), presets.current());
            ++presetChanged;
        }
}

} // namespace looper

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new looper::StarLooperProcessor();
}
