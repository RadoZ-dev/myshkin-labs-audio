#include "Plugin.h"

namespace rsk
{
using namespace brand;

// Slices sit in the bottom left 4 x 4 pads, from the bottom left up. Just above them: PLAY,
// BACKWARDS, REC. Three ways a Launchpad numbers its pads:
int noteFor (int layout, int pad)
{
    const int slot = pad >= jobPlay ? 16 + pad - jobPlay : pad, row = slot / 4, col = slot % 4;     // row 0 = bottom
    if (layout == padsProgrammer)  return 11 + 10 * row + col;
    if (layout == padsXY)          return 16 * (7 - row) + col;
    return 36 + slot;                                       // drum rack: each 4 x 4 block runs on by itself
}

int padFor (int layout, int note)
{
    for (int p = 0; p < maxSlices; ++p)
        if (noteFor (layout, p) == note) return p;

    for (int j : { (int) jobPlay, (int) jobBack, (int) jobRec })
        if (noteFor (layout, j) == note) return j;

    return -1;
}

static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    l.choice (id::cutMode, "Cut", { "At transients", "Equal parts" }, 0);
    l.whole  (id::slices, "Pieces", 2, 16, 16, [] (int x, int) { return String (x); });
    l.number (id::sens, "Sensitivity", { 0.0f, 1.0f, 0.001f }, 0.5f, L::percent);
    l.choice (id::wait, "Recording starts", { "At once", "With the first note" }, 1);
    l.choice (id::held, "While a pad is held", { "Play once", "Repeat" }, 1);
    l.choice (id::reroll, "New glitch", { "With every press", "On every repeat too" }, 0);
    l.number (id::glitch, "Glitch", { 0.0f, 1.0f, 0.001f }, 0.5f, L::percent);
    l.number (id::fast, "Faster", { 0.0f, 1.0f, 0.001f }, 0.5f, L::percent);
    l.number (id::slow, "Slower", { 0.0f, 1.0f, 0.001f }, 0.3f, L::percent);
    l.number (id::octave, "Octave", { 0.0f, 1.0f, 0.001f }, 0.5f, L::percent);
    l.number (id::reverse, "Reverse", { 0.0f, 1.0f, 0.001f }, 0.5f, L::percent);
    l.whole  (id::times, "Up to", 2, 16, 8, [] (int x, int) { return "x " + String (x); });
    l.toggle (id::glitchLoop, "Glitch the whole loop", false);
    l.number (id::pitch, "Pitch", { -24.0f, 24.0f, 0.01f }, 0.0f, [] (float x, int) { return (x > 0 ? "+" : "") + String (x, 1) + " st"; });
    l.number (id::spread, "Spread", { 0.0f, 1.0f, 0.001f }, 0.4f, L::percent);
    l.number (id::dry, "Guitar", { 0.0f, 1.5f, 0.001f }, 1.0f, L::percent);
    l.number (id::wet, "Loop", { 0.0f, 1.5f, 0.001f }, 1.0f, L::percent);
    l.choice (id::pads, "Pads", { "Launchpad: Drums mode (from note 36)", "Launchpad Mini MK3: Programmer mode", "Launchpad Mini MK1 / MK2: X-Y" }, padsDrum);
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::rec, "Record", false);
    l.toggle (id::play, "Play loop (while held)", false);
    l.toggle (id::back, "Play backwards (while held)", false);
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "Raskol";
    s.extension = "rskpreset";
    s.switches = { { "Effect on/off", id::on, true }, { "REC", id::rec, true },
                   { "PLAY", id::play, true, false, true }, { "BACKWARDS", id::back, true, false, true } };
    s.knobs = { id::glitch, id::fast, id::slow, id::octave, id::reverse, id::times, id::pitch, id::slices, id::sens, id::spread, id::dry, id::wet };
    s.notInPresets = { id::pads };
    s.factory = {
        { "01 Split",                  {} },
        { "02 Clean pieces",           { { id::glitch, 0.0f } } },
        { "03 Fever",                  { { id::glitch, 1.0f }, { id::times, 16 }, { id::reroll, 1 }, { id::spread, 0.8f } } },
        { "04 Slow motion",            { { id::glitch, 0.9f }, { id::fast, 0.0f }, { id::slow, 1.0f }, { id::octave, 0.3f }, { id::reverse, 0.3f }, { id::times, 4 } } },
        { "05 Everything backwards",   { { id::glitch, 1.0f }, { id::fast, 0.0f }, { id::slow, 0.0f }, { id::octave, 0.0f }, { id::reverse, 1.0f } } },
        { "06 Octave choir",           { { id::glitch, 0.9f }, { id::fast, 0.0f }, { id::slow, 0.1f }, { id::octave, 1.0f }, { id::reverse, 0.1f } } },
        { "07 Whole loop in pieces",   { { id::glitchLoop, 1 }, { id::glitch, 0.6f }, { id::times, 4 } } },
        { "08 Machine, eight parts",   { { id::cutMode, 1 }, { id::slices, 8 }, { id::glitch, 0.4f }, { id::octave, 0.2f }, { id::times, 4 } } },
    };
    return s;
}

Raskol::Raskol() : PluginBase (describe(), parameters()) {}

void Raskol::noteReceived (const MidiMessage& m)
{
    const int pad = padFor (roundToInt (value (id::pads)), m.getNoteNumber());
    const bool down = m.isNoteOn();

    if (pad < 0)                 return;
    if (pad < maxSlices)         { if (down) engine.padDown (pad); else engine.padUp (pad); }
    else if (pad == jobPlay)     setSwitch (swPlay, down);
    else if (pad == jobBack)     setSwitch (swBack, down);
    else if (down)               setSwitch (swRec, ! switchOn (swRec));
}

void Raskol::onTimer()
{
    if (engine.full() && value (id::rec) > 0.5f)        // 30 seconds are up
        setParameter (id::rec, 0.0f);
}

void Raskol::render (AudioBuffer<float>& io, int numIn)
{
    Settings s;
    s.equal = value (id::cutMode) > 0.5f;           s.slices = roundToInt (value (id::slices));
    s.sensitivity = value (id::sens);               s.waitForNote = value (id::wait) > 0.5f;
    s.repeat = value (id::held) > 0.5f;             s.rerollEveryPass = value (id::reroll) > 0.5f;
    s.glitch = value (id::glitch);                  s.fast = value (id::fast);
    s.slow = value (id::slow);                      s.octave = value (id::octave);
    s.reverse = value (id::reverse);                s.maxTimes = roundToInt (value (id::times));
    s.glitchLoop = value (id::glitchLoop) > 0.5f;   s.pitch = value (id::pitch);
    s.spread = value (id::spread);                  s.dry = value (id::dry);
    s.wet = value (id::wet);                        s.on = switchOn (swOn); s.wetOnly = wetOnly();
    engine.process (io, numIn, s, switchOn (swRec), switchOn (swPlay), switchOn (swBack));
}

//==============================================================================
static Colour pieceColour (int i)
{
    static const Colour c[4] = { colours::neon, colours::purple.brighter (0.4f), colours::green, colours::royal.brighter (0.35f) };
    return c[i % 4];
}

// The loop, split where the axe fell.
class LoopView final : public Component
{
public:
    explicit LoopView (Raskol& p) : proc (p)        { setInterceptsMouseClicks (false, false); }
    void update()                                   { proc.engine.readView (view); repaint(); }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);
        const int state = proc.engine.uiState.load();
        auto inner = r.reduced (16.0f, 8.0f);
        auto head = inner.removeFromTop (40.0f);
        const float t = proc.engine.uiRecSeconds.load();
        const String title = state == 0 ? "Press REC and play" : state == 1 ? "Waiting for the first note" : state == 2 ? "Recording  " + String (t, 1) + " s"
                                        : String (view.seconds, 1) + " s in " + String (view.count) + (view.count == 1 ? " piece" : " pieces");
        drawGlowText (g, title, head, display (34.0f), state == 2 ? colours::red : state == 1 ? colours::amber : state == 3 ? colours::neon : colours::dim, Justification::centredLeft, 0.3f);

        const auto field = inner.withTrimmedTop (6.0f);
        const float gap = 5.0f, mid = field.getCentreY();

        if (view.count > 0)
        {
            const float ink = state == 3 ? 1.0f : 0.35f;

            for (int c = 0; c < Engine::columns; ++c)
            {
                const float at = ((float) c + 0.5f) / (float) Engine::columns;
                int piece = -1;
                while (piece + 1 < view.count && view.start[(size_t) piece + 1] <= at) ++piece;
                const float h = jmax (1.5f, jmin (1.0f, view.wave[(size_t) c] * 1.5f) * field.getHeight());
                const bool lit = piece >= 0 && proc.engine.uiPads[(size_t) piece].playing.load();
                // the halves of a split don't quite meet
                const float lean = piece >= 0 ? ((piece & 1) ? 1.0f : -1.0f) * gap * 0.6f : 0.0f;
                g.setColour ((piece < 0 ? colours::dim : pieceColour (piece)).withAlpha ((lit ? 1.0f : piece < 0 ? 0.2f : 0.5f) * ink));
                g.fillRect (Rectangle<float> (field.getWidth() / (float) Engine::columns - 0.5f, h).withCentre ({ field.getX() + field.getWidth() * at, mid + lean }));
            }

            g.setFont (ui (12.0f, true));

            for (int i = 0; i < view.count; ++i)
            {
                const float x = field.getX() + field.getWidth() * view.start[(size_t) i];
                Path crack;                                 // a crooked cut
                crack.startNewSubPath (x + 2.0f, field.getY());
                crack.lineTo (x - 2.5f, field.getY() + field.getHeight() * 0.35f);
                crack.lineTo (x + 2.0f, field.getY() + field.getHeight() * 0.6f);
                crack.lineTo (x - 1.0f, field.getBottom());
                g.setColour (Colours::white.withAlpha (0.55f * ink));
                g.strokePath (crack, PathStrokeType (1.3f));
                g.setColour (pieceColour (i).withAlpha (ink));
                g.drawText (String (i + 1), Rectangle<float> (x + 5.0f, field.getY() - 2.0f, 24.0f, 14.0f), Justification::centredLeft);
            }

            for (int k = 0; k <= maxSlices; ++k)
                if (auto& u = proc.engine.uiPads[(size_t) k]; u.playing.load())
                {
                    g.setColour (Colours::white);
                    g.fillRect (field.getX() + field.getWidth() * u.pos.load() - 1.0f, field.getY(), 2.0f, field.getHeight());
                }
        }

        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

    Engine::View view;

private:
    Raskol& proc;
};

// The same sixteen pads as on the Launchpad, for the mouse.
class PadGrid final : public Component
{
public:
    PadGrid (Raskol& p, LoopView& v) : proc (p), loop (v)   {}

    void paint (Graphics& g) override
    {
        for (int i = 0; i < maxSlices; ++i)
        {
            const auto r = pad (i).toFloat().reduced (3.0f);
            auto& u = proc.engine.uiPads[(size_t) i];
            const bool there = i < loop.view.count, lit = u.playing.load();
            const auto c = pieceColour (i);
            if (lit) { g.setColour (c.withAlpha (0.3f)); g.fillRoundedRectangle (r.expanded (4.0f), 9.0f); }
            g.setColour (lit ? c : there ? c.withAlpha (0.26f) : colours::panelHi);
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (there ? (lit ? colours::background : colours::text) : colours::dim.withAlpha (0.4f));
            g.setFont (ui (15.0f, true));
            g.drawText (String (i + 1), r.reduced (8.0f, 5.0f), Justification::topLeft);

            if (lit)        // what the dice did
            {
                const float s = u.speed.load();
                String t = s > 1.5f ? "x" + String (roundToInt (s)) : s < 0.75f ? "/" + String (roundToInt (1.0f / s)) : String();
                if (const int o = u.octave.load(); o != 0) t << (o > 0 ? " +oct" : " -oct");
                if (u.reverse.load()) t << " rev";
                g.setFont (ui (12.0f, true));
                g.drawText (t.trim(), r.reduced (6.0f, 5.0f), Justification::bottomRight);
            }
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        for (int i = 0; i < maxSlices; ++i)
            if (pad (i).contains (e.getPosition())) { held = i; proc.engine.padDown (i); }
    }

    void mouseUp (const MouseEvent&) override       { if (held >= 0) proc.engine.padUp (held); held = -1; }
    ~PadGrid() override                             { if (held >= 0) proc.engine.padUp (held); }

private:
    Rectangle<int> pad (int i) const
    {
        const int col = i % 4, row = 3 - i / 4;
        const int x0 = getWidth() * col / 4, x1 = getWidth() * (col + 1) / 4, y0 = getHeight() * row / 4, y1 = getHeight() * (row + 1) / 4;
        return { x0, y0, x1 - x0, y1 - y0 };
    }

    Raskol& proc;
    LoopView& loop;
    int held = -1;
};

class RaskolEditor final : public mysh::EditorBase
{
public:
    explicit RaskolEditor (Raskol& p) : EditorBase (p), loop (p), grid (p, loop)
    {
        addAndMakeVisible (loop);
        addAndMakeVisible (grid);
        on   = &addSwitch (Raskol::swOn, "EFFECT", "On / off", colours::neon);
        rec  = &addSwitch (Raskol::swRec, "REC", "Press: record. Press again: stop and cut. Nothing plays until you ask for it", colours::red);
        play = &addSwitch (Raskol::swPlay, "PLAY", "The whole loop, while you hold it", colours::green);
        back = &addSwitch (Raskol::swBack, "BACKWARDS", "The whole loop backwards, while you hold it", colours::purple);
        whole = &addChoices (id::glitchLoop, { "PLAY AS IT IS", "GLITCH IT TOO" }, { "PLAY and BACKWARDS leave the loop alone", "PLAY and BACKWARDS throw the dice for every piece, in time" }, colours::purple.brighter (0.2f));
        cut  = &addCombo (id::cutMode, "Cut", "At transients: where your notes begin.  Equal parts: for a loop with a steady beat");
        wait = &addCombo (id::wait, "Recording starts", "With the first note: press REC in peace, silence isn't recorded");
        held = &addCombo (id::held, "While a pad is held", "Repeat the piece, or play it once");
        roll = &addCombo (id::reroll, "New glitch", "When the dice are thrown");
        pads = &addCombo (id::pads, "Pads", "How your Launchpad numbers its pads. Slices: the bottom left 4 x 4. Above them: PLAY, BACKWARDS, REC");

        const auto n = colours::neon, v = colours::purple.brighter (0.3f), b = colours::royal, am = colours::amber;
        knobs = { &addKnob (id::glitch, "GLITCH", am, "How often something happens to a piece"),
                  &addKnob (id::fast, "FASTER", v, "How likely: 2 to 16 times faster"),
                  &addKnob (id::slow, "SLOWER", v, "How likely: 2 to 16 times slower"),
                  &addKnob (id::octave, "OCTAVE", v, "How likely: a second voice an octave up or down"),
                  &addKnob (id::reverse, "REVERSE", v, "How likely: backwards"),
                  &addKnob (id::times, "UP TO", v, "The most it can be sped up or slowed down"),
                  &addKnob (id::slices, "PIECES", n, "Not more than this many"),
                  &addKnob (id::sens, "SENSITIVITY", n, "Higher: softer notes count as a start too. You can change it after recording"),
                  &addKnob (id::pitch, "PITCH", n, "Everything, like tape speed", true),
                  &addKnob (id::spread, "SPREAD", b, "Pieces left and right"),
                  &addKnob (id::dry, "GUITAR", b, "Your guitar"),
                  &addKnob (id::wet, "LOOP", b, "The pieces and the loop") };

        setResizable (true, true);
        setResizeLimits (1000, 700, 2400, 1600);
        setSize (1100, 780);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        on->setBounds (row.removeFromLeft (84).reduced (2, 1));
        rec->setBounds (row.removeFromLeft (70).reduced (2, 1));
        play->setBounds (row.removeFromLeft (70).reduced (2, 1));
        back->setBounds (row.removeFromLeft (104).reduced (2, 1));
        row.removeFromLeft (10);
        whole->setBounds (row.removeFromLeft (jmin (250, row.getWidth())));

        auto k = c.removeFromBottom (120);
        panels = { k };
        k.reduce (10, 6);
        spread (k, knobs, 1);
        c.removeFromBottom (8);

        auto low = c.removeFromBottom (jmin (320, c.getHeight() * 11 / 20));
        c.removeFromBottom (8);
        loop.setBounds (c);
        grid.setBounds (low.removeFromLeft (jmin (low.getWidth() * 11 / 20, low.getHeight() * 2)));
        low.removeFromLeft (14);
        panels.push_back (low);
        low.reduce (18, 6);
        const int h = low.getHeight() / 5;
        for (auto* x : { cut, wait, held, roll, pads })
            x->setBounds (low.removeFromTop (h).withSizeKeepingCentre (low.getWidth(), 46));
    }

    void tick (float) override      { loop.update(); grid.repaint(); }

private:
    LoopView loop;
    PadGrid grid;
    mysh::LearnButton *on, *rec, *play, *back;
    mysh::ChoiceButtons* whole;
    mysh::LabelledCombo *cut, *wait, *held, *roll, *pads;
    std::vector<Component*> knobs;
};

AudioProcessorEditor* Raskol::createEditor()   { return new RaskolEditor (*this); }
} // namespace rsk

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new rsk::Raskol(); }
