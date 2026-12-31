#include "MainComponent.h"
#include <map>

namespace rack
{

static const char* learnPrompt = "MIDI learn: press a footswitch or move a pedal on the MP-100...";

//==============================================================================
struct ChainView::Row final : public Component
{
    Row (ChainView& o, int i, Slot& s) : owner (o), index (i), slot (s)
    {
        power.setTooltip (slot.inLoop ? "Effect on / off.  It's in an FX loop: it hears only the plugin above, not your guitar" : "Effect on / off");
        power.onClick = [this] { slot.bypassed = ! power.getToggleState(); };
        addAndMakeVisible (power);

        name.setButtonText (slot.plugin->getName());
        name.setTooltip ("Open the plugin window");
        name.onClick = [this] { owner.engine.openEditor (slot); };
        addAndMakeVisible (name);

        menu.onClick = [this] { showMenu(); };
        addAndMakeVisible (menu);

        if (slot.isSynth)
        {
            power.setTooltip ("Synth on / off");
            level.setSliderStyle (Slider::LinearBar);
            level.setTextBoxIsEditable (false);
            level.setColour (Slider::trackColourId, brand::colours::amber);
            level.setRange (0.0, 1.5, 0.01);
            level.setSkewFactorFromMidPoint (0.5);
            level.setDoubleClickReturnValue (true, 1.0);
            level.textFromValueFunction = [] (double v) { return v < 0.005 ? String ("off") : String (roundToInt (Decibels::gainToDecibels (v))) + " dB"; };
            level.setTooltip ("Synth volume (the synth is added to your guitar)");
            level.setValue (slot.level.load(), dontSendNotification);
            level.updateText();
            level.onValueChange = [this] { slot.level = (float) level.getValue(); };
            addAndMakeVisible (level);
        }
        else if (slot.makesMidi)
        {
            name.setTooltip ("Open the plugin window.  This plugin plays the synths that come after it");
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 2);

        if (slot.inLoop)
            r.removeFromLeft (loopIndent);

        power.setBounds (r.removeFromLeft (30));
        menu.setBounds (r.removeFromRight (34));

        if (slot.isSynth)
            level.setBounds (r.removeFromRight (62).reduced (2, 1));

        name.setBounds (r.reduced (3, 0));
    }

    void paint (Graphics& g) override
    {
        if (! slot.inLoop)
            return;

        // a line from the plugin above
        const float x = 15.0f, mid = (float) getHeight() * 0.5f;
        g.setColour (owner.accent.withAlpha (0.7f));
        g.fillRect (x, 0.0f, 1.5f, lastInLoop ? mid : (float) getHeight());
        g.fillRect (x, mid, (float) loopIndent - x + 2.0f, 1.5f);
    }

    void showMenu()
    {
        auto* chain = owner.engine.getChain (owner.section);

        if (chain == nullptr || ! isPositiveAndBelow (index, chain->size()) || chain->slots[(size_t) index].get() != &slot)
            return;

        PopupMenu m;
        m.addItem (1, "Open plugin window");
        PopupMenu sizes;
        for (int pc : { 100, 90, 80, 70, 60, 50 })
            sizes.addItem (200000 + pc, String (pc) + "%", true, roundToInt (slot.windowScale * 100.0f) == pc);
        m.addSubMenu ("Plugin window size (if the plugin allows it)", sizes);
        m.addSeparator();
        m.addItem (2, "MIDI learn: on/off footswitch");

        PopupMenu params;
        auto& ps = slot.plugin->getParameters();

        for (int i = 0; i < jmin (ps.size(), 400); ++i)
            if (ps.getUnchecked (i)->isAutomatable())
                params.addItem (1000 + i, ps.getUnchecked (i)->getName (48));

        if (slot.isSynth)
            m.addItem (6, "MIDI learn: synth volume (expression pedal)");

        if (slot.hasSidechain())
            m.addItem (7, "Hears the mic (input 2 to its sidechain)", true, slot.hearsMic);

        m.addSubMenu ("MIDI learn: parameter (expression pedal)", params, params.getNumItems() > 0);
        m.addSeparator();
        const auto types = owner.effects();

        if (chain->canHaveLoop (index))
        {
            PopupMenu fx;
            KnownPluginList::addToMenu (fx, types, KnownPluginList::sortByManufacturer);
            m.addSubMenu ("FX loop: add an effect to this plugin's sound only", fx, ! types.isEmpty());
        }

        if (chain->canEnterLoop (index))
            m.addItem (8, "Move into the FX loop of " + chain->slots[(size_t) chain->ownerOf (index - 1)]->plugin->getName());

        if (slot.inLoop)
            m.addItem (9, "Take out of the FX loop");

        m.addSeparator();
        m.addItem (3, "Move up", chain->canMove (index, -1));
        m.addItem (4, "Move down", chain->canMove (index, 1));
        m.addItem (5, chain->hasLoop (index) ? "Remove, with its FX loop" : "Remove");

        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&menu),
                         [safe = Component::SafePointer<ChainView> (&owner), i = index, s = &slot, types] (int result)
                         {
                             if (safe == nullptr || result == 0)
                                 return;

                             if (const int fx = KnownPluginList::getIndexChosenByMenu (types, result); isPositiveAndBelow (fx, types.size()))
                                 safe->addToLoop (i, s, types.getReference (fx));
                             else
                                 safe->handleMenu (i, s, result);
                         });
    }

    ChainView& owner;
    static constexpr int loopIndent = 26;
    const int index;
    Slot& slot;
    bool lastInLoop = false;
    ToggleButton power;
    TextButton name, menu { "..." };
    Slider level;
};

ChainView::ChainView (Engine& e, int sec, std::function<void (const String&)> statusFn)
    : engine (e), section (sec), title (Engine::sectionName (sec)), setStatus (std::move (statusFn))
{
    addButton.onClick = [this] { showAddMenu(); };
    addAndMakeVisible (addButton);
}

void ChainView::setAccent (Colour c)
{
    accent = c;
    addButton.setColour (TextButton::buttonColourId, brand::colours::panelHi);
    repaint();
}

void ChainView::paint (Graphics& g)
{
    using namespace brand::colours;
    auto r = getLocalBounds().toFloat().reduced (2.0f);

    g.setColour (panel.withAlpha (0.88f));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (line);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);

    // accent strip along the top, like a coloured pedal
    auto strip = r.removeFromTop (4.0f).reduced (8.0f, 0.0f);
    g.setColour (accent);
    g.fillRoundedRectangle (strip.translated (0.0f, 2.0f), 2.0f);

    brand::drawGlowText (g, title, getLocalBounds().removeFromTop (40).reduced (12, 0).toFloat().translated (0.0f, 3.0f),
                         brand::display (22.0f), text.withAlpha (isEnabled() ? 1.0f : 0.4f), Justification::centredLeft, 0.25f);
}

void ChainView::resized()
{
    auto r = getLocalBounds().reduced (10, 4);
    r.removeFromTop (38);

    for (auto* row : rows)
        row->setBounds (r.removeFromTop (32));

    r.removeFromTop (4);
    addButton.setBounds (r.removeFromTop (28));
}

void ChainView::refresh()
{
    std::vector<std::pair<Slot*, bool>> now;

    if (auto* chain = engine.getChain (section))
        for (auto& s : chain->slots)
            now.push_back ({ s.get(), s->inLoop });

    if (now != cached)
    {
        cached = now;
        rows.clear();

        for (int i = 0; i < (int) now.size(); ++i)
        {
            auto* row = rows.add (new Row (*this, i, *now[(size_t) i].first));
            row->lastInLoop = i + 1 >= (int) now.size() || ! now[(size_t) i + 1].second;
            row->power.setColour (ToggleButton::tickColourId, accent);
            addAndMakeVisible (row);
        }

        resized();
    }

    for (auto* row : rows)
    {
        row->power.setToggleState (! row->slot.bypassed.load(), dontSendNotification);

        if (row->slot.isSynth && ! row->level.isMouseButtonDown())
            row->level.setValue (row->slot.level.load(), dontSendNotification);     // a pedal may have moved it
    }
}

Array<PluginDescription> ChainView::effects() const
{
    Array<PluginDescription> types;

    for (auto& t : engine.knownPlugins.getTypes())
        if (! t.isInstrument && t.name != brand::productName)     // never host ourselves
            types.add (t);

    return types;
}

void ChainView::addToLoop (int index, Slot* slot, const PluginDescription& desc)
{
    auto* chain = engine.getChain (section);

    if (chain == nullptr || ! isPositiveAndBelow (index, chain->size()) || chain->slots[(size_t) index].get() != slot)
        return;

    const auto name = slot->plugin->getName();
    const auto error = engine.addToLoop (section, index, desc);

    if (error.isNotEmpty())                 setStatus ("Could not add " + desc.name + ": " + error);
    else if (slot->wetLink || slot->isSynth) setStatus (desc.name + " is in the FX loop of " + name + ".  Your guitar goes around it");
    else                                    setStatus ("Now set " + name + " to 100% wet (mix up, or dry down): your guitar already goes around it");

    refresh();
}

void ChainView::showAddMenu()
{
    const auto types = effects();
    Array<PluginDescription> synths;

    for (auto& t : engine.knownPlugins.getTypes())
        if (t.isInstrument)
            synths.add (t);

    if (types.isEmpty() && synths.isEmpty())
    {
        setStatus ("No plugins found yet - open \"Plugins\" and run a scan first.");
        return;
    }

    PopupMenu m;
    KnownPluginList::addToMenu (m, types, KnownPluginList::sortByManufacturer);

    // synths: grouped by manufacturer, item id = 1 + index
    std::map<String, PopupMenu> makers;

    for (int i = 0; i < synths.size(); ++i)
        makers[synths[i].manufacturerName].addItem (1 + i, synths[i].name);

    PopupMenu synthMenu;

    for (auto& [maker, sub] : makers)
        synthMenu.addSubMenu (maker.isEmpty() ? String ("Other") : maker, sub);

    m.addSeparator();
    m.addSubMenu ("Synths (played by The Double or a MIDI keyboard)", synthMenu, ! synths.isEmpty());

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&addButton),
                     [safe = Component::SafePointer<ChainView> (this), types, synths] (int result)
                     {
                         if (safe == nullptr || result == 0)
                             return;

                         const bool isSynth = result <= synths.size();
                         const auto& list = isSynth ? synths : types;
                         const int i = isSynth ? result - 1 : KnownPluginList::getIndexChosenByMenu (types, result);

                         if (! isPositiveAndBelow (i, list.size()))
                             return;

                         const auto& chosen = list.getReference (i);
                         const auto error = safe->engine.addPlugin (safe->section, chosen);
                         safe->setStatus (error.isEmpty() ? "Added " + chosen.name : "Could not load plugin: " + error);
                         safe->refresh();
                     });
}

void ChainView::handleMenu (int index, Slot* slot, int result)
{
    auto* chain = engine.getChain (section);

    if (chain == nullptr || ! isPositiveAndBelow (index, (int) chain->slots.size())
         || chain->slots[(size_t) index].get() != slot)
        return;

    MidiMapping m;
    m.section = section;
    m.index = chain->numberOf (index);

    if (result == 1)        engine.openEditor (*slot);
    else if (result == 3)   engine.moveSlot (section, index, -1);
    else if (result == 4)   engine.moveSlot (section, index, 1);
    else if (result == 5)   engine.removeSlot (section, index);
    else if (result == 8)
    {
        auto& owner = *chain->slots[(size_t) chain->ownerOf (index - 1)];
        const auto name = owner.plugin->getName();
        engine.setInLoop (section, index, true);

        if (owner.wetLink == nullptr && ! owner.isSynth)
            setStatus ("Now set " + name + " to 100% wet (mix up, or dry down): your guitar already goes around it");
    }
    else if (result == 9)   engine.setInLoop (section, index, false);
    else if (result >= 200000) engine.setWindowScale (*slot, (float) (result - 200000) / 100.0f);
    else if (result == 7)   engine.setHearsMic (*slot, ! slot->hearsMic);
    else if (result == 6)
    {
        m.target = MidiMapping::slotLevel;
        engine.beginLearn (m);
        setStatus (learnPrompt);
    }
    else if (result == 2)
    {
        m.target = MidiMapping::slotBypass;
        m.followValue = true;
        engine.beginLearn (m);
        setStatus (learnPrompt);
    }
    else if (result >= 1000)
    {
        m.target = MidiMapping::slotParam;
        m.param = result - 1000;
        engine.beginLearn (m);
        setStatus (learnPrompt);
    }

    refresh();
}

//==============================================================================
// MIDI map dialog: list of mappings + "learn" for the non-slot targets.
class MidiMapPanel final : public Component,
                           private ListBoxModel,
                           private Timer
{
public:
    explicit MidiMapPanel (Engine& e) : engine (e)
    {
        list.setModel (this);
        list.setRowHeight (24);
        addAndMakeVisible (list);

        targetBox.addItem ("Select preset number...", 1 + MidiMapping::presetSelect);
        targetBox.addItem ("Next preset",             1 + MidiMapping::presetNext);
        targetBox.addItem ("Previous preset",         1 + MidiMapping::presetPrev);
        targetBox.addItem ("A/B switch",              1 + MidiMapping::toggleAB);
        targetBox.addItem ("Slot on/off...",          1 + MidiMapping::slotBypass);
        targetBox.addItem ("Master volume (pedal)",   1 + MidiMapping::masterVolume);
        targetBox.addItem ("Input gain (pedal)",      1 + MidiMapping::inputGain);
        targetBox.addItem ("A/B mix (pedal)",         1 + MidiMapping::abMix);
        targetBox.addItem ("Tap tempo",               1 + MidiMapping::tapTempo);
        targetBox.addItem ("Sequencer on/off...",     1 + MidiMapping::seqOnOff);
        targetBox.addItem ("Restart the sequencers",  1 + MidiMapping::seqRestart);
        targetBox.addItem ("Mic & tape in the output on/off", 1 + MidiMapping::micOnOff);
        targetBox.addItem ("Mic volume (pedal)",      1 + MidiMapping::micVolume);
        targetBox.addItem ("Recording start / stop",  1 + MidiMapping::record);
        targetBox.setSelectedId (1 + MidiMapping::slotBypass, dontSendNotification);
        targetBox.onChange = [this] { updateControls (true); };
        addAndMakeVisible (targetBox);

        for (int s = secInput; s < numSections; ++s)
            sectionBox.addItem (Engine::sectionName (s), s + 1);

        sectionBox.setSelectedId (secMidA + 1, dontSendNotification);
        addAndMakeVisible (sectionBox);

        number.setSliderStyle (Slider::IncDecButtons);
        number.setRange (1.0, 64.0, 1.0);
        number.setValue (1.0, dontSendNotification);
        addAndMakeVisible (number);

        follow.setButtonText ("Use CC value (0 = off, anything else = on)");
        follow.setTooltip ("On: the footswitch LED and the effect stay in sync (MP-100 toggle mode sends 64 / 0). "
                           "Off: every message from the switch flips the state / fires the action.");
        addAndMakeVisible (follow);

        learnBtn.onClick = [this]
        {
            if (engine.isLearning())
            {
                engine.cancelLearn();
                return;
            }

            MidiMapping m;
            m.target = targetBox.getSelectedId() - 1;
            m.section = sectionBox.getSelectedId() - 1;
            m.index = (int) number.getValue() - 1;
            m.followValue = follow.getToggleState();
            engine.beginLearn (m);
        };
        addAndMakeVisible (learnBtn);

        removeBtn.onClick = [this] { engine.removeMapping (list.getSelectedRow()); list.updateContent(); list.repaint(); };
        addAndMakeVisible (removeBtn);

        info.setJustificationType (Justification::centredLeft);
        addAndMakeVisible (info);

        updateControls (true);
        setSize (560, 440);
        startTimerHz (10);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        info.setBounds (r.removeFromBottom (24));
        r.removeFromBottom (6);

        auto row2 = r.removeFromBottom (28);
        learnBtn.setBounds (row2.removeFromRight (120));
        row2.removeFromRight (8);
        follow.setBounds (row2);
        r.removeFromBottom (6);

        auto row1 = r.removeFromBottom (28);
        targetBox.setBounds (row1.removeFromLeft (220));
        row1.removeFromLeft (8);
        sectionBox.setBounds (row1.removeFromLeft (110));
        row1.removeFromLeft (8);
        number.setBounds (row1.removeFromLeft (110));
        r.removeFromBottom (10);

        removeBtn.setBounds (r.removeFromBottom (26).removeFromRight (150));
        r.removeFromBottom (6);
        list.setBounds (r);
    }

private:
    int getNumRows() override   { return (int) engine.mappings.size(); }

    void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
    {
        if (selected)
            g.fillAll (findColour (TextEditor::highlightColourId).withAlpha (0.5f));

        if (isPositiveAndBelow (row, (int) engine.mappings.size()))
        {
            g.setColour (Colours::white);
            g.setFont (FontOptions (14.0f));
            g.drawText (engine.mappings[(size_t) row].describe(), 8, 0, w - 16, h, Justification::centredLeft);
        }
    }

    void updateControls (bool resetFollow)
    {
        const int t = targetBox.getSelectedId() - 1;
        sectionBox.setEnabled (t == MidiMapping::slotBypass);
        number.setEnabled (t == MidiMapping::slotBypass || t == MidiMapping::presetSelect || t == MidiMapping::seqOnOff);
        follow.setEnabled (t <= MidiMapping::slotBypass || t == MidiMapping::tapTempo || (t >= MidiMapping::seqOnOff && t <= MidiMapping::micOnOff));

        if (resetFollow)
            follow.setToggleState (t == MidiMapping::slotBypass || t == MidiMapping::toggleAB || t == MidiMapping::seqOnOff || t == MidiMapping::micOnOff, dontSendNotification);
    }

    void timerCallback() override
    {
        const auto c = engine.changeCounter.load();

        if (c != lastChange)
        {
            lastChange = c;
            list.updateContent();
            list.repaint();
        }

        learnBtn.setButtonText (engine.isLearning() ? "Waiting... (cancel)" : "Learn");
        info.setText ("Last MIDI received: " + engine.lastMidiText(), dontSendNotification);
    }

    Engine& engine;
    uint32 lastChange = 0xffffffff;
    ListBox list;
    ComboBox targetBox, sectionBox;
    Slider number;
    ToggleButton follow;
    TextButton learnBtn { "Learn" }, removeBtn { "Remove selected" };
    Label info;
};

//==============================================================================
void MainComponent::launchDialog (Component* content, const String& title)
{
    DialogWindow::LaunchOptions o;
    o.content.setOwned (content);
    o.dialogTitle = title;
    o.componentToCentreAround = this;
    o.dialogBackgroundColour = brand::colours::background;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;

    if (auto* dw = o.launchAsync())
    {
        dw->setLookAndFeel (&getLookAndFeel());
        dw->setAlwaysOnTop (engine.runningAsPlugin);
        dialogs.emplace_back (dw);
    }
}

MainComponent::MainComponent (Engine& e)
    : engine (e),
      inputView  (e, secInput,  [this] (const String& s) { setStatus (s); }),
      aView      (e, secMidA,   [this] (const String& s) { setStatus (s); }),
      bView      (e, secMidB,   [this] (const String& s) { setStatus (s); }),
      outputView (e, secOutput, [this] (const String& s) { setStatus (s); }),
      micView    (e, secMic,    [this] (const String& s) { setStatus (s); }),
      seqPanel   (e, [this] (const String& s) { setStatus (s); })
{
    using namespace brand::colours;

    inputView.setTitle ("Input");
    outputView.setTitle ("Output");
    inputView.setAccent (green);
    aView.setAccent (royal);
    bView.setAccent (purple);
    outputView.setAccent (neon);
    micView.setAccent (amber);

    for (auto* b : { &audioBtn, &pluginsBtn, &midiBtn, &sessionBtn, &newBtn, &dupBtn, &renBtn, &delBtn, &upBtn, &downBtn, &abBtn })
        addAndMakeVisible (b);

    audioBtn.setVisible (showStandaloneAudioSettings != nullptr);
    audioBtn.onClick   = [this] { showAudioSettings(); };
    pluginsBtn.onClick = [this] { showPluginList(); };
    midiBtn.onClick    = [this] { showMidiMap(); };
    sessionBtn.onClick = [this] { showSessionMenu(); };
    sessionBtn.setTooltip ("Save or open a session file (e.g. one per gig type). Inside a DAW, the project also saves everything.");

    recBtn.setColour (TextButton::buttonOnColourId, red.withAlpha (0.55f));
    recBtn.setColour (TextButton::textColourOnId, text);
    recBtn.setTooltip ("Record everything you hear (with the loops, effects and Master volume) to a WAV file.\n"
                       "To find the files or use a footswitch: Session menu");
    recBtn.onClick = [this]
    {
        if (engine.recorder.isRecording())  engine.recorder.stop();
        else                                engine.recorder.start (engine.getSampleRate());
    };
    addAndMakeVisible (recBtn);
    lastRecMessage = engine.recorder.messageCount.load();

    micBtn.setClickingTogglesState (true);
    micBtn.setColour (TextButton::buttonOnColourId, amber.withAlpha (0.4f));
    micBtn.setColour (TextButton::textColourOnId, text);
    micBtn.setTooltip ("Input 2 is the microphone. With what's in \"Mic & tape\", it never goes through the guitar effects.\n"
                       "On: you hear it directly.  Off: only plugins that listen to it do (The Grand Inquisitor, StarLooper)");
    micBtn.onClick = [this] { engine.micToOutput = micBtn.getToggleState(); };
    addAndMakeVisible (micBtn);

    auto setupDb = [this] (Slider& s, Label& l, double lo, double hi, std::atomic<float>& target)
    {
        s.setSliderStyle (Slider::LinearBar);
        s.setRange (lo, hi, 0.1);
        s.setTextValueSuffix (" dB");
        s.setDoubleClickReturnValue (true, 0.0);
        s.onValueChange = [&s, &target] { target = (float) s.getValue(); };
        addAndMakeVisible (s);
        l.setJustificationType (Justification::centredRight);
        l.setColour (Label::textColourId, dim);
        addAndMakeVisible (l);
    };

    setupDb (inGain, inLabel, -24.0, 24.0, engine.inputGainDb);
    setupDb (master, masterLabel, -60.0, 6.0, engine.masterDb);
    setupDb (micGain, inLabel, -60.0, 30.0, engine.micGainDb);
    micGain.setTooltip ("Microphone volume (input 2)");
    micGain.setSkewFactorFromMidPoint (-6.0);

    seqBtn.setClickingTogglesState (true);
    seqBtn.setTooltip ("Show the step sequencers of this preset: they move any knob of any plugin in time");
    seqBtn.setColour (TextButton::buttonOnColourId, green.withAlpha (0.4f));
    seqBtn.setColour (TextButton::textColourOnId, text);
    seqBtn.onClick = [this] { seqPanel.setVisible (seqBtn.getToggleState()); resized(); repaint(); };
    addAndMakeVisible (seqBtn);
    addChildComponent (seqPanel);

    bpmSlider.setSliderStyle (Slider::LinearBar);
    bpmSlider.setRange (20.0, 300.0, 0.1);
    bpmSlider.setTextValueSuffix (" BPM");
    bpmSlider.setTooltip ("Tempo for synced delays and modulation. Inside a DAW it follows the DAW; otherwise StarLooper's first loop, when there is one.");
    bpmSlider.onValueChange = [this] { engine.requestedBpm = bpmSlider.getValue(); };
    addAndMakeVisible (bpmSlider);

    tapBtn.setTooltip ("Tap tempo (also available as a MIDI map target for a footswitch)");
    tapBtn.onClick = [this]
    {
        const double t = uiTapper.tap (Time::getMillisecondCounterHiRes() * 0.001);

        if (t > 0.0)
            engine.requestedBpm = t;
    };
    addAndMakeVisible (tapBtn);

    tempoLabel.setJustificationType (Justification::centredRight);
    tempoLabel.setColour (Label::textColourId, dim);
    addAndMakeVisible (tempoLabel);

    for (auto* l : { &cpuLabel, &latencyLabel })
    {
        l->setJustificationType (Justification::centredRight);
        l->setColour (Label::textColourId, dim);
        l->setFont (brand::ui (12.5f));
        l->setBorderSize ({});
        addAndMakeVisible (l);
    }

    latencyLabel.setTooltip ("Latency added by the plugins in the current signal path");
    status.setJustificationType (Justification::centredLeft);
    status.setColour (Label::textColourId, dim);
    addAndMakeVisible (status);

    presetBox.onChange = [this] { engine.selectPreset (presetBox.getSelectedId() - 1); };
    addAndMakeVisible (presetBox);

    modeBox.addItem ("Single chain (A only)", modeSingle + 1);
    modeBox.addItem ("Parallel (A + B mixed)", modeParallel + 1);
    modeBox.addItem ("A/B switch (one at a time)", modeAB + 1);
    modeBox.onChange = [this]
    {
        if (auto* p = engine.viewedPreset())
            p->mode = modeBox.getSelectedId() - 1;

        ++engine.changeCounter;
    };
    addAndMakeVisible (modeBox);

    mixSlider.setSliderStyle (Slider::LinearHorizontal);
    mixSlider.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    mixSlider.setRange (0.0, 1.0, 0.01);
    mixSlider.setDoubleClickReturnValue (true, 0.5);
    mixSlider.setTooltip ("Left = only chain A, centre = both at full level, right = only chain B");
    mixSlider.onValueChange = [this]
    {
        if (auto* p = engine.viewedPreset())
            p->mix = (float) mixSlider.getValue();
    };
    addAndMakeVisible (mixSlider);
    mixLabel.setColour (Label::textColourId, dim);
    addAndMakeVisible (mixLabel);

    abBtn.setTooltip ("Which chain is heard in A/B mode");
    abBtn.onClick = [this]
    {
        if (auto* p = engine.viewedPreset())
            p->bActive = ! p->bActive.load();

        ++engine.changeCounter;
    };

    newBtn.onClick  = [this] { engine.addPreset ("Preset " + String ((int) engine.presets.size() + 1)); };
    dupBtn.onClick  = [this] { engine.duplicatePreset (engine.pendingPreset.load()); };
    delBtn.onClick  = [this] { engine.deletePreset (engine.pendingPreset.load()); };
    upBtn.onClick   = [this] { engine.movePreset (engine.pendingPreset.load(), -1); };
    downBtn.onClick = [this] { engine.movePreset (engine.pendingPreset.load(), 1); };
    renBtn.onClick  = [this] { renameCurrentPreset(); };
    upBtn.setTooltip ("Move preset earlier (changes its Program Change number)");
    downBtn.setTooltip ("Move preset later (changes its Program Change number)");

    for (auto* v : { &inputView, &aView, &bView, &outputView, &micView })
        addAndMakeVisible (v);

    setSize (1240, 760);
    refreshAll();
    startTimerHz (20);
}

MainComponent::~MainComponent()
{
    stopTimer();

    // dialogs talk to the engine: close them with the editor
    for (auto& d : dialogs)
        if (auto* w = d.getComponent())
            delete w;
}

void MainComponent::setStatus (const String& s)   { status.setText (s, dontSendNotification); }

void MainComponent::showWarnings (const StringArray& warnings)
{
    setStatus ("Some plugins could not be loaded - see the message.");
    auto* w = new AlertWindow ("GuitaRack", "Some things could not be restored:\n\n" + warnings.joinIntoString ("\n"),
                               MessageBoxIconType::WarningIcon, this);
    w->setLookAndFeel (&getLookAndFeel());
    w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
    w->enterModalState (true, nullptr, true);
}

void MainComponent::paint (Graphics& g)
{
    using namespace brand::colours;
    g.fillAll (background);
    brand::paintBackdrop (g, getLocalBounds());

    // ---- header: cat + product name + lab wordmark --------------------------------
    auto h = headerArea;
    auto cat = brand::catImage();

    if (cat.isValid())
        g.drawImage (cat, h.removeFromLeft (h.getHeight()).reduced (2).toFloat(), RectanglePlacement::centred);

    h.removeFromLeft (10);
    auto nameArea = h.removeFromTop (h.getHeight() * 62 / 100).toFloat();
    brand::drawGlowText (g, brand::productName, nameArea.withWidth (300.0f), brand::display (40.0f), text,
                         Justification::bottomLeft, 0.5f);

    g.setFont (brand::display (17.0f));
    g.setColour (dim);
    const String lab = String::fromUTF8 (brand::labWordmark);
    g.drawText (lab, h.withWidth (130), Justification::centredLeft);
    brand::drawGlowText (g, brand::tagline, h.withTrimmedLeft (128).withWidth (260).toFloat(), brand::ui (13.0f, true),
                         neon, Justification::centredLeft, 0.4f);

    // hand-drawn green line under the header, from the site
    auto border = brand::borderImage();

    if (border.isValid())
    {
        g.setOpacity (0.9f);
        g.drawImage (border, Rectangle<float> (8.0f, (float) headerArea.getBottom() + 2.0f, (float) getWidth() - 16.0f, 12.0f),
                     RectanglePlacement::stretchToFit);
        g.setOpacity (1.0f);
    }

    // ---- meters -----------------------------------------------------------------------
    auto drawMeter = [&g] (Rectangle<int> area, float level)
    {
        auto r = area.toFloat();
        g.setColour (panelHi);
        g.fillRoundedRectangle (r, 3.0f);
        const float db = Decibels::gainToDecibels (level, -60.0f);
        const float w = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f) * r.getWidth();
        g.setColour (level >= 1.0f ? red : (db > -6.0f ? amber : neon));
        g.fillRoundedRectangle (r.withWidth (w), 3.0f);
        g.setColour (line);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
    };

    drawMeter (inMeterArea, inMeter);
    drawMeter (outMeterArea, outMeter);
    drawMeter (micMeterArea, micMeter);

    // ---- beat light: neon on the downbeat, green on other beats --------------------------
    const double beat = engine.beatNow.load();
    const double frac = beat - std::floor (beat);
    const bool downbeat = ((int) std::floor (beat) % 4 + 4) % 4 == 0;
    const bool running = beatStillTicks < 10;
    auto light = beatArea.toFloat();

    if (running && frac < 0.18)
    {
        const auto c = downbeat ? neon : green;
        g.setColour (c.withAlpha (0.3f));
        g.fillEllipse (light.expanded (4.0f));
        g.setColour (c);
    }
    else
    {
        g.setColour (panelHi);
    }

    g.fillEllipse (light);
    g.setColour (line);
    g.drawEllipse (light, 1.0f);
}

void MainComponent::resized()
{
    auto r = getLocalBounds().reduced (12, 8);

    // ---- header: logo on the left, levels on the right --------------------------------
    headerArea = r.removeFromTop (60);
    {
        auto right = headerArea;
        auto levels = right.removeFromRight (560).withSizeKeepingCentre (560, 28);
        auto stats = levels.removeFromRight (110);
        cpuLabel.setBounds (stats.removeFromTop (13));
        latencyLabel.setBounds (stats);
        levels.removeFromRight (8);
        outMeterArea = levels.removeFromRight (70).reduced (0, 8);   levels.removeFromRight (6);
        master.setBounds (levels.removeFromRight (110));
        masterLabel.setBounds (levels.removeFromRight (58));
        levels.removeFromRight (8);
        inMeterArea = levels.removeFromRight (70).reduced (0, 8);    levels.removeFromRight (6);
        inGain.setBounds (levels.removeFromRight (110));
        inLabel.setBounds (levels.removeFromRight (30));
        headerArea.setWidth (right.getWidth() - 560);
    }

    r.removeFromTop (18);   // hand-drawn divider

    // ---- toolbar: setup buttons left, tempo right -----------------------------------
    auto top = r.removeFromTop (30);

    if (audioBtn.isVisible())
    {
        audioBtn.setBounds (top.removeFromLeft (100));
        top.removeFromLeft (6);
    }

    pluginsBtn.setBounds (top.removeFromLeft (70));   top.removeFromLeft (6);
    midiBtn.setBounds (top.removeFromLeft (80));      top.removeFromLeft (6);
    sessionBtn.setBounds (top.removeFromLeft (74));   top.removeFromLeft (10);
    recBtn.setBounds (top.removeFromLeft (100));      top.removeFromLeft (10);
    seqBtn.setBounds (top.removeFromLeft (94));       top.removeFromLeft (10);
    micBtn.setBounds (top.removeFromLeft (76));       top.removeFromLeft (4);
    micGain.setBounds (top.removeFromLeft (90));      top.removeFromLeft (6);
    micMeterArea = top.removeFromLeft (46).reduced (0, 9);

    beatArea = top.removeFromRight (14).withSizeKeepingCentre (14, 14);
    top.removeFromRight (12);
    tapBtn.setBounds (top.removeFromRight (50));      top.removeFromRight (6);
    bpmSlider.setBounds (top.removeFromRight (130));  top.removeFromRight (6);
    tempoLabel.setBounds (top.removeFromRight (jmin (120, top.getWidth())));

    status.setBounds (r.removeFromBottom (24));
    r.removeFromTop (10);

    if (seqPanel.isVisible())
    {
        seqPanel.setBounds (r.removeFromBottom (jlimit (170, 260, r.getHeight() * 2 / 5)));
        r.removeFromBottom (6);
    }

    // ---- the three sections ------------------------------------------------------------
    const int side = jmax (210, r.getWidth() * 23 / 100);
    auto left = r.removeFromLeft (side);
    // as tall as what's in it, but never more than half
    micView.setBounds (left.removeFromBottom (jmin (left.getHeight() / 2, 82 + 32 * micRows)));
    left.removeFromBottom (6);
    inputView.setBounds (left);
    outputView.setBounds (r.removeFromRight (side));

    auto mid = r.reduced (8, 0);
    auto row1 = mid.removeFromTop (30);
    for (auto* b : { &downBtn, &upBtn, &delBtn, &renBtn, &dupBtn, &newBtn })
    {
        b->setBounds (row1.removeFromRight (b == &renBtn || b == &delBtn ? 70 : 56));
        row1.removeFromRight (4);
    }
    presetBox.setBounds (row1);

    mid.removeFromTop (8);
    auto row2 = mid.removeFromTop (28);
    modeBox.setBounds (row2.removeFromLeft (240));
    row2.removeFromLeft (12);
    abBtn.setBounds (row2.withWidth (160));
    mixLabel.setBounds (row2.removeFromLeft (74));
    mixSlider.setBounds (row2);

    mid.removeFromTop (8);
    aView.setBounds (mid.removeFromLeft (mid.getWidth() / 2));
    bView.setBounds (mid);
}

void MainComponent::timerCallback()
{
    using namespace brand::colours;

    if (engine.pollLearn() && ! engine.mappings.empty())
        setStatus ("Mapped:  " + engine.mappings.back().describe());

    const auto c = engine.changeCounter.load();

    if (c != lastChange)
    {
        lastChange = c;
        refreshAll();
    }

    for (auto* v : { &inputView, &aView, &bView, &outputView, &micView })
        v->refresh();

    if (const int rows = jmax (1, engine.micChain.size()); rows != micRows)
    {
        micRows = rows;
        resized();
    }

    if (seqPanel.isVisible())
        seqPanel.refresh();

    inMeter  = jmax (engine.inLevel.exchange (0.0f),  inMeter * 0.8f);
    outMeter = jmax (engine.outLevel.exchange (0.0f), outMeter * 0.8f);
    micMeter = jmax (engine.micLevel.exchange (0.0f), micMeter * 0.8f);
    repaint (micMeterArea.expanded (2));
    repaint (inMeterArea.expanded (2));
    repaint (outMeterArea.expanded (2));

    // ---- recorder --------------------------------------------------------------------------
    const bool rec = engine.recorder.isRecording();
    const int secs = (int) engine.recorder.seconds();
    recBtn.setToggleState (rec, dontSendNotification);
    recBtn.setButtonText (! rec ? String ("Record")
                                : "REC " + (secs >= 3600 ? String (secs / 3600) + ":" + String (secs / 60 % 60).paddedLeft ('0', 2)
                                                         : String (secs / 60)) + ":" + String (secs % 60).paddedLeft ('0', 2));

    if (const auto n = engine.recorder.messageCount.load(); n != lastRecMessage)
    {
        lastRecMessage = n;
        setStatus (engine.recorder.message());
    }

    // ---- tempo ----------------------------------------------------------------------------
    const bool fromHost = engine.tempoFromHost.load();

    if (! bpmSlider.isMouseButtonDown())
        bpmSlider.setValue (std::round (engine.bpm.load() * 10.0) / 10.0, dontSendNotification);

    const bool fromLoop = ! fromHost && engine.tempoFromLoop.load();
    bpmSlider.setEnabled (! fromHost && ! fromLoop);
    tapBtn.setEnabled (! fromHost && ! fromLoop);
    tempoLabel.setText (fromHost ? "Tempo from DAW" : fromLoop ? "Tempo from loop" : "Tempo", dontSendNotification);

    const double beatValue = engine.beatNow.load();
    beatStillTicks = beatValue != lastBeatValue ? 0 : beatStillTicks + 1;
    lastBeatValue = beatValue;

    const int beatIndex = (int) std::floor (beatValue * 4.0) + (beatStillTicks == 10 ? 100000 : 0);

    if (beatIndex != lastBeatShown)
    {
        lastBeatShown = beatIndex;
        repaint (beatArea.expanded (6));
    }

    cpuLabel.setText ("CPU " + String (roundToInt (engine.cpuLoad.load() * 100.0f)) + "%", dontSendNotification);
    const double ms = 1000.0 * engine.pathLatency.load() / jmax (1.0, engine.getSampleRate());
    latencyLabel.setText ("Plugins +" + String (ms, 1) + " ms", dontSendNotification);
    latencyLabel.setColour (Label::textColourId, ms > 5.0 ? amber : dim);
}

void MainComponent::refreshAll()
{
    StringArray names;

    for (int i = 0; i < (int) engine.presets.size(); ++i)
        names.add (String (i + 1) + "   " + engine.presets[(size_t) i]->name + "      (PC " + String (i) + ")");

    if (names != presetNames)
    {
        presetNames = names;
        presetBox.clear (dontSendNotification);

        for (int i = 0; i < names.size(); ++i)
            presetBox.addItem (names[i], i + 1);
    }

    presetBox.setSelectedId (engine.pendingPreset.load() + 1, dontSendNotification);

    if (auto* p = engine.viewedPreset())
    {
        const int mode = p->mode.load();
        modeBox.setSelectedId (mode + 1, dontSendNotification);

        if (! mixSlider.isMouseButtonDown())
            mixSlider.setValue (p->mix.load(), dontSendNotification);

        mixSlider.setVisible (mode == modeParallel);
        mixLabel.setVisible (mode == modeParallel);
        abBtn.setVisible (mode == modeAB);

        const bool b = p->bActive.load();
        abBtn.setButtonText (b ? "Playing: chain B" : "Playing: chain A");

        aView.setTitle (mode == modeAB && ! b ? "Chain A  (playing)" : "Chain A");
        bView.setTitle (mode == modeSingle ? "Chain B  (off)"
                                           : (mode == modeAB && b ? "Chain B  (playing)" : "Chain B"));
        bView.setAlpha (mode == modeSingle ? 0.45f : 1.0f);
    }

    if (! inGain.isMouseButtonDown())
        inGain.setValue (engine.inputGainDb.load(), dontSendNotification);

    if (! master.isMouseButtonDown())
        master.setValue (jmax (-60.0f, engine.masterDb.load()), dontSendNotification);

    micBtn.setToggleState (engine.micToOutput.load(), dontSendNotification);

    if (! micGain.isMouseButtonDown())
        micGain.setValue (jmax (-60.0f, engine.micGainDb.load()), dontSendNotification);
    delBtn.setEnabled (engine.presets.size() > 1);
}

//==============================================================================
void MainComponent::showAudioSettings()
{
    if (showStandaloneAudioSettings)
        showStandaloneAudioSettings();
}

void MainComponent::showPluginList()
{
    auto* list = new PluginListComponent (engine.formatManager, engine.knownPlugins,
                                          Engine::dataDir().getChildFile ("scan-crash-guard.txt"), nullptr, true);
    list->setSize (760, 520);
    launchDialog (list, "Plugins  (Options > Scan for new or updated VST3 plug-ins)");
}

void MainComponent::showMidiMap()   { launchDialog (new MidiMapPanel (engine), "MIDI map"); }

void MainComponent::showSessionMenu()
{
    PopupMenu m;
    m.addItem (1, "Save session as...");
    m.addItem (2, "Open session...");
    m.addSeparator();
    m.addItem (4, "Open the recordings folder");
    m.addItem (5, "MIDI learn: start / stop recording");
    m.addSeparator();
    m.addItem (3, "Import old GuitarRack app session", Engine::legacySessionFile().existsAsFile());

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&sessionBtn),
                     [safe = Component::SafePointer<MainComponent> (this)] (int result)
    {
        if (safe == nullptr || result == 0)
            return;

        auto& self = *safe;

        if (result == 3)
        {
            const auto warnings = self.engine.loadFromFile (Engine::legacySessionFile());
            self.setStatus ("Imported the old GuitarRack session");

            if (! warnings.isEmpty())
                self.showWarnings (warnings);

            return;
        }

        if (result == 4)
        {
            self.engine.recorder.folder.createDirectory();
            self.engine.recorder.folder.startAsProcess();
            return;
        }

        if (result == 5)
        {
            MidiMapping map;
            map.target = MidiMapping::record;
            self.engine.beginLearn (map);
            self.setStatus (learnPrompt);
            return;
        }

        const bool saving = result == 1;
        const auto folder = Engine::dataDir().getChildFile ("Sessions");
        folder.createDirectory();

        self.chooser = std::make_unique<FileChooser> (saving ? "Save GuitaRack session" : "Open GuitaRack session",
                                                      folder, "*.guitarack");
        const int flags = saving ? (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting)
                                 : FileBrowserComponent::openMode;

        self.chooser->launchAsync (flags | FileBrowserComponent::canSelectFiles, [safe, saving] (const FileChooser& fc)
        {
            if (safe == nullptr)
                return;

            auto file = fc.getResult();

            if (file == File())
                return;

            if (saving)
            {
                file = file.withFileExtension (".guitarack");
                safe->setStatus (safe->engine.saveToFile (file) ? "Saved " + file.getFullPathName()
                                                                : "Could not write " + file.getFullPathName());
            }
            else
            {
                const auto warnings = safe->engine.loadFromFile (file);
                safe->setStatus ("Opened " + file.getFileName());

                if (! warnings.isEmpty())
                    safe->showWarnings (warnings);
            }
        });
    });
}

void MainComponent::renameCurrentPreset()
{
    const int index = engine.pendingPreset.load();
    auto* p = engine.viewedPreset();

    if (p == nullptr)
        return;

    auto* w = new AlertWindow ("Rename preset", {}, MessageBoxIconType::NoIcon, this);
    w->setLookAndFeel (&getLookAndFeel());
    w->addTextEditor ("name", p->name);
    w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));

    w->enterModalState (true, ModalCallbackFunction::create ([this, w, index] (int result)
    {
        if (result == 1)
            engine.renamePreset (index, w->getTextEditorContents ("name").trim());
    }), true);
}

} // namespace rack
