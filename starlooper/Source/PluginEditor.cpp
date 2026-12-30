#include "PluginEditor.h"

namespace looper
{
using namespace brand;

static Colour trackColour (int k)
{
    return k == 0 ? colours::neon : k == 1 ? colours::purple : colours::green;
}

static Colour stateColour (State s, Colour accent)
{
    switch (s)
    {
        case State::recording:
        case State::finishing:   return colours::red;
        case State::overdubbing: return colours::amber;
        case State::playing:     return accent;
        case State::armed:
        case State::waiting:     return accent.withAlpha (0.7f);
        default:                 return colours::dim;
    }
}

//==============================================================================
// The hand-drawn star from myshkinlabs.dev, tinted, spinning with the loop
// (the other way round when the loop plays in reverse), with a progress ring.
class StarView final : public Component
{
public:
    StarView (int k) : track (k)
    {
        const auto src = starImage (k);
        tinted = Image (Image::ARGB, src.getWidth(), src.getHeight(), true);
        Graphics g (tinted);
        g.setColour (trackColour (k));
        g.drawImageAt (src, 0, 0, true);     // alpha channel as a mask, filled with the track colour
        setInterceptsMouseClicks (false, false);
    }

    void update (State s, float p, bool rev, float lvl)
    {
        state = s; progress = p; reverse = rev;
        level = jmax (lvl, level * 0.85f);
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto accent = trackColour (track);
        const auto col = stateColour (state, accent);
        auto r = getLocalBounds().toFloat().reduced (6.0f);
        const float side = jmin (r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre (side, side);
        const auto c = r.getCentre();

        // ring
        g.setColour (colours::line);
        g.drawEllipse (r.reduced (2.0f), 2.0f);

        const bool running = state == State::playing || state == State::overdubbing
                          || state == State::recording || state == State::finishing;

        if (running && progress > 0.0f)
        {
            Path arc;
            const float a = MathConstants<float>::twoPi * jlimit (0.0f, 1.0f, progress);
            arc.addCentredArc (c.x, c.y, side * 0.5f - 2.0f, side * 0.5f - 2.0f, 0.0f,
                               reverse ? -a : 0.0f, reverse ? 0.0f : a, true);
            g.setColour (col.withAlpha (0.25f));
            g.strokePath (arc, PathStrokeType (9.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (col);
            g.strokePath (arc, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }

        // glow behind the star follows the loop's level
        const float glow = jlimit (0.0f, 1.0f, level * 2.5f);

        if (running || glow > 0.01f)
        {
            ColourGradient grad (col.withAlpha (0.10f + 0.35f * glow), c, col.withAlpha (0.0f), c.translated (side * 0.42f, 0), true);
            g.setGradientFill (grad);
            g.fillEllipse (r.reduced (side * 0.08f));
        }

        // the star itself
        const float starSide = side * 0.62f;
        const float angle = (reverse ? -1.0f : 1.0f) * MathConstants<float>::twoPi * (running ? progress : 0.0f);
        const float alpha = state == State::empty ? 0.22f : state == State::stopped ? 0.45f : 1.0f;
        const float scale = starSide / (float) jmax (tinted.getWidth(), tinted.getHeight());

        g.setOpacity (alpha);
        g.drawImageTransformed (tinted,
            AffineTransform::translation (-tinted.getWidth() * 0.5f, -tinted.getHeight() * 0.5f)
                .scaled (scale * (1.0f + 0.06f * glow))
                .rotated (angle)
                .translated (c.x, c.y));
        g.setOpacity (1.0f);
    }

private:
    int track;
    Image tinted;
    State state = State::empty;
    float progress = 0.0f, level = 0.0f;
    bool reverse = false;
};

//==============================================================================
void FootButton::mouseDown (const MouseEvent& m)
{
    if (m.mods.isPopupMenu())
    {
        editor.showMidiMenu (action, *this);
        return;
    }

    TextButton::mouseDown (m);

    if (onHold != nullptr && editor.proc.params.getRawParameterValue (id::holdClear)->load() > 0.5f)
        startTimer (roundToInt (editor.proc.params.getRawParameterValue (id::holdTime)->load() * 1000.0f));
}

void FootButton::mouseUp (const MouseEvent& m)
{
    stopTimer();

    if (! m.mods.isPopupMenu())
        TextButton::mouseUp (m);
}

void FootButton::timerCallback()
{
    stopTimer();

    if (isDown() && onHold != nullptr)
        onHold();
}

void FootButton::paintOverChildren (Graphics& g)
{
    if (editor.proc.learning() == action)
    {
        g.setColour (colours::amber);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, 2.0f);
    }
    else if (editor.proc.getMapping (action) >= 0)
    {
        g.setColour (colours::green);                        // small dot: mapped to a switch
        g.fillEllipse ((float) getWidth() - 9.0f, 4.0f, 5.0f, 5.0f);
    }
}

//==============================================================================
class TrackPanel final : public Component
{
public:
    TrackPanel (StarLooperEditor& e, int k)
        : editor (e), track (k), star (k),
          recPlay ("REC / PLAY", e, k * 4 + 0), stop ("STOP", e, k * 4 + 1),
          clear ("CLEAR", e, k * 4 + 2), undo ("UNDO", e, k * 4 + 3)
    {
        auto& p = e.proc;
        const auto accent = trackColour (k);

        addAndMakeVisible (star);

        title.setText ("LOOP " + String (k + 1), dontSendNotification);
        title.setFont (display (26.0f));
        title.setColour (Label::textColourId, accent);
        addAndMakeVisible (title);

        stateLabel.setFont (display (20.0f));
        stateLabel.setJustificationType (Justification::centred);
        addAndMakeVisible (stateLabel);

        timeLabel.setFont (ui (13.0f));
        timeLabel.setJustificationType (Justification::centred);
        timeLabel.setColour (Label::textColourId, colours::dim);
        addAndMakeVisible (timeLabel);

        const Command cmds[] = { cmdRecPlay, cmdStop, cmdClear, cmdUndoRedo };
        FootButton* btns[] = { &recPlay, &stop, &clear, &undo };

        for (int i = 0; i < 4; ++i)
        {
            const Command c = cmds[i];
            btns[i]->onClick = [&p, k, c] { p.engine.post (k, c); };
            btns[i]->setTooltip ("Right-click: assign a footswitch (MIDI learn)");
            addAndMakeVisible (*btns[i]);
        }

        stop.onHold = [&p, k] { p.engine.post (k, cmdClear); };
        stop.setTooltip ("Stop.  Hold: clear this loop.  Right-click: assign a footswitch (MIDI learn)");

        recPlay.setColour (TextButton::buttonColourId, accent.withAlpha (0.25f));

        auto addToggle = [&] (ToggleButton& b, const char* pid, const String& tip)
        {
            b.setTooltip (tip);
            b.setColour (ToggleButton::tickColourId, accent);
            addAndMakeVisible (b);
            buttonAtts.push_back (std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.params, id::track (k, pid), b));
        };

        addToggle (reverse,  "reverse",  "Play this loop backwards (overdubs follow the playback direction)");
        addToggle (oneShot,  "oneShot",  "Play once and stop; REC/PLAY plays it again from the top");
        addToggle (quantize, "quantize", "Start/stop/record on the bar (or master loop) when other loops run");

        auto addCombo = [&] (ComboBox& c, Label& l, const String& name, const char* pid)
        {
            auto* prm = dynamic_cast<AudioParameterChoice*> (p.params.getParameter (id::track (k, pid)));
            c.addItemList (prm->choices, 1);
            addAndMakeVisible (c);
            l.setText (name, dontSendNotification);
            l.setFont (ui (12.0f));
            l.setColour (Label::textColourId, colours::dim);
            addAndMakeVisible (l);
            comboAtts.push_back (std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (p.params, id::track (k, pid), c));
        };

        addCombo (input,     inputL,   "Input",     "input");
        addCombo (measure,   measureL, "Length",    "measure");
        addCombo (recAction, recL,     "After rec", "recAction");
        addCombo (startMode, startL,   "Start",     "startMode");
        addCombo (stopMode,  stopL,    "Stop",      "stopMode");

        auto addSlider = [&] (Slider& s, Label& l, const String& name, const char* pid)
        {
            s.setSliderStyle (Slider::LinearBar);
            s.setColour (Slider::trackColourId, accent.withAlpha (0.6f));
            s.setTextBoxIsEditable (false);
            addAndMakeVisible (s);
            l.setText (name, dontSendNotification);
            l.setFont (ui (12.0f));
            l.setColour (Label::textColourId, colours::dim);
            addAndMakeVisible (l);
            sliderAtts.push_back (std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.params, id::track (k, pid), s));
        };

        addSlider (level,   levelL,   "Level",   "level");
        addSlider (pan,     panL,     "Pan",     "pan");
        addSlider (repeats, repeatsL, "Chain x", "repeats");
        repeats.setTooltip ("Chain mode: how many times this loop plays before the next one takes over");
        pan.textFromValueFunction = [] (double v) { return std::abs (v) < 0.01 ? String ("C") : (v < 0 ? "L" : "R") + String (roundToInt (std::abs (v) * 100)); };
        pan.setDoubleClickReturnValue (true, 0.0);
        level.setDoubleClickReturnValue (true, 1.0);
        pan.updateText();
    }

    void update()
    {
        auto& p = editor.proc;
        auto& st = p.engine.status[(size_t) track];
        const auto s = (State) st.state.load();
        const float lvl = st.level.exchange (0.0f);
        const bool rev = reverse.getToggleState();

        star.update (s, st.progress.load(), rev, lvl);

        String text = stateName (s);
        if (st.stopAtEnd.load() && s == State::playing)
            text = "STOP AT END";
        if (s == State::playing && p.engine.chainTrack.load() == track && p.params.getRawParameterValue (id::playMode)->load() > 1.5f)
            text = "PLAY  (chain)";

        stateLabel.setText (text, dontSendNotification);
        stateLabel.setColour (Label::textColourId, stateColour (s, trackColour (track)));

        const float secs = st.seconds.load();
        timeLabel.setText (secs > 0.0f ? String (secs, 2) + " s" + (rev ? "   \xe2\x97\x80 reverse" : "") : String(),
                           dontSendNotification);

        undo.setButtonText (st.canRedo.load() && ! st.canUndo.load() ? "REDO" : "UNDO");
        undo.setEnabled (st.canUndo.load() || st.canRedo.load());
        clear.setEnabled (s != State::empty);
        stop.setEnabled (s != State::empty && s != State::stopped);
        recPlay.setButtonText (s == State::empty ? "REC" : s == State::playing ? (oneShot.getToggleState() ? "PLAY" : "DUB")
                             : s == State::stopped ? "PLAY" : s == State::overdubbing ? "PLAY" : s == State::armed ? "CANCEL" : "PLAY");

        recPlay.repaint(); stop.repaint(); clear.repaint(); undo.repaint();
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (colours::panel.withAlpha (0.9f));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (trackColour (track).withAlpha (0.35f));
        g.drawRoundedRectangle (r, 12.0f, 1.2f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 10);
        title.setBounds (r.removeFromTop (30));

        const int starSize = jmin (r.getWidth(), jmax (90, r.getHeight() - 392));
        star.setBounds (r.removeFromTop (starSize).withSizeKeepingCentre (starSize, starSize));
        stateLabel.setBounds (r.removeFromTop (24));
        timeLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (6);

        auto row = r.removeFromTop (40);
        recPlay.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (2));
        stop.setBounds (row.reduced (2));
        row = r.removeFromTop (30);
        undo.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (2));
        clear.setBounds (row.reduced (2));
        r.removeFromTop (8);

        row = r.removeFromTop (24);
        const int tw = row.getWidth() / 3;
        reverse.setBounds (row.removeFromLeft (tw));
        oneShot.setBounds (row.removeFromLeft (tw));
        quantize.setBounds (row);
        r.removeFromTop (6);

        auto line = [&] (Label& l, Component& c)
        {
            auto rr = r.removeFromTop (24);
            l.setBounds (rr.removeFromLeft (70));
            c.setBounds (rr.reduced (0, 1));
            r.removeFromTop (3);
        };

        line (levelL, level);
        line (panL, pan);
        line (inputL, input);
        line (measureL, measure);
        line (recL, recAction);
        line (startL, startMode);
        line (stopL, stopMode);
        line (repeatsL, repeats);
    }

private:
    StarLooperEditor& editor;
    int track;
    StarView star;
    Label title, stateLabel, timeLabel;
    FootButton recPlay, stop, clear, undo;
    ToggleButton reverse { "Reverse" }, oneShot { "One-shot" }, quantize { "Quantize" };
    ComboBox input, measure, recAction, startMode, stopMode;
    Label inputL, measureL, recL, startL, stopL, levelL, panL, repeatsL;
    Slider level, pan, repeats;

    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment>> comboAtts;
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment>> buttonAtts;
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment>> sliderAtts;
};

//==============================================================================
StarLooperEditor::StarLooperEditor (StarLooperProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&p.lookAndFeel.get());

    for (int k = 0; k < numTracks; ++k)
    {
        panels[(size_t) k] = std::make_unique<TrackPanel> (*this, k);
        addAndMakeVisible (*panels[(size_t) k]);
    }

    // presets
    addAndMakeVisible (presetBox);
    presetBox.setTextWhenNothingSelected ("(unsaved settings)");
    presetBox.onChange = [this]
    {
        const auto name = presetBox.getText();
        if (name.isNotEmpty() && name != proc.presets.current())
            proc.presets.load (name);
    };

    for (auto* b : std::initializer_list<Button*> { &prevPreset, &nextPreset, &savePreset, &saveAs, &deletePreset })
        addAndMakeVisible (*b);

    prevPreset.onClick = [this] { proc.presets.step (-1); refreshPresets(); };
    nextPreset.onClick = [this] { proc.presets.step (1);  refreshPresets(); };
    savePreset.onClick = [this]
    {
        if (proc.presets.current().isEmpty()) savePresetAs();
        else proc.presets.save (proc.presets.current());
    };
    saveAs.onClick = [this] { savePresetAs(); };
    deletePreset.onClick = [this]
    {
        const auto name = proc.presets.current();
        if (name.isEmpty())
            return;

        AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Delete preset", "Delete \"" + name + "\"?",
                                      "Delete", "Cancel", this,
                                      ModalCallbackFunction::create ([this, name] (int r)
                                      {
                                          if (r == 1) { proc.presets.remove (name); refreshPresets(); }
                                      }));
    };
    prevPreset.setTooltip ("Right-click: assign a footswitch");
    nextPreset.setTooltip ("Right-click: assign a footswitch");

    // global settings
    auto addCombo = [this] (ComboBox& c, const char* pid)
    {
        auto* prm = dynamic_cast<AudioParameterChoice*> (proc.params.getParameter (pid));
        c.addItemList (prm->choices, 1);
        addAndMakeVisible (c);
        comboAtts.push_back (std::make_unique<ComboAtt> (proc.params, pid, c));
    };
    addCombo (playMode, id::playMode);
    addCombo (switchMode, id::switchMode);
    addCombo (fsMode, id::fsMode);
    addCombo (tempoSrc, id::tempoSrc);
    tempoSrc.setTooltip ("Auto: in a DAW the loops lock to its tempo and bars; without one, play freely and the first loop sets the tempo (GuitaRack follows it).  First loop always sets it: ignore the DAW too");
    playMode.setTooltip ("Parallel: loops play together.  Serial: one loop at a time (song sections).  Chain: loops take turns by themselves");
    switchMode.setTooltip ("Serial/Chain: when you start another loop, switch right away or when the current loop ends");
    fsMode.setTooltip ("Use 'Every change' for latching switches (MP-100 CC toggles), 'Press only' for momentary ones");

    for (auto* t : { &sync, &dry, &autoRec })
    {
        t->setColour (ToggleButton::tickColourId, colours::neon);
        addAndMakeVisible (*t);
    }
    sync.setTooltip ("Loops lock to the first loop (or the DAW tempo): lengths and starts snap to bars");
    dry.setTooltip ("Pass your live signal through. Turn off if your rig already sends the dry signal elsewhere");
    autoRec.setTooltip ("An armed loop starts recording when you start playing");
    buttonAtts.push_back (std::make_unique<ButtonAtt> (proc.params, id::sync, sync));
    buttonAtts.push_back (std::make_unique<ButtonAtt> (proc.params, id::dry, dry));
    buttonAtts.push_back (std::make_unique<ButtonAtt> (proc.params, id::autoRec, autoRec));

    auto addSlider = [this] (Slider& s, Label& l, const String& name, const char* pid)
    {
        s.setSliderStyle (Slider::LinearBar);
        s.setColour (Slider::trackColourId, colours::royal.withAlpha (0.7f));
        s.setTextBoxIsEditable (false);
        addAndMakeVisible (s);
        l.setText (name, dontSendNotification);
        l.setFont (ui (12.0f));
        l.setColour (Label::textColourId, colours::dim);
        addAndMakeVisible (l);
        sliderAtts.push_back (std::make_unique<SliderAtt> (proc.params, pid, s));
    };
    addSlider (fade, fadeLabel, "Fade", id::fade);
    addSlider (threshold, thresholdLabel, "Threshold", id::autoRecDb);
    addSlider (loopsLevel, levelLabel, "Loops", id::loopsLevel);
    fade.textFromValueFunction = [] (double v) { return String (v, 2) + " s"; };
    fade.updateText();

    for (auto* l : { &modeLabel, &switchLabel })
    {
        l->setFont (ui (12.0f));
        l->setColour (Label::textColourId, colours::dim);
        addAndMakeVisible (*l);
    }
    modeLabel.setText ("Play mode", dontSendNotification);
    switchLabel.setText ("Switch", dontSendNotification);

    tempoLabel.setFont (display (20.0f));
    tempoLabel.setJustificationType (Justification::centredRight);
    tempoLabel.setColour (Label::textColourId, colours::neon);
    addAndMakeVisible (tempoLabel);

    allButton.onClick = [this] { proc.engine.post (-1, cmdAllStartStop); };
    allButton.onHold = [this] { for (int k = 0; k < numTracks; ++k) proc.engine.post (k, cmdClear); };

    holdClear.setColour (ToggleButton::tickColourId, colours::neon);
    holdClear.setTooltip ("Hold a loop's STOP to clear it; hold ALL START/STOP to clear everything.\n"
                          "Footswitches: needs 'Press only' mode and switches that send press AND release (momentary CC, or notes)");
    addAndMakeVisible (holdClear);
    buttonAtts.push_back (std::make_unique<ButtonAtt> (proc.params, id::holdClear, holdClear));
    holdTime.setSliderStyle (Slider::LinearBar);
    holdTime.setColour (Slider::trackColourId, colours::royal.withAlpha (0.7f));
    holdTime.setTextBoxIsEditable (false);
    holdTime.setTooltip ("How long to hold");
    addAndMakeVisible (holdTime);
    sliderAtts.push_back (std::make_unique<SliderAtt> (proc.params, id::holdTime, holdTime));
    holdTime.textFromValueFunction = [] (double v) { return "hold " + String (v, 1) + " s"; };
    holdTime.updateText();
    allButton.setColour (TextButton::buttonColourId, colours::royal.withAlpha (0.35f));
    allButton.setTooltip ("Stop everything / start all loops again from the top.  Hold: clear all loops.  Right-click: assign a footswitch");
    addAndMakeVisible (allButton);

    exportButton.setTooltip ("Save every loop as a WAV file of its own. They keep playing meanwhile");
    exportButton.onClick = [this] { showExportMenu(); };
    addAndMakeVisible (exportButton);
    lastExport = proc.exporter.finished.load();

    refreshPresets();
    lastPresetChange = proc.presetChanged.load();

    setResizable (true, true);
    setResizeLimits (1100, 700, 2600, 1800);
    setSize (1240, 820);
    startTimerHz (30);
}

StarLooperEditor::~StarLooperEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void StarLooperEditor::showMidiMenu (int action, Component& target)
{
    PopupMenu m;
    m.addSectionHeader (StarLooperProcessor::actionName (action) + ":  " + StarLooperProcessor::describeKey (proc.getMapping (action)));
    m.addItem (1, "Learn: press the footswitch next...");
    m.addItem (2, "Forget the footswitch", proc.getMapping (action) >= 0);
    m.addSeparator();
    m.addItem (3, "Your DAW can also map or automate it as a parameter", false, false);

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&target),
                     [this, action] (int r)
                     {
                         if (r == 1) proc.learn (action);
                         if (r == 2) proc.clearMapping (action);
                     });
}

void StarLooperEditor::showExportMenu()
{
    const auto folder = proc.exportFolder();

    PopupMenu m;
    m.addSectionHeader ("One WAV file per loop, in a new folder with the date and time");
    m.addItem (1, "Export to " + folder.getFullPathName());
    m.addItem (2, "Export somewhere else...");
    m.addSeparator();
    m.addItem (3, "Open the folder with the exported loops", folder.isDirectory());

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&exportButton),
                     [safe = Component::SafePointer<StarLooperEditor> (this), folder] (int r)
    {
        if (safe == nullptr)
            return;

        if (r == 1)
        {
            safe->proc.exporter.start (folder);
        }
        else if (r == 2)
        {
            safe->chooser = std::make_unique<FileChooser> ("Where should the loops go?",
                                                           folder.isDirectory() ? folder : File::getSpecialLocation (File::userMusicDirectory));
            safe->chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                                        [safe] (const FileChooser& fc)
            {
                if (safe == nullptr || fc.getResult() == File())
                    return;

                safe->proc.setExportFolder (fc.getResult());
                safe->proc.exporter.start (fc.getResult());
            });
        }
        else if (r == 3)
        {
            folder.startAsProcess();
        }
    });
}

void StarLooperEditor::updateExportButton()
{
    const auto now = Time::getMillisecondCounter();

    if (const auto f = proc.exporter.finished.load(); f != lastExport)
    {
        lastExport = f;
        const auto r = proc.exporter.lastResult();

        if (r.error.isEmpty())
        {
            exportedAt = now;
            exportButton.setButtonText (r.files == 1 ? String ("1 LOOP SAVED") : String (r.files) + " LOOPS SAVED");
        }
        else
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Export loops", r.error, {}, this);
        }
    }

    bool any = false;

    for (auto& st : proc.engine.status)
    {
        const auto s = (State) st.state.load();
        any = any || s == State::playing || s == State::overdubbing || s == State::stopped || s == State::waiting;
    }

    const bool busy = proc.exporter.isBusy(), justSaved = exportedAt != 0 && now - exportedAt < 4000;
    exportButton.setEnabled (any && ! busy);

    if (busy)               exportButton.setButtonText ("EXPORTING...");
    else if (! justSaved)   exportButton.setButtonText ("EXPORT LOOPS");
}

void StarLooperEditor::refreshPresets()
{
    presetBox.clear (dontSendNotification);
    const auto names = proc.presets.names();
    presetBox.addItemList (names, 1);
    const int idx = names.indexOf (proc.presets.current());

    if (idx >= 0)
        presetBox.setSelectedItemIndex (idx, dontSendNotification);
}

void StarLooperEditor::savePresetAs()
{
    auto* w = new AlertWindow ("Save preset", "Name for these settings (modes, inputs, lengths, levels - not the recorded audio):",
                               MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", proc.presets.current(), "Preset name");
    w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    w->enterModalState (true, ModalCallbackFunction::create ([this, w] (int r)
    {
        if (r == 1)
        {
            proc.presets.save (w->getTextEditorContents ("name").trim());
            refreshPresets();
        }
    }), true);
}

void StarLooperEditor::timerCallback()
{
    for (auto& p : panels)
        p->update();

    if (const auto c = proc.presetChanged.load(); c != lastPresetChange)
    {
        lastPresetChange = c;
        refreshPresets();
    }

    const int src = proc.engine.bpmSource.load();
    const float bpm = proc.engine.bpm.load();
    tempoLabel.setText (src == 3 ? String ("free tempo") : String (bpm, 1) + " BPM" + (src == 1 ? "  (DAW)" : "  (loop)"),
                        dontSendNotification);

    const bool serialish = playMode.getSelectedItemIndex() > 0;
    switchMode.setEnabled (serialish);
    threshold.setEnabled (autoRec.getToggleState());

    const float lvl = proc.engine.inputLevel.exchange (0.0f);
    inLevel = jmax (lvl, inLevel * 0.85f);
    repaint (meterArea);

    if (proc.learning() >= 0)
        allButton.setButtonText ("Press a footswitch for: " + StarLooperProcessor::actionName (proc.learning()));
    else
        allButton.setButtonText ("ALL START / STOP");

    holdTime.setEnabled (holdClear.getToggleState());
    updateExportButton();

    allButton.repaint();
}

void StarLooperEditor::paint (Graphics& g)
{
    g.fillAll (colours::background);
    paintBackdrop (g, getLocalBounds(), 0.06f);

    // header: cat + name + wordmark
    auto h = headerArea;
    const auto cat = catImage();
    auto catBox = h.removeFromLeft (64).reduced (6).toFloat();
    g.drawImage (cat, catBox, RectanglePlacement::centred);
    drawGlowText (g, brand::productName, h.removeFromTop (40).toFloat().withWidth (300.0f), display (34.0f), colours::text, Justification::bottomLeft);
    auto sub = h.withWidth (340);
    g.setColour (colours::neon.withAlpha (0.85f));
    g.setFont (display (15.0f));
    g.drawText (String::fromUTF8 (labWordmark), sub.removeFromLeft (110), Justification::topLeft);
    g.setColour (colours::dim);
    g.setFont (ui (12.0f));
    g.drawText (tagline, sub.withTrimmedTop (2), Justification::topLeft);

    // border line under the header
    const auto border = borderImage();
    g.setOpacity (0.8f);
    g.drawImage (border, Rectangle<float> (12.0f, (float) headerArea.getBottom() + 82.0f, (float) getWidth() - 24.0f, 10.0f),
                 RectanglePlacement::stretchToFit);
    g.setOpacity (1.0f);

    // input meter
    if (! meterArea.isEmpty())
    {
        auto m = meterArea.toFloat();
        g.setColour (colours::panelHi);
        g.fillRoundedRectangle (m, 3.0f);
        const float db = Decibels::gainToDecibels (inLevel, -60.0f);
        const float frac = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour (inLevel > 0.89f ? colours::red : colours::green);
        g.fillRoundedRectangle (m.withWidth (m.getWidth() * frac), 3.0f);
        g.setColour (colours::dim);
        g.setFont (ui (11.0f));
        g.drawText ("IN", meterArea.translated (-26, 0).withWidth (22), Justification::centredRight);
    }
}

void StarLooperEditor::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    auto top = r.removeFromTop (48);
    headerArea = top.withWidth (420);
    top.removeFromLeft (420);

    tempoLabel.setBounds (top.removeFromRight (190));
    auto presetRow = top.reduced (0, 9);
    prevPreset.setBounds (presetRow.removeFromLeft (30));
    presetRow.removeFromLeft (4);
    deletePreset.setBounds (presetRow.removeFromRight (62));
    presetRow.removeFromRight (4);
    saveAs.setBounds (presetRow.removeFromRight (70));
    presetRow.removeFromRight (4);
    savePreset.setBounds (presetRow.removeFromRight (56));
    presetRow.removeFromRight (4);
    nextPreset.setBounds (presetRow.removeFromRight (30));
    presetRow.removeFromRight (4);
    presetBox.setBounds (presetRow);

    // settings row
    r.removeFromTop (4);
    auto row = r.removeFromTop (28);
    modeLabel.setBounds (row.removeFromLeft (64));
    playMode.setBounds (row.removeFromLeft (110).reduced (0, 1));
    row.removeFromLeft (12);
    switchLabel.setBounds (row.removeFromLeft (48));
    switchMode.setBounds (row.removeFromLeft (120).reduced (0, 1));
    row.removeFromLeft (12);
    sync.setBounds (row.removeFromLeft (70));
    dry.setBounds (row.removeFromLeft (110));
    autoRec.setBounds (row.removeFromLeft (92));
    thresholdLabel.setBounds (row.removeFromLeft (66));
    threshold.setBounds (row.removeFromLeft (110).reduced (0, 2));
    row.removeFromLeft (12);
    fadeLabel.setBounds (row.removeFromLeft (36));
    fade.setBounds (row.removeFromLeft (90).reduced (0, 2));
    row.removeFromLeft (12);
    levelLabel.setBounds (row.removeFromLeft (40));
    loopsLevel.setBounds (row.reduced (0, 2));

    r.removeFromTop (6);
    row = r.removeFromTop (34);
    fsMode.setBounds (row.removeFromRight (215).reduced (0, 3));
    row.removeFromRight (10);
    tempoSrc.setBounds (row.removeFromRight (190).reduced (0, 3));
    row.removeFromRight (20);
    meterArea = row.removeFromRight (100).reduced (0, 12);
    row.removeFromRight (34);                       // room for the meter's "IN" label
    holdTime.setBounds (row.removeFromRight (96).reduced (0, 7));
    row.removeFromRight (4);
    holdClear.setBounds (row.removeFromRight (150));
    row.removeFromRight (12);
    exportButton.setBounds (row.removeFromRight (124));
    row.removeFromRight (8);
    allButton.setBounds (row.removeFromLeft (jmin (420, row.getWidth())));

    r.removeFromTop (22);
    const int gap = 12;
    const int w = (r.getWidth() - gap * (numTracks - 1)) / numTracks;

    for (int k = 0; k < numTracks; ++k)
    {
        panels[(size_t) k]->setBounds (r.removeFromLeft (w));
        r.removeFromLeft (gap);
    }
}

} // namespace looper
