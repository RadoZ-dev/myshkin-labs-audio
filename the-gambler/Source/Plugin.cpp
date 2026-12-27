#include "Plugin.h"

namespace gmb
{
using namespace brand;

static const char* const stepNames[] = { "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32" };
static const float stepBeats[] = { 2.0f, 1.0f, 2.0f / 3.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f };

static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    l.choice (id::bank, "Filters", { "Guitar", "Bass", "Voice" }, 0);
    l.choice (id::pattern, "Pattern", StringArray (patternNames, numPatterns), 0);
    l.whole  (id::seed, "Roulette number", 0, 999, 36, [] (int x, int) { return String (x); });
    l.choice (id::step, "Step", StringArray (stepNames, (int) std::size (stepNames)), 5);
    l.number (id::swing, "Swing", { 0.0f, 1.0f, 0.001f }, 0.0f, L::percent);
    l.number (id::luck, "Luck", { 0.0f, 1.0f, 0.001f }, 0.0f, L::percent);
    l.number (id::shape, "Shape", { 0.0f, 1.0f, 0.001f }, 0.0f, [] (float x, int) { return x < 0.02f ? String ("pluck") : x > 0.98f ? String ("swell") : String (roundToInt (x * 100.0f)) + "%"; });
    l.number (id::decay, "Decay", { 0.1f, 8.0f, 0.001f, 0.4f }, 1.2f, [] (float x, int) { return String (x, 2) + " steps"; });
    l.number (id::reso, "Resonance", { 0.0f, 1.0f, 0.001f }, 0.4f, L::percent);
    l.number (id::shift, "Shift", { -24.0f, 24.0f, 0.01f }, 0.0f, [] (float x, int) { return (x > 0 ? "+" : "") + String (x, 1) + " st"; });
    l.number (id::lfoRate, "Sweep rate", { 0.02f, 8.0f, 0.001f, 0.35f }, 0.15f, L::hertz);
    l.number (id::lfoDepth, "Sweep", { 0.0f, 1.0f, 0.001f }, 0.0f, L::percent);
    l.number (id::drive, "Drive", { 0.0f, 1.0f, 0.001f }, 0.15f, L::percent);
    l.number (id::spread, "Spread", { 0.0f, 1.0f, 0.001f }, 0.6f, L::percent);
    l.number (id::mix, "Mix", { 0.0f, 1.0f, 0.001f }, 0.85f, L::percent);
    l.number (id::output, "Output", { 0.0f, 2.0f, 0.001f }, 1.0f, L::percent);
    for (int b = 0; b < numBands; ++b)
        l.number (id::level[(size_t) b], "Filter " + String (b + 1), { 0.0f, 1.5f, 0.001f }, 1.0f, L::percent);
    l.choice (id::tempoSrc, "Tempo", { "From host", "Own / tap" }, 0);
    l.number (id::bpm, "Own tempo", { 40.0f, 240.0f, 0.1f }, 110.0f, [] (float x, int) { return String (x, 1) + " BPM"; });
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::deal, "Pattern on", true);
    l.toggle (id::spin, "SPIN (footswitch)", false);
    l.toggle (id::tap, "TAP TEMPO (footswitch)", false);
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "The Gambler";
    s.extension = "gmbpreset";
    s.switches = { { "Effect on/off", id::on, true }, { "PATTERN on/off", id::deal, true, true }, { "SPIN", id::spin, false }, { "TAP TEMPO", id::tap, false } };
    s.knobs = { id::shift, id::reso, id::decay, id::shape, id::luck, id::swing, id::lfoDepth, id::lfoRate, id::drive, id::spread, id::mix, id::output, id::bpm };
    s.knobs.insert (s.knobs.end(), id::level.begin(), id::level.end());
    s.notInPresets = { id::tempoSrc, id::bpm };
    s.factory = {
        { "01 First bet",              {} },
        { "02 Down the stairs",        { { id::pattern, 1 }, { id::step, 3 }, { id::decay, 2.5f }, { id::reso, 0.5f } } },
        { "03 Roulettenburg",          { { id::pattern, patRoulette }, { id::luck, 0.15f }, { id::decay, 1.0f }, { id::reso, 0.55f }, { id::spread, 0.9f } } },
        { "04 Swelling pairs",         { { id::pattern, 3 }, { id::step, 1 }, { id::shape, 0.9f }, { id::decay, 1.0f }, { id::reso, 0.35f } } },
        { "05 Slicer",                 { { id::pattern, 8 }, { id::decay, 0.6f }, { id::reso, 0.1f }, { id::mix, 1.0f }, { id::spread, 0.2f } } },
        { "06 Three three two",        { { id::pattern, 9 }, { id::step, 3 }, { id::decay, 0.9f }, { id::drive, 0.4f }, { id::swing, 0.2f } } },
        { "07 Eight clocks",           { { id::pattern, patPoly }, { id::decay, 2.0f }, { id::reso, 0.65f }, { id::spread, 1.0f } } },
        { "08 Speaking machine",       { { id::bank, 2 }, { id::pattern, 11 }, { id::step, 3 }, { id::decay, 1.5f }, { id::reso, 0.7f }, { id::drive, 0.5f } } },
        { "09 Fixed filters",          { { id::deal, 0 }, { id::reso, 0.55f }, { id::lfoDepth, 0.35f }, { id::lfoRate, 0.12f }, { id::level[1], 0.4f }, { id::level[4], 0.3f } } },
        { "10 All on zero",            { { id::pattern, 7 }, { id::step, 3 }, { id::luck, 0.3f }, { id::reso, 0.0f }, { id::decay, 0.7f }, { id::mix, 1.0f } } },
    };
    return s;
}

Gambler::Gambler() : PluginBase (describe(), parameters()) {}

void Gambler::tapped (int index)
{
    if (index == swSpin)
        spinWanted = true;

    if (index == swTap)
        if (const double gap = taps.tap ((double) samples / jmax (1.0, getSampleRate())); gap > 0.0)
            tappedBpm = (float) jlimit (40.0, 240.0, 60.0 / gap);
}

void Gambler::onTimer()
{
    if (const float b = tappedBpm.exchange (0.0f); b > 0.0f)
    {
        setParameter (id::bpm, b);
        setParameter (id::tempoSrc, 1.0f);      // you tapped, so you want your own tempo
    }

    if (spinWanted.exchange (false))
    {
        setParameter (id::seed, (float) rng.nextInt (1000));
        setParameter (id::pattern, (float) patRoulette);
    }
}

void Gambler::render (AudioBuffer<float>& io, int numIn)
{
    Settings s;
    s.bank = roundToInt (value (id::bank));         s.pattern = roundToInt (value (id::pattern));
    s.seed = roundToInt (value (id::seed));         s.swing = value (id::swing);
    s.beatsPerStep = stepBeats[(size_t) jlimit (0, (int) std::size (stepBeats) - 1, roundToInt (value (id::step)))];
    s.luck = value (id::luck);                      s.shape = value (id::shape);
    s.decay = value (id::decay);                    s.resonance = value (id::reso);
    s.shift = value (id::shift);                    s.lfoRate = value (id::lfoRate);
    s.lfoDepth = value (id::lfoDepth);              s.drive = value (id::drive);
    s.spread = value (id::spread);                  s.mix = value (id::mix);
    s.output = value (id::output);                  s.on = switchOn (swOn);
    s.deal = switchOn (swDeal);

    for (size_t b = 0; b < numBands; ++b)
        s.level[b] = value (id::level[b]);

    const auto clock = mysh::Clock::read (getPlayHead(), value (id::tempoSrc) < 0.5f, value (id::bpm));
    uiBpm = (float) clock.bpm;
    uiFromHost = clock.fromHost;
    engine.process (io, numIn, s, clock.bpm, clock.beat);
    samples += io.getNumSamples();
}

//==============================================================================
// The table: one column per filter, one row of cards per step coming towards you. The lights at the
// bottom are the filters themselves.
class TableView final : public Component
{
public:
    explicit TableView (Gambler& p) : proc (p)      { setInterceptsMouseClicks (false, false); }

    void update()
    {
        for (size_t b = 0; b < numBands; ++b)
            glow[b] = jmax (proc.engine.uiEnv[b].load(), glow[b] * 0.7f);
        repaint();
    }

    Rectangle<int> columnFor (int band) const
    {
        const auto r = getLocalBounds().reduced (16, 0);
        const int x0 = r.getX() + r.getWidth() * band / numBands, x1 = r.getX() + r.getWidth() * (band + 1) / numBands;
        return { x0, 0, x1 - x0, getHeight() };
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        const bool on = proc.value (id::on) > 0.5f, deal = proc.value (id::deal) > 0.5f;
        const int pattern = roundToInt (proc.value (id::pattern)), seed = roundToInt (proc.value (id::seed));
        const int length = lengthOf (pattern), now = proc.engine.uiStep.load();

        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);

        // title
        auto head = r.reduced (20.0f, 8.0f).removeFromTop (44.0f);
        auto* name = dynamic_cast<AudioParameterChoice*> (proc.params.getParameter (id::pattern));
        drawGlowText (g, ! deal ? "All open" : name->getCurrentChoiceName() + (pattern == patRoulette ? "  no. " + String (seed) : String()),
                      head, display (38.0f), on ? colours::neon : colours::dim, Justification::centredLeft, 0.3f);
        g.setColour (colours::dim);
        g.setFont (ui (13.0f));
        g.drawText (String (proc.uiBpm.load(), 1) + (proc.uiFromHost.load() ? " BPM from host" : " BPM"), head, Justification::centredRight);

        // cards: this step at the bottom, the next ones above it
        const float top = 62.0f, bottom = r.getHeight() - 78.0f;
        const int rows = 8;
        const float rowH = (bottom - top) / (float) rows;

        for (int k = 0; k < rows; ++k)
        {
            const int step = (now + k) % jmax (1, length);
            const int mask = deal ? maskFor (pattern, seed, pattern == patPoly ? now + k : step) : 0xff;
            const float y = bottom - rowH * (float) (k + 1);

            for (int b = 0; b < numBands; ++b)
            {
                const auto card = columnFor (b).toFloat().withY (y).withHeight (rowH).reduced (7.0f, 2.5f);
                const bool dealt = (mask >> b) & 1;
                const float fade = 1.0f - 0.1f * (float) k;

                if (dealt && k == 0 && on)
                {
                    g.setColour (colourFor (b).withAlpha (0.25f + 0.6f * glow[(size_t) b]));
                    g.fillRoundedRectangle (card, 4.0f);
                }
                else if (dealt)
                {
                    g.setColour (colourFor (b).withAlpha ((on ? 0.26f : 0.12f) * fade));
                    g.fillRoundedRectangle (card, 4.0f);
                }
                else
                {
                    g.setColour (Colours::white.withAlpha (0.035f));
                    g.drawRoundedRectangle (card, 4.0f, 1.0f);
                }
            }
        }

        // the lights
        for (int b = 0; b < numBands; ++b)
        {
            const auto col = columnFor (b).toFloat().withTop (bottom + 6.0f).withBottom (r.getHeight() - 26.0f);
            const float v = on ? glow[(size_t) b] * jmin (1.0f, proc.value (id::level[(size_t) b])) : 0.0f;
            const auto dot = Rectangle<float> (26.0f, 26.0f).withCentre (col.getCentre());

            if (v > 0.02f)
            {
                const auto halo = dot.expanded (26.0f);
                g.setGradientFill (ColourGradient (colourFor (b).withAlpha (0.5f * v), halo.getCentre(), colourFor (b).withAlpha (0.0f), { halo.getRight(), halo.getCentreY() }, true));
                g.fillEllipse (halo);
            }

            g.setColour (colourFor (b).withAlpha (0.18f + 0.8f * v));
            g.fillEllipse (dot);
            g.setColour (colours::line);
            g.drawEllipse (dot, 1.0f);

            const float f = frequencyOf (roundToInt (proc.value (id::bank)), b) * std::pow (2.0f, proc.value (id::shift) / 12.0f);
            g.setColour (colours::dim);
            g.setFont (ui (11.5f));
            g.drawText (f < 1000.0f ? String (roundToInt (f)) + " Hz" : String (f / 1000.0f, 2) + " kHz",
                        columnFor (b).withTop (getHeight() - 24).withHeight (18), Justification::centred);
        }

        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

private:
    static Colour colourFor (int b)
    {
        static const Colour c[4] = { colours::green, colours::neon, colours::royal.brighter (0.35f), colours::purple.brighter (0.4f) };
        return c[b / 2].brighter ((b & 1) ? 0.2f : 0.0f);
    }

    Gambler& proc;
    std::array<float, numBands> glow {};
};

class GamblerEditor final : public mysh::EditorBase
{
public:
    explicit GamblerEditor (Gambler& p) : EditorBase (p), view (p)
    {
        addAndMakeVisible (view);
        on   = &addSwitch (Gambler::swOn, "EFFECT", "On / off", colours::neon);
        deal = &addSwitch (Gambler::swDeal, "PATTERN", "Off: all eight filters stay open", colours::green);
        spin = &addSwitch (Gambler::swSpin, "SPIN", "Deal a new Roulette pattern", colours::amber);
        tap  = &addSwitch (Gambler::swTap, "TAP", "Tap the tempo (switches Tempo to your own)", colours::neon);
        pattern = &addCombo (id::pattern, "Pattern", "Which filters open on each step.  Roulette: a pattern of its own for every number, SPIN finds a new one");
        step = &addCombo (id::step, "Step", "Length of one step");
        src  = &addCombo (id::tempoSrc, "Tempo", "From host: the DAW's or GuitaRack's tempo.  Own / tap: the OWN TEMPO knob and the TAP switch");
        bank = &addChoices (id::bank, { "GUITAR", "BASS", "VOICE" }, { "180 Hz to 3.4 kHz", "80 Hz to 1.7 kHz", "Closer together, like vowels" }, colours::purple.brighter (0.2f));

        const auto n = colours::neon, v = colours::purple.brighter (0.3f), b = colours::royal, gr = colours::green;
        for (int i = 0; i < numBands; ++i)
            levels.push_back (&addKnob (id::level[(size_t) i], "", i < 2 ? gr : i < 4 ? n : i < 6 ? b : v, "Level of this filter"));

        knobs = { &addKnob (id::decay, "DECAY", n, "How long a filter rings after its step"),
                  &addKnob (id::shape, "SHAPE", n, "From plucked to swelling into the next step"),
                  &addKnob (id::luck, "LUCK", colours::amber, "How often a step is dealt differently"),
                  &addKnob (id::swing, "SWING", n, "Holds back every second step"),
                  &addKnob (id::reso, "RESONANCE", v, "Narrower, more singing filters"),
                  &addKnob (id::shift, "SHIFT", v, "Moves all filters.  Good on an expression pedal", true),
                  &addKnob (id::lfoDepth, "SWEEP", v, "Slow movement of all filters"),
                  &addKnob (id::lfoRate, "RATE", v, "Speed of the sweep"),
                  &addKnob (id::drive, "DRIVE", b, "Dirt in front of the filters: gives them more to work with"),
                  &addKnob (id::spread, "SPREAD", b, "Odd filters left, even filters right"),
                  &addKnob (id::mix, "MIX", b, "Guitar / filters"),
                  &addKnob (id::output, "OUTPUT", b, "Volume"),
                  &addKnob (id::bpm, "OWN TEMPO", gr, "Used when Tempo is set to your own") };

        setResizable (true, true);
        setResizeLimits (1000, 700, 2400, 1600);
        setSize (1100, 780);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        on->setBounds (row.removeFromLeft (92).reduced (2, 1));
        deal->setBounds (row.removeFromLeft (92).reduced (2, 1));
        spin->setBounds (row.removeFromLeft (70).reduced (2, 1));
        tap->setBounds (row.removeFromLeft (70).reduced (2, 1));
        row.removeFromLeft (10);
        bank->setBounds (row.removeFromLeft (jmin (230, row.getWidth())));

        auto k = c.removeFromBottom (170);
        panels = { k };
        k.reduce (10, 6);
        auto combos = k.removeFromTop (48);
        spread (combos.withSizeKeepingCentre (jmin (700, combos.getWidth()), 46), { pattern, step, src }, 8);
        spread (k.withTrimmedTop (4), knobs, 1);

        c.removeFromBottom (6);
        auto lv = c.removeFromBottom (84);
        view.setBounds (c);

        for (int b = 0; b < numBands; ++b)
            levels[(size_t) b]->setBounds (view.columnFor (b).withY (lv.getY() - 14).withHeight (96).translated (view.getX(), 0));
    }

    void tick (float) override      { view.update(); }

private:
    TableView view;
    mysh::LearnButton *on, *deal, *spin, *tap;
    mysh::LabelledCombo *pattern, *step, *src;
    mysh::ChoiceButtons* bank;
    std::vector<Component*> levels, knobs;
};

AudioProcessorEditor* Gambler::createEditor()   { return new GamblerEditor (*this); }
} // namespace gmb

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new gmb::Gambler(); }
