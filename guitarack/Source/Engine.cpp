#include "Engine.h"

namespace rack
{

static std::atomic<int> lastSlotUid { 0 };

//==============================================================================
// Plugin editor window. Closing just hides it, so the editor keeps its state.
//
// Many plugins only say how big they really are after their window is on the screen. So the window is
// placed again whenever its size changes, in the middle of the screen GuitaRack is on, until you move
// it yourself. Plugins bigger than the screen are made smaller if they allow it; if not, at least the
// top left corner, where most of them keep their menus, stays visible.
struct PluginWindow final : public DocumentWindow,
                            private AsyncUpdater
{
    PluginWindow (Slot& s, bool alwaysOnTop)
        : DocumentWindow (s.plugin->getName(),
                          LookAndFeel::getDefaultLookAndFeel().findColour (ResizableWindow::backgroundColourId),
                          DocumentWindow::closeButton | DocumentWindow::minimiseButton),
          slot (s)
    {
        AudioProcessorEditor* ed = s.plugin->hasEditor() ? s.plugin->createEditorIfNeeded() : nullptr;

        if (ed == nullptr)
            ed = new GenericAudioProcessorEditor (*s.plugin);

        editor = ed;
        setUsingNativeTitleBar (true);
        setContentOwned (ed, true);

        if (alwaysOnTop)
            setAlwaysOnTop (true);      // inside a DAW: don't vanish behind the host window
        setResizable (ed->isResizable(), false);

        if (slot.windowScale < 0.999f)
            ed->setScaleFactor (slot.windowScale);
    }

    ~PluginWindow() override
    {
        cancelPendingUpdate();
        editor = nullptr;
        clearContentComponent();
    }

    void open()
    {
        near = Desktop::getMousePosition();     // you've just clicked in GuitaRack, so that's the right screen
        if (! isVisible()) fitted = false;
        place();
        setVisible (true);
        toFront (true);
        place();                                // now the title bar's size is known too
        triggerAsyncUpdate();
    }

    void setScale (float s)
    {
        slot.windowScale = s;
        fitted = true;                          // your choice, even if it's too big
        movedByUser = false;
        if (editor != nullptr) editor->setScaleFactor (s);
        triggerAsyncUpdate();
    }

    void closeButtonPressed() override   { setVisible (false); }

    void resized() override
    {
        DocumentWindow::resized();
        if (! placing) triggerAsyncUpdate();
    }

    void moved() override
    {
        DocumentWindow::moved();
        if (! placing && isVisible() && getPosition() != placedAt) movedByUser = true;
    }

private:
    void handleAsyncUpdate() override    { place(); }

    Rectangle<int> room() const
    {
        auto& displays = Desktop::getInstance().getDisplays();
        const auto* d = displays.getDisplayForPoint (movedByUser ? getBounds().getCentre() : near);
        if (d == nullptr) d = displays.getPrimaryDisplay();
        if (d == nullptr) return {};

        auto area = d->userArea;

        if (auto* peer = getPeer())             // the title bar is outside our bounds
            if (const auto frame = peer->getFrameSizeIfPresent())
                area = frame->subtractedFrom (area);

        return area;
    }

    void place()
    {
        const auto area = room();

        if (area.isEmpty() || editor == nullptr)
            return;

        const ScopedValueSetter<bool> svs (placing, true);

        if (! fitted && isVisible() && (editor->getWidth() > area.getWidth() || editor->getHeight() > area.getHeight()))
        {
            fitted = true;                      // once: after that the size is yours, or the plugin's
            const double s = jmin (1.0, area.getWidth() / (double) editor->getWidth(), area.getHeight() / (double) editor->getHeight());

            if (editor->isResizable())
                editor->setSize ((int) (editor->getWidth() * s), (int) (editor->getHeight() * s));
            else
                editor->setScaleFactor (slot.windowScale * (float) (std::floor (s * 20.0) / 20.0));     // ignored by plugins that can't
        }

        auto b = getBounds();

        if (! movedByUser)
            b.setCentre (area.getCentre());

        b.setX (jmax (area.getX(), jmin (b.getX(), movedByUser ? area.getRight() - 80 : area.getRight() - b.getWidth())));
        b.setY (jmax (area.getY(), jmin (b.getY(), movedByUser ? area.getBottom() - 40 : area.getBottom() - b.getHeight())));
        setTopLeftPosition (b.getPosition());
        placedAt = b.getPosition();
    }

    Slot& slot;
    Component::SafePointer<AudioProcessorEditor> editor;
    Point<int> near, placedAt;
    bool placing = false, movedByUser = false, fitted = false;
};

//==============================================================================
void HeldNotes::clear()
{
    for (auto& ch : velocity) ch.fill (0);
    bend.fill (8192);
    count = 0;
}

void HeldNotes::update (const MidiMessage& m)
{
    const int ch = m.getChannel() - 1;

    if (ch < 0)
        return;

    if (m.isPitchWheel())
    {
        bend[(size_t) ch] = m.getPitchWheelValue();
    }
    else if (m.isNoteOnOrOff())
    {
        auto& v = velocity[(size_t) ch][(size_t) m.getNoteNumber()];
        const uint8 now = m.isNoteOn() ? m.getVelocity() : (uint8) 0;
        count += (now > 0 ? 1 : 0) - (v > 0 ? 1 : 0);
        v = now;
    }
}

void HeldNotes::addNoteOffs (MidiBuffer& dest, int pos)
{
    if (count > 0)
        for (int ch = 0; ch < 16; ++ch)
            for (int n = 0; n < 128; ++n)
                if (velocity[(size_t) ch][(size_t) n] > 0)
                    dest.addEvent (MidiMessage::noteOff (ch + 1, n, (uint8) 0), pos);

    for (auto& ch : velocity) ch.fill (0);
    count = 0;
}

void HeldNotes::addNoteOns (MidiBuffer& dest, int pos) const
{
    if (count > 0)
        for (int ch = 0; ch < 16; ++ch)
            for (int n = 0; n < 128; ++n)
                if (const auto v = velocity[(size_t) ch][(size_t) n]; v > 0)
                {
                    dest.addEvent (MidiMessage::pitchWheel (ch + 1, bend[(size_t) ch]), pos);
                    dest.addEvent (MidiMessage::noteOn (ch + 1, n, v), pos);
                }
}

// Copies events that aren't in `known` (same place, same bytes).
static void addNewEvents (MidiBuffer& dest, const MidiBuffer& src, const MidiBuffer& known)
{
    for (const auto e : src)
    {
        bool isKnown = false;

        for (const auto k : known)
            if (k.samplePosition == e.samplePosition && k.numBytes == e.numBytes
                 && std::memcmp (k.data, e.data, (size_t) e.numBytes) == 0)
            {
                isKnown = true;
                break;
            }

        if (! isKnown)
            dest.addEvent (e.data, e.numBytes, e.samplePosition);
    }
}

//==============================================================================
bool Slot::hasSidechain() const
{
    return plugin != nullptr && ! desc.isInstrument && plugin->getBusCount (true) > 1;
}

void Slot::configureLayout()
{
    auto tryLayout = [this] (const AudioChannelSet& in, const AudioChannelSet& out, const AudioChannelSet& mic = AudioChannelSet::disabled())
    {
        AudioProcessor::BusesLayout l;

        for (int i = 0; i < plugin->getBusCount (true); ++i)
            l.inputBuses.add (i == 0 ? in : i == 1 ? mic : AudioChannelSet::disabled());

        for (int i = 0; i < plugin->getBusCount (false); ++i)
            l.outputBuses.add (i == 0 ? out : AudioChannelSet::disabled());

        return plugin->setBusesLayout (l);
    };

    const auto mono = AudioChannelSet::mono(), stereo = AudioChannelSet::stereo();

    if (hearsMic && hasSidechain())
        if (tryLayout (stereo, stereo, stereo) || tryLayout (stereo, stereo, mono) || tryLayout (mono, stereo, mono) || tryLayout (mono, mono, mono))
            return;

    if (tryLayout (AudioChannelSet::stereo(), AudioChannelSet::stereo())) return;
    if (tryLayout (AudioChannelSet::mono(),   AudioChannelSet::stereo())) return;
    tryLayout (AudioChannelSet::mono(), AudioChannelSet::mono());
    // otherwise keep the plugin's default layout; process() adapts to whatever it is
}

void Slot::prepare (double sampleRate, int blockSize)
{
    plugin->releaseResources();
    plugin->setRateAndBufferSizeDetails (sampleRate, blockSize);
    plugin->prepareToPlay (sampleRate, blockSize);

    tempoLink = tempolink::find (*plugin);
    wetLink = fxloop::find (*plugin);
    loopBuf.setSize (2, blockSize);

    numIn  = plugin->getTotalNumInputChannels();
    numOut = plugin->getTotalNumOutputChannels();
    mainIn = plugin->getBusCount (true) > 0 ? jmin (numIn, plugin->getMainBusNumInputChannels()) : numIn;
    scratch.setSize (jmax (2, numIn, numOut), blockSize);
    wasActive = false;

    isSynth = desc.isInstrument || (plugin->acceptsMidi() && numIn == 0 && numOut > 0);
    makesMidi = ! isSynth && plugin->producesMidi();
    lastLevel = level.load();
    heldIn.clear();
    heldOut.clear();
}

void Slot::process (AudioBuffer<float>& stereo, int n, MidiBus& bus)
{
    if (bypassed.load (std::memory_order_relaxed))
    {
        if (makesMidi)
            heldOut.addNoteOffs (bus.notes, 0);     // switched off in the middle of a note

        wasActive = false;
        return;
    }

    auto& midi = bus.scratch;
    midi.clear();

    if (! wasActive)
    {
        plugin->reset();    // drop stale delay/reverb tails from before it was switched off

        if (isSynth)
        {
            heldIn.addNoteOffs (midi, 0);           // notes it never heard the end of

            if (bus.upstream != nullptr)
            {
                bus.upstream->addNoteOns (midi, 0); // pick up the note you're playing right now

                for (const auto e : midi)
                    heldIn.update (e.getMessage());
            }
        }

        wasActive = true;
    }

    if (seenPanic != bus.panic)
    {
        seenPanic = bus.panic;

        if (isSynth)
            heldIn.addNoteOffs (midi, 0);
    }

    const int ch = jmax (1, numIn, numOut);
    AudioBuffer<float> view (scratch.getArrayOfWritePointers(), ch, n);
    view.clear();

    if (! isSynth)
    {
        if (mainIn == 1)
        {
            view.copyFrom (0, 0, stereo, 0, 0, n);
            view.addFrom  (0, 0, stereo, 1, 0, n);
            view.applyGain (0, 0, n, 0.5f);
        }
        else if (mainIn >= 2)
        {
            view.copyFrom (0, 0, stereo, 0, 0, n);
            view.copyFrom (1, 0, stereo, 1, 0, n);
        }
    }

    if (hearsMic && bus.mic != nullptr)
        for (int c = mainIn; c < numIn; ++c)
            view.copyFrom (c, 0, bus.mic, n);

    // Each plugin gets its own copy (plugins may change or clear the buffer). Notes made inside the
    // rack go only to synths and MIDI plugins: an effect waiting for MIDI learn shouldn't learn your solo.
    midi.addEvents (bus.external, 0, n, 0);

    if (isSynth || makesMidi)
        midi.addEvents (bus.notes, 0, n, 0);

    if (isSynth)
        for (const auto e : midi)
            heldIn.update (e.getMessage());

    if (tempoLink != nullptr)
        tempoLink->setRigClock (bus.rigClock);

    plugin->processBlock (view, midi);

    if (tempoLink != nullptr && bus.loopBpm <= 0.0)         // two loopers: the first one with a loop leads
        if (double b = 0.0, beat = 0.0; tempoLink->getLoopClock (&b, &beat) != 0 && b > 0.0)
        {
            bus.loopBpm = b;
            bus.loopBeat = beat;
        }

    if (isSynth)
    {
        const float now = level.load (std::memory_order_relaxed);

        for (int c = 0; c < 2 && numOut > 0; ++c)
            stereo.addFromWithRamp (c, 0, view.getReadPointer (jmin (c, numOut - 1)), n, lastLevel, now);

        lastLevel = now;
        return;
    }

    if (makesMidi)
    {
        // keep only what the plugin added, not what it passed through
        known.clear();
        known.addEvents (bus.external, 0, n, 0);
        known.addEvents (bus.notes, 0, n, 0);
        added.clear();
        addNewEvents (added, midi, known);

        for (const auto e : added)
        {
            const auto m = e.getMessage();

            // we may have ended this note already (preset switch, plugin switched off and on)
            if (m.isNoteOff() && heldOut.velocity[(size_t) (m.getChannel() - 1)][(size_t) m.getNoteNumber()] == 0)
                continue;

            heldOut.update (m);
            bus.notes.addEvent (m, e.samplePosition);
        }
    }

    if (numOut == 1)
    {
        stereo.copyFrom (0, 0, view, 0, 0, n);
        stereo.copyFrom (1, 0, view, 0, 0, n);
    }
    else if (numOut >= 2)
    {
        stereo.copyFrom (0, 0, view, 0, 0, n);
        stereo.copyFrom (1, 0, view, 1, 0, n);
    }
}

void Chain::prepare (double sr, int bs)       { for (auto& s : slots) s->prepare (sr, bs); }
void Chain::markStale()                       { for (auto& s : slots) s->wasActive = false; }

void Chain::process (AudioBuffer<float>& stereo, int n, MidiBus& bus)
{
    for (int i = 0; i < size();)
    {
        auto& s = *slots[(size_t) i];
        const int end = groupEnd (i);
        const bool loop = end > i + 1;

        if (s.wetLink != nullptr)
            s.wetLink->setWetOnly (loop ? 1 : 0);

        if (! loop)
        {
            s.process (stereo, n, bus);
        }
        else
        {
            AudioBuffer<float> own (s.loopBuf.getArrayOfWritePointers(), 2, n);

            if (s.isSynth || s.bypassed.load (std::memory_order_relaxed))
                own.clear();                            // switched off: the effects ring out, no guitar gets in
            else
                for (int ch = 0; ch < 2; ++ch)
                    own.copyFrom (ch, 0, stereo, ch, 0, n);

            s.process (own, n, bus);

            for (int k = i + 1; k < end; ++k)
                slots[(size_t) k]->process (own, n, bus);

            for (int ch = 0; ch < 2; ++ch)
                stereo.addFrom (ch, 0, own, ch, 0, n);
        }

        i = end;
    }
}

int Chain::ownerOf (int index) const
{
    while (index > 0 && slots[(size_t) index]->inLoop)
        --index;

    return index;
}

int Chain::groupEnd (int index) const
{
    ++index;

    while (index < size() && slots[(size_t) index]->inLoop)
        ++index;

    return index;
}

bool Chain::canMove (int index, int delta) const
{
    if (! isPositiveAndBelow (index, size()) || delta == 0)
        return false;

    if (slots[(size_t) index]->inLoop)          // within its loop
        return isPositiveAndBelow (index + delta, size()) && slots[(size_t) (index + delta)]->inLoop;

    return delta < 0 ? index > 0 : groupEnd (index) < size();
}

bool Chain::canEnterLoop (int index) const
{
    if (index <= 0 || index >= size() || hasLoop (index))
        return false;

    const auto& s = *slots[(size_t) index];
    return ! s.inLoop && ! s.isSynth && ! s.makesMidi && canHaveLoop (ownerOf (index - 1));
}

int Chain::numberOf (int index) const
{
    const int owner = ownerOf (index);
    int n = 0;

    for (int i = 0; i < owner; ++i)
        if (! slots[(size_t) i]->inLoop)
            ++n;

    return index == owner ? n : 1000 * (n + 1) + index - owner - 1;
}

int Chain::indexOf (int number) const
{
    const int wanted = number < 1000 ? number : number / 1000 - 1;
    int n = 0;

    for (int i = 0; i < size(); i = groupEnd (i))
        if (n++ == wanted)
        {
            const int index = number < 1000 ? i : i + 1 + number % 1000;
            return index < groupEnd (i) ? index : -1;
        }

    return -1;
}

String Chain::describeNumber (int number)
{
    return number < 1000 ? "slot " + String (number + 1)
                         : "slot " + String (number / 1000) + " FX loop " + String (number % 1000 + 1);
}

void Chain::releaseNotes (MidiBuffer& dest, int pos)
{
    for (auto& s : slots)
        if (s->makesMidi)
            s->heldOut.addNoteOffs (dest, pos);
}

int Chain::latency() const
{
    int total = 0;

    // a synth doesn't delay the guitar, and neither does a plugin with an FX loop
    for (int i = 0; i < size(); i = groupEnd (i))
        if (auto& s = *slots[(size_t) i]; ! s.bypassed.load (std::memory_order_relaxed) && ! s.isSynth && ! hasLoop (i))
            total += s.plugin->getLatencySamples();

    return total;
}

void StereoDelay::process (AudioBuffer<float>& b, int n, int delaySamples)
{
    const int d = jlimit (0, (int) size - 1, delaySamples);
    auto* l = b.getWritePointer (0);
    auto* r = b.getWritePointer (1);

    for (int i = 0; i < n; ++i)
    {
        buf[0][(size_t) pos] = l[i];
        buf[1][(size_t) pos] = r[i];
        const auto rp = (size_t) ((pos - d) & (size - 1));
        l[i] = buf[0][rp];
        r[i] = buf[1][rp];
        pos = (pos + 1) & (size - 1);
    }
}

//==============================================================================
String Engine::sectionName (int section)
{
    switch (section)
    {
        case secInput:  return "Input";
        case secMidA:   return "Chain A";
        case secMidB:   return "Chain B";
        case secOutput: return "Output";
        case secMic:    return "Mic & tape";
        default:        return "?";
    }
}

String MidiMapping::describe() const
{
    String t;

    switch (target)
    {
        case presetSelect:  t = "Select preset " + String (index + 1); break;
        case presetNext:    t = "Next preset"; break;
        case presetPrev:    t = "Previous preset"; break;
        case toggleAB:      t = "A/B switch"; break;
        case slotBypass:    t = Engine::sectionName (section) + " " + Chain::describeNumber (index) + " on/off"; break;
        case slotParam:     t = Engine::sectionName (section) + " " + Chain::describeNumber (index) + " parameter #" + String (param + 1); break;
        case masterVolume:  t = "Master volume"; break;
        case inputGain:     t = "Input gain"; break;
        case abMix:         t = "A/B mix"; break;
        case tapTempo:      t = "Tap tempo"; break;
        case seqOnOff:      t = "Sequencer " + String (index + 1) + " on/off"; break;
        case seqRestart:    t = "Restart the sequencers"; break;
        case micOnOff:      t = "Mic & tape in the output on/off"; break;
        case micVolume:     t = "Mic volume"; break;
        case record:        t = "Recording start / stop"; break;
        case slotLevel:     t = Engine::sectionName (section) + " " + Chain::describeNumber (index) + " synth volume"; break;
        default:            t = "?"; break;
    }

    return "CC " + String (cc) + "   ->   " + t
         + (isSwitch() && target != record ? (followValue ? "   (value: 0 = off)" : "   (every message)") : String());
}

//==============================================================================
Engine::Engine()
{
    addDefaultFormatsToManager (formatManager);
    presets.push_back (std::make_unique<Preset>());
    presets.back()->name = "Preset 1";

    // The scanned plugin list is shared by every GuitaRack (app and plugin instances)
    if (auto xml = parseXML (knownPluginsFile()))
        knownPlugins.recreateFromXml (*xml);
    else if (auto legacy = parseXML (legacySessionFile()))     // list saved by the old app
        if (auto* k = legacy->getChildByName ("KnownPlugins"))
            if (auto* list = k->getFirstChildElement())
                knownPlugins.recreateFromXml (*list);

    knownPlugins.addChangeListener (this);
}

Engine::~Engine()
{
    knownPlugins.removeChangeListener (this);

    // plugins (and their windows) must go before the format manager
    presets.clear();
    inputChain.slots.clear();
    outputChain.slots.clear();
    micChain.slots.clear();
}

void Engine::changeListenerCallback (ChangeBroadcaster*)
{
    dataDir().createDirectory();

    if (auto xml = knownPlugins.createXml())
        xml->writeTo (knownPluginsFile());
}

void Engine::forEachChain (const std::function<void (Chain&)>& fn)
{
    fn (inputChain);
    fn (outputChain);
    fn (micChain);

    for (auto& p : presets)
    {
        fn (p->a);
        fn (p->b);
    }
}

void Engine::closeAllPluginWindows()
{
    forEachChain ([] (Chain& c) { for (auto& s : c.slots) s->window.reset(); });
}

File Engine::dataDir()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("GuitarRack");
}

//==============================================================================
std::unique_ptr<Slot> Engine::createSlot (const PluginDescription& desc, String& error)
{
    auto instance = formatManager.createPluginInstance (desc, sampleRate, blockSize, error);

    if (instance == nullptr)
    {
        if (error.isEmpty())
            error = "Could not load " + desc.name;

        return {};
    }

    auto slot = std::make_unique<Slot>();
    slot->uid = ++lastSlotUid;
    slot->desc = desc;
    slot->plugin = std::move (instance);
    slot->plugin->setPlayHead (&playHead);
    slot->hearsMic = desc.manufacturerName == "Myshkin Labs" && slot->hasSidechain();       // ours are made for it; others: slot menu
    slot->configureLayout();
    slot->prepare (sampleRate, blockSize);
    return slot;
}

std::unique_ptr<XmlElement> Engine::chainToXml (const Chain& c, const String& tag)
{
    auto xml = std::make_unique<XmlElement> (tag);

    for (auto& s : c.slots)
    {
        auto* e = xml->createNewChildElement ("Slot");
        e->setAttribute ("bypassed", s->bypassed.load());
        e->setAttribute ("uid", s->uid);

        if (s->inLoop)
            e->setAttribute ("fxLoop", true);

        if (s->windowScale < 0.999f)
            e->setAttribute ("windowScale", (double) s->windowScale);


        if (s->hasSidechain())
            e->setAttribute ("mic", s->hearsMic);


        if (s->isSynth)
            e->setAttribute ("level", (double) s->level.load());

        e->addChildElement (s->desc.createXml().release());

        MemoryBlock state;
        s->plugin->getStateInformation (state);
        e->createNewChildElement ("State")->addTextElement (state.toBase64Encoding());
    }

    return xml;
}

void Engine::chainFromXml (Chain& c, const XmlElement* xml, StringArray& warnings)
{
    if (xml == nullptr)
        return;

    bool ownerMissing = false;

    for (auto* e : xml->getChildWithTagNameIterator ("Slot"))
    {
        const bool inLoop = e->getBoolAttribute ("fxLoop", false);

        if (! inLoop)
            ownerMissing = true;                // until it's loaded

        PluginDescription desc;
        auto* pd = e->getChildByName ("PLUGIN");

        if (pd == nullptr || ! desc.loadFromXml (*pd))
            continue;

        String error;
        auto slot = createSlot (desc, error);

        if (slot == nullptr)
        {
            warnings.add (desc.name + ": " + error);
            continue;
        }

        if (slot->hasSidechain() && e->hasAttribute ("mic") && e->getBoolAttribute ("mic") != slot->hearsMic)
        {
            slot->hearsMic = ! slot->hearsMic;
            slot->plugin->releaseResources();
            slot->configureLayout();
            slot->prepare (sampleRate, blockSize);
        }

        if (auto* st = e->getChildByName ("State"))
        {
            MemoryBlock state;

            if (state.fromBase64Encoding (st->getAllSubText()) && state.getSize() > 0)
                slot->plugin->setStateInformation (state.getData(), (int) state.getSize());
        }

        slot->bypassed = e->getBoolAttribute ("bypassed", false);
        slot->windowScale = (float) jlimit (0.4, 1.0, e->getDoubleAttribute ("windowScale", 1.0));

        if (const int saved = e->getIntAttribute ("uid", 0); saved > 0)
        {
            slot->uid = saved;
            lastSlotUid = jmax (lastSlotUid.load(), saved);
        }

        slot->level = slot->lastLevel = (float) e->getDoubleAttribute ("level", 1.0);

        if (! inLoop)
        {
            ownerMissing = false;
        }
        else if (! ownerMissing && ! c.slots.empty())
        {
            slot->inLoop = true;
        }
        else
        {
            slot->bypassed = true;              // it was never meant for the guitar itself
            warnings.add (desc.name + ": the plugin whose FX loop it was in is missing, so it's switched off");
        }

        c.slots.push_back (std::move (slot));
    }
}

std::unique_ptr<XmlElement> Engine::presetToXml (const Preset& p)
{
    auto xml = std::make_unique<XmlElement> ("Preset");
    xml->setAttribute ("name", p.name);
    xml->setAttribute ("mode", p.mode.load());
    xml->setAttribute ("mix", (double) p.mix.load());
    xml->setAttribute ("bActive", p.bActive.load());
    xml->addChildElement (chainToXml (p.a, "ChainA").release());
    xml->addChildElement (chainToXml (p.b, "ChainB").release());

    for (auto& q : p.sequencers)
        xml->addChildElement (q->toXml().release());

    return xml;
}

std::unique_ptr<Preset> Engine::presetFromXml (const XmlElement& xml, StringArray& warnings)
{
    auto p = std::make_unique<Preset>();
    p->name    = xml.getStringAttribute ("name", "Preset");
    p->mode    = jlimit (0, 2, xml.getIntAttribute ("mode", modeSingle));
    p->mix     = (float) jlimit (0.0, 1.0, xml.getDoubleAttribute ("mix", 0.5));
    p->bActive = xml.getBoolAttribute ("bActive", false);
    chainFromXml (p->a, xml.getChildByName ("ChainA"), warnings);
    chainFromXml (p->b, xml.getChildByName ("ChainB"), warnings);

    for (auto* e : xml.getChildWithTagNameIterator ("Sequencer"))
        p->sequencers.push_back (StepSequencer::fromXml (*e));

    return p;
}

std::unique_ptr<XmlElement> Engine::toXml()
{
    auto xml = std::make_unique<XmlElement> ("GuitarRack");     // tag kept so old sessions still load
    xml->setAttribute ("version", 2);
    xml->setAttribute ("currentPreset", pendingPreset.load());
    xml->setAttribute ("inputGainDb", (double) inputGainDb.load());
    xml->setAttribute ("masterDb", (double) masterDb.load());
    xml->setAttribute ("micGainDb", (double) micGainDb.load());
    xml->setAttribute ("micToOutput", micToOutput.load());
    xml->setAttribute ("bpm", internalBpm);

    xml->addChildElement (chainToXml (inputChain, "Input").release());
    xml->addChildElement (chainToXml (outputChain, "Output").release());
    xml->addChildElement (chainToXml (micChain, "Mic").release());

    auto* ps = xml->createNewChildElement ("Presets");

    for (auto& p : presets)
        ps->addChildElement (presetToXml (*p).release());

    auto* mm = xml->createNewChildElement ("Midi");

    for (auto& m : mappings)
    {
        auto* e = mm->createNewChildElement ("Map");
        e->setAttribute ("cc", m.cc);
        e->setAttribute ("target", m.target);
        e->setAttribute ("section", m.section);
        e->setAttribute ("index", m.index);
        e->setAttribute ("param", m.param);
        e->setAttribute ("follow", m.followValue);
    }

    return xml;
}

StringArray Engine::restore (const XmlElement& xml)
{
    StringArray warnings;

    if (! xml.hasTagName ("GuitarRack"))
    {
        warnings.add ("This is not a GuitaRack session.");
        return warnings;
    }

    // Build everything first (loading plugins can take a while), then swap it in.
    Chain newInput, newOutput, newMic;
    std::vector<std::unique_ptr<Preset>> newPresets;
    std::vector<MidiMapping> newMappings;

    chainFromXml (newInput,  xml.getChildByName ("Input"),  warnings);
    chainFromXml (newOutput, xml.getChildByName ("Output"), warnings);
    chainFromXml (newMic,    xml.getChildByName ("Mic"),    warnings);         // not in sessions from before 0.12

    if (auto* ps = xml.getChildByName ("Presets"))
        for (auto* e : ps->getChildWithTagNameIterator ("Preset"))
            newPresets.push_back (presetFromXml (*e, warnings));

    if (newPresets.empty())
    {
        newPresets.push_back (std::make_unique<Preset>());
        newPresets.back()->name = "Preset 1";
    }

    if (auto* mm = xml.getChildByName ("Midi"))
    {
        for (auto* e : mm->getChildWithTagNameIterator ("Map"))
        {
            MidiMapping m;
            m.cc          = e->getIntAttribute ("cc", -1);
            m.target      = e->getIntAttribute ("target", MidiMapping::slotBypass);
            m.section     = e->getIntAttribute ("section", secMidA);
            m.index       = e->getIntAttribute ("index", 0);
            m.param       = e->getIntAttribute ("param", 0);
            m.followValue = e->getBoolAttribute ("follow", true);

            if (m.cc >= 0)
                newMappings.push_back (m);
        }
    }

    const int cur = jlimit (0, (int) newPresets.size() - 1, xml.getIntAttribute ("currentPreset", 0));

    {
        const ScopedLock sl (lock);
        ++panicCount;
        std::swap (inputChain.slots, newInput.slots);
        std::swap (outputChain.slots, newOutput.slots);
        std::swap (micChain.slots, newMic.slots);
        presets.swap (newPresets);
        mappings.swap (newMappings);

        currentPreset = cur;
        pendingPreset = cur;
        activeB = presets[(size_t) cur]->bActive;
        fadeInNext = true;
    }

    inputGainDb = (float) xml.getDoubleAttribute ("inputGainDb", 0.0);
    masterDb    = (float) xml.getDoubleAttribute ("masterDb", 0.0);
    micGainDb   = (float) xml.getDoubleAttribute ("micGainDb", 0.0);
    micToOutput = xml.getBoolAttribute ("micToOutput", false);
    requestedBpm = jlimit (20.0, 300.0, xml.getDoubleAttribute ("bpm", 120.0));

    ++changeCounter;
    return warnings;        // the old plugins are destroyed here, outside the lock
}

bool Engine::saveToFile (const File& f)
{
    auto xml = toXml();
    return xml != nullptr && xml->writeTo (f);
}

StringArray Engine::loadFromFile (const File& f)
{
    if (auto xml = parseXML (f))
        return restore (*xml);

    return StringArray ("Could not read " + f.getFullPathName());
}

//==============================================================================
Chain* Engine::chainFor (int section, int presetIndex)
{
    if (section == secInput)  return &inputChain;
    if (section == secOutput) return &outputChain;
    if (section == secMic)    return &micChain;

    if (! isPositiveAndBelow (presetIndex, (int) presets.size()))
        return nullptr;

    auto& p = *presets[(size_t) presetIndex];
    return section == secMidA ? &p.a : &p.b;
}

Preset* Engine::viewedPreset()
{
    const int i = pendingPreset.load();
    return isPositiveAndBelow (i, (int) presets.size()) ? presets[(size_t) i].get() : nullptr;
}

Chain* Engine::getChain (int section)   { return chainFor (section, pendingPreset.load()); }

String Engine::addPlugin (int section, const PluginDescription& desc)
{
    String error;
    auto slot = createSlot (desc, error);

    if (slot == nullptr)
        return error;

    if (auto* c = getChain (section))
    {
        const ScopedLock sl (lock);
        c->slots.push_back (std::move (slot));
    }

    ++changeCounter;
    return {};
}

String Engine::addToLoop (int section, int owner, const PluginDescription& desc)
{
    auto* c = getChain (section);

    if (c == nullptr || ! isPositiveAndBelow (owner, c->size()) || ! c->canHaveLoop (owner))
        return "This plugin can't have an FX loop";

    String error;
    auto slot = createSlot (desc, error);

    if (slot == nullptr)
        return error;

    if (slot->isSynth || slot->makesMidi)
        return "Only effects can go into an FX loop";

    slot->inLoop = true;

    {
        const ScopedLock sl (lock);
        c->slots.insert (c->slots.begin() + c->groupEnd (owner), std::move (slot));
    }

    ++changeCounter;
    return {};
}

void Engine::setInLoop (int section, int index, bool shouldBeIn)
{
    if (auto* c = getChain (section); c != nullptr && isPositiveAndBelow (index, c->size()))
    {
        const ScopedLock sl (lock);
        auto first = c->slots.begin();

        if (shouldBeIn && c->canEnterLoop (index))
        {
            c->slots[(size_t) index]->inLoop = true;
        }
        else if (! shouldBeIn && c->slots[(size_t) index]->inLoop)
        {
            const int end = c->groupEnd (index);                    // it comes right after the loop
            c->slots[(size_t) index]->inLoop = false;
            std::rotate (first + index, first + index + 1, first + end);
        }
    }

    ++changeCounter;
}

void Engine::removeSlot (int section, int index)
{
    std::vector<std::unique_ptr<Slot>> dead;

    if (auto* c = getChain (section))
    {
        if (isPositiveAndBelow (index, (int) c->slots.size()))
        {
            const ScopedLock sl (lock);
            ++panicCount;       // its notes would never end
            const auto first = c->slots.begin() + index;
            const auto last = c->slots.begin() + (c->slots[(size_t) index]->inLoop ? index + 1 : c->groupEnd (index));
            dead.insert (dead.end(), std::make_move_iterator (first), std::make_move_iterator (last));
            c->slots.erase (first, last);
            forgetMissingTargets();
        }
    }

    ++changeCounter;    // `dead` is destroyed here, outside the lock
}

void Engine::moveSlot (int section, int index, int delta)
{
    if (auto* c = getChain (section))
    {
        if (c->canMove (index, delta))
        {
            const ScopedLock sl (lock);
            ++panicCount;
            const auto first = c->slots.begin();
            const int end = c->groupEnd (index);

            if (c->slots[(size_t) index]->inLoop)
                std::swap (c->slots[(size_t) index], c->slots[(size_t) (index + delta)]);
            else if (delta < 0)                         // a plugin takes its FX loop along
                std::rotate (first + c->ownerOf (index - 1), first + index, first + end);
            else
                std::rotate (first + index, first + end, first + c->groupEnd (end));
        }
    }

    ++changeCounter;
}

void Engine::setHearsMic (Slot& slot, bool shouldHear)
{
    if (! slot.hasSidechain() || slot.hearsMic == shouldHear)
        return;

    const ScopedLock sl (lock);         // a plugin can't be playing while its inputs change
    slot.hearsMic = shouldHear;
    slot.plugin->releaseResources();
    slot.configureLayout();
    slot.prepare (sampleRate, blockSize);
}

void Engine::openEditor (Slot& slot)
{
    if (slot.window == nullptr)
        slot.window = std::make_unique<PluginWindow> (slot, runningAsPlugin);

    static_cast<PluginWindow*> (slot.window.get())->open();
}

void Engine::setWindowScale (Slot& slot, float scale)
{
    openEditor (slot);
    static_cast<PluginWindow*> (slot.window.get())->setScale (scale);
}

//==============================================================================
void Engine::selectPreset (int index)
{
    if (isPositiveAndBelow (index, (int) presets.size()))
        pendingPreset = index;

    ++changeCounter;
}

void Engine::programChangeFromHost (int program)
{
    lastMidi = (1 << 16) | (jlimit (0, 127, program) << 8);
    selectPreset (program);
}

void Engine::stepPreset (int delta)
{
    pendingSteps += delta;              // done in process(), where the preset list can't change under us
}

void Engine::addPreset (const String& name)
{
    auto p = std::make_unique<Preset>();
    p->name = name;

    {
        const ScopedLock sl (lock);
        presets.push_back (std::move (p));
    }

    selectPreset ((int) presets.size() - 1);
}

void Engine::duplicatePreset (int index)
{
    if (! isPositiveAndBelow (index, (int) presets.size()))
        return;

    StringArray ignored;
    auto xml = presetToXml (*presets[(size_t) index]);
    auto p = presetFromXml (*xml, ignored);
    p->name << " copy";

    {
        const ScopedLock sl (lock);
        presets.push_back (std::move (p));
    }

    selectPreset ((int) presets.size() - 1);
}

void Engine::deletePreset (int index)
{
    if (presets.size() <= 1 || ! isPositiveAndBelow (index, (int) presets.size()))
        return;

    std::unique_ptr<Preset> dead;

    {
        const ScopedLock sl (lock);
        ++panicCount;
        restAll (currentPreset.load());
        dead = std::move (presets[(size_t) index]);
        presets.erase (presets.begin() + index);

        int cur = pendingPreset.load();

        if (cur > index)
            --cur;

        cur = jlimit (0, (int) presets.size() - 1, cur);
        currentPreset = cur;
        pendingPreset = cur;

        auto& p = *presets[(size_t) cur];
        activeB = p.bActive;
        p.a.markStale();
        p.b.markStale();
    }

    ++changeCounter;
}

void Engine::movePreset (int index, int delta)
{
    const int other = index + delta;

    if (! isPositiveAndBelow (index, (int) presets.size()) || ! isPositiveAndBelow (other, (int) presets.size()))
        return;

    {
        const ScopedLock sl (lock);
        std::swap (presets[(size_t) index], presets[(size_t) other]);

        auto remap = [index, other] (std::atomic<int>& v)
        {
            const int x = v.load();
            if (x == index)       v = other;
            else if (x == other)  v = index;
        };

        remap (currentPreset);
        remap (pendingPreset);
    }

    ++changeCounter;
}

void Engine::renamePreset (int index, const String& name)
{
    if (isPositiveAndBelow (index, (int) presets.size()))
        presets[(size_t) index]->name = name;

    ++changeCounter;
}

//==============================================================================
std::vector<std::unique_ptr<StepSequencer>>* Engine::sequencers()
{
    auto* p = viewedPreset();
    return p != nullptr ? &p->sequencers : nullptr;
}

void Engine::addSequencer()
{
    if (auto* list = sequencers())
    {
        auto q = std::make_unique<StepSequencer>();

        for (int i = 0; i < StepSequencer::maxSteps; ++i)
            q->values[(size_t) i] = (i % 4) == 0 ? 1.0f : (i % 4) == 2 ? 0.6f : 0.2f;

        const ScopedLock sl (lock);
        list->push_back (std::move (q));
    }

    ++changeCounter;
}

void Engine::removeSequencer (int index)
{
    std::unique_ptr<StepSequencer> dead;

    if (auto* list = sequencers(); list != nullptr && isPositiveAndBelow (index, (int) list->size()))
    {
        const ScopedLock sl (lock);

        for (auto& t : (*list)[(size_t) index]->targets)
            rest (*t, pendingPreset.load());

        dead = std::move ((*list)[(size_t) index]);
        list->erase (list->begin() + index);
    }

    ++changeCounter;
}

bool Engine::addSeqTarget (int index, int section, int uid, int param)
{
    auto* list = sequencers();
    auto* slot = findSlot (section, uid);

    if (list == nullptr || slot == nullptr || ! isPositiveAndBelow (index, (int) list->size())
         || ! isPositiveAndBelow (param, slot->plugin->getParameters().size()))
        return false;

    for (auto& q : *list)       // two sequencers on one knob would only fight
        for (auto& t : q->targets)
            if (t->section == section && t->slot == uid && t->param == param)
                return false;

    auto t = std::make_unique<SeqTarget>();
    t->section = section;
    t->slot = uid;
    t->param = param;

    {
        const ScopedLock sl (lock);
        (*list)[(size_t) index]->targets.push_back (std::move (t));
    }

    ++changeCounter;
    return true;
}

void Engine::removeSeqTarget (int index, int target)
{
    std::unique_ptr<SeqTarget> dead;

    if (auto* list = sequencers(); list != nullptr && isPositiveAndBelow (index, (int) list->size()))
        if (auto& ts = (*list)[(size_t) index]->targets; isPositiveAndBelow (target, (int) ts.size()))
        {
            const ScopedLock sl (lock);
            rest (*ts[(size_t) target], pendingPreset.load());
            dead = std::move (ts[(size_t) target]);
            ts.erase (ts.begin() + target);
        }

    ++changeCounter;
}

Slot* Engine::findSlot (int section, int uid, int presetIndex)
{
    if (auto* c = chainFor (section, presetIndex))
        for (auto& s : c->slots)
            if (s->uid == uid)
                return s.get();

    return nullptr;
}

static AudioProcessorParameter* parameterOf (Slot* s, int index)
{
    if (s == nullptr || s->plugin == nullptr)
        return nullptr;

    auto& ps = s->plugin->getParameters();
    return isPositiveAndBelow (index, ps.size()) ? ps.getUnchecked (index) : nullptr;
}

void Engine::rest (SeqTarget& t, int presetIndex)
{
    if (const float r = t.rest.exchange (-1.0f); r >= 0.0f)
        if (auto* p = parameterOf (findSlot (t.section, t.slot, presetIndex), t.param))
            p->setValue (r);

    t.sent = -1.0f;
}

void Engine::restAll (int presetIndex)
{
    if (isPositiveAndBelow (presetIndex, (int) presets.size()))
        for (auto& q : presets[(size_t) presetIndex]->sequencers)
            for (auto& t : q->targets)
                rest (*t, presetIndex);
}

void Engine::forgetMissingTargets()
{
    for (int i = 0; i < (int) presets.size(); ++i)
        for (auto& q : presets[(size_t) i]->sequencers)
            q->targets.erase (std::remove_if (q->targets.begin(), q->targets.end(),
                                              [this, i] (auto& t) { return findSlot (t->section, t->slot, i) == nullptr; }),
                              q->targets.end());
}

// audio thread, before each piece of audio
void Engine::runSequencers (int presetIndex, double beat)
{
    for (auto& q : presets[(size_t) presetIndex]->sequencers)
    {
        if (q->restart.exchange (false))
        {
            const double r = StepSequencer::rateBeats (q->rate.load());
            q->start = std::round (beat / r) * r;       // step 1 now, still on the grid
        }

        if (! q->on.load())
        {
            q->shownStep = -1;
            for (auto& t : q->targets) rest (*t, presetIndex);
            continue;
        }

        int step = 0;
        const float v = q->valueAt (beat, &step);
        q->shownStep = step;

        for (auto& t : q->targets)
            if (auto* p = parameterOf (findSlot (t->section, t->slot, presetIndex), t->param))
            {
                if (t->rest.load() < 0.0f)
                    t->rest = p->getValue();

                const float lo = t->lo.load(), out = lo + (t->hi.load() - lo) * v;

                if (std::abs (out - t->sent) > 1.0e-4f)
                {
                    t->sent = out;
                    p->setValue (out);
                }
            }
    }
}

//==============================================================================
void Engine::beginLearn (const MidiMapping& t)
{
    learnTemplate = t;
    learnedCC = -1;
    learnActive = true;
}

void Engine::cancelLearn()      { learnActive = false; learnedCC = -1; }

bool Engine::pollLearn()
{
    const int cc = learnedCC.exchange (-1);

    if (cc < 0)
        return false;

    auto m = learnTemplate;
    m.cc = cc;

    {
        const ScopedLock sl (lock);
        mappings.erase (std::remove_if (mappings.begin(), mappings.end(),
                                        [&m] (const MidiMapping& o) { return o.sameTarget (m); }),
                        mappings.end());
        mappings.push_back (m);
    }

    ++changeCounter;
    return true;
}

void Engine::removeMapping (int index)
{
    if (isPositiveAndBelow (index, (int) mappings.size()))
    {
        const ScopedLock sl (lock);
        mappings.erase (mappings.begin() + index);
    }

    ++changeCounter;
}

String Engine::lastMidiText() const
{
    const int v = lastMidi.load();

    if (v < 0)
        return "nothing received yet";

    const int type = v >> 16, num = (v >> 8) & 0x7f, val = v & 0x7f;
    return type == 1 ? "Program Change " + String (num) + "  (preset " + String (num + 1) + ")"
                     : "CC " + String (num) + " = " + String (val);
}

//==============================================================================
bool Engine::handleMidiOnAudioThread (const MidiMessage& m)
{
    if (m.isProgramChange())
    {
        const int pc = m.getProgramChangeNumber();
        lastMidi = (1 << 16) | (pc << 8);
        ++changeCounter;

        if (pc < (int) presets.size())
        {
            pendingPreset = pc;
            return true;
        }

        return false;           // no such preset: pass it on to the plugins
    }
    else if (m.isController())
    {
        const int cc = m.getControllerNumber(), value = m.getControllerValue();
        lastMidi = (2 << 16) | (cc << 8) | value;

        if (learnActive.load())
        {
            learnedCC = cc;
            learnActive = false;
            return true;
        }

        bool used = false;

        for (auto& map : mappings)
            if (map.cc == cc)
            {
                applyMapping (map, value);
                used = true;
            }

        ++changeCounter;
        return used;            // CCs GuitaRack isn't mapped to go on to the plugins
    }

    return false;               // notes etc.: for the plugins
}

void Engine::applyMapping (const MidiMapping& m, int value)
{
    const int numPresets = (int) presets.size();
    const int pending = jlimit (0, numPresets - 1, pendingPreset.load());
    const bool trigger = ! m.followValue || value > 0;
    const float norm = (float) value / 127.0f;

    switch (m.target)
    {
        case MidiMapping::presetSelect:
            if (trigger && m.index < numPresets)
                pendingPreset = m.index;
            break;

        case MidiMapping::presetNext:
            if (trigger)
                pendingPreset = (pending + 1) % numPresets;
            break;

        case MidiMapping::presetPrev:
            if (trigger)
                pendingPreset = (pending + numPresets - 1) % numPresets;
            break;

        case MidiMapping::toggleAB:
        {
            auto& p = *presets[(size_t) pending];
            p.bActive = m.followValue ? value > 0 : ! p.bActive.load();
            break;
        }

        case MidiMapping::slotBypass:
        case MidiMapping::slotParam:
        case MidiMapping::slotLevel:
        {
            auto* c = chainFor (m.section, pending);

            const int index = c != nullptr ? c->indexOf (m.index) : -1;

            if (index < 0)
                break;

            auto& s = *c->slots[(size_t) index];

            if (m.target == MidiMapping::slotBypass)
            {
                const bool active = m.followValue ? value > 0 : s.bypassed.load();
                s.bypassed = ! active;
            }
            else if (m.target == MidiMapping::slotLevel)
            {
                s.level = norm * norm * 1.5f;       // smooth at the quiet end, toe down = a little boost
            }
            else
            {
                auto& params = s.plugin->getParameters();

                if (isPositiveAndBelow (m.param, params.size()))
                    params.getUnchecked (m.param)->setValue (norm);
            }

            break;
        }

        case MidiMapping::masterVolume:
            masterDb = value == 0 ? -100.0f : Decibels::gainToDecibels (norm * norm);
            break;

        case MidiMapping::inputGain:
            inputGainDb = jmap (norm, -24.0f, 24.0f);
            break;

        case MidiMapping::abMix:
            presets[(size_t) pending]->mix = norm;
            break;

        case MidiMapping::micOnOff:
            micToOutput = m.followValue ? value > 0 : ! micToOutput.load();
            break;

        case MidiMapping::record:
            recorder.footswitch (value > 0, audioTimeSec);
            break;

        case MidiMapping::micVolume:
            micGainDb = value == 0 ? -60.0f : jmax (-60.0f, Decibels::gainToDecibels (norm * norm * 2.0f));
            break;

        case MidiMapping::seqOnOff:
            if (auto& q = presets[(size_t) pending]->sequencers; isPositiveAndBelow (m.index, (int) q.size()))
                q[(size_t) m.index]->on = m.followValue ? value > 0 : ! q[(size_t) m.index]->on.load();
            break;

        case MidiMapping::seqRestart:
            if (trigger)
                for (auto& q : presets[(size_t) pending]->sequencers)
                    q->restart = true;
            break;

        case MidiMapping::tapTempo:
            if (trigger)
            {
                const double tapped = midiTapper.tap (audioTimeSec);

                if (tapped > 0.0)
                    requestedBpm = tapped;
            }
            break;

        default:
            break;
    }
}

//==============================================================================
void Engine::prepare (double sr, int maxBlock)
{
    const ScopedLock sl (lock);
    prepared = false;

    sampleRate = sr > 0.0 ? sr : 48000.0;

    if (recorder.isRecording() && recorder.getSampleRate() != sampleRate)
        recorder.stop ("Stopped recording: the sample rate has changed.");      // one file can't hold both
    blockSize  = jmax (16, maxBlock);

    mainBuf.setSize (2, blockSize);

    for (auto* m : { &forwardMidi, &bus.external, &bus.notes, &bus.scratch, &notesBefore, &notesB, &notesFromInput })
        m->ensureSize (8192);

    inputNotes.clear();
    sideBuf.setSize (2, blockSize);
    micBuf.setSize (1, blockSize);
    micLine.setSize (2, blockSize);
    micBuf.clear();
    micLine.clear();
    mainBuf.clear();
    sideBuf.clear();

    forEachChain ([this] (Chain& c) { c.prepare (sampleRate, blockSize); });
    prepared = true;
}

void Engine::release()
{
    prepared = false;
}

void Engine::process (AudioBuffer<float>& io, int numIn, int numOut, MidiBuffer& midi, AudioPlayHead* host)
{
    ScopedNoDenormals noDenormals;
    const int numSamples = io.getNumSamples();
    numIn  = jmin (numIn,  io.getNumChannels());
    numOut = jmin (numOut, io.getNumChannels());

    const int64 blockStart = samplePos;
    samplePos += numSamples;

    const ScopedTryLock tl (lock);     // the UI holds this only for pointer swaps

    if (! tl.isLocked() || ! prepared.load() || presets.empty())
    {
        io.clear();
        recorder.write (io, numOut);
        return;
    }

    audioTimeSec = (double) blockStart / sampleRate;

    forwardMidi.clear();

    if (const int steps = pendingSteps.exchange (0); steps != 0)
    {
        const int n = (int) presets.size();
        pendingPreset = (((jlimit (0, n - 1, pendingPreset.load()) + steps) % n) + n) % n;
        ++changeCounter;
    }

    for (const auto meta : midi)
        if (! handleMidiOnAudioThread (meta.getMessage()))
            forwardMidi.addEvent (meta.getMessage(), meta.samplePosition);

    // ---- tempo: the DAW if it gives one, else our own clock --------------------------------
    hostBpm = -1.0;
    hostBeatValid = false;

    if (host != nullptr)
    {
        if (const auto pos = host->getPosition())
        {
            if (const auto b = pos->getBpm(); b.hasValue() && *b > 0.0)
                hostBpm = *b;

            if (const auto ppq = pos->getPpqPosition(); ppq.hasValue() && pos->getIsPlaying())
            {
                hostBeat = *ppq;
                hostBeatValid = true;
            }
        }
    }

    tempoFromHost = hostBpm > 0.0;
    const double req = requestedBpm.exchange (-1.0);

    if (req > 0.0 && ! tempoFromHost.load())
        internalBpm = jlimit (20.0, 300.0, req);

    // in-place processing: each chunk reads its input before writing its output
    const float* in[2]  = { numIn  > 0 ? io.getReadPointer (0) : nullptr,
                            numIn  > 1 ? io.getReadPointer (1) : nullptr };
    float*       out[2] = { numOut > 0 ? io.getWritePointer (0) : nullptr,
                            numOut > 1 ? io.getWritePointer (1) : nullptr };

    // shorter pieces while a sequencer runs, so its steps land within 3 ms even with big buffers
    const auto& seqs = presets[(size_t) jlimit (0, (int) presets.size() - 1, currentPreset.load())]->sequencers;
    const bool stepping = std::any_of (seqs.begin(), seqs.end(), [] (auto& q) { return q->on.load() && ! q->targets.empty(); });
    const int piece = stepping ? jmin (blockSize, 128) : blockSize;

    for (int offset = 0; offset < numSamples; offset += piece)
    {
        const int n = jmin (piece, numSamples - offset);
        updateTempo (blockStart, offset, n);
        processChunk (in, jmin (numIn, 2), out, jmin (numOut, 2), offset, n);
    }

    for (int ch = 2; ch < io.getNumChannels(); ++ch)
        io.clear (ch, 0, numSamples);

    recorder.write (io, numOut);
}

void Engine::updateTempo (int64 blockStart, int offset, int n)
{
    double beat = internalBeat, tempo = internalBpm;

    if (hostBpm > 0.0)
    {
        tempo = hostBpm;
        internalBpm = tempo;

        if (hostBeatValid)      // DAW playing: follow its bar position
            beat = hostBeat + offset * tempo / (60.0 * sampleRate);
        // DAW stopped: keep running on our own clock at the DAW's tempo
    }

    // No DAW: the loop sets the tempo. Its bars count too, also while a DAW stands still.
    const bool hasLoop = bus.loopBpm > 0.0;
    tempoFromLoop = hasLoop && hostBpm <= 0.0;

    if (tempoFromLoop.load())
        internalBpm = tempo = bus.loopBpm;          // and it stays when the loop is cleared

    if (hasLoop && ! hostBeatValid)
    {
        if (std::abs (bus.loopBeat - beat) > 0.001)     // a new loop, or loops started again: patterns begin with it
            for (auto& p : presets)
                for (auto& q : p->sequencers)
                    q->start = 0.0;

        beat = bus.loopBeat;
    }

    bus.rigClock = hostBpm <= 0.0 ? tempolink::ownClock : hostBeatValid ? tempolink::dawPlaying : tempolink::dawStopped;

    auto& info = playHead.info;
    info.setBpm (tempo);
    info.setPpqPosition (beat);
    info.setPpqPositionOfLastBarStart (std::floor (beat / 4.0) * 4.0);
    info.setTimeSignature (AudioPlayHead::TimeSignature { 4, 4 });
    info.setIsPlaying (true);       // a guitar rig is always "playing"
    info.setTimeInSamples (blockStart + offset);
    info.setTimeInSeconds ((double) (blockStart + offset) / sampleRate);

    internalBeat = beat + n * tempo / (60.0 * sampleRate);
    bpm = tempo;
    beatNow = beat;
}

int Engine::currentLatency (const Preset& p) const
{
    const int mode = p.mode.load();

    if (mode == modeParallel)
        return jmax (p.a.latency(), p.b.latency());

    return ((mode == modeAB && activeB) ? p.b : p.a).latency();
}

void Engine::processMiddle (Preset& p, AudioBuffer<float>& main, int n)
{
    const int mode = p.mode.load();

    if (mode == modeParallel)
    {
        AudioBuffer<float> side (sideBuf.getArrayOfWritePointers(), 2, n);
        side.copyFrom (0, 0, main, 0, 0, n);
        side.copyFrom (1, 0, main, 1, 0, n);

        // both chains hear the notes from the input section; whatever either adds goes on to the output
        notesBefore.clear();
        notesBefore.addEvents (bus.notes, 0, n, 0);
        p.a.process (main, n, bus);

        std::swap (bus.notes, notesB);              // notesB = input + A
        bus.notes.clear();
        bus.notes.addEvents (notesBefore, 0, n, 0);
        p.b.process (side, n, bus);

        std::swap (bus.notes, notesB);              // notes = input + A, notesB = input + B
        addNewEvents (bus.notes, notesB, notesBefore);

        // keep both chains time-aligned so they don't comb-filter
        const int la = p.a.latency(), lb = p.b.latency();
        delayA.process (main, n, jmax (0, lb - la));
        delayB.process (side, n, jmax (0, la - lb));

        const float mix = jlimit (0.0f, 1.0f, p.mix.load());
        const float gA = jmin (1.0f, 2.0f * (1.0f - mix));
        const float gB = jmin (1.0f, 2.0f * mix);

        main.applyGainRamp (0, n, lastGA, gA);

        for (int ch = 0; ch < 2; ++ch)
            main.addFromWithRamp (ch, 0, side.getReadPointer (ch), n, lastGB, gB);

        lastGA = gA;
        lastGB = gB;
    }
    else
    {
        ((mode == modeAB && activeB) ? p.b : p.a).process (main, n, bus);
    }
}

void Engine::processChunk (const float* const* in, int numIn, float* const* out, int numOut, int offset, int n)
{
    AudioBuffer<float> main (mainBuf.getArrayOfWritePointers(), 2, n);

    // the MIDI for this chunk, timed from its start
    bus.external.clear();
    bus.external.addEvents (forwardMidi, offset, n, -offset);
    bus.notes.clear();
    bus.upstream = nullptr;
    bus.loopBpm = 0.0;
    bus.panic = panicCount.load();

    if (seenPanic != bus.panic)
    {
        seenPanic = bus.panic;
        inputNotes.clear();
    }

    // ---- input -------------------------------------------------------------
    if (numIn <= 0 || in[0] == nullptr)
    {
        main.clear();
    }
    else
    {
        main.copyFrom (0, 0, in[0] + offset, n);        // the guitar, in the centre
        main.copyFrom (1, 0, in[0] + offset, n);
    }

    if (numIn > 1 && in[1] != nullptr)  micBuf.copyFrom (0, 0, in[1] + offset, n);
    else                                micBuf.clear (0, n);

    const float micGain = Decibels::decibelsToGain (micGainDb.load(), -60.0f);
    micBuf.applyGainRamp (0, n, lastMicGain, micGain);
    lastMicGain = micGain;
    bus.mic = micBuf.getReadPointer (0);

    const float inGain = Decibels::decibelsToGain (inputGainDb.load(), -60.0f);
    main.applyGainRamp (0, n, lastInGain, inGain);
    lastInGain = inGain;
    inLevel = jmax (inLevel.load(), main.getMagnitude (0, n));

    runSequencers (jlimit (0, (int) presets.size() - 1, currentPreset.load()), beatNow.load());

    // ---- the mic line: microphone and tapes, for the sidechains --------------
    AudioBuffer<float> voice (micLine.getArrayOfWritePointers(), 2, n);
    voice.copyFrom (0, 0, micBuf, 0, 0, n);
    voice.copyFrom (1, 0, micBuf, 0, 0, n);

    if (micChain.size() > 0)
    {
        micChain.process (voice, n, bus);
        micBuf.copyFrom (0, 0, voice, 0, 0, n);         // the sidechains get it in mono
        micBuf.addFrom (0, 0, voice, 1, 0, n);
        micBuf.applyGain (0, 0, n, 0.5f);
    }

    micLevel = jmax (micLevel.load(), micBuf.getMagnitude (0, n));

    // ---- section 1: always-on input chain ------------------------------------
    inputChain.process (main, n, bus);

    // From here on, a synth that's switched on in the middle of a note joins in.
    // (inputNotes is brought up to date after the chains: they get this block's notes from the bus.)
    notesFromInput.clear();
    notesFromInput.addEvents (bus.notes, 0, n, 0);
    bus.upstream = &inputNotes;

    // ---- section 2: switchable presets ----------------------------------------
    const int numPresets = (int) presets.size();
    const int cur  = jlimit (0, numPresets - 1, currentPreset.load());
    const int pend = jlimit (0, numPresets - 1, pendingPreset.load());
    auto& preset = *presets[(size_t) cur];

    const bool wantB = preset.bActive.load();
    const bool switching = pend != cur || (preset.mode.load() == modeAB && wantB != activeB);

    processMiddle (preset, main, n);
    pathLatency = inputChain.latency() + currentLatency (preset) + outputChain.latency();

    if (fadeInNext)
    {
        main.applyGainRamp (0, n, 0.0f, 1.0f);
        fadeInNext = false;
    }

    if (switching)
    {
        // fade this block out, switch, fade the next one in => no click
        main.applyGainRamp (0, n, 1.0f, 0.0f);

        // notes started inside the old preset end here, for any synth in the output section
        preset.a.releaseNotes (bus.notes, n - 1);
        preset.b.releaseNotes (bus.notes, n - 1);

        if (pend != cur)
            restAll (cur);

        auto& next = *presets[(size_t) pend];
        currentPreset = pend;
        activeB = next.bActive.load();
        next.a.markStale();
        next.b.markStale();
        fadeInNext = true;
        ++changeCounter;
    }

    if (const int mode = preset.mode.load(); mode != lastChainMode)
    {
        lastChainMode = mode;                       // chain B may have just stopped running
        preset.a.releaseNotes (bus.notes, n - 1);
        preset.b.releaseNotes (bus.notes, n - 1);
    }

    // ---- section 3: always-on output chain --------------------------------------
    outputChain.process (main, n, bus);

    for (const auto e : notesFromInput)
        inputNotes.update (e.getMessage());

    // the mic line itself, past all the guitar effects
    const float micOut = micToOutput.load() ? 1.0f : 0.0f;

    if (micOut > 0.0f || lastMicOut > 0.0f)
        for (int ch = 0; ch < 2; ++ch)
            main.addFromWithRamp (ch, 0, voice.getReadPointer (ch), n, lastMicOut, micOut);

    lastMicOut = micOut;

    const float master = Decibels::decibelsToGain (masterDb.load(), -60.0f);
    main.applyGainRamp (0, n, lastMaster, master);
    lastMaster = master;
    outLevel = jmax (outLevel.load(), main.getMagnitude (0, n));

    // ---- output ---------------------------------------------------------------------
    if (numOut >= 2 && out[0] != nullptr && out[1] != nullptr)
    {
        FloatVectorOperations::copy (out[0] + offset, main.getReadPointer (0), n);
        FloatVectorOperations::copy (out[1] + offset, main.getReadPointer (1), n);
    }
    else if (numOut >= 1 && out[0] != nullptr)
    {
        FloatVectorOperations::copy (out[0] + offset, main.getReadPointer (0), n);
        FloatVectorOperations::add  (out[0] + offset, main.getReadPointer (1), n);
        FloatVectorOperations::multiply (out[0] + offset, 0.5f, n);
    }
}

} // namespace rack
