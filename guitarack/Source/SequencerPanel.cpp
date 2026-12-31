#include "SequencerPanel.h"

namespace rack
{
using namespace brand::colours;

static String parameterName (Slot& s, int param)
{
    auto& ps = s.plugin->getParameters();
    return isPositiveAndBelow (param, ps.size()) ? ps.getUnchecked (param)->getName (40) : String ("?");
}

SequencerPanel::Reading SequencerPanel::reading (const String& pluginText, const String& unit)
{
    auto text = pluginText.trim();

    if (unit.trim().isNotEmpty() && text.isNotEmpty() && CharacterFunctions::isDigit (text.getLastCharacter()) && text.containsOnly ("+-0123456789., "))
        text << " " << unit.trim();

    const float hz = hertzIn (text);
    if (hz <= 0.0f)
        return { text, {} };

    // some plugins (Demons) already write the note after the frequency
    const int end = text.indexOfIgnoreCase ("hz") + 2;
    const auto value = text.substring (0, end);
    if (const auto rest = text.substring (end).trim(); rest.isNotEmpty())
        return { value, rest };

    if (hz < 27.0f || hz > 8400.0f)         // slower is an LFO, higher is no note anyone plays
        return { value, {} };

    const float n = 69.0f + 12.0f * std::log2 (hz / 440.0f);
    const int note = roundToInt (n), cents = roundToInt ((n - (float) note) * 100.0f);
    auto name = MidiMessage::getMidiNoteName (note, true, true, 4);

    if (std::abs (cents) >= 10)             // the text is rounded, so less than this says nothing
        name << (cents > 0 ? " +" : " ") << cents;

    return { value, name };
}

//==============================================================================
struct SequencerPanel::Bars final : public Component, public SettableTooltipClient
{
    explicit Bars (SequencerPanel& p) : panel (p)
    {
        setMouseCursor (MouseCursor::PointingHandCursor);
        setWantsKeyboardFocus (true);
        setTooltip ("Draw with the mouse. To type a value or a note, click the text under a fader, or double-click the fader. "
                    "Scroll or press up / down to fine-tune, with Shift in tiny steps. Right button: to zero");

        box.setJustification (Justification::centred);
        box.setSelectAllWhenFocused (true);
        box.setColour (TextEditor::backgroundColourId, brand::colours::background);
        box.setColour (TextEditor::textColourId, brand::colours::text);
        box.setColour (TextEditor::highlightedTextColourId, brand::colours::text);
        box.setColour (TextEditor::outlineColourId, neon);
        box.setColour (TextEditor::focusedOutlineColourId, neon);
        box.onReturnKey = [this] { finishTyping (true); };
        box.onEscapeKey = [this] { finishTyping (false); };
        box.onFocusLost = [this] { finishTyping (true); };
        box.onTab = [this] (int way) { const int from = typing; finishTyping (true); if (auto* q = panel.current()) startTyping ((from + way + q->steps.load()) % q->steps.load()); };
        addChildComponent (box);
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (panelHi.withAlpha (0.55f));
        g.fillRoundedRectangle (r, 6.0f);
        auto* q = panel.current();

        if (q == nullptr)
        {
            g.setColour (dim);
            g.setFont (brand::ui (14.0f));
            g.drawText ("Add a sequencer, draw its steps, then assign it to any knob of any plugin", r, Justification::centred);
            return;
        }

        const int n = q->steps.load(), now = q->shownStep.load();
        const bool on = q->on.load();
        const bool readings = readKnob(), upright = isUpright (n);
        r = barArea();

        for (int i = 0; i < n; ++i)
        {
            auto cell = Rectangle<float> (r.getX() + r.getWidth() * (float) i / (float) n, r.getY(), r.getWidth() / (float) n, r.getHeight()).reduced (1.5f, 3.0f);
            const float v = q->values[(size_t) i].load();

            if ((i / 4) % 2 == 0)
            {
                g.setColour (Colours::white.withAlpha (0.03f));
                g.fillRect (cell);
            }

            const auto c = i == now ? green : neon;
            g.setColour (c.withAlpha (on ? (i == now ? 0.95f : 0.5f) : 0.2f));
            g.fillRoundedRectangle (cell.withTop (cell.getBottom() - jmax (2.0f, v * cell.getHeight())), 2.5f);

            if (i == picked && hasKeyboardFocus (true))
            {
                g.setColour (brand::colours::text.withAlpha (0.8f));
                g.drawRoundedRectangle (cell, 2.5f, 1.0f);
            }

            if (readings)
                drawReading (g, readingOf (i, v), cell, upright, i == now && on);
        }
    }

    //==============================================================================
    // The value of the knob on every fader. Wide faders have it underneath, in two lines; on narrow
    // ones it stands upright inside the fader.
    static constexpr float lane = 30.0f;

    bool isUpright (int n) const    { return (float) getWidth() / (float) jmax (1, n) < 48.0f; }

    Rectangle<float> barArea()
    {
        auto r = getLocalBounds().toFloat();
        auto* q = panel.current();
        return q != nullptr && panel.readTarget() != nullptr && ! isUpright (q->steps.load()) ? r.withTrimmedBottom (lane) : r;
    }

    // Finds the knob again and forgets the texts if it's another one, or moves over another range.
    bool readKnob()
    {
        auto* t = panel.readTarget();
        auto* s = t != nullptr ? panel.engine.findSlot (t->section, t->slot) : nullptr;
        knob = s != nullptr && isPositiveAndBelow (t->param, s->plugin->getParameters().size()) ? s->plugin->getParameters().getUnchecked (t->param) : nullptr;
        const float newLo = t != nullptr ? t->lo.load() : 0.0f, newHi = t != nullptr ? t->hi.load() : 0.0f;

        // now and then anyway: another setting of the plugin can change what a value means
        if (knob != textsOf) finder = {};

        if (knob != textsOf || newLo != lo || newHi != hi || ++age > 20)
        {
            textsOf = knob; lo = newLo; hi = newHi; age = 0;
            for (auto& c : texts) c.at = -1.0f;
        }

        return knob != nullptr;
    }

    const Reading& readingOf (int step, float v)
    {
        auto& c = texts[(size_t) step];

        if (c.at != v)
        {
            c.at = v;
            c.reading = reading (knob->getText (lo + (hi - lo) * v, 32), knob->getLabel());
        }

        return c.reading;
    }

    void drawReading (Graphics& g, const Reading& what, Rectangle<float> cell, bool upright, bool playing) const
    {
        const auto valueColour = playing ? green : brand::colours::text, noteColour = playing ? green : neon;

        if (! upright)
        {
            auto under = Rectangle<float> (cell.getX(), cell.getBottom() + 3.0f, cell.getWidth(), lane - 3.0f);
            g.setFont (brand::ui (12.0f));
            g.setColour (valueColour);
            g.drawFittedText (what.value, under.removeFromTop (what.note.isEmpty() ? under.getHeight() : 13.0f).toNearestInt(), Justification::centred, 1, 0.6f);
            g.setColour (noteColour);
            g.drawFittedText (what.note, under.toNearestInt(), Justification::centred, 1, 0.6f);
            return;
        }

        const auto font = brand::ui (jlimit (9.0f, 12.0f, cell.getWidth() - 3.0f));
        AttributedString line;
        line.setWordWrap (AttributedString::none);
        line.setJustification (Justification::centredLeft);
        line.append (what.value, font, brand::colours::text);
        if (what.note.isNotEmpty()) line.append ("  " + what.note, font, playing ? green : neon.brighter (0.4f));

        TextLayout layout;
        layout.createLayout (line, 1000.0f);
        const float length = jmin (cell.getHeight() - 4.0f, layout.getWidth() + 8.0f), thick = jmin (cell.getWidth(), font.getHeight() + 3.0f);
        const auto strip = Rectangle<float> (thick, length).withCentre ({ cell.getCentreX(), cell.getBottom() - 2.0f - length * 0.5f });
        g.setColour (brand::colours::background.withAlpha (0.78f));
        g.fillRoundedRectangle (strip, 2.5f);

        Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (strip.toNearestInt());
        g.addTransform (AffineTransform::rotation (-MathConstants<float>::halfPi).translated (strip.getX(), strip.getBottom()));
        layout.draw (g, { 4.0f, 0.0f, 1000.0f, thick });
    }

    void draw (const MouseEvent& e)
    {
        auto* q = panel.current();
        if (q == nullptr) return;

        const int n = q->steps.load();
        const float height = barArea().getHeight();
        const auto stepAt = [&] (float x) { return jlimit (0, n - 1, (int) (x * (float) n / (float) jmax (1, getWidth()))); };
        const auto valueAt = [&] (float y) { return e.mods.isPopupMenu() ? 0.0f : jlimit (0.0f, 1.0f, 1.0f - (y - 3.0f) / jmax (1.0f, height - 6.0f)); };
        const int a = stepAt (last.x), b = stepAt (e.position.x);

        for (int i = jmin (a, b); i <= jmax (a, b); ++i)       // no gaps when the mouse is fast
        {
            const float t = a == b ? 1.0f : (float) (i - a) / (float) (b - a);
            const float v = valueAt (last.y + (e.position.y - last.y) * t);
            q->values[(size_t) i] = q->toNotes.load() && ! e.mods.isPopupMenu() ? onNote (v) : v;
        }

        picked = b;
        last = e.position;
        repaint();
    }

    int stepAtX (float x) const
    {
        auto* q = panel.current();
        const int n = q != nullptr ? q->steps.load() : 1;
        return jlimit (0, n - 1, (int) (x * (float) n / (float) jmax (1, getWidth())));
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto* q = panel.current();
        drawing = false;
        if (q == nullptr) return;
        finishTyping (true);
        const int step = stepAtX (e.position.x);

        if (e.getNumberOfClicks() == 1)
        {
            if (! e.mods.isPopupMenu() && e.position.y > barArea().getBottom())
                return startTyping (step);

            finder = {};                // the plugin may have changed since the last time
            before = q->values[(size_t) step].load();
            beforeStep = step;
        }
        else if (! e.mods.isPopupMenu())
        {
            if (step == beforeStep) q->values[(size_t) step] = before;      // the first click wasn't meant to draw
            return startTyping (step);
        }

        drawing = true;
        last = e.position;
        draw (e);
    }

    void mouseDrag (const MouseEvent& e) override   { if (drawing) draw (e); }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (panel.current() == nullptr || box.isVisible() || w.isInertial) return;
        const int step = stepAtX (e.position.x);
        if (step != picked) { scrolled = 0.0f; picked = step; }

        // with Shift, some systems scroll sideways instead
        scrolled += (std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
        const int clicks = (int) (scrolled / 0.2f);         // a wheel's notch, or a short way on a touchpad

        if (clicks != 0)
        {
            scrolled -= (float) clicks * 0.2f;
            panel.nudge (step, clicks, e.mods.isShiftDown());
        }

        repaint();
    }

    bool keyPressed (const KeyPress& k) override
    {
        auto* q = panel.current();
        if (q == nullptr) return false;
        const int n = q->steps.load(), code = k.getKeyCode();
        picked = jlimit (0, n - 1, picked);

        if (code == KeyPress::leftKey || code == KeyPress::rightKey)    { picked = (picked + (code == KeyPress::rightKey ? 1 : n - 1)) % n; repaint(); return true; }
        if (code == KeyPress::upKey || code == KeyPress::downKey)       { panel.nudge (picked, code == KeyPress::upKey ? 1 : -1, k.getModifiers().isShiftDown()); return true; }
        if (code == KeyPress::returnKey)                                { startTyping (picked); return true; }

        // just start typing: a number, or a note on a frequency knob
        const auto c = k.getTextCharacter();
        const bool letter = CharacterFunctions::isLetter (c) && readKnob();
        if (k.getModifiers().isCommandDown() || k.getModifiers().isAltDown() || ! (CharacterFunctions::isDigit (c) || c == '-' || letter)) return false;
        startTyping (picked, String::charToString (c));
        return true;
    }

    void focusGained (FocusChangeType) override     { repaint(); }
    void focusLost (FocusChangeType) override       { repaint(); }

    //==============================================================================
    void startTyping (int step, const String& first = {})
    {
        auto* q = panel.current();
        if (q == nullptr) return;
        finder = {};
        picked = typing = step;
        const float v = q->values[(size_t) step].load(), cell = (float) getWidth() / (float) jmax (1, q->steps.load());
        const int w = jmax (74, (int) cell - 4), h = 28;
        box.setBounds (jlimit (0, jmax (0, getWidth() - w), roundToInt (((float) step + 0.5f) * cell) - w / 2), getHeight() - h, w, h);
        box.applyFontToAllText (brand::ui (13.0f));
        box.applyColourToAllText (brand::colours::text);
        box.setText (first.isNotEmpty() ? first : readKnob() ? readingOf (step, v).value : String (roundToInt (v * 100.0f)) + " %", dontSendNotification);
        box.setVisible (true);
        box.grabKeyboardFocus();
        if (first.isNotEmpty()) { box.setHighlightedRegion ({}); box.moveCaretToEnd(); } else box.selectAll();
        repaint();
    }

    void finishTyping (bool keep)
    {
        const int step = std::exchange (typing, -1);
        if (step < 0) return;           // hiding the box also takes its focus
        const auto text = box.getText();
        auto* q = panel.current();
        const auto was = q == nullptr ? String() : readKnob() ? readingOf (step, q->values[(size_t) step].load()).value : String (roundToInt (q->values[(size_t) step].load() * 100.0f)) + " %";
        const bool focus = box.hasKeyboardFocus (true);
        box.setVisible (false);
        if (keep && text.trim() != was) panel.type (step, text);        // unchanged: don't round it
        if (focus) grabKeyboardFocus();
        repaint();
    }

    // the nearest note's place on the fader, or the same place if the knob isn't a frequency
    float onNote (float v)
    {
        if (! readKnob() || hi == lo) return v;
        const float hz = hertzIn (reading (knob->getText (lo + (hi - lo) * v, 32), knob->getLabel()).value);
        if (hz < 27.0f || hz > 8400.0f) return v;

        for (int away : { 0, 1, -1 })       // at the end of the range, the nearest note can be outside
            if (const auto x = finder.findHertz (*knob, noteHz (noteAt (hz) + away)))
                if (const float at = (*x - lo) / (hi - lo); at >= -1.0e-4f && at <= 1.0001f)
                    return jlimit (0.0f, 1.0f, at);

        return v;
    }

    struct Box final : public TextEditor
    {
        bool keyPressed (const KeyPress& k) override
        {
            if (k.getKeyCode() != KeyPress::tabKey) return TextEditor::keyPressed (k);
            NullCheckedInvocation::invoke (onTab, k.getModifiers().isShiftDown() ? -1 : 1);
            return true;
        }
        std::function<void (int)> onTab;
    };

    SequencerPanel& panel;
    Point<float> last;

    struct Text { float at = -1.0f; Reading reading; };
    std::array<Text, StepSequencer::maxSteps> texts;
    AudioProcessorParameter* knob = nullptr;            // only valid while painting
    const AudioProcessorParameter* textsOf = nullptr;   // only compared
    float lo = 0.0f, hi = 0.0f;
    int age = 0;

    KnobFinder finder;
    Box box;
    int picked = 0, typing = -1, beforeStep = -1;       // the step the keys work on; the one in the box
    float before = 0.0f, scrolled = 0.0f;
    bool drawing = false;
};

struct SequencerPanel::TargetRow final : public Component, public SettableTooltipClient
{
    TargetRow (SequencerPanel& p, int i, SeqTarget& t, const String& text) : panel (p), index (i), target (t)
    {
        name.setText (text, dontSendNotification);
        name.setFont (brand::ui (13.0f));
        name.setMinimumHorizontalScale (0.7f);
        name.setInterceptsMouseClicks (false, false);
        setTooltip ("Click to see this knob's values on the faders");
        addAndMakeVisible (name);

        range.setSliderStyle (Slider::TwoValueHorizontal);
        range.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
        range.setRange (0.0, 1.0, 0.001);
        range.setMinAndMaxValues (jmin (t.lo.load(), t.hi.load()), jmax (t.lo.load(), t.hi.load()), dontSendNotification);
        range.setTooltip ("How far it moves the knob: from the left handle (step at the bottom) to the right one (step at the top)");
        range.onValueChange = [this] { target.lo = (float) (flipped ? range.getMaxValue() : range.getMinValue());
                                       target.hi = (float) (flipped ? range.getMinValue() : range.getMaxValue()); };
        addAndMakeVisible (range);

        flipped = t.lo.load() > t.hi.load();
        flip.setClickingTogglesState (true);
        flip.setToggleState (flipped, dontSendNotification);
        flip.setTooltip ("Upside down: a high step turns the knob down");
        flip.setColour (TextButton::buttonOnColourId, amber.withAlpha (0.45f));
        flip.setColour (TextButton::textColourOnId, brand::colours::text);
        flip.onClick = [this] { flipped = flip.getToggleState(); range.onValueChange(); };
        addAndMakeVisible (flip);

        remove.setTooltip ("Let go of this knob");
        remove.onClick = [this] { auto& p2 = panel; const int k = index; MessageManager::callAsync ([safe = Component::SafePointer<SequencerPanel> (&p2), k] { if (safe != nullptr) safe->engine.removeSeqTarget (safe->chosen, k); }); };
        addAndMakeVisible (remove);
    }

    void mouseDown (const MouseEvent&) override
    {
        panel.readIndex = index;
        panel.showWhichIsRead();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 2);
        auto top = r.removeFromTop (18);
        remove.setBounds (top.removeFromRight (22));
        top.removeFromRight (3);
        flip.setBounds (top.removeFromRight (34));
        name.setBounds (top);
        range.setBounds (r);
    }

    SequencerPanel& panel;
    const int index;
    SeqTarget& target;
    bool flipped = false;
    Label name;
    Slider range;
    TextButton flip { "+/-" }, remove { "x" };
};

//==============================================================================
SequencerPanel::SequencerPanel (Engine& e, std::function<void (const String&)> s)
    : engine (e), setStatus (std::move (s)), bars (std::make_unique<Bars> (*this))
{
    addAndMakeVisible (*bars);
    addBtn.onClick = [this] { engine.addSequencer(); if (auto* l = engine.sequencers()) chosen = (int) l->size() - 1; };
    addBtn.setTooltip ("Another sequencer for this preset");
    onBtn.setClickingTogglesState (true);
    onBtn.setColour (TextButton::buttonOnColourId, green.withAlpha (0.4f));
    onBtn.setColour (TextButton::textColourOnId, brand::colours::text);
    onBtn.setTooltip ("On / off. When it's off, the knobs go back to where they were.  MIDI map: Sequencer on/off");
    onBtn.onClick = [this] { if (auto* q = current()) q->on = onBtn.getToggleState(); };
    removeBtn.onClick = [this] { engine.removeSequencer (chosen); };
    shapeBtn.onClick = [this] { showShapeMenu(); };
    assignBtn.onClick = [this] { if (touching) { touching = false; setStatus ({}); } else showAssignMenu(); };

    steps.setSliderStyle (Slider::LinearBar);
    steps.setRange (1.0, StepSequencer::maxSteps, 1.0);
    steps.setTextValueSuffix (" steps");
    steps.onValueChange = [this] { if (auto* q = current()) q->steps = (int) steps.getValue(); bars->repaint(); };
    glide.setSliderStyle (Slider::LinearBar);
    glide.setRange (0.0, 100.0, 1.0);
    glide.setTextValueSuffix (" % glide");
    glide.setTooltip ("0: jumps from step to step.  100: always on the way to the next value");
    glide.onValueChange = [this] { if (auto* q = current()) q->glide = (float) glide.getValue() * 0.01f; };
    notesBtn.setClickingTogglesState (true);
    notesBtn.setColour (TextButton::buttonOnColourId, neon.withAlpha (0.4f));
    notesBtn.setColour (TextButton::textColourOnId, brand::colours::text);
    notesBtn.setTooltip ("Snap to notes: the steps move to the nearest note, and drawing lands only on notes. For knobs that show a frequency");
    notesBtn.onClick = [this] { if (auto* q = current()) { q->toNotes = notesBtn.getToggleState(); snapToNotes(); } };
    rate.addItemList (StepSequencer::rateNames(), 1);
    rate.setTooltip ("Length of one step");
    rate.onChange = [this] { if (auto* q = current()) q->rate = rate.getSelectedItemIndex(); };
    direction.addItemList ({ "Forwards", "Backwards", "There and back", "Random" }, 1);
    direction.onChange = [this] { if (auto* q = current()) q->direction = direction.getSelectedItemIndex(); };

    for (auto* c : std::initializer_list<Component*> { &addBtn, &onBtn, &removeBtn, &shapeBtn, &assignBtn, &steps, &glide, &rate, &direction, &notesBtn, &view })
        addAndMakeVisible (c);

    view.setViewedComponent (&rowHolder, false);
    view.setScrollBarsShown (true, false);
}

SequencerPanel::~SequencerPanel() = default;

StepSequencer* SequencerPanel::current()
{
    auto* l = engine.sequencers();
    return l != nullptr && isPositiveAndBelow (chosen, (int) l->size()) ? (*l)[(size_t) chosen].get() : nullptr;
}

SeqTarget* SequencerPanel::readTarget()
{
    auto* q = current();
    return q != nullptr && isPositiveAndBelow (readIndex, (int) q->targets.size()) ? q->targets[(size_t) readIndex].get() : nullptr;
}

SequencerPanel::Reading SequencerPanel::readingAt (int step)
{
    auto* q = current();
    return q != nullptr && bars->readKnob() ? bars->readingOf (step, q->values[(size_t) step].load()) : Reading();
}

bool SequencerPanel::type (int step, const String& text)
{
    auto* q = current();
    if (q == nullptr || ! isPositiveAndBelow (step, StepSequencer::maxSteps) || text.trim().isEmpty()) return false;
    auto& value = q->values[(size_t) step];

    if (! bars->readKnob())             // no knob yet: per cent of the fader
    {
        if (! text.containsAnyOf ("0123456789")) return false;
        value = jlimit (0.0f, 1.0f, text.replace (",", ".").getFloatValue() * 0.01f);
        return true;
    }

    const auto x = bars->finder.find (*bars->knob, text, bars->readingOf (step, value.load()).value);
    const float lo = bars->lo, hi = bars->hi;

    if (! x)
    {
        setStatus ("This knob has no value \"" + text.trim() + "\"");
        return false;
    }

    if (std::abs (hi - lo) < 1.0e-6f) { setStatus ("This knob's range is closed: open it on the right first"); return false; }
    const float at = (*x - lo) / (hi - lo);
    value = jlimit (0.0f, 1.0f, at);
    bars->repaint();
    setStatus ({});

    if (at < -0.0005f || at > 1.0005f)
        setStatus (text.trim() + " is outside the range set on the right, so the fader stops at " + bars->readingOf (step, value.load()).value);

    return true;
}

void SequencerPanel::nudge (int step, int clicks, bool fine)
{
    auto* q = current();
    if (q == nullptr || clicks == 0 || ! isPositiveAndBelow (step, StepSequencer::maxSteps)) return;
    auto& value = q->values[(size_t) step];
    const float v = value.load();
    float size = 0.01f;

    if (bars->readKnob() && std::abs (bars->hi - bars->lo) > 1.0e-6f)
    {
        const float lo = bars->lo, range = bars->hi - bars->lo;
        const float hz = hertzIn (bars->readingOf (step, v).value);
        auto& knob = *bars->knob;

        if (! fine && hz >= 27.0f && hz <= 8400.0f)
        {
            // up is always up on the fader, also when it's upside down
            if (const auto x = bars->finder.findHertz (knob, noteHz (noteAt (hz) + (range > 0.0f ? clicks : -clicks))))
                if (const float at = (*x - lo) / range; at >= -1.0e-4f && at <= 1.0001f)
                    value = jlimit (0.0f, 1.0f, at);

            bars->repaint();
            return;
        }

        if (const int n = knob.getNumSteps(); knob.isDiscrete() && n >= 2 && n <= 200)
        {
            const float place = std::round ((lo + range * v) * (float) (n - 1)) + (float) (range > 0.0f ? clicks : -clicks);
            value = jlimit (0.0f, 1.0f, (place / (float) (n - 1) - lo) / range);
            bars->repaint();
            return;
        }
    }

    if (fine) size = 0.001f;
    value = jlimit (0.0f, 1.0f, v + (float) clicks * size);
    bars->repaint();
}

void SequencerPanel::snapToNotes()
{
    if (auto* q = current(); q != nullptr && q->toNotes.load())
    {
        bars->finder = {};
        for (auto& v : q->values) v = bars->onNote (v.load());
        bars->repaint();
    }
}

void SequencerPanel::showWhichIsRead()
{
    for (auto* row : rows)
        row->name.setColour (Label::textColourId, rows.size() > 1 && row->index == readIndex ? neon : brand::colours::text);

    bars->repaint();
}

void SequencerPanel::rebuild()
{
    bars->typing = -1;              // it belonged to what was here before
    bars->box.setVisible (false);
    auto* list = engine.sequencers();
    const int n = list != nullptr ? (int) list->size() : 0;
    chosen = jlimit (0, jmax (0, n - 1), chosen);
    tabs.clear();

    for (int i = 0; i < n; ++i)
    {
        auto* b = tabs.add (new TextButton (String (i + 1)));
        b->setColour (TextButton::buttonColourId, i == chosen ? neon.withAlpha (0.4f) : panelHi);
        b->onClick = [this, i] { MessageManager::callAsync ([safe = Component::SafePointer<SequencerPanel> (this), i] { if (safe != nullptr) { safe->chosen = i; safe->readIndex = 0; safe->rebuild(); } }); };
        addAndMakeVisible (b);
    }

    rows.clear();
    auto* q = current();
    if (engine.pendingPreset.load() != shownPreset) readIndex = 0;
    readIndex = jlimit (0, jmax (0, q != nullptr ? (int) q->targets.size() - 1 : 0), readIndex);

    if (q != nullptr)
    {
        for (int i = 0; i < (int) q->targets.size(); ++i)
        {
            auto& t = *q->targets[(size_t) i];
            auto* s = engine.findSlot (t.section, t.slot);
            rowHolder.addAndMakeVisible (rows.add (new TargetRow (*this, i, t, s != nullptr ? s->plugin->getName() + ": " + parameterName (*s, t.param) : String ("(missing plugin)"))));
        }

        steps.setValue (q->steps.load(), dontSendNotification);
        glide.setValue (std::round (q->glide.load() * 100.0f), dontSendNotification);
        rate.setSelectedItemIndex (q->rate.load(), dontSendNotification);
        direction.setSelectedItemIndex (q->direction.load(), dontSendNotification);
    }

    for (auto* c : std::initializer_list<Component*> { &onBtn, &removeBtn, &shapeBtn, &assignBtn, &steps, &glide, &rate, &direction })
        c->setEnabled (q != nullptr);

    shownPreset = engine.pendingPreset.load();
    shownCount = n;
    shownTargets = q != nullptr ? q->targets.size() : 0;
    showWhichIsRead();
    resized();
    repaint();
}

void SequencerPanel::refresh()
{
    if (const auto c = engine.changeCounter.load(); c != lastChange)
    {
        lastChange = c;
        auto* l = engine.sequencers();
        auto* q = current();

        if (engine.pendingPreset.load() != shownPreset || l == nullptr || (int) l->size() != shownCount || q == nullptr || q->targets.size() != shownTargets
             || (rows.size() > 0 && &rows[0]->target != q->targets[0].get()))
            rebuild();
    }

    if (auto* q = current())
    {
        onBtn.setToggleState (q->on.load(), dontSendNotification);
        notesBtn.setToggleState (q->toNotes.load(), dontSendNotification);
    }

    notesBtn.setEnabled (hertzIn (readingAt (0).value) > 0.0f);

    if (touching)
        checkTouch();

    assignBtn.setButtonText (touching ? "Move a knob now...  (cancel)" : "+ Assign to a knob...");
    assignBtn.setColour (TextButton::buttonColourId, touching ? amber.withAlpha (0.45f) : panelHi);
    bars->repaint();
}

void SequencerPanel::assign (int section, int uid, int param)
{
    auto* s = engine.findSlot (section, uid);
    if (s == nullptr) return;
    const auto what = s->plugin->getName() + ": " + parameterName (*s, param);
    setStatus (engine.addSeqTarget (chosen, section, uid, param) ? "Sequencer " + String (chosen + 1) + "  ->  " + what
                                                                  : what + " already has a sequencer");
}

void SequencerPanel::showAssignMenu()
{
    PopupMenu m;
    m.addItem (1, "Move a knob in a plugin window...");
    m.addSeparator();
    struct Item { int section, uid, param; };
    std::vector<Item> items;

    for (int sec = secInput; sec < numSections; ++sec)
        if (auto* c = engine.getChain (sec))
            for (auto& s : c->slots)
            {
                PopupMenu sub;
                auto& ps = s->plugin->getParameters();

                for (int i = 0; i < ps.size() && sub.getNumItems() < 400; ++i)
                    if (ps.getUnchecked (i)->isAutomatable() && ! ps.getUnchecked (i)->getName (16).startsWith ("MIDI CC"))
                    {
                        items.push_back ({ sec, s->uid, i });
                        sub.addItem (100 + (int) items.size() - 1, ps.getUnchecked (i)->getName (48));
                    }

                m.addSubMenu (Engine::sectionName (sec) + ":  " + s->plugin->getName(), sub, sub.getNumItems() > 0);
            }

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&assignBtn),
                     [safe = Component::SafePointer<SequencerPanel> (this), items] (int r)
                     {
                         if (safe == nullptr) return;
                         if (r == 1) safe->beginTouch();
                         if (r >= 100 && r - 100 < (int) items.size()) { const auto& i = items[(size_t) (r - 100)]; safe->assign (i.section, i.uid, i.param); }
                     });
}

void SequencerPanel::beginTouch()
{
    watched.clear();

    for (int sec = secInput; sec < numSections; ++sec)
        if (auto* c = engine.getChain (sec))
            for (auto& s : c->slots)
            {
                Watched w { sec, s->uid, {} };
                for (auto* p : s->plugin->getParameters()) w.values.push_back (p->getValue());
                watched.push_back (std::move (w));
            }

    touching = true;
    setStatus ("Open a plugin and move the knob you want the sequencer to turn...");
}

void SequencerPanel::checkTouch()
{
    auto* list = engine.sequencers();
    if (list == nullptr) { touching = false; return; }

    for (auto& w : watched)
        if (auto* s = engine.findSlot (w.section, w.uid))
        {
            auto& ps = s->plugin->getParameters();

            for (int i = 0; i < jmin (ps.size(), (int) w.values.size()); ++i)
            {
                if (std::abs (ps.getUnchecked (i)->getValue() - w.values[(size_t) i]) < 0.01f || ! ps.getUnchecked (i)->isAutomatable()
                     || ps.getUnchecked (i)->getName (16).startsWith ("MIDI CC"))
                    continue;

                bool ours = false;      // it moves because a sequencer moves it
                for (auto& q : *list)
                    for (auto& t : q->targets) ours = ours || (t->section == w.section && t->slot == w.uid && t->param == i);
                if (ours) continue;

                touching = false;
                assign (w.section, w.uid, i);
                return;
            }
        }
}

void SequencerPanel::showShapeMenu()
{
    PopupMenu m;
    const StringArray names { "All down", "All up", "Up", "Down", "Hill", "Every other", "Slicer", "Random" };
    for (int i = 0; i < names.size(); ++i) m.addItem (i + 1, names[i]);

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&shapeBtn), [safe = Component::SafePointer<SequencerPanel> (this)] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto* q = safe->current();
        if (q == nullptr) return;
        const int n = q->steps.load();
        auto& rnd = Random::getSystemRandom();
        static const int slicer[16] = { 1, 0, 1, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1 };

        for (int i = 0; i < StepSequencer::maxSteps; ++i)
        {
            const float t = n > 1 ? (float) (i % n) / (float) (n - 1) : 0.0f;
            const float v[] = { 0.0f, 1.0f, t, 1.0f - t, 1.0f - std::abs (2.0f * t - 1.0f), (i & 1) ? 0.0f : 1.0f, (float) slicer[i % 16], rnd.nextFloat() };
            q->values[(size_t) i] = v[r - 1];
        }

        safe->snapToNotes();
    });
}

void SequencerPanel::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (panel.withAlpha (0.9f));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (line);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);
    g.setColour (green);
    g.fillRoundedRectangle (r.removeFromTop (3.0f).reduced (8.0f, 0.0f).translated (0.0f, 1.0f), 1.5f);
}

void SequencerPanel::resized()
{
    auto r = getLocalBounds().reduced (10, 9);
    auto top = r.removeFromTop (26);

    for (auto* b : tabs)
    {
        b->setBounds (top.removeFromLeft (30));
        top.removeFromLeft (3);
    }

    addBtn.setBounds (top.removeFromLeft (104));
    r.removeFromTop (6);

    auto right = r.removeFromRight (jmin (330, r.getWidth() / 3));
    r.removeFromRight (10);
    top.removeFromRight (right.getWidth() + 10);
    top.removeFromLeft (14);

    removeBtn.setBounds (top.removeFromRight (70));     top.removeFromRight (4);
    shapeBtn.setBounds (top.removeFromRight (74));      top.removeFromRight (10);
    notesBtn.setBounds (top.removeFromRight (56));      top.removeFromRight (4);
    onBtn.setBounds (top.removeFromLeft (44));          top.removeFromLeft (6);
    const int w = jmax (40, (top.getWidth() - 12) / 4);
    steps.setBounds (top.removeFromLeft (w));           top.removeFromLeft (4);
    rate.setBounds (top.removeFromLeft (w));            top.removeFromLeft (4);
    direction.setBounds (top.removeFromLeft (w));       top.removeFromLeft (4);
    glide.setBounds (top.removeFromLeft (w));
    bars->setBounds (r);

    assignBtn.setBounds (right.withY (9).withHeight (26));
    right.removeFromTop (3);
    view.setBounds (right);
    rowHolder.setSize (jmax (10, right.getWidth() - 12), rows.size() * 44);

    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, i * 44, rowHolder.getWidth(), 42);
}

} // namespace rack
