#include "PluginEditor.h"

namespace frz
{
using namespace brand;

static Colour layerColour (int i)
{
    static const Colour c[] = { colours::neon, colours::purple, colours::green, colours::royal };
    return c[(size_t) (i & 3)];
}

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
// The frozen sound, drawn as a night sky: each partial a glowing line, the noise a soft haze.
class SpectrumView final : public Component
{
public:
    explicit SpectrumView (WhiteNightsProcessor& p) : proc (p) { setInterceptsMouseClicks (false, false); }

    void update()
    {
        if (proc.engine.readSnapshot (snap))
            repaint();
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel.withAlpha (0.85f));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);

        plot = r.reduced (14.0f, 12.0f).withTrimmedBottom (14.0f);

        // grid
        g.setFont (ui (11.0f));
        for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const float x = xFor (f);
            g.setColour (colours::line.withMultipliedAlpha (0.6f));
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            g.setColour (colours::dim.withAlpha (0.7f));
            g.drawText (f >= 1000.0f ? String (f / 1000.0f, 0) + "k" : String (f, 0), Rectangle<float> (x - 20.0f, plot.getBottom() + 1.0f, 40.0f, 13.0f), Justification::centred);
        }

        for (float db : { -24.0f, -48.0f, -72.0f })
        {
            g.setColour (colours::line.withMultipliedAlpha (0.4f));
            g.drawHorizontalLine ((int) yFor (Decibels::decibelsToGain (db)), plot.getX(), plot.getRight());
        }

        // residual haze
        Path haze;
        haze.startNewSubPath (plot.getX(), plot.getBottom());
        for (int i = 0; i < (int) snap.residual.size(); ++i)
            haze.lineTo (xFor (Engine::residualFreq (i)), yFor (snap.residual[(size_t) i]));
        haze.lineTo (plot.getRight(), plot.getBottom());
        haze.closeSubPath();
        g.setGradientFill (ColourGradient (colours::royal.withAlpha (0.35f), 0, plot.getY(), colours::royal.withAlpha (0.02f), 0, plot.getBottom(), false));
        g.fillPath (haze);

        // partials
        for (int i = 0; i < snap.numPartials; ++i)
        {
            const auto& pv = snap.partials[(size_t) i];
            if (pv.freq < 20.0f || pv.freq > 20000.0f) continue;

            const float x = xFor (pv.freq), y = yFor (pv.amp);
            const auto c = layerColour (pv.colour);
            g.setColour (c.withAlpha (0.18f));
            g.fillRect (Rectangle<float> (x - 3.0f, y, 6.0f, plot.getBottom() - y));
            g.setColour (c.withAlpha (0.9f));
            g.fillRect (Rectangle<float> (x - 0.75f, y, 1.5f, plot.getBottom() - y));
            g.setColour (Colours::white.withAlpha (0.9f));
            g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
        }

        if (snap.numPartials == 0)
        {
            g.setColour (colours::dim.withAlpha (0.8f));
            g.setFont (display (24.0f));
            g.drawText (hint, plot, Justification::centred);
        }
    }

    String hint;

private:
    float xFor (float f) const  { return plot.getX() + plot.getWidth() * std::log (f / 30.0f) / std::log (16000.0f / 30.0f); }
    float yFor (float a) const
    {
        const float db = jlimit (-90.0f, 0.0f, Decibels::gainToDecibels (a, -90.0f));
        return plot.getY() + plot.getHeight() * (db / -90.0f);
    }

    WhiteNightsProcessor& proc;
    Engine::Snapshot snap;
    Rectangle<float> plot;
};

//==============================================================================
// The big footswitch: the site's hand-drawn house, frozen under a neon glow.
class FreezePad final : public Component,
                        public SettableTooltipClient
{
public:
    explicit FreezePad (WhiteNightsEditor& e) : editor (e)
    {
        const auto src = houseImage();
        tinted = Image (Image::ARGB, src.getWidth(), src.getHeight(), true);
        Graphics g (tinted);
        g.setColour (Colours::white);
        g.drawImageAt (src, 0, 0, true);
        setTooltip ("Click: freeze (hold the mouse in Momentary mode).  Right-click: assign a footswitch");
    }

    void update (bool f, bool cap, bool autoOn, int m, float level, int layers)
    {
        frozenNow = f; capturing = cap; autoEngaged = autoOn; mode = m; layersNow = layers;
        glow = jmax (level, glow * 0.9f);
        repaint();
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            editor.showLearnMenu (WhiteNightsProcessor::actFreeze, *this);
            return;
        }

        down = true;
        editor.proc.engine.post (mode == modeMomentary ? cmdHoldOn : cmdFreeze);
        repaint();
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! down)
            return;

        down = false;

        if (mode == modeMomentary)
            editor.proc.engine.post (cmdHoldOff);

        repaint();
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const auto accent = capturing ? colours::amber : frozenNow ? colours::neon : colours::dim;

        g.setColour (colours::panel.withAlpha (0.92f));
        g.fillRoundedRectangle (r, 16.0f);

        if (frozenNow)
        {
            const auto c = r.getCentre();
            ColourGradient grad (colours::neon.withAlpha (0.25f + 0.3f * jmin (1.0f, glow * 3.0f)), c,
                                 colours::neon.withAlpha (0.0f), c.translated (r.getWidth() * 0.55f, 0), true);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r, 16.0f);
        }

        g.setColour (down ? colours::neon : accent.withAlpha (0.6f));
        g.drawRoundedRectangle (r, 16.0f, down ? 2.5f : 1.5f);

        auto art = r.reduced (r.getWidth() * 0.2f).withTrimmedBottom (r.getHeight() * 0.12f);
        const auto placement = RectanglePlacement (RectanglePlacement::centred).getTransformToFit (tinted.getBounds().toFloat(), art);

        g.setColour (accent.withAlpha (frozenNow ? 0.35f : 0.0f));
        if (frozenNow)
            for (float d : { -2.0f, 2.0f })
                g.drawImageTransformed (tinted, placement.translated (d, d), true);

        g.setColour (accent.withAlpha (frozenNow || capturing ? 1.0f : 0.55f));
        g.drawImageTransformed (tinted, placement, true);

        String label = mode == modeLatch ? "FREEZE" : mode == modeMomentary ? "HOLD" : (autoEngaged ? "AUTO ON" : "AUTO OFF");
        drawGlowText (g, label, r.removeFromBottom (r.getHeight() * 0.2f), display (26.0f),
                      frozenNow || (mode == modeAuto && autoEngaged) ? colours::neon : colours::text, Justification::centred);

        if (layersNow > 1)
        {
            g.setColour (colours::dim);
            g.setFont (ui (12.0f));
            g.drawText (String (layersNow) + " layers", getLocalBounds().reduced (12, 8), Justification::topRight);
        }

        if (editor.proc.getMapping (WhiteNightsProcessor::actFreeze) >= 0)
        {
            g.setColour (colours::green);
            g.fillEllipse (10.0f, 10.0f, 6.0f, 6.0f);
        }
    }

private:
    WhiteNightsEditor& editor;
    Image tinted;
    bool frozenNow = false, capturing = false, autoEngaged = false, down = false;
    int mode = 0, layersNow = 0;
    float glow = 0.0f;
};

//==============================================================================
class Knob final : public Component
{
public:
    Knob (WhiteNightsEditor& e, int index, const String& title, Colour accent, const String& tip)
        : editor (e), idx (index)
    {
        slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (Slider::TextBoxBelow, true, 80, 18);
        slider.setColour (Slider::rotarySliderFillColourId, accent);
        slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        slider.setColour (Slider::textBoxTextColourId, colours::text);
        slider.setTooltip (tip + "\nRight-click: control it with a pedal (MIDI CC learn)");
        slider.onRightClick = [this] { editor.showLearnMenu (WhiteNightsProcessor::knobBase + idx, slider); };
        addAndMakeVisible (slider);

        const char* pid = knobIds[(size_t) index];
        slider.getProperties().set ("bipolar", String (pid) == id::pitch || String (pid) == id::tone);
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
        if (editor.proc.learning() == WhiteNightsProcessor::knobBase + idx)
        {
            g.setColour (colours::amber);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 6.0f, 2.0f);
        }
        else if (editor.proc.getMapping (WhiteNightsProcessor::knobBase + idx) >= 0)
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
    WhiteNightsEditor& editor;
    int idx;
    Label name;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att;
};

//==============================================================================
WhiteNightsEditor::WhiteNightsEditor (WhiteNightsProcessor& p)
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

    // mode
    const char* modeNames[] = { "LATCH", "MOMENTARY", "AUTO" };
    const char* modeTips[] = { "Tap to freeze. Tap again for a new freeze (or to release, see 'Tap again')",
                               "Frozen while you hold the switch; let go and it fades",
                               "Every new note you play is frozen by itself. The switch turns Auto on/off" };

    for (int i = 0; i < 3; ++i)
    {
        auto& b = modeButtons[(size_t) i];
        b.setButtonText (modeNames[i]);
        b.setTooltip (modeTips[i]);
        b.onClick = [this, i]
        {
            auto* prm = proc.params.getParameter (id::mode);
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i));
        };
        addAndMakeVisible (b);
    }

    auto addCombo = [this] (ComboBox& c, const char* pid)
    {
        auto* prm = dynamic_cast<AudioParameterChoice*> (proc.params.getParameter (pid));
        c.addItemList (prm->choices, 1);
        addAndMakeVisible (c);
        comboAtts.push_back (std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.params, pid, c));
    };
    addCombo (latchTap, id::latchTap);
    addCombo (fsMode, id::fsMode);
    latchTap.setTooltip ("Latch mode: what tapping FREEZE does while something is frozen");
    fsMode.setTooltip ("'Every change' for latching switches (MP-100 CC toggles), 'Press only' for momentary switches");
    latchTapLabel.setText ("Tap again", dontSendNotification);
    latchTapLabel.setFont (ui (12.0f));
    latchTapLabel.setColour (Label::textColourId, colours::dim);
    addAndMakeVisible (latchTapLabel);

    statusLabel.setFont (display (20.0f));
    statusLabel.setJustificationType (Justification::centredRight);
    addAndMakeVisible (statusLabel);

    spectrum = std::make_unique<SpectrumView> (p);
    addAndMakeVisible (*spectrum);

    pad = std::make_unique<FreezePad> (*this);
    addAndMakeVisible (*pad);

    releaseButton.onClick = [this] { proc.engine.post (cmdRelease); };
    releaseButton.setTooltip ("Fade everything out.  Right-click: assign a footswitch");
    addAndMakeVisible (releaseButton);

    // knobs: freeze behaviour (neon), sound (purple / green), mix (royal)
    struct K { const char* title; Colour c; const char* tip; };
    const K k[] = {
        { "SPEED",    colours::neon,   "How fast the freeze fades in and out" },
        { "GLISS",    colours::neon,   "A new freeze slides into the next one, partial by partial (one layer). Off = crossfade" },
        { "LAYERS",   colours::neon,   "How many freezes sound at once. More taps stack up; the oldest fades out" },
        { "DECAY",    colours::neon,   "How long a freeze takes to die away (infinite at the top)" },
        { "CAPTURE",  colours::neon,   "How much of your playing each freeze listens to" },
        { "AUTO SENS",colours::neon,   "Auto mode: how loud a note must be to be frozen" },
        { "PITCH",    colours::purple, "Shift the frozen sound (great on an expression pedal)" },
        { "OCT DOWN", colours::purple, "Add an octave below" },
        { "OCT UP",   colours::purple, "Add an octave above" },
        { "TONE",     colours::green,  "Darker or brighter" },
        { "DRIFT",    colours::green,  "Slow, gentle wandering of each partial: life and chorus" },
        { "WIDTH",    colours::green,  "Spread the partials across the stereo field" },
        { "TEXTURE",  colours::green,  "The breathy, noisy part of the sound" },
        { "DRY",      colours::royal,  "Your live signal" },
        { "WET",      colours::royal,  "The frozen sound" },
    };

    for (int i = 0; i < (int) knobIds.size(); ++i)
    {
        knobs.push_back (std::make_unique<Knob> (*this, i, k[i].title, k[i].c, k[i].tip));
        addAndMakeVisible (*knobs.back());
    }

    refreshPresets();
    lastPresetChange = proc.presetChanged.load();

    setResizable (true, true);
    setResizeLimits (960, 680, 2400, 1600);
    setSize (1140, 760);
    startTimerHz (30);
}

WhiteNightsEditor::~WhiteNightsEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void WhiteNightsEditor::showLearnMenu (int target, Component& where)
{
    const bool knob = target >= WhiteNightsProcessor::knobBase;
    PopupMenu m;
    m.addSectionHeader (WhiteNightsProcessor::actionName (target) + ":  " + WhiteNightsProcessor::describeKey (proc.getMapping (target)));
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

void WhiteNightsEditor::refreshPresets()
{
    presetBox.clear (dontSendNotification);
    const auto names = proc.presets.names();
    presetBox.addItemList (names, 1);
    const int idx = names.indexOf (proc.presets.current());

    if (idx >= 0)
        presetBox.setSelectedItemIndex (idx, dontSendNotification);
}

void WhiteNightsEditor::savePresetAs()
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

void WhiteNightsEditor::timerCallback()
{
    auto& e = proc.engine;
    const int m = (int) std::lround (proc.params.getRawParameterValue (id::mode)->load());

    for (int i = 0; i < 3; ++i)
        modeButtons[(size_t) i].setColour (TextButton::buttonColourId, i == m ? colours::neon.withAlpha (0.32f) : colours::panelHi);

    latchTap.setEnabled (m == modeLatch);
    knobs[5]->setEnabled (m == modeAuto);

    const bool frozenNow = e.frozen.load(), cap = e.capturing.load();
    const int layers = e.layersActive.load();
    pad->update (frozenNow, cap, e.autoEngaged.load(), m, e.wetLevel.exchange (0.0f), layers);

    spectrum->hint = m == modeAuto ? (e.autoEngaged.load() ? "play a note..." : "auto is off: tap the switch")
                                   : "play, then " + String (m == modeLatch ? "freeze" : "hold");
    spectrum->update();

    if (learnTargetShown != proc.learning())
    {
        learnTargetShown = proc.learning();
        repaint();
    }

    if (proc.learning() >= 0)
    {
        statusLabel.setText ("learning: " + WhiteNightsProcessor::actionName (proc.learning()), dontSendNotification);
        statusLabel.setColour (Label::textColourId, colours::amber);
    }
    else
    {
        statusLabel.setText (cap ? "capturing..." : frozenNow ? "frozen" + (layers > 1 ? "  x" + String (layers) : String()) : "", dontSendNotification);
        statusLabel.setColour (Label::textColourId, cap ? colours::amber : colours::neon);
    }

    if (const auto c = proc.presetChanged.load(); c != lastPresetChange)
    {
        lastPresetChange = c;
        refreshPresets();
    }

    const float lvl = e.inputLevel.exchange (0.0f);
    inLevel = jmax (lvl, inLevel * 0.85f);
    repaint (meterArea);

    for (auto& k : knobs) k->repaint();
    prevPreset.repaint(); nextPreset.repaint(); releaseButton.repaint();
}

void WhiteNightsEditor::paint (Graphics& g)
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

    // knob panel
    g.setColour (colours::panel.withAlpha (0.85f));
    g.fillRoundedRectangle (knobArea.toFloat(), 12.0f);
    g.setColour (colours::line);
    g.drawRoundedRectangle (knobArea.toFloat().reduced (0.5f), 12.0f, 1.0f);

    // input meter
    auto m = meterArea.toFloat();
    g.setColour (colours::panelHi);
    g.fillRoundedRectangle (m, 3.0f);
    const float frac = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (inLevel, -60.0f) + 60.0f) / 60.0f);
    g.setColour (inLevel > 0.89f ? colours::red : colours::green);
    g.fillRoundedRectangle (m.withWidth (m.getWidth() * frac), 3.0f);
    g.setColour (colours::dim);
    g.setFont (ui (11.0f));
    g.drawText ("IN", meterArea.translated (-26, 0).withWidth (22), Justification::centredRight);
}

void WhiteNightsEditor::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    auto top = r.removeFromTop (48);
    headerArea = top.withWidth (420);
    top.removeFromLeft (420);

    statusLabel.setBounds (top.removeFromRight (190));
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
    for (auto& b : modeButtons)
    {
        b.setBounds (row.removeFromLeft (118).reduced (2, 1));
    }
    row.removeFromLeft (16);
    latchTapLabel.setBounds (row.removeFromLeft (64));
    latchTap.setBounds (row.removeFromLeft (130).reduced (0, 3));
    fsMode.setBounds (row.removeFromRight (250).reduced (0, 3));
    row.removeFromRight (20);
    meterArea = row.removeFromRight (140).reduced (0, 11);

    r.removeFromTop (22);

    auto bottom = r.removeFromBottom (jmax (250, r.getHeight() * 46 / 100));
    spectrum->setBounds (r.withTrimmedBottom (10));

    auto left = bottom.removeFromLeft (jmin (240, bottom.getHeight() - 10));
    releaseButton.setBounds (left.removeFromBottom (40).reduced (0, 2));
    left.removeFromBottom (6);
    pad->setBounds (left);
    bottom.removeFromLeft (12);

    knobArea = bottom;
    auto kr = bottom.reduced (10, 8);
    const int rowH = kr.getHeight() / 2;
    auto row1 = kr.removeFromTop (rowH), row2 = kr;
    const int w = row1.getWidth() / 8;

    for (int i = 0; i < 8; ++i)
        knobs[(size_t) (i < 6 ? i : 13 + (i - 6))]->setBounds (row1.removeFromLeft (w).reduced (3));

    for (int i = 6; i < 13; ++i)
        knobs[(size_t) i]->setBounds (row2.removeFromLeft (w).reduced (3));
}

} // namespace frz
