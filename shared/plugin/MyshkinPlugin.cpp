#include "MyshkinPlugin.h"

namespace mysh
{
using namespace brand;

//==============================================================================
void Layout::choice (const char* pid, const String& name, const StringArray& items, int def)
{
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid, 1 }, name, items, def));
}

void Layout::toggle (const char* pid, const String& name, bool def)
{
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid, 1 }, name, def));
}

void Layout::number (const char* pid, const String& name, NormalisableRange<float> r, float def, Text text)
{
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { pid, 1 }, name, r, def,
                    AudioParameterFloatAttributes().withStringFromValueFunction (std::move (text))));
}

void Layout::whole (const char* pid, const String& name, int lo, int hi, int def, std::function<String (int, int)> text)
{
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { pid, 1 }, name, lo, hi, def,
                    AudioParameterIntAttributes().withStringFromValueFunction (std::move (text))));
}

//==============================================================================
Presets::Presets (AudioProcessorValueTreeState& s, const Spec& sp) : state (s), spec (sp)
{
    if (folder().isDirectory() && folder().getNumberOfChildFiles (File::findFiles, "*." + spec.extension) > 0)
        return;

    folder().createDirectory();

    for (const auto& f : spec.factory)
    {
        XmlElement xml ("MyshkinPreset");
        xml.setAttribute ("name", f.name);

        for (auto* p : stored())
        {
            float v = p->convertFrom0to1 (p->getDefaultValue());

            for (const auto& [pid, given] : f.values)
                if (p->getParameterID() == pid)
                    v = given;

            auto* e = xml.createNewChildElement ("P");
            e->setAttribute ("id", p->getParameterID());
            e->setAttribute ("value", (double) v);
        }

        xml.writeTo (fileFor (f.name));
    }
}

std::vector<RangedAudioParameter*> Presets::stored() const
{
    std::vector<RangedAudioParameter*> list;

    for (auto* p : state.processor.getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
        {
            const auto pid = rp->getParameterID();
            bool keep = pid != fsModeId && pid != nextId && pid != prevId;

            for (auto* x : spec.notInPresets)  keep = keep && pid != x;
            for (auto& sw : spec.switches)     keep = keep && (sw.inPresets || pid != sw.param);

            if (keep)
                list.push_back (rp);
        }

    return list;
}

File Presets::folder() const
{
    return File::getSpecialLocation (File::userApplicationDataDirectory)
             .getChildFile ("Myshkin Labs").getChildFile (spec.folder).getChildFile ("Presets");
}

StringArray Presets::names() const
{
    StringArray list;

    for (const auto& f : folder().findChildFiles (File::findFiles, false, "*." + spec.extension))
        list.add (f.getFileNameWithoutExtension());

    list.sortNatural();
    return list;
}

bool Presets::save (const String& name)
{
    if (name.trim().isEmpty())
        return false;

    XmlElement xml ("MyshkinPreset");
    xml.setAttribute ("name", name);

    for (auto* p : stored())
    {
        auto* e = xml.createNewChildElement ("P");
        e->setAttribute ("id", p->getParameterID());
        e->setAttribute ("value", (double) p->convertFrom0to1 (p->getValue()));
    }

    folder().createDirectory();

    if (! xml.writeTo (fileFor (name)))
        return false;

    currentName = name;
    return true;
}

bool Presets::load (const String& name)
{
    const auto xml = parseXML (fileFor (name));

    if (xml == nullptr || ! xml->hasTagName ("MyshkinPreset"))
        return false;

    for (auto* p : stored())
        if (auto* e = xml->getChildByAttribute ("id", p->getParameterID()))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) e->getDoubleAttribute ("value")));

    currentName = name;
    return true;
}

bool Presets::remove (const String& name)
{
    const bool ok = fileFor (name).deleteFile();

    if (ok && currentName == name)
        currentName = {};

    return ok;
}

void Presets::step (int delta)
{
    const auto list = names();

    if (list.isEmpty())
        return;

    const int i = list.indexOf (currentName), n = list.size();
    load (list[i < 0 ? 0 : ((i + delta) % n + n) % n]);
}

//==============================================================================
static AudioProcessorValueTreeState::ParameterLayout finish (Layout&& l)
{
    l.choice (fsModeId, "Footswitch mode", { "Toggle switches (every message)", "Momentary: press flips", "Momentary: only while held" }, 0);
    l.toggle (nextId, "Next preset", false);
    l.toggle (prevId, "Previous preset", false);
    return std::move (l.layout);
}

AudioProcessor::BusesProperties PluginBase::buses (bool sidechain)
{
    auto b = BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                              .withOutput ("Output", AudioChannelSet::stereo(), true);
    return sidechain ? b.withInput ("Sidechain", AudioChannelSet::stereo(), false) : b;
}

PluginBase::PluginBase (Spec s, Layout&& l)
    : AudioProcessor (buses (s.sidechain)),
      spec (std::move (s)),
      params (*this, nullptr, "MyshkinPlugin", finish (std::move (l))),
      presets (params, spec)
{
    jassert ((int) spec.switches.size() <= maxSwitches);

    for (auto& w : wanted)     w = -1;
    for (auto& m : switchMap)  m = -1;

    for (size_t i = 0; i < spec.knobs.size(); ++i)
    {
        jassert (params.getParameter (spec.knobs[i]) != nullptr);
        knobMap.push_back (std::make_unique<std::atomic<int>> (-1));
        knobPending.push_back (std::make_unique<std::atomic<float>> (-1.0f));
    }

    for (auto& sw : spec.switches)
        switchValues.push_back (params.getRawParameterValue (sw.param));

    fsMode = params.getRawParameterValue (fsModeId);
    stepValues = { params.getRawParameterValue (nextId), params.getRawParameterValue (prevId) };
    programs.refresh (presets.names(), presets.current());
    startTimerHz (60);
}

PluginBase::~PluginBase()   { stopTimer(); }

bool PluginBase::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();

    if (l.inputBuses.size() > 1)
        if (const auto sc = l.inputBuses.getReference (1); ! sc.isDisabled() && sc != AudioChannelSet::mono() && sc != AudioChannelSet::stereo())
            return false;

    return (in == AudioChannelSet::mono() || in == AudioChannelSet::stereo())
        && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo());
}

bool PluginBase::switchOn (int i) const
{
    const int w = wanted[(size_t) i].load();
    return w >= 0 ? w > 0 : switchValues[(size_t) i]->load() > 0.5f;
}

void PluginBase::setParameter (const char* pid, float v)
{
    if (auto* p = params.getParameter (pid))
        p->setValueNotifyingHost (p->convertTo0to1 (v));
}

int PluginBase::knobTarget (const String& pid) const
{
    for (size_t i = 0; i < spec.knobs.size(); ++i)
        if (pid == spec.knobs[i])
            return knobBase + (int) i;

    return -1;
}

String PluginBase::targetName (int t) const
{
    if (t == nextTarget())  return "Next preset";
    if (t == prevTarget())  return "Previous preset";

    if (t >= knobBase && t - knobBase < (int) spec.knobs.size())
        return params.getParameter (spec.knobs[(size_t) (t - knobBase)])->getName (40);

    return isPositiveAndBelow (t, (int) spec.switches.size()) ? String (spec.switches[(size_t) t].name) : String();
}

// key = type << 16 | channel << 8 | number; type 1 CC, 2 program change, 3 note
String PluginBase::describeKey (int key)
{
    if (key < 0)
        return "not mapped";

    const int type = key >> 16;
    return (type == 1 ? "CC " : type == 2 ? "PC " : "Note ") + String (key & 0xff) + " (ch " + String (((key >> 8) & 0xff) + 1) + ")";
}

std::atomic<int>* PluginBase::slotFor (int t)
{
    if (t >= knobBase)
        return t - knobBase < (int) knobMap.size() ? knobMap[(size_t) (t - knobBase)].get() : nullptr;

    return isPositiveAndBelow (t, prevTarget() + 1) ? &switchMap[(size_t) t] : nullptr;
}

int PluginBase::getMapping (int t) const
{
    auto* s = const_cast<PluginBase*> (this)->slotFor (t);
    return s != nullptr ? s->load() : -1;
}

void PluginBase::clearMapping (int t)
{
    if (auto* s = slotFor (t))
        *s = -1;
}

void PluginBase::press (int t, bool on, bool isPress, bool canHold, int mode)
{
    if (t >= nextTarget())
    {
        if (isPress)
            presetSteps += t == nextTarget() ? 1 : -1;
    }
    else if (spec.switches[(size_t) t].state)
    {
        const bool momentary = mode == whileHeld || spec.switches[(size_t) t].momentary;

        if (momentary && canHold)           wanted[(size_t) t] = on ? 1 : 0;
        else if (isPress)                   wanted[(size_t) t] = switchOn (t) ? 0 : 1;
    }
    else if (isPress)
    {
        tapped (t);
    }
}

void PluginBase::handleMidi (const MidiBuffer& midi)
{
    int mode = (int) std::lround (fsMode->load());

    if (mode == everyMessage && switchLearn.foundMomentary())
        mode = pressFlips;

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int ch = m.getChannel() - 1;
        int key = -1;
        bool on = true, isPress = true;

        if (m.isController())
        {
            const int idx = ch * 128 + m.getControllerNumber();
            on = m.getControllerValue() >= 64;
            isPress = mode == everyMessage || (on && ! ccHigh[(size_t) idx]);
            ccHigh[(size_t) idx] = on;
            key = (1 << 16) | (ch << 8) | m.getControllerNumber();
        }
        else if (m.isProgramChange())
        {
            key = (2 << 16) | (ch << 8) | m.getProgramChangeNumber();
        }
        else if (m.isNoteOnOrOff())
        {
            on = isPress = m.isNoteOn();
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
            const bool knob = t >= knobBase;

            if (knob ? (key >> 16) == 1 : ! m.isNoteOff())
            {
                if (! knob)
                {
                    for (auto& s : switchMap)           // one switch, one job
                        if (s.load() == key) s = -1;

                    switchLearn.learned (m, key, getSampleRate());
                }

                if (auto* s = slotFor (t))
                    *s = key;

                learnTarget = -1;
            }

            continue;
        }

        bool used = false;

        for (int t = 0; t <= prevTarget(); ++t)
            if (switchMap[(size_t) t].load() == key)
            {
                press (t, on, isPress, ! m.isProgramChange(), mode);
                used = true;
            }

        if (! used && m.isProgramChange())   programs.select (m.getProgramChangeNumber());
        if (! used && m.isNoteOnOrOff())     noteReceived (m);

        if ((key >> 16) == 1)
            for (size_t k = 0; k < knobMap.size(); ++k)
                if (knobMap[k]->load() == key)
                    *knobPending[k] = (float) m.getControllerValue() / 127.0f;
    }
}

void PluginBase::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;

    // taps that arrive as parameters (Ableton's MIDI Map, GuitaRack's learn)
    for (size_t i = 0; i < spec.switches.size(); ++i)
        if (! spec.switches[i].state)
        {
            const float v = switchValues[i]->load();
            const bool was = lastTap[i] > 0.5f, is = v > 0.5f;
            lastTap[i] = v;

            if (stepsArmed && was != is && (is || (int) std::lround (fsMode->load()) == everyMessage))
                tapped ((int) i);
        }

    // next / previous preset as parameters. The first block only looks: a project saved with one
    // held down mustn't step on loading
    for (size_t i = 0; i < 2; ++i)
    {
        const bool is = stepValues[i]->load() > 0.5f;

        if (stepsArmed && is != lastStep[i] && (is || (int) std::lround (fsMode->load()) == everyMessage))
            presetSteps += i == 0 ? 1 : -1;

        lastStep[i] = is;
    }

    stepsArmed = true;
    handleMidi (midi);
    switchLearn.advance (buffer.getNumSamples());
    midi.clear();

    auto main = getBusBuffer (buffer, false, 0);
    const int numIn = getMainBusNumInputChannels();

    if (numIn > 0)
        inputLevel = jmax (inputLevel.load(), buffer.getMagnitude (0, 0, buffer.getNumSamples()));

    std::optional<AudioBuffer<float>> second;

    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled() && getBus (true, 1)->getNumberOfChannels() > 0)
        second.emplace (getBusBuffer (buffer, true, 1));

    side = second.has_value() ? &*second : nullptr;
    render (main, numIn);
    side = nullptr;

    for (int ch = getMainBusNumOutputChannels(); ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
}

void PluginBase::timerCallback()
{
    switchLearn.apply (fsMode->load() < 0.5f, [this] { setParameter (fsModeId, (float) pressFlips); });

    for (size_t i = 0; i < spec.switches.size(); ++i)
        if (int now = wanted[i].load(); now >= 0)
        {
            setParameter (spec.switches[i].param, (float) now);
            wanted[i].compare_exchange_strong (now, -1);        // unless it was pressed again meanwhile
        }

    if (const int steps = presetSteps.exchange (0); steps != 0)
    {
        presets.step (steps);
        ++presetChanged;
    }

    if (programs.poll (presets, *this))
        ++presetChanged;

    for (size_t k = 0; k < knobPending.size(); ++k)
        if (const float v = knobPending[k]->exchange (-1.0f); v >= 0.0f)
            params.getParameter (spec.knobs[k])->setValueNotifyingHost (v);

    onTimer();
}

void PluginBase::getStateInformation (MemoryBlock& dest)
{
    auto state = params.copyState();
    String sw, kn;

    for (auto& m : switchMap)  sw << m.load() << " ";
    for (auto& m : knobMap)    kn << m->load() << " ";

    state.setProperty ("preset", presets.current(), nullptr);
    state.setProperty ("switchMap", sw.trim(), nullptr);
    state.setProperty ("knobMap", kn.trim(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void PluginBase::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (params.state.getType()))
    {
        auto tree = ValueTree::fromXml (*xml);
        const auto sw = StringArray::fromTokens (tree["switchMap"].toString(), " ", {});
        const auto kn = StringArray::fromTokens (tree["knobMap"].toString(), " ", {});
        presets.setCurrentNameOnly (tree["preset"].toString());

        for (int i = 0; i < (int) switchMap.size(); ++i)  switchMap[(size_t) i] = i < sw.size() ? sw[i].getIntValue() : -1;
        for (int i = 0; i < (int) knobMap.size(); ++i)    *knobMap[(size_t) i]  = i < kn.size() ? kn[i].getIntValue() : -1;

        params.replaceState (tree);
        stepsArmed = false;
        programs.restored (presets.names(), presets.current());
        ++presetChanged;
    }
}

//==============================================================================
static void paintLearnMark (Graphics& g, Rectangle<int> r, const PluginBase& p, int target)
{
    if (p.learning() == target)
    {
        g.setColour (colours::amber);
        g.drawRoundedRectangle (r.toFloat().reduced (1.0f), 5.0f, 2.0f);
    }
    else if (p.getMapping (target) >= 0)
    {
        g.setColour (colours::green);
        g.fillEllipse ((float) r.getRight() - 10.0f, 4.0f, 6.0f, 6.0f);
    }
}

void LearnButton::mouseDown (const MouseEvent& m)
{
    if (m.mods.isPopupMenu())  editor.showLearnMenu (target, *this);
    else                       TextButton::mouseDown (m);
}

void LearnButton::mouseUp (const MouseEvent& m)     { if (! m.mods.isPopupMenu()) TextButton::mouseUp (m); }
void LearnButton::paintOverChildren (Graphics& g)   { paintLearnMark (g, getLocalBounds(), editor.base, target); }

Knob::Knob (EditorBase& e, const char* pid, const String& title, Colour accent, const String& tip, bool bipolar)
    : editor (e), target (e.base.knobTarget (pid))
{
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::TextBoxBelow, true, 90, 18);
    slider.setColour (Slider::rotarySliderFillColourId, accent);
    slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    slider.setColour (Slider::textBoxTextColourId, colours::text);
    slider.getProperties().set ("bipolar", bipolar);
    slider.setTooltip (tip + (target >= 0 ? "\nRight-click: control it with a pedal (MIDI CC learn)" : ""));

    if (target >= 0)
        slider.onRightClick = [this] { editor.showLearnMenu (target, slider); };

    addAndMakeVisible (slider);
    att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (e.base.params, pid, slider);

    if (auto* p = e.base.params.getParameter (pid))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));

    name.setText (title, dontSendNotification);
    name.setFont (ui (12.5f, true));
    name.setJustificationType (Justification::centred);
    name.setColour (Label::textColourId, colours::dim);
    addAndMakeVisible (name);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromTop (16));
    slider.setBounds (r);
}

void Knob::paintOverChildren (Graphics& g)
{
    if (target >= 0)
        paintLearnMark (g, getLocalBounds(), editor.base, target);
}

ChoiceButtons::ChoiceButtons (PluginBase& p, const char* id, const StringArray& labels, const StringArray& tips, Colour c, int cols)
    : proc (p), pid (id), colour (c), columns (cols > 0 ? cols : labels.size())
{
    for (int i = 0; i < labels.size(); ++i)
    {
        auto* b = buttons.add (new TextButton (labels[i]));
        b->setTooltip (tips[i]);
        b->onClick = [this, i] { proc.setParameter (pid, (float) i); };
        addAndMakeVisible (b);
    }

    timerCallback();
    startTimerHz (30);
}

void ChoiceButtons::timerCallback()
{
    const int now = (int) std::lround (proc.value (pid));

    if (now == shown)
        return;

    shown = now;

    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setColour (TextButton::buttonColourId, i == now ? colour.withAlpha (0.38f) : colours::panelHi);
}

void ChoiceButtons::resized()
{
    const int rows = (buttons.size() + columns - 1) / columns;

    for (int i = 0; i < buttons.size(); ++i)
    {
        const int c = i % columns, r = i / columns;
        const int x0 = getWidth() * c / columns, x1 = getWidth() * (c + 1) / columns;
        const int y0 = getHeight() * r / rows, y1 = getHeight() * (r + 1) / rows;
        buttons[i]->setBounds (Rectangle<int> (x0, y0, x1 - x0, y1 - y0).reduced (2, 1));
    }
}

LabelledCombo::LabelledCombo (PluginBase& p, const char* pid, const String& title, const String& tip)
{
    if (auto* c = dynamic_cast<AudioParameterChoice*> (p.params.getParameter (pid)))
        box.addItemList (c->choices, 1);

    box.setTooltip (tip);
    addAndMakeVisible (box);
    att = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (p.params, pid, box);
    label.setText (title, dontSendNotification);
    label.setFont (ui (12.0f));
    label.setColour (Label::textColourId, colours::dim);
    addAndMakeVisible (label);
}

void LabelledCombo::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (17));
    box.setBounds (r.removeFromTop (28));
}

//==============================================================================
EditorBase::EditorBase (PluginBase& p)
    : AudioProcessorEditor (p), base (p),
      prevPreset ("<", *this, p.prevTarget()), nextPreset (">", *this, p.nextTarget())
{
    setLookAndFeel (&p.lookAndFeel.get());

    addAndMakeVisible (presetBox);
    presetBox.setTextWhenNothingSelected ("(unsaved settings)");
    presetBox.onChange = [this]
    {
        const auto name = presetBox.getText();
        if (name.isNotEmpty() && name != base.presets.current())
            base.presets.load (name);
    };

    for (auto* b : std::initializer_list<Button*> { &prevPreset, &nextPreset, &savePreset, &saveAs, &deletePreset })
        addAndMakeVisible (*b);

    prevPreset.onClick = [this] { base.presets.step (-1); refreshPresets(); };
    nextPreset.onClick = [this] { base.presets.step (1);  refreshPresets(); };
    prevPreset.setTooltip ("Previous preset.  Right-click: assign a footswitch");
    nextPreset.setTooltip ("Next preset.  Right-click: assign a footswitch");
    saveAs.onClick = [this] { savePresetAs(); };
    savePreset.onClick = [this]
    {
        if (base.presets.current().isEmpty()) savePresetAs();
        else base.presets.save (base.presets.current());
    };
    deletePreset.onClick = [this]
    {
        const auto name = base.presets.current();
        if (name.isEmpty())
            return;

        AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Delete preset", "Delete \"" + name + "\"?", "Delete", "Cancel", this,
                                      ModalCallbackFunction::create ([safe = SafePointer<EditorBase> (this), name] (int r)
                                      {
                                          if (r == 1 && safe != nullptr) { safe->base.presets.remove (name); safe->refreshPresets(); }
                                      }));
    };

    if (auto* c = dynamic_cast<AudioParameterChoice*> (p.params.getParameter (fsModeId)))
        fsMode.addItemList (c->choices, 1);

    fsMode.setTooltip ("How your footswitch behaves. Learning a switch sets this by itself when it's a momentary one; change it if a press does nothing, or counts twice");
    addAndMakeVisible (fsMode);
    fsAtt = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (p.params, fsModeId, fsMode);

    statusLabel.setFont (display (20.0f));
    statusLabel.setJustificationType (Justification::centredRight);
    statusLabel.setColour (Label::textColourId, colours::amber);
    addAndMakeVisible (statusLabel);

    refreshPresets();
    lastPresetChange = p.presetChanged.load();
    startTimerHz (30);
}

EditorBase::~EditorBase()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

Knob& EditorBase::addKnob (const char* pid, const String& title, Colour c, const String& tip, bool bipolar)
{
    auto* k = new Knob (*this, pid, title, c, tip, bipolar);
    owned.add (k);
    addAndMakeVisible (k);

    if (base.guitarKnob() != nullptr && String (pid) == base.guitarKnob())
        guitar = k;

    return *k;
}

LearnButton& EditorBase::addSwitch (int index, const String& text, const String& tip, Colour c)
{
    auto* b = new LearnButton (text, *this, index);
    const auto& sw = base.spec.switches[(size_t) index];
    b->setTooltip (tip + ".  Right-click: assign a footswitch");
    b->setClickingTogglesState (! sw.momentary);
    b->setColour (TextButton::textColourOnId, colours::text);
    b->setColour (TextButton::buttonOnColourId, sw.state ? c.withAlpha (0.38f) : colours::panelHi);
    owned.add (b);
    addAndMakeVisible (b);

    if (sw.momentary)
        b->onStateChange = [this, b, param = sw.param]
        {
            const bool down = b->isDown(), is = base.value (param) > 0.5f;

            if (down != b->wasDown)     // only the mouse: a footswitch may be holding it too
            {
                b->wasDown = down;
                if (down != is) base.setParameter (param, down ? 1.0f : 0.0f);
            }
        };
    else if (sw.state)
        buttonAtts.push_back (std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (base.params, sw.param, *b));
    else
        b->onClick = [this, index]      // a click is one tap in either footswitch mode
        {
            auto* p = base.params.getParameter (base.spec.switches[(size_t) index].param);
            const bool every = base.value (fsModeId) < 0.5f;
            p->setValueNotifyingHost (every ? 1.0f - std::round (p->getValue()) : 1.0f);

            if (! every)
                Timer::callAfterDelay (60, [safe = SafePointer<EditorBase> (this), p] { if (safe != nullptr) p->setValueNotifyingHost (0.0f); });
        };

    return *b;
}

LabelledCombo& EditorBase::addCombo (const char* pid, const String& title, const String& tip)
{
    auto* c = new LabelledCombo (base, pid, title, tip);
    owned.add (c);
    addAndMakeVisible (c);
    return *c;
}

ChoiceButtons& EditorBase::addChoices (const char* pid, const StringArray& labels, const StringArray& tips, Colour c, int columns)
{
    auto* b = new ChoiceButtons (base, pid, labels, tips, c, columns);
    owned.add (b);
    addAndMakeVisible (b);
    return *b;
}

void EditorBase::spread (Rectangle<int> area, const std::vector<Component*>& items, int gap)
{
    const int n = (int) items.size();

    for (int i = 0; i < n; ++i)
    {
        const int x0 = area.getX() + area.getWidth() * i / n, x1 = area.getX() + area.getWidth() * (i + 1) / n;
        items[(size_t) i]->setBounds (Rectangle<int> (x0, area.getY(), x1 - x0, area.getHeight()).reduced (gap, 0));
    }
}

void EditorBase::showLearnMenu (int target, Component& where)
{
    const bool knob = target >= PluginBase::knobBase;
    PopupMenu m;
    m.addSectionHeader (base.targetName (target) + ":  " + PluginBase::describeKey (base.getMapping (target)));
    m.addItem (1, knob ? "Learn: move the pedal / knob next..." : "Learn: press the footswitch next...");
    m.addItem (2, "Forget it", base.getMapping (target) >= 0);
    m.addSeparator();
    m.addItem (3, "Your DAW can also map or automate it as a parameter", false, false);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&where),
                     [safe = SafePointer<EditorBase> (this), target] (int r)
                     {
                         if (safe != nullptr && r == 1) safe->base.learn (target);
                         if (safe != nullptr && r == 2) safe->base.clearMapping (target);
                     });
}

void EditorBase::refreshPresets()
{
    presetBox.clear (dontSendNotification);
    const auto names = base.presets.names();
    presetBox.addItemList (names, 1);

    if (const int i = names.indexOf (base.presets.current()); i >= 0)
        presetBox.setSelectedItemIndex (i, dontSendNotification);
}

void EditorBase::savePresetAs()
{
    auto* w = new AlertWindow ("Save preset", "Name for these settings:", MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", base.presets.current(), "Preset name");
    w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    w->enterModalState (true, ModalCallbackFunction::create ([safe = SafePointer<EditorBase> (this), w] (int r)
    {
        if (r == 1 && safe != nullptr)
        {
            safe->base.presets.save (w->getTextEditorContents ("name").trim());
            safe->refreshPresets();
        }
    }), true);
}

void EditorBase::timerCallback()
{
    const float lvl = base.inputLevel.exchange (0.0f);
    inLevel = jmax (lvl, inLevel * 0.85f);
    statusLabel.setText (base.learning() >= 0 ? "learning: " + base.targetName (base.learning())
                         : base.wetOnly() ? String ("FX loop: no guitar") : String(), dontSendNotification);

    if (guitar != nullptr && guitar->isEnabled() == base.wetOnly())
    {
        guitar->setEnabled (! base.wetOnly());          // the guitar goes around this plugin
        guitar->setAlpha (base.wetOnly() ? 0.35f : 1.0f);
    }

    if (const auto c = base.presetChanged.load(); c != lastPresetChange)
    {
        lastPresetChange = c;
        refreshPresets();
    }

    tick (lvl);
    repaint (meterArea);
    prevPreset.repaint();
    nextPreset.repaint();

    for (auto* c : owned)
        if (dynamic_cast<ChoiceButtons*> (c) == nullptr && dynamic_cast<LabelledCombo*> (c) == nullptr)
            c->repaint();
}

void EditorBase::paint (Graphics& g)
{
    g.fillAll (colours::background);
    paintBackdrop (g, getLocalBounds(), 0.06f);

    auto h = headerArea;
    g.drawImage (catImage(), h.removeFromLeft (64).reduced (6).toFloat(), RectanglePlacement::centred);
    drawGlowText (g, productName, h.removeFromTop (40).toFloat(), display (34.0f), colours::text, Justification::bottomLeft);
    auto sub = h.withWidth (340);
    g.setColour (colours::neon.withAlpha (0.85f));
    g.setFont (display (15.0f));
    g.drawText (String::fromUTF8 (labWordmark), sub.removeFromLeft (110), Justification::topLeft);
    g.setColour (colours::dim);
    g.setFont (ui (12.0f));
    g.drawText (tagline, sub.withTrimmedTop (2), Justification::topLeft);

    g.setOpacity (0.8f);
    g.drawImage (borderImage(), Rectangle<float> (12.0f, (float) headerArea.getBottom() + 50.0f, (float) getWidth() - 24.0f, 10.0f),
                 RectanglePlacement::stretchToFit);
    g.setOpacity (1.0f);

    for (const auto& area : panels)
    {
        g.setColour (colours::panel.withAlpha (0.85f));
        g.fillRoundedRectangle (area.toFloat(), 12.0f);
        g.setColour (colours::line);
        g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 12.0f, 1.0f);
    }

    const auto m = meterArea.toFloat();
    g.setColour (colours::panelHi);
    g.fillRoundedRectangle (m, 3.0f);
    const float frac = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (inLevel, -60.0f) + 60.0f) / 60.0f);
    g.setColour (inLevel > 0.89f ? colours::red : colours::green);
    g.fillRoundedRectangle (m.withWidth (m.getWidth() * frac), 3.0f);
    g.setColour (colours::dim);
    g.setFont (ui (11.0f));
    g.drawText ("IN", meterArea.translated (-26, 0).withWidth (22).expanded (0, 4), Justification::centredRight);
}

void EditorBase::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    auto top = r.removeFromTop (48);
    const int nameWidth = jmax (330, 64 + 26 + (int) std::ceil (GlyphArrangement::getStringWidth (display (34.0f), productName)));
    headerArea = top.withWidth (nameWidth);
    top.removeFromLeft (nameWidth);
    statusLabel.setBounds (top.removeFromRight (jmin (230, top.getWidth() - 440)));

    auto row = top.reduced (0, 9);
    prevPreset.setBounds (row.removeFromLeft (30));
    row.removeFromLeft (4);
    deletePreset.setBounds (row.removeFromRight (62));
    row.removeFromRight (4);
    saveAs.setBounds (row.removeFromRight (70));
    row.removeFromRight (4);
    savePreset.setBounds (row.removeFromRight (56));
    row.removeFromRight (4);
    nextPreset.setBounds (row.removeFromRight (30));
    row.removeFromRight (4);
    presetBox.setBounds (row);

    r.removeFromTop (6);
    row = r.removeFromTop (32);
    fsMode.setBounds (row.removeFromRight (230).reduced (0, 3));
    row.removeFromRight (14);
    meterArea = row.removeFromRight (110).reduced (0, 12);
    row.removeFromRight (34);
    r.removeFromTop (22);
    panels.clear();
    layout (row, r);
}

} // namespace mysh
