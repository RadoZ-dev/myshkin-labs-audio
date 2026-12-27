#include "PluginEditor.h"

namespace dbl
{
using namespace brand;

//==============================================================================
void LearnButton::mouseDown (const MouseEvent& m)
{
    if (m.mods.isPopupMenu())
        editor.showLearnMenu (target, *this);
    else
        TextButton::mouseDown (m);
}

void LearnButton::mouseUp (const MouseEvent& m)
{
    if (! m.mods.isPopupMenu())
        TextButton::mouseUp (m);
}

void LearnButton::paintOverChildren (Graphics& g)
{
    if (editor.proc.learning() == target)
    {
        g.setColour (colours::amber);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, 2.0f);
    }
    else if (editor.proc.getMapping (target) >= 0)
    {
        g.setColour (colours::green);
        g.fillEllipse ((float) getWidth() - 9.0f, 4.0f, 5.0f, 5.0f);
    }
}

//==============================================================================
// The site's cat on the left is your guitar. Its double, in neon, is the synth: it appears with every
// note and leans up and down with your bends. Behind them runs the trail of what you just played.
class DoubleView final : public Component
{
public:
    explicit DoubleView (TheDoubleProcessor& p) : proc (p)
    {
        setInterceptsMouseClicks (false, false);
        const auto src = catImage();
        shadow = Image (Image::ARGB, src.getWidth(), src.getHeight(), true);
        Graphics g (shadow);
        g.setColour (Colours::white);
        g.drawImageAt (src, 0, 0, true);
    }

    void update (float inputLevel)
    {
        auto& e = proc.engine;
        note = e.uiNote.load();
        pitch = e.uiPitch.load();
        held = proc.params.getRawParameterValue (id::hold)->load() > 0.5f;
        active = proc.params.getRawParameterValue (id::active)->load() > 0.5f;
        transpose = (int) std::lround (proc.params.getRawParameterValue (id::transpose)->load());

        if (const auto n = e.uiNoteCount.load(); n != seenNotes)
        {
            seenNotes = n;
            flash = 1.0f;
            velocity = e.uiVelocity.load();
        }

        flash *= 0.86f;
        guitar = jmax (jmin (1.0f, inputLevel * 2.5f), guitar * 0.85f);
        presence += (note >= 0 ? 0.6f : 0.12f) * ((note >= 0 ? 1.0f : 0.0f) - presence);

        const float bend = note >= 0 && pitch > 0.0f && ! held ? pitch + (float) transpose - (float) note : 0.0f;
        lean += 0.35f * (jlimit (-3.0f, 3.0f, bend) - lean);

        trail[(size_t) head] = { note >= 0 ? (held || pitch <= 0.0f ? (float) note : pitch + (float) transpose) : 0.0f, seenNotes };
        head = (head + 1) % (int) trail.size();
        repaint();
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);

        drawTrail (g, r.reduced (14.0f, 16.0f));

        const float size = jmin (r.getHeight() * 0.72f, r.getWidth() * 0.24f);
        const auto left  = Rectangle<float> (size, size).withCentre ({ r.getX() + r.getWidth() * 0.16f, r.getCentreY() });
        const auto right = Rectangle<float> (size, size).withCentre ({ r.getRight() - r.getWidth() * 0.16f, r.getCentreY() - lean * size * 0.07f });

        // the guitar
        if (guitar > 0.02f)
            glow (g, left, Colours::white.withAlpha (0.16f * guitar));

        const auto fit = [this] (Rectangle<float> box, bool mirrored)
        {
            auto t = RectanglePlacement (RectanglePlacement::centred).getTransformToFit (shadow.getBounds().toFloat(), box);
            return mirrored ? t.followedBy (AffineTransform::scale (-1.0f, 1.0f, box.getCentreX(), box.getCentreY())) : t;
        };

        g.setColour (Colours::white.withAlpha (active ? 0.75f + 0.25f * guitar : 0.3f));
        g.drawImageTransformed (shadow, fit (left, false), true);

        // its double
        const auto c = held ? colours::amber : colours::neon;

        if (presence > 0.02f)
        {
            glow (g, right, c.withAlpha ((0.22f + 0.35f * flash) * presence));
            g.setColour (c.withAlpha (0.28f * presence));

            for (float d : { -3.0f, 3.0f })
                g.drawImageTransformed (shadow, fit (right.translated (d, -d), true), true);
        }

        g.setColour (c.withAlpha (0.10f + 0.90f * presence));
        g.drawImageTransformed (shadow, fit (right, true), true);

        // note name
        auto mid = r.withSizeKeepingCentre (r.getWidth() * 0.34f, r.getHeight() * 0.62f);
        String text, small;

        if (note >= 0)
        {
            text = MidiMessage::getMidiNoteName (note, true, true, 4);
            small = "velocity " + String (velocity) + (held ? "   held" : String());
        }
        else
        {
            text = active ? "..." : "off";
            small = active ? "play a note" : "tracking is off: the guitar passes through";
        }

        drawGlowText (g, text, mid.removeFromTop (mid.getHeight() * 0.62f), display (jmin (120.0f, r.getHeight() * 0.42f)),
                      note >= 0 ? c : colours::dim.withAlpha (0.6f), Justification::centred, 0.25f + 0.4f * flash);
        g.setColour (colours::dim);
        g.setFont (ui (13.0f));
        g.drawText (small, mid.removeFromTop (20.0f), Justification::centred);

        // tuner / bend: the centre is the note, the ends are a semitone away
        if (note >= 0 && ! held)
        {
            const auto bar = mid.removeFromTop (22.0f).withSizeKeepingCentre (mid.getWidth() * 0.8f, 4.0f);
            g.setColour (colours::panelHi.brighter (0.2f));
            g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (colours::dim);
            g.fillRect (Rectangle<float> (1.5f, 12.0f).withCentre (bar.getCentre()));
            const float dev = jlimit (-1.0f, 1.0f, lean);
            g.setColour (c);
            g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre ({ bar.getCentreX() + dev * bar.getWidth() * 0.5f, bar.getCentreY() }));
        }
    }

private:
    struct Point2 { float pitch = 0.0f; uint32 id = 0; };

    static void glow (Graphics& g, Rectangle<float> box, Colour c)
    {
        const auto o = box.expanded (box.getWidth() * 0.22f);
        g.setGradientFill (ColourGradient (c, o.getCentre(), c.withAlpha (0.0f), { o.getRight(), o.getCentreY() }, true));
        g.fillEllipse (o);
    }

    void drawTrail (Graphics& g, Rectangle<float> r)
    {
        // follow the player's range, at least two octaves of it
        float lo = 128.0f, hi = 0.0f;

        for (auto& p : trail)
            if (p.pitch > 0.0f) { lo = jmin (lo, p.pitch); hi = jmax (hi, p.pitch); }

        if (hi <= 0.0f)
            return;

        const float centre = 0.5f * (lo + hi), span = jmax (24.0f, hi - lo + 4.0f);
        const int n = (int) trail.size();
        Path path;
        uint32 last = 0;
        bool open = false;

        for (int i = 0; i < n; ++i)
        {
            const auto& p = trail[(size_t) ((head + i) % n)];
            const float x = r.getX() + r.getWidth() * (float) i / (float) (n - 1);
            const float y = r.getCentreY() - (p.pitch - centre) / span * r.getHeight();

            if (p.pitch <= 0.0f)               open = false;
            else if (! open || p.id != last)   { path.startNewSubPath (x, y); path.lineTo (x + 1.0f, y); open = true; }
            else                               path.lineTo (x, y);

            last = p.id;
        }

        g.setGradientFill (ColourGradient (colours::purple.withAlpha (0.0f), r.getX(), 0, colours::purple.withAlpha (0.55f), r.getRight(), 0, false));
        g.strokePath (path, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    TheDoubleProcessor& proc;
    Image shadow;
    std::array<Point2, 180> trail {};          // 6 s at 30 fps
    int head = 0, note = -1, velocity = 0, transpose = 0;
    uint32 seenNotes = 0;
    float pitch = 0.0f, presence = 0.0f, flash = 0.0f, guitar = 0.0f, lean = 0.0f;
    bool held = false, active = true;
};

//==============================================================================
class Knob final : public Component
{
public:
    Knob (TheDoubleEditor& e, int index, const String& title, Colour accent, const String& tip)
        : editor (e), idx (index)
    {
        slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (Slider::TextBoxBelow, true, 80, 18);
        slider.setColour (Slider::rotarySliderFillColourId, accent);
        slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        slider.setColour (Slider::textBoxTextColourId, colours::text);
        slider.setTooltip (tip + "\nRight-click: control it with a pedal (MIDI CC learn)");
        slider.onRightClick = [this] { editor.showLearnMenu (TheDoubleProcessor::knobBase + idx, slider); };
        addAndMakeVisible (slider);

        const char* pid = knobIds[(size_t) index];
        slider.getProperties().set ("bipolar", String (pid) == id::transpose || String (pid) == id::tuning);
        att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (e.proc.params, pid, slider);

        name.setText (title, dontSendNotification);
        name.setFont (ui (12.5f, true));
        name.setJustificationType (Justification::centred);
        name.setColour (Label::textColourId, colours::dim);
        addAndMakeVisible (name);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        name.setBounds (r.removeFromTop (16));
        slider.setBounds (r);
    }

    void paintOverChildren (Graphics& g) override
    {
        if (editor.proc.learning() == TheDoubleProcessor::knobBase + idx)
        {
            g.setColour (colours::amber);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 6.0f, 2.0f);
        }
        else if (editor.proc.getMapping (TheDoubleProcessor::knobBase + idx) >= 0)
        {
            g.setColour (colours::green);
            g.fillEllipse ((float) getWidth() - 10.0f, 2.0f, 6.0f, 6.0f);
        }
    }

    struct RightClickSlider final : public Slider
    {
        std::function<void()> onRightClick;
        void mouseDown (const MouseEvent& m) override
        {
            if (m.mods.isPopupMenu() && onRightClick) onRightClick();
            else Slider::mouseDown (m);
        }
        void mouseDrag (const MouseEvent& m) override   { if (! m.mods.isPopupMenu()) Slider::mouseDrag (m); }
        void mouseUp (const MouseEvent& m) override     { if (! m.mods.isPopupMenu()) Slider::mouseUp (m); }
    };

    RightClickSlider slider;

private:
    TheDoubleEditor& editor;
    int idx;
    Label name;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att;
};

//==============================================================================
TheDoubleEditor::TheDoubleEditor (TheDoubleProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&p.lookAndFeel.get());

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
    prevPreset.setTooltip ("Previous preset.  Right-click: assign a footswitch");
    nextPreset.setTooltip ("Next preset.  Right-click: assign a footswitch");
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

    // switches
    for (auto* b : { &activeButton, &holdButton })
    {
        const char* pid = b == &activeButton ? id::active : id::hold;
        b->setClickingTogglesState (true);
        b->setColour (TextButton::textColourOnId, colours::text);
        b->setColour (TextButton::buttonOnColourId, (b == &activeButton ? colours::neon : colours::amber).withAlpha (0.35f));
        addAndMakeVisible (*b);
        buttonAtts.push_back (std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.params, pid, *b));
    }
    activeButton.setTooltip ("Guitar-to-MIDI on / off; the guitar always passes through.  Right-click: assign a footswitch");
    holdButton.setTooltip ("Keep the current synth note sounding and play guitar over it.  Right-click: assign a footswitch");

    const char* speedNames[] = { "FAST", "NORMAL", "SAFE" };
    const char* speedTips[] = { "Quickest. Best for an electric guitar plugged straight in",
                                "A little slower and steadier: for acoustic or nylon guitar, or a noisy signal",
                                "Waits a little longer to be sure of the note" };

    for (int i = 0; i < 3; ++i)
    {
        auto& b = speedButtons[(size_t) i];
        b.setButtonText (speedNames[i]);
        b.setTooltip (speedTips[i]);
        b.onClick = [this, i]
        {
            auto* prm = proc.params.getParameter (id::speed);
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i));
        };
        addAndMakeVisible (b);
    }

    auto addCombo = [this] (ComboBox& c, const char* pid, const String& tip)
    {
        auto* prm = proc.params.getParameter (pid);

        if (auto* ch = dynamic_cast<AudioParameterChoice*> (prm))
            c.addItemList (ch->choices, 1);
        else if (auto* in = dynamic_cast<AudioParameterInt*> (prm))
            for (int v = in->getRange().getStart(); v < in->getRange().getEnd(); ++v)
                c.addItem (prm->getText (prm->convertTo0to1 ((float) v), 32), c.getNumItems() + 1);

        c.setTooltip (tip);
        addAndMakeVisible (c);
        comboAtts.push_back (std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.params, pid, c));
    };

    addCombo (fsMode, id::fsMode, "How your footswitch behaves");
    addCombo (pitchMode, id::pitchMode, "Bends: string bends and vibrato become pitch bend.  Notes only: every semitone is a new note");
    addCombo (bendRange, id::bendRange, "Set the same pitch bend range in your synth, or bends will sound out of tune (2 is the usual default)");
    addCombo (dynamics, id::dynamics, "Also send how loud the string is ringing, so the synth can swell and fade with it");
    addCombo (lowest, id::lowest, "Lower notes are ignored");
    addCombo (input, id::input, "Where the guitar is");
    addCombo (channel, id::channel, "MIDI channel of the notes");

    const char* names[] = { "Pitch", "Bend range", "Send level as", "Lowest note", "Input", "Channel" };

    for (size_t i = 0; i < labels.size(); ++i)
    {
        labels[i].setText (names[i], dontSendNotification);
        labels[i].setFont (ui (12.0f));
        labels[i].setColour (Label::textColourId, colours::dim);
        addAndMakeVisible (labels[i]);
    }

    legato.setColour (ToggleButton::tickColourId, colours::neon);
    legato.setTooltip ("Hammer-ons, pull-offs and slides overlap, so a mono synth glides instead of attacking again");
    addAndMakeVisible (legato);
    buttonAtts.push_back (std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.params, id::legato, legato));

    statusLabel.setFont (display (20.0f));
    statusLabel.setJustificationType (Justification::centredRight);
    addAndMakeVisible (statusLabel);

    view = std::make_unique<DoubleView> (p);
    addAndMakeVisible (*view);

    struct K { const char* title; Colour c; const char* tip; };
    const K k[] = {
        { "GATE",       colours::neon,   "Quieter than this is silence. Raise it if noise plays notes, lower it if notes stop too soon" },
        { "PICK",       colours::neon,   "How easily a new pick stroke starts a new note. Lower it if notes stutter" },
        { "VELOCITY",   colours::neon,   "How much your picking strength changes the note's velocity. Fully down = always the same" },
        { "TRANSPOSE",  colours::purple, "Shift the synth against the guitar" },
        { "TUNING",     colours::purple, "Reference pitch of your guitar" },
        { "GUITAR",     colours::royal,  "Your guitar's own sound. Turn it down to hear only the synth" },
        { "TEST SYNTH", colours::royal,  "A simple built-in synth, for checking the tracking without another plugin" },
    };

    for (int i = 0; i < (int) knobIds.size(); ++i)
    {
        knobs.push_back (std::make_unique<Knob> (*this, i, k[i].title, k[i].c, k[i].tip));
        addAndMakeVisible (*knobs.back());
    }

    refreshPresets();
    lastPresetChange = proc.presetChanged.load();

    setResizable (true, true);
    setResizeLimits (960, 620, 2400, 1600);
    setSize (1080, 700);
    startTimerHz (30);
}

TheDoubleEditor::~TheDoubleEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void TheDoubleEditor::showLearnMenu (int target, Component& where)
{
    const bool knob = target >= TheDoubleProcessor::knobBase;
    PopupMenu m;
    m.addSectionHeader (TheDoubleProcessor::actionName (target) + ":  " + TheDoubleProcessor::describeKey (proc.getMapping (target)));
    m.addItem (1, knob ? "Learn: move the pedal / knob next..." : "Learn: press the footswitch next...");
    m.addItem (2, "Forget it", proc.getMapping (target) >= 0);
    m.addSeparator();
    m.addItem (3, "Your DAW can also map or automate it as a parameter", false, false);

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&where),
                     [this, target] (int r)
                     {
                         if (r == 1) proc.learn (target);
                         if (r == 2) proc.clearMapping (target);
                     });
}

void TheDoubleEditor::refreshPresets()
{
    presetBox.clear (dontSendNotification);
    const auto names = proc.presets.names();
    presetBox.addItemList (names, 1);
    const int idx = names.indexOf (proc.presets.current());

    if (idx >= 0)
        presetBox.setSelectedItemIndex (idx, dontSendNotification);
}

void TheDoubleEditor::savePresetAs()
{
    auto* w = new AlertWindow ("Save preset", "Name for these settings:", MessageBoxIconType::NoIcon, this);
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

void TheDoubleEditor::timerCallback()
{
    const float lvl = proc.engine.uiLevel.exchange (0.0f);
    inLevel = jmax (lvl, inLevel * 0.85f);
    view->update (lvl);

    const int sp = (int) std::lround (proc.params.getRawParameterValue (id::speed)->load());

    for (int i = 0; i < 3; ++i)
        speedButtons[(size_t) i].setColour (TextButton::buttonColourId, i == sp ? colours::neon.withAlpha (0.32f) : colours::panelHi);

    bendRange.setEnabled (pitchMode.getSelectedItemIndex() == 0);

    if (proc.learning() >= 0)
    {
        statusLabel.setText ("learning: " + TheDoubleProcessor::actionName (proc.learning()), dontSendNotification);
        statusLabel.setColour (Label::textColourId, colours::amber);
    }
    else
    {
        statusLabel.setText ({}, dontSendNotification);
    }

    if (const auto c = proc.presetChanged.load(); c != lastPresetChange)
    {
        lastPresetChange = c;
        refreshPresets();
    }

    repaint (meterArea);
    for (auto& k : knobs) k->repaint();
    for (auto* b : { &prevPreset, &nextPreset, &activeButton, &holdButton }) b->repaint();
}

void TheDoubleEditor::paint (Graphics& g)
{
    g.fillAll (colours::background);
    paintBackdrop (g, getLocalBounds(), 0.06f);

    auto h = headerArea;
    g.drawImage (catImage(), h.removeFromLeft (64).reduced (6).toFloat(), RectanglePlacement::centred);
    drawGlowText (g, productName, h.removeFromTop (40).toFloat().withWidth (320.0f), display (34.0f), colours::text, Justification::bottomLeft);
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

    for (auto area : { knobArea, optionArea })
    {
        g.setColour (colours::panel.withAlpha (0.85f));
        g.fillRoundedRectangle (area.toFloat(), 12.0f);
        g.setColour (colours::line);
        g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 12.0f, 1.0f);
    }

    // input meter, with the gate marked on it
    auto m = meterArea.toFloat();
    auto pos = [] (float db) { return jlimit (0.0f, 1.0f, (db + 70.0f) / 70.0f); };
    const float gateDb = proc.params.getRawParameterValue (id::gate)->load();
    const float db = Decibels::gainToDecibels (inLevel, -70.0f);
    g.setColour (colours::panelHi);
    g.fillRoundedRectangle (m, 3.0f);
    g.setColour (inLevel > 0.89f ? colours::red : db >= gateDb ? colours::green : colours::dim);
    g.fillRoundedRectangle (m.withWidth (m.getWidth() * pos (db)), 3.0f);
    g.setColour (colours::neon);
    g.fillRect (Rectangle<float> (2.0f, m.getHeight() + 8.0f).withCentre ({ m.getX() + m.getWidth() * pos (gateDb), m.getCentreY() }));
    g.setColour (colours::dim);
    g.setFont (ui (11.0f));
    g.drawText ("IN", meterArea.translated (-26, 0).withWidth (22).expanded (0, 4), Justification::centredRight);
}

void TheDoubleEditor::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    auto top = r.removeFromTop (48);
    headerArea = top.withWidth (330);
    top.removeFromLeft (330);

    statusLabel.setBounds (top.removeFromRight (210));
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
    activeButton.setBounds (row.removeFromLeft (120).reduced (2, 1));
    holdButton.setBounds (row.removeFromLeft (120).reduced (2, 1));
    row.removeFromLeft (18);
    for (auto& b : speedButtons)
        b.setBounds (row.removeFromLeft (84).reduced (2, 1));
    fsMode.setBounds (row.removeFromRight (230).reduced (0, 3));
    row.removeFromRight (14);
    meterArea = row.removeFromRight (130).reduced (0, 12);

    r.removeFromTop (22);

    optionArea = r.removeFromBottom (56);
    r.removeFromBottom (8);
    knobArea = r.removeFromBottom (130);
    r.removeFromBottom (8);
    view->setBounds (r);

    auto kr = knobArea.reduced (10, 6);
    const int w = kr.getWidth() / (int) knobs.size();
    for (auto& k : knobs)
        k->setBounds (kr.removeFromLeft (w).reduced (3, 0));

    auto o = optionArea.reduced (12, 5);
    ComboBox* boxes[] = { &pitchMode, &bendRange, &dynamics, &lowest, &input, &channel };
    const int parts[] = { 13, 11, 20, 11, 10, 9 };
    const int legatoW = 86, unit = o.getWidth() - legatoW;

    for (int i = 0; i < 6; ++i)
    {
        auto cell = o.removeFromLeft (unit * parts[i] / 74).reduced (4, 0);
        labels[(size_t) i].setBounds (cell.removeFromTop (17));
        boxes[i]->setBounds (cell);

        if (i == 1)
            legato.setBounds (o.removeFromLeft (legatoW).withTrimmedTop (17));
    }
}

} // namespace dbl
