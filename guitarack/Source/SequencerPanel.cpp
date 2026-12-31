#include "SequencerPanel.h"

namespace rack
{
using namespace brand::colours;

static String parameterName (Slot& s, int param)
{
    auto& ps = s.plugin->getParameters();
    return isPositiveAndBelow (param, ps.size()) ? ps.getUnchecked (param)->getName (40) : String ("?");
}

// "220 Hz", "1.25 kHz", "1,250 Hz" -> Hz, or 0 if the text isn't a frequency
static float hertzIn (const String& text)
{
    const int unit = text.indexOfIgnoreCase ("hz");
    auto number = text.substring (0, jmax (0, unit)).trim();
    const bool kilo = number.endsWithIgnoreCase ("k");
    if (kilo) number = number.dropLastCharacters (1).trim();

    if (number.isEmpty() || ! number.containsOnly ("0123456789.,"))
        return 0.0f;

    const bool thousands = number.containsChar ('.') || (! kilo && number.fromLastOccurrenceOf (",", false, false).length() == 3);
    return number.replace (",", thousands ? "" : ".").getFloatValue() * (kilo ? 1000.0f : 1.0f);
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
struct SequencerPanel::Bars final : public Component
{
    explicit Bars (SequencerPanel& p) : panel (p)   { setMouseCursor (MouseCursor::PointingHandCursor); }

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
            q->values[(size_t) i] = valueAt (last.y + (e.position.y - last.y) * t);
        }

        last = e.position;
        repaint();
    }

    void mouseDown (const MouseEvent& e) override   { last = e.position; draw (e); }
    void mouseDrag (const MouseEvent& e) override   { draw (e); }

    SequencerPanel& panel;
    Point<float> last;

    struct Text { float at = -1.0f; Reading reading; };
    std::array<Text, StepSequencer::maxSteps> texts;
    AudioProcessorParameter* knob = nullptr;            // only valid while painting
    const AudioProcessorParameter* textsOf = nullptr;   // only compared
    float lo = 0.0f, hi = 0.0f;
    int age = 0;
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
    rate.addItemList (StepSequencer::rateNames(), 1);
    rate.setTooltip ("Length of one step");
    rate.onChange = [this] { if (auto* q = current()) q->rate = rate.getSelectedItemIndex(); };
    direction.addItemList ({ "Forwards", "Backwards", "There and back", "Random" }, 1);
    direction.onChange = [this] { if (auto* q = current()) q->direction = direction.getSelectedItemIndex(); };

    for (auto* c : std::initializer_list<Component*> { &addBtn, &onBtn, &removeBtn, &shapeBtn, &assignBtn, &steps, &glide, &rate, &direction, &view })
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

void SequencerPanel::showWhichIsRead()
{
    for (auto* row : rows)
        row->name.setColour (Label::textColourId, rows.size() > 1 && row->index == readIndex ? neon : brand::colours::text);

    bars->repaint();
}

void SequencerPanel::rebuild()
{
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
        onBtn.setToggleState (q->on.load(), dontSendNotification);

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

    for (int sec = secInput; sec <= secOutput; ++sec)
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

    for (int sec = secInput; sec <= secOutput; ++sec)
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
