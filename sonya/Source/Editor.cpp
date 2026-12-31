#include "Plugin.h"

namespace sonya
{
using namespace brand;

static Colour bandColour (int i)
{
    static const Colour c[] = { colours::neon, colours::green, colours::purple.brighter (0.45f), colours::red, colours::royal.brighter (0.3f),
                                colours::neon.withRotatedHue (-0.12f), colours::green.withRotatedHue (0.08f), colours::purple.withRotatedHue (0.12f).brighter (0.3f) };
    return c[i % 8];
}

static const char* const shapeNames[] = { "", "Low cut", "Low shelf", "Bell", "High shelf", "High cut", "Bandpass", "Band reject", "Tilt" };

//==============================================================================
// The sound behind, what Sonya takes away hanging from the middle line, and the curve that says where
// she listens harder. The bands are the dots on it.
class Graph final : public Component,
                    public SettableTooltipClient
{
public:
    explicit Graph (Sonya& s) : proc (s)
    {
        setTooltip ("Double-click: add a band. Drag it: where, and how much more or less to calm there. Wheel: width.\n"
                    "Shift: fine.  Ctrl + drag: width.  Alt + drag: hear it.  Ctrl + wheel: left / right or mid / side.  Right-click: shapes");
        spectrum.fill (-120.0f);
    }

    ~Graph() override                   { proc.listenBand = -1; }

    std::function<void()> onSelect;
    int selected = -1;

    void select (int b)
    {
        if (b != selected) { selected = proc.uiBand = b; if (onSelect) onSelect(); }
    }

    void update()
    {
        for (size_t k = 0; k < Suppressor::points; ++k)
        {
            const float v = proc.engine.uiSpectrum[k].load (std::memory_order_relaxed);
            spectrum[k] += (v > spectrum[k] ? 0.6f : 0.18f) * (v - spectrum[k]);
            for (size_t c = 0; c < 2; ++c)
                cut[c][k] += 0.6f * (proc.engine.uiCut[c][k].load (std::memory_order_relaxed) - cut[c][k]);
        }

        if (selected >= 0 && proc.band (selected).type == bandNone)
            select (-1);

        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        const auto s = proc.settings();
        const bool active = proc.value (id::on) > 0.5f;
        g.setColour (colours::panel.withAlpha (0.92f));
        g.fillRoundedRectangle (r, 12.0f);

        Path edge;
        edge.addRoundedRectangle (r, 12.0f);
        Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (edge);

        g.setFont (ui (11.0f));
        for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const float x = xOf (hz);
            g.setColour (colours::line.withMultipliedAlpha (0.45f));
            g.drawVerticalLine (roundToInt (x), 0.0f, r.getHeight());
            g.setColour (colours::dim);
            g.drawText (hz < 1000.0f ? String (roundToInt (hz)) : String (roundToInt (hz / 1000.0f)) + "k", Rectangle<float> (x - 20.0f, r.getHeight() - 18.0f, 40.0f, 14.0f), Justification::centred);
        }
        for (int db = 10; db >= -30; db -= 10)
        {
            g.setColour (colours::line.withMultipliedAlpha (db == 0 ? 1.6f : 0.45f));
            g.drawHorizontalLine (roundToInt (yOf ((float) db)), 0.0f, r.getWidth());
            g.setColour (colours::dim);
            g.drawText (String (db), Rectangle<float> (6.0f, yOf ((float) db) - 14.0f, 30.0f, 13.0f), Justification::centredLeft);
        }

        // the sound itself, with the usual slope of music taken out
        Path sound;
        sound.startNewSubPath (0.0f, r.getHeight());
        for (int k = 0; k < Suppressor::points; k += 2)
        {
            const float hz = Suppressor::gridHz ((float) k), db = spectrum[(size_t) k] + 3.0f * std::log2 (hz / 1000.0f);
            sound.lineTo (xOf (hz), jmap (jlimit (-85.0f, 0.0f, db), -85.0f, 0.0f, r.getHeight(), r.getHeight() * 0.08f));
        }
        sound.lineTo (r.getWidth(), r.getHeight());
        sound.closeSubPath();
        g.setGradientFill (ColourGradient (colours::royal.withAlpha (0.42f), 0, r.getHeight() * 0.2f, colours::purple.withAlpha (0.10f), 0, r.getHeight(), false));
        g.fillPath (sound);

        if (s.maxCut < 40.0f)       // no cut goes below this
        {
            const float y = yOf (-s.maxCut);
            g.setColour (colours::background.withAlpha (0.55f));
            g.fillRect (Rectangle<float> (0.0f, y, r.getWidth(), r.getHeight() - y));
            g.setColour (colours::dim.withAlpha (0.7f));
            g.drawHorizontalLine (roundToInt (y), 0.0f, r.getWidth());
        }

        // what is being taken away: candlelight
        const bool two = differ();
        for (size_t c = two ? 2 : 1; c-- > 0;)
        {
            const Colour light = ! active ? colours::dim : c == 0 ? colours::amber : colours::purple.brighter (0.4f);
            Path p;
            p.startNewSubPath (xOf (20.0f), yOf (0.0f));
            for (int k = 0; k < Suppressor::points; ++k)
            {
                const float left = 1.0f - s.mix + s.mix * Decibels::decibelsToGain (-cut[c][(size_t) k]);
                p.lineTo (xOf (Suppressor::gridHz ((float) k)), yOf (Decibels::gainToDecibels (left, -60.0f)));
            }
            auto line = p;
            p.lineTo (r.getWidth(), yOf (0.0f));
            p.closeSubPath();
            g.setGradientFill (ColourGradient (light.withAlpha (0.55f), 0, yOf (0.0f), light.withAlpha (0.12f), 0, yOf (-26.0f), false));
            g.fillPath (p);
            g.setColour (light.withAlpha (0.25f));
            g.strokePath (line, PathStrokeType (5.0f));
            g.setColour (light);
            g.strokePath (line, PathStrokeType (1.6f));
        }

        // the bands: their sum, and the chosen one by itself
        bool sides = false;
        for (auto& b : s.bands) sides |= b.type != bandNone && b.on && std::abs (b.focus) > 0.005f;
        for (int ch = sides ? 1 : 0; ch >= 0; --ch)
        {
            g.setColour (ch == 0 ? colours::text.withAlpha (0.9f) : colours::dim.withAlpha (0.8f));
            g.strokePath (curve ([&s, ch] (float hz) { float v = 0; for (auto& b : s.bands) if (b.on && b.type != bandNone) v += b.response (hz) * b.forChannel (ch); return v; }), PathStrokeType (1.8f));
        }

        if (selected >= 0)
        {
            const auto b = s.bands[(size_t) selected];
            auto p = curve ([&b] (float hz) { return b.response (hz); });
            p.lineTo (r.getWidth(), yOf (0.0f));
            p.lineTo (0.0f, yOf (0.0f));
            p.closeSubPath();
            g.setColour (bandColour (selected).withAlpha (0.16f));
            g.fillPath (p);
        }

        int count = 0;
        for (int i = 0; i < Settings::maxBands; ++i)
        {
            const auto& b = s.bands[(size_t) i];
            if (b.type == bandNone) continue;
            ++count;
            const auto at = nodeAt (b);
            const auto c = b.on ? bandColour (i) : colours::dim;
            const float size = i == selected ? 22.0f : 18.0f;
            const auto dot = Rectangle<float> (size, size).withCentre (at);
            g.setColour (c.withAlpha (0.22f));
            g.fillEllipse (dot.expanded (5.0f));
            g.setColour (b.on ? c.darker (0.5f) : colours::panelHi);
            g.fillEllipse (dot);
            g.setColour (i == selected ? colours::text : c);
            g.drawEllipse (dot, i == selected ? 2.0f : 1.5f);
            g.setFont (ui (12.0f, true));
            g.setColour (colours::text);
            g.drawText (String (i + 1), dot, Justification::centred);
        }

        paintWords (g, r, s, active, count);
        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

    //==============================================================================
    void mouseDown (const MouseEvent& m) override
    {
        const int hit = bandUnder (m.position);
        dragging = -1;

        if (m.mods.isPopupMenu())
        {
            if (hit >= 0) select (hit);
            showMenu (hit, m.position);
            return;
        }

        select (hit);
        if (hit < 0) return;

        dragging = hit;
        start = proc.band (hit);
        for (int f : { id::bandFreq, id::bandDepth, id::bandQ }) parameter (hit, f).beginChangeGesture();
        if (m.mods.isAltDown()) listen (hit);
    }

    void mouseDrag (const MouseEvent& m) override
    {
        if (dragging < 0) return;

        const float speed = m.mods.isShiftDown() ? 0.15f : 1.0f;
        const auto moved = m.getOffsetFromDragStart().toFloat() * speed;

        if (m.mods.isCommandDown())
        {
            put (id::bandQ, start.q * std::exp2 (-moved.y / 50.0f));
        }
        else
        {
            put (id::bandFreq, start.freq * std::exp2 (moved.x / (float) getWidth() * octaves));
            if (start.hasDepth()) put (id::bandDepth, start.depth - moved.y * (top - bottom) / (float) getHeight());
        }

        if (m.mods.isAltDown()) listen (dragging);
        else                    proc.listenBand = -1;
    }

    void mouseUp (const MouseEvent&) override
    {
        if (dragging >= 0)
            for (int f : { id::bandFreq, id::bandDepth, id::bandQ }) parameter (dragging, f).endChangeGesture();
        dragging = -1;
        proc.listenBand = -1;
    }

    void mouseDoubleClick (const MouseEvent& m) override
    {
        if (m.mods.isPopupMenu()) return;

        if (const int hit = bandUnder (m.position); hit >= 0)
        {
            proc.setParameter (id::band (hit, id::bandOn), proc.band (hit).on ? 0.0f : 1.0f);
            return;
        }

        const float hz = hzOf (m.position.x);
        add (m.mods.isCommandDown() ? bandPass : hz < 45.0f ? bandLowCut : hz > 12000.0f ? bandHighCut : bandBell, m.position);
    }

    void mouseWheelMove (const MouseEvent& m, const MouseWheelDetails& w) override
    {
        int b = bandUnder (m.position);
        if (b < 0) b = selected;
        if (b < 0) return;

        const auto now = proc.band (b);
        const float d = w.deltaY * (m.mods.isShiftDown() ? 0.3f : 1.0f);

        if (m.mods.isCommandDown())     proc.setParameter (id::band (b, id::bandFocus), jlimit (-1.0f, 1.0f, now.focus + d * 0.5f));
        else if (! now.isCut())         proc.setParameter (id::band (b, id::bandQ), jlimit (0.1f, 12.0f, now.q * std::exp2 (d * 1.5f)));
        else if (wheel += d; std::abs (wheel) > 0.2f)
        {
            proc.setParameter (id::band (b, id::bandSlope), (float) jlimit (0, 3, now.slope + (wheel > 0 ? 1 : -1)));
            wheel = 0.0f;
        }
    }

private:
    static constexpr float top = 24.0f, bottom = -40.0f, octaves = 10.0f;

    float xOf (float hz) const          { return std::log2 (hz / 20.0f) / octaves * (float) getWidth(); }
    float hzOf (float x) const          { return jlimit (20.0f, 20000.0f, 20.0f * std::exp2 (x / (float) getWidth() * octaves)); }
    float yOf (float db) const          { return (top - jlimit (bottom - 5.0f, top + 5.0f, db)) / (top - bottom) * (float) getHeight(); }
    float dbOf (float y) const          { return top - y / (float) getHeight() * (top - bottom); }
    Point<float> nodeAt (const Band& b) const       { return { xOf (b.freq), yOf (b.hasDepth() ? b.depth : 0.0f) }; }
    RangedAudioParameter& parameter (int b, int f) const    { return *proc.params.getParameter (id::band (b, f)); }

    void put (int field, float v)
    {
        auto& p = parameter (dragging, field);
        p.setValueNotifyingHost (p.convertTo0to1 (p.getNormalisableRange().getRange().clipValue (v)));
    }

    void listen (int b)     { proc.listenDelta = true; proc.listenBand = b; }

    bool differ() const
    {
        for (size_t k = 0; k < Suppressor::points; ++k)
            if (std::abs (cut[0][k] - cut[1][k]) > 0.1f) return true;
        return false;
    }

    template <class F> Path curve (F&& f) const
    {
        Path p;
        for (float x = 0.0f; x <= (float) getWidth(); x += 3.0f)
        {
            const float y = yOf (f (20.0f * std::exp2 (x / (float) getWidth() * octaves)));
            x <= 0.0f ? p.startNewSubPath (x, y) : p.lineTo (x, y);
        }
        return p;
    }

    int bandUnder (Point<float> p) const
    {
        int best = -1;
        float closest = 16.0f;
        for (int i = 0; i < Settings::maxBands; ++i)
            if (const auto b = proc.band (i); b.type != bandNone)
                if (const float d = nodeAt (b).getDistanceFrom (p); d < closest || (i == selected && d < 14.0f)) { closest = d; best = i; }
        return best;
    }

    void add (int type, Point<float> p)
    {
        const float db = jlimit (-20.0f, 20.0f, dbOf (p.y));
        if (const int b = proc.addBand (type, hzOf (p.x), type == bandPass ? 0.0f : db); b >= 0)
            select (b);
    }

    void showMenu (int hit, Point<float> p)
    {
        PopupMenu m;
        m.addSectionHeader (hit >= 0 ? "Band " + String (hit + 1) : "Add a band here");
        const auto b = hit >= 0 ? proc.band (hit) : Band();
        for (int t = bandLowCut; t < numBandTypes; ++t) m.addItem (t, shapeNames[t], true, hit >= 0 && b.type == t);
        if (hit >= 0)
        {
            m.addSeparator();
            m.addItem (100, "On", true, b.on);
            m.addItem (101, "Delete");
        }
        m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (Rectangle<int> (1, 1).withPosition (localPointToGlobal (p).toInt())),
                         [safe = SafePointer<Graph> (this), hit, p] (int r)
                         {
                             if (safe == nullptr || r == 0) return;
                             if (hit < 0)          safe->add (r, p);
                             else if (r == 100)    safe->proc.setParameter (id::band (hit, id::bandOn), safe->proc.band (hit).on ? 0.0f : 1.0f);
                             else if (r == 101)    safe->proc.removeBand (hit);
                             else                  safe->proc.setParameter (id::band (hit, id::bandType), (float) r);
                         });
    }

    void paintWords (Graphics& g, Rectangle<float> r, const Settings& s, bool active, int count) const
    {
        auto words = r.reduced (44.0f, 8.0f).removeFromTop (22.0f);
        int at = 0;
        float most = 0.0f;
        for (int k = 0; k < Suppressor::points; ++k)
            for (auto& c : cut)
                if (c[(size_t) k] > most) { most = c[(size_t) k]; at = k; }

        g.setFont (display (20.0f));
        const float hz = Suppressor::gridHz ((float) at);
        if (! active)
        {
            g.setColour (colours::dim);
            g.drawText ("off", words, Justification::centredLeft);
        }
        else if (most > 0.5f)
        {
            const int note = roundToInt (69.0f + 12.0f * std::log2 (hz / 440.0f));
            g.setColour (colours::amber);
            g.drawText (String (-most, 1) + " dB at " + mysh::Layout::hertz (hz, 0) + "  " + MidiMessage::getMidiNoteName (note, true, true, 4), words, Justification::centredLeft);
        }
        else
        {
            g.setColour (colours::dim);
            g.drawText ("nothing sticks out", words, Justification::centredLeft);
        }

        g.setFont (ui (13.0f));
        const bool heard = s.key && ! proc.keyMissing;
        g.setColour (proc.keyMissing ? colours::red : colours::green);
        if (proc.keyMissing || heard)
            g.drawText (heard ? "listening to the sidechain" : "no sidechain connected: listening to the input", words, Justification::centredRight);
        else if (count == 0)
        {
            g.setColour (colours::dim);
            g.drawText ("double-click to add a band", words, Justification::centredRight);
        }
    }

    Sonya& proc;
    std::array<float, Suppressor::points> spectrum;
    std::array<std::array<float, Suppressor::points>, 2> cut {};
    int dragging = -1;
    Band start;
    float wheel = 0.0f;
};

//==============================================================================
// The chosen band in numbers
class BandStrip final : public Component
{
public:
    BandStrip (Sonya& s, mysh::EditorBase& e) : proc (s), editor (e)
    {
        for (int i = 1; i < numBandTypes; ++i) shape.addItem (shapeNames[i], i + 1);
        slope.addItemList ({ "6 dB/oct", "12 dB/oct", "24 dB/oct", "48 dB/oct" }, 1);
        shape.setTooltip ("The band's shape");
        slope.setTooltip ("How steep");
        power.setClickingTogglesState (true);
        power.setColour (TextButton::buttonOnColourId, colours::neon.withAlpha (0.38f));
        power.setTooltip ("Off: the band stops steering, Sonya still works there");
        hearCut.setTooltip ("Hold: hear what is being taken away around this band");
        hearArea.setTooltip ("Hold: hear only this band's part of the sound");
        hearCut.onStateChange = hearArea.onStateChange = [this]
        {
            const bool c = hearCut.isDown(), a = hearArea.isDown();
            if (c || a) { proc.listenDelta = c; proc.listenBand = band; heard = true; }
            else if (heard) { proc.listenBand = -1; heard = false; }
        };
        remove.onClick = [this] { if (band >= 0) proc.removeBand (band); };

        const char* const tips[] = { "Where. Type 6300, 6.3k or 6k3", "Up: calm more here. Down: leave it alone", "Width: higher is narrower",
                                     "Left / right, or mid / side: which one the band is for" };
        for (size_t i = 0; i < 4; ++i)
        {
            auto& b = boxes[i];
            b.setSliderStyle (Slider::LinearBar);
            b.setTooltip (tips[i]);
            b.setColour (Slider::textBoxTextColourId, colours::text);
            b.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
            b.onRightClick = [this, i] { if (band >= 0 && i < 2) editor.showLearnMenu (proc.knobTarget (id::band (band, i == 0 ? id::bandFreq : id::bandDepth)), boxes[i]); };
            addAndMakeVisible (b);
        }
        for (auto* c : std::initializer_list<Component*> { &power, &shape, &slope, &hearCut, &hearArea, &remove }) addAndMakeVisible (*c);
        show (-1);
    }

    void show (int b)
    {
        band = b;
        powerAtt.reset(); shapeAtt.reset(); slopeAtt.reset();
        for (auto& a : atts) a.reset();
        for (auto* c : getChildren()) c->setVisible (b >= 0);

        if (b >= 0)
        {
            using S = AudioProcessorValueTreeState;
            powerAtt = std::make_unique<S::ButtonAttachment> (proc.params, id::band (b, id::bandOn), power);
            slopeAtt = std::make_unique<S::ComboBoxAttachment> (proc.params, id::band (b, id::bandSlope), slope);
            shapeAtt = std::make_unique<ParameterAttachment> (*proc.params.getParameter (id::band (b, id::bandType)), [this] (float v) { shape.setSelectedId (roundToInt (v) + 1, dontSendNotification); });
            shape.onChange = [this] { if (shapeAtt != nullptr) shapeAtt->setValueAsCompleteGesture ((float) (shape.getSelectedId() - 1)); };
            shapeAtt->sendInitialUpdate();
            const int fields[] = { id::bandFreq, id::bandDepth, id::bandQ, id::bandFocus };
            for (size_t i = 0; i < 4; ++i)
            {
                atts[i] = std::make_unique<S::SliderAttachment> (proc.params, id::band (b, fields[i]), boxes[i]);
                auto* p = proc.params.getParameter (id::band (b, fields[i]));
                boxes[i].setDoubleClickReturnValue (i > 0, p->convertFrom0to1 (p->getDefaultValue()));
                boxes[i].setColour (Slider::trackColourId, bandColour (b));
            }
        }
        update();
        repaint();
    }

    void update()
    {
        if (band < 0) return;
        const auto b = proc.band (band);
        slope.setVisible (b.isCut());
        boxes[2].setVisible (! b.isCut());
        boxes[1].setEnabled (b.hasDepth());
        boxes[1].setAlpha (b.hasDepth() ? 1.0f : 0.35f);
        power.setButtonText (b.on ? "ON" : "OFF");
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds();
        if (band < 0)
        {
            g.setColour (colours::dim);
            g.setFont (ui (13.0f));
            g.drawText ("Up to eight bands tell Sonya where to listen harder and what to leave alone.  Double-click the graph for the first one, right-click for shapes.", r.reduced (12, 0), Justification::centredLeft);
            return;
        }
        g.setColour (bandColour (band));
        const auto dot = Rectangle<float> (22.0f, 22.0f).withCentre ({ 22.0f, (float) getHeight() * 0.5f + 7.0f });
        g.fillEllipse (dot);
        g.setColour (colours::background);
        g.setFont (ui (13.0f, true));
        g.drawText (String (band + 1), dot, Justification::centred);

        g.setFont (ui (11.0f, true));
        g.setColour (colours::dim);
        const char* const titles[] = { "FREQUENCY", "DEPTH", proc.band (band).isCut() ? "SLOPE" : "Q", proc.value (id::stereo) > 0.5f ? "MID / SIDE" : "LEFT / RIGHT" };
        for (size_t i = 0; i < 4; ++i)
            g.drawText (titles[i], boxes[i].getBounds().withY (2).withHeight (14), Justification::centred);
        g.drawText ("SHAPE", shape.getBounds().withY (2).withHeight (14), Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedTop (17).withTrimmedBottom (5).reduced (8, 0);
        r.removeFromLeft (30);
        power.setBounds (r.removeFromLeft (52).reduced (2, 0));
        shape.setBounds (r.removeFromLeft (118).reduced (2, 0));
        remove.setBounds (r.removeFromRight (70).reduced (2, 0));
        hearArea.setBounds (r.removeFromRight (90).reduced (2, 0));
        hearCut.setBounds (r.removeFromRight (84).reduced (2, 0));
        const int w = r.getWidth() / 4;
        for (auto& b : boxes) b.setBounds (r.removeFromLeft (w).reduced (3, 0));
        slope.setBounds (boxes[2].getBounds());
    }

private:
    struct Box final : public Slider
    {
        std::function<void()> onRightClick;
        void mouseDown (const MouseEvent& m) override   { if (m.mods.isPopupMenu()) { if (onRightClick) onRightClick(); } else Slider::mouseDown (m); }
        void mouseDrag (const MouseEvent& m) override   { if (! m.mods.isPopupMenu()) Slider::mouseDrag (m); }
        void mouseUp (const MouseEvent& m) override     { if (! m.mods.isPopupMenu()) Slider::mouseUp (m); }
    };

    Sonya& proc;
    mysh::EditorBase& editor;
    int band = -1;
    bool heard = false;
    TextButton power { "ON" }, hearCut { "HEAR CUT" }, hearArea { "HEAR AREA" }, remove { "DELETE" };
    ComboBox shape, slope;
    std::array<Box, 4> boxes;
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> powerAtt;
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> slopeAtt;
    std::unique_ptr<ParameterAttachment> shapeAtt;
    std::array<std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment>, 4> atts;
};

//==============================================================================
class SonyaEditor final : public mysh::EditorBase
{
public:
    explicit SonyaEditor (Sonya& p) : EditorBase (p), proc (p), graph (p), strip (p, *this)
    {
        addAndMakeVisible (graph);
        addAndMakeVisible (strip);
        graph.onSelect = [this] { strip.show (graph.selected); };
        graph.select (p.uiBand);

        const auto n = colours::neon, a = colours::amber, v = colours::purple.brighter (0.3f), b = colours::royal, gr = colours::green;
        top = { &addSwitch (Sonya::swOn, "EFFECT", "On / off, without a click and without a jump in time", n),
                &addSwitch (Sonya::swDelta, "DELTA", "Hear only what is being taken away", a),
                &addSwitch (Sonya::swKey, "SIDECHAIN", "Listen to the sidechain instead: what's loud there makes room here. In GuitaRack that's the mic", gr),
                &addSwitch (Sonya::swKeyListen, "HEAR IT", "Hear the sidechain itself", gr) };
        mode = &addChoices (id::mode, { "SOFT", "HARD" }, { "Only what sticks out of its surroundings, the same whether you play quietly or loud",
                                                            "Over a fixed level: loud playing is calmed more. Stronger, and right for the sidechain" }, n);
        ab = &addSwitch (Sonya::swAB, "A", "Compare two settings", v);
        for (auto* t : { &copy, &undo, &redo, &more }) addAndMakeVisible (*t);
        copy.setTooltip ("Copy these settings to the other side");
        copy.onClick = [this] { proc.copyToOther(); };
        undo.onClick = [this] { proc.undo(); };
        redo.onClick = [this] { proc.redo(); };
        more.setTooltip ("Stereo, tilt and limits: show or hide");
        more.onClick = [this] { proc.showMore = ! proc.showMore; resized(); repaint(); };

        knobs = { &addKnob (id::depth, "DEPTH", a, "How much is taken away. At the top, up to 40 dB"),
                  &addKnob (id::detail, "DETAIL", n, "Down: wide and gentle. Up: narrow and deep, single whistles and overtones"),
                  &addKnob (id::attack, "ATTACK", n, "How fast it closes. Up: the pick gets through first. Highs always react faster than lows"),
                  &addKnob (id::release, "RELEASE", n, "How slowly it lets go"),
                  &addKnob (id::mix, "MIX", b, "Calmed against untouched"),
                  &addKnob (id::out, "OUT", b, "Level after everything", true) };

        live = &addSwitch (Sonya::swLive, "LIVE", "No delay at all, for playing. It reacts a little later, because it can't see ahead", gr);
        linear = &addSwitch (Sonya::swLinear, "LINEAR", "Linear phase: for MIX in between and for mid / side. More delay; not while LIVE is on", v);
        quality = &addCombo (id::quality, "Quality", "How often the filter moves. High and Ultra need two and four times the power; LIVE always uses Normal");

        stereo = &addChoices (id::stereo, { "L / R", "M / S" }, { "Left and right", "Mid and side" }, v);
        side = { &addKnob (id::link, "LINK", v, "100%: both sides get the same. 0%: each for itself"),
                 &addKnob (id::focus, "FOCUS", v, "Down: only left, or mid. Up: only right, or side", true),
                 &addKnob (id::detailLow, "DETAIL", n, "Added to DETAIL below about 500 Hz", true),
                 &addKnob (id::attackLow, "ATTACK", n, "Added to ATTACK below about 500 Hz", true),
                 &addKnob (id::releaseLow, "RELEASE", n, "Added to RELEASE below about 500 Hz", true),
                 &addKnob (id::detailHigh, "DETAIL", n, "Added to DETAIL above about 2 kHz", true),
                 &addKnob (id::attackHigh, "ATTACK", n, "Added to ATTACK above about 2 kHz", true),
                 &addKnob (id::releaseHigh, "RELEASE", n, "Added to RELEASE above about 2 kHz", true),
                 &addKnob (id::maxCut, "MAX CUT", a, "No frequency is turned down further than this, however hard you push DEPTH"),
                 &addKnob (id::trim, "WET TRIM", b, "Level of the calmed sound, before MIX", true) };

        setResizable (true, true);
        setResizeLimits (1080, 700, 2400, 1600);
        setSize (1200, 790);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        const int widths[] = { 80, 72, 98, 78 };
        for (size_t i = 0; i < 4; ++i) top[i]->setBounds (row.removeFromLeft (widths[i]).reduced (2, 1));
        row.removeFromLeft (8);
        mode->setBounds (row.removeFromLeft (130));
        row.removeFromLeft (8);
        ab->setBounds (row.removeFromLeft (38).reduced (2, 1));
        copy.setBounds (row.removeFromLeft (54).reduced (2, 1));
        undo.setBounds (row.removeFromLeft (54).reduced (2, 1));
        redo.setBounds (row.removeFromLeft (54).reduced (2, 1));

        auto k = c.removeFromBottom (128);
        c.removeFromBottom (8);
        panels = { k };
        k.reduce (10, 6);
        auto right = k.removeFromRight (264).reduced (6, 4);
        spread (k, std::vector<Component*> (knobs.begin(), knobs.end()), 2);
        auto line = right.removeFromTop (34);
        const int third = line.getWidth() / 3;
        live->setBounds (line.removeFromLeft (third).reduced (3, 2));
        linear->setBounds (line.removeFromLeft (third).reduced (3, 2));
        more.setBounds (line.reduced (3, 2));
        right.removeFromTop (8);
        quality->setBounds (right.removeFromTop (46).withWidth (128).translated (3, 0));
        delayArea = right.withY (quality->getY()).withHeight (46).withTrimmedLeft (142);

        for (auto* s : side) s->setVisible (proc.showMore);
        stereo->setVisible (proc.showMore);
        titles.clear();
        more.setButtonText (proc.showMore ? "LESS" : "MORE");

        if (proc.showMore)
        {
            auto p = c.removeFromRight (264);
            c.removeFromRight (8);
            panels.push_back (p);
            p.reduce (8, 8);
            stereo->setBounds (p.removeFromTop (28).reduced (4, 0));
            p.removeFromTop (6);
            const int h = (p.getHeight() - 2 * 18) / 4;
            spread (p.removeFromTop (h), { side[0], side[1] });
            titles.push_back ({ "TILT: LOWS", p.removeFromTop (18) });
            spread (p.removeFromTop (h), { side[2], side[3], side[4] });
            titles.push_back ({ "TILT: HIGHS", p.removeFromTop (18) });
            spread (p.removeFromTop (h), { side[5], side[6], side[7] });
            spread (p, { side[8], side[9] });
        }

        auto s = c.removeFromBottom (50);
        panels.push_back (s);
        strip.setBounds (s);
        c.removeFromBottom (8);
        graph.setBounds (c);
    }

    void paint (Graphics& g) override
    {
        EditorBase::paint (g);
        g.setFont (ui (11.0f, true));
        g.setColour (colours::neon.withAlpha (0.8f));
        for (auto& [text, area] : titles) g.drawText (text, area, Justification::centred);

        g.setColour (colours::dim);
        g.setFont (ui (12.0f));
        const double ms = 1000.0 * proc.getLatencySamples() / jmax (1.0, proc.getSampleRate());
        g.drawText (ms > 0.0 ? "Delay: " + String (ms, 0) + " ms" : String ("No delay"), delayArea.withTrimmedTop (17).withHeight (28), Justification::centredLeft);
    }

    void tick (float) override
    {
        graph.update();
        strip.update();
        ab->setButtonText (proc.isB() ? "B" : "A");
        undo.setEnabled (proc.canUndo());
        redo.setEnabled (proc.canRedo());
        const bool isLive = proc.value (id::live) > 0.5f;
        linear->setAlpha (isLive ? 0.35f : 1.0f);
        quality->setAlpha (isLive ? 0.35f : 1.0f);
        repaint (delayArea);
    }

private:
    Sonya& proc;
    Graph graph;
    BandStrip strip;
    std::array<mysh::LearnButton*, 4> top {};
    mysh::ChoiceButtons *mode, *stereo;
    mysh::LearnButton *ab, *live, *linear;
    mysh::LabelledCombo* quality;
    TextButton copy { "COPY" }, undo { "UNDO" }, redo { "REDO" }, more { "MORE" };
    std::array<mysh::Knob*, 6> knobs {};
    std::array<mysh::Knob*, 10> side {};
    std::vector<std::pair<const char*, Rectangle<int>>> titles;
    Rectangle<int> delayArea;
};

AudioProcessorEditor* Sonya::createEditor()     { return new SonyaEditor (*this); }
} // namespace sonya
