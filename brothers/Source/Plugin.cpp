#include "Plugin.h"

namespace brt
{
using namespace brand;

static const float barBeats[] = { 0.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f };

static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    l.number (id::length, "Length", { 0.25f, 16.0f, 0.001f, 0.5f }, 4.5f, L::seconds);
    l.choice (id::bars, "Length in bars", { "Free (LENGTH)", "1/2 bar", "1 bar", "2 bars", "4 bars", "8 bars" }, 0);
    l.number (id::regen, "Regeneration", { 0.0f, 1.0f, 0.001f }, 0.78f, L::percent);
    l.number (id::wear, "Wear", { 0.0f, 1.0f, 0.001f }, 0.35f, L::percent);
    l.number (id::wow, "Wow", { 0.0f, 1.0f, 0.001f }, 0.25f, L::percent);
    l.number (id::hiss, "Hiss", { 0.0f, 1.0f, 0.001f }, 0.1f, L::percent);
    l.number (id::split, "Split", { 0.0f, 1.0f, 0.001f }, 0.0f, L::percent);
    l.number (id::cross, "Cross", { 0.0f, 1.0f, 0.001f }, 0.0f, L::percent);
    l.number (id::dry, "Guitar", { 0.0f, 1.5f, 0.001f }, 1.0f, L::percent);
    l.number (id::wet, "Tape", { 0.0f, 1.5f, 0.001f }, 0.9f, L::percent);
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::record, "Record", true);
    l.toggle (id::hold, "Hold", false);
    l.toggle (id::half, "Half speed", false);
    l.toggle (id::erase, "ERASE (footswitch)", false);
    l.toggle (id::tap, "TAP LENGTH (footswitch)", false);
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "Brothers";
    s.extension = "brtpreset";
    s.switches = { { "Effect on/off", id::on, true }, { "RECORD", id::record, true }, { "HOLD", id::hold, true },
                   { "HALF SPEED", id::half, true }, { "ERASE", id::erase, false }, { "TAP LENGTH", id::tap, false } };
    s.knobs = { id::length, id::regen, id::wear, id::wow, id::hiss, id::split, id::cross, id::dry, id::wet };
    s.factory = {
        { "01 Two machines",           {} },
        { "02 Evening star",           { { id::length, 5.2f }, { id::regen, 0.9f }, { id::wear, 0.45f }, { id::wow, 0.35f }, { id::split, 0.15f } } },
        { "03 No end to it",           { { id::length, 7.0f }, { id::regen, 1.0f }, { id::wear, 0.15f }, { id::wow, 0.15f } } },
        { "04 Left hand, right hand",  { { id::length, 3.4f }, { id::cross, 1.0f }, { id::split, 0.5f }, { id::regen, 0.82f } } },
        { "05 In time, two bars",      { { id::bars, 3 }, { id::regen, 0.8f }, { id::wow, 0.08f }, { id::wear, 0.2f }, { id::hiss, 0.0f } } },
        { "06 Old tape",               { { id::length, 3.0f }, { id::wear, 0.8f }, { id::wow, 0.7f }, { id::hiss, 0.6f }, { id::regen, 0.88f } } },
        { "07 Short memory",           { { id::length, 0.9f }, { id::regen, 0.7f }, { id::wear, 0.5f }, { id::split, 0.3f } } },
    };
    return s;
}

Brothers::Brothers() : PluginBase (describe(), parameters()) {}

void Brothers::tapped (int index)
{
    if (index == swErase)
        engine.erase();

    if (index == swTap)
        if (const double gap = taps.tap ((double) samples / jmax (1.0, getSampleRate())); gap > 0.0)
            tappedSeconds = (float) gap;
}

void Brothers::onTimer()
{
    if (const float t = tappedSeconds.exchange (0.0f); t > 0.0f)
    {
        setParameter (id::length, t);
        setParameter (id::bars, 0.0f);
    }
}

void Brothers::render (AudioBuffer<float>& io, int numIn)
{
    Settings s;
    s.seconds = value (id::length);     s.regen = value (id::regen);    s.wear = value (id::wear);
    s.wow = value (id::wow);            s.hiss = value (id::hiss);      s.split = value (id::split);
    s.cross = value (id::cross);        s.dry = value (id::dry);        s.wet = value (id::wet);
    s.on = switchOn (swOn); s.wetOnly = wetOnly();             s.record = switchOn (swRecord); s.hold = switchOn (swHold);
    s.half = switchOn (swHalf);

    if (const int b = roundToInt (value (id::bars)); b > 0)
    {
        const auto clock = mysh::Clock::read (getPlayHead(), true, 120.0);
        s.seconds = (float) (barBeats[(size_t) jlimit (0, 5, b)] * 60.0 / clock.bpm);
        while (s.seconds > (float) Engine::maxSeconds) s.seconds *= 0.5f;
    }

    engine.process (io, numIn, s);
    samples += io.getNumSamples();
}

//==============================================================================
// Two tape machines and the tape between them, with what's on it.
class MachinesView final : public Component
{
public:
    explicit MachinesView (Brothers& p) : proc (p)      { setInterceptsMouseClicks (false, false); }

    void update (float in)
    {
        const float speed = proc.engine.uiSpeed.load();
        angle += 0.11f * speed;
        light[0] = jmax (jmin (1.0f, in * 2.5f), light[0] * 0.85f);
        light[1] = jmax (jmin (1.0f, proc.engine.uiWet.exchange (0.0f) * 2.5f), light[1] * 0.85f);
        shownSpeed += 0.2f * (speed - shownSpeed);
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        const bool on = proc.value (id::on) > 0.5f, hold = proc.value (id::hold) > 0.5f, rec = proc.value (id::record) > 0.5f && on && ! hold;
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);

        const float mw = jmin (r.getWidth() * 0.27f, 300.0f), mh = r.getHeight() * 0.66f, my = r.getHeight() * 0.10f;
        const Rectangle<float> a (24.0f, my, mw, mh), b (r.getWidth() - mw - 24.0f, my, mw, mh);
        const float tapeY = my + mh * 0.80f;

        // the tape between them: new on the left, old on the right
        const auto span = Rectangle<float> (a.getRight() - 6.0f, tapeY - r.getHeight() * 0.12f, b.getX() - a.getRight() + 12.0f, r.getHeight() * 0.24f);
        g.setColour (Colour (0xff3a2a22));
        g.fillRect (span.withSizeKeepingCentre (span.getWidth(), 10.0f));
        const auto colour = hold ? colours::amber : colours::neon;

        for (int c = 0; c < Engine::columns; ++c)
        {
            const float v = jmin (1.0f, proc.engine.uiTape[(size_t) c].load() * 1.6f);
            const float x = span.getX() + span.getWidth() * ((float) c + 0.5f) / (float) Engine::columns;
            const float h = jmax (1.0f, v * span.getHeight());
            const float t = (float) c / (float) Engine::columns;
            g.setColour (colour.interpolatedWith (colours::purple.brighter (0.4f), hold ? 0.0f : t).withAlpha (0.25f + 0.65f * v));
            g.fillRect (Rectangle<float> (span.getWidth() / (float) Engine::columns - 0.8f, h).withCentre ({ x, span.getCentreY() }));
        }

        machine (g, a, rec ? "recording" : hold ? "resting" : "not recording", rec ? colours::red : colours::dim, light[0] * (rec ? 1.0f : 0.0f), 0.0f);
        machine (g, b, on ? "playing" : "off", on ? colours::green : colours::dim, light[1], 0.8f);

        auto mid = Rectangle<float> (a.getRight() + 10.0f, 14.0f, b.getX() - a.getRight() - 20.0f, r.getHeight() * 0.34f);
        drawGlowText (g, String (proc.engine.uiSeconds.load(), 2) + " s", mid.removeFromTop (mid.getHeight() * 0.7f), display (jmin (64.0f, r.getHeight() * 0.2f)), on ? colour : colours::dim, Justification::centred, 0.3f);
        g.setColour (colours::dim);
        g.setFont (ui (13.0f));
        const float sp = shownSpeed;
        g.drawText (hold ? "held: every pass is an exact copy" : sp < 0.97f || sp > 1.03f ? "tape speed " + String (sp, 2) + " x" : String ("between the brothers"), mid, Justification::centredTop);

        // the first machine gets it back
        const float by = r.getHeight() - 30.0f, regen = proc.value (id::regen);
        Path back;
        back.startNewSubPath (b.getCentreX(), b.getBottom() + 4.0f);
        back.cubicTo (b.getCentreX(), by + 10.0f, a.getCentreX(), by + 10.0f, a.getCentreX(), a.getBottom() + 4.0f);
        g.setColour (colours::purple.brighter (0.3f).withAlpha (0.15f + 0.6f * regen));
        g.strokePath (back, PathStrokeType (1.5f + 3.0f * regen));
        g.setColour (colours::dim);
        g.setFont (ui (12.0f));
        g.drawText (hold ? "" : String (roundToInt (regen * 100.0f)) + "% goes back, a little more worn", Rectangle<float> (a.getRight(), by + 4.0f, b.getX() - a.getRight(), 16.0f), Justification::centred);

        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

private:
    void machine (Graphics& g, Rectangle<float> m, const String& state, Colour lamp, float level, float phase)
    {
        g.setColour (Colour (0xff202024));
        g.fillRoundedRectangle (m, 10.0f);
        g.setColour (colours::line);
        g.drawRoundedRectangle (m, 10.0f, 1.0f);
        const float d = jmin (m.getWidth() * 0.43f, m.getHeight() * 0.52f);

        for (int i = 0; i < 2; ++i)
        {
            const Point<float> c (m.getX() + m.getWidth() * (i == 0 ? 0.27f : 0.73f), m.getY() + m.getHeight() * 0.33f);
            g.setColour (Colour (0xff3a2a22));
            g.fillEllipse (Rectangle<float> (d, d).withCentre (c));
            g.setColour (Colour (0xff2b2b30));
            g.fillEllipse (Rectangle<float> (d * 0.62f, d * 0.62f).withCentre (c));
            g.setColour (colours::text.withAlpha (0.65f));

            for (int k = 0; k < 3; ++k)
            {
                const float t = angle + phase + MathConstants<float>::twoPi * (float) k / 3.0f;
                const auto p = c + Point<float> (std::cos (t), std::sin (t)) * (d * 0.19f);
                g.fillEllipse (Rectangle<float> (d * 0.13f, d * 0.13f).withCentre (p));
            }

            g.setColour (colours::background);
            g.fillEllipse (Rectangle<float> (d * 0.1f, d * 0.1f).withCentre (c));
        }

        const auto head = Rectangle<float> (m.getWidth() * 0.26f, m.getHeight() * 0.13f).withCentre ({ m.getCentreX(), m.getY() + m.getHeight() * 0.80f });
        g.setColour (Colour (0xff3a2a22));
        g.fillRect (m.getX() + 4.0f, head.getCentreY() - 3.0f, m.getWidth() - 8.0f, 6.0f);
        if (level > 0.03f) { g.setColour (lamp.withAlpha (0.35f * level)); g.fillRoundedRectangle (head.expanded (10.0f), 10.0f); }
        g.setColour (Colour (0xff4a4a52));
        g.fillRoundedRectangle (head, 4.0f);
        const auto l = Rectangle<float> (9.0f, 9.0f).withPosition (m.getX() + 12.0f, m.getBottom() - 21.0f);
        g.setColour (lamp);
        g.fillEllipse (l);
        g.setColour (colours::dim);
        g.setFont (ui (12.5f));
        g.drawText (state, m.withTop (m.getBottom() - 25.0f).withTrimmedLeft (28.0f).withHeight (17.0f), Justification::centredLeft);
    }

    Brothers& proc;
    float angle = 0.0f, shownSpeed = 1.0f, light[2] {};
};

class BrothersEditor final : public mysh::EditorBase
{
public:
    explicit BrothersEditor (Brothers& p) : EditorBase (p), view (p)
    {
        addAndMakeVisible (view);
        on    = &addSwitch (Brothers::swOn, "EFFECT", "On / off. The tape keeps running, unheard", colours::neon);
        rec   = &addSwitch (Brothers::swRecord, "RECORD", "Off: what's on the tape goes round, and you can solo over it", colours::red);
        hold  = &addSwitch (Brothers::swHold, "HOLD", "Keep the tape as it is: no fading, no wear, nothing new", colours::amber);
        half  = &addSwitch (Brothers::swHalf, "HALF SPEED", "Slow both machines: an octave down until the tape has come round, and twice as long", colours::purple);
        erase = &addSwitch (Brothers::swErase, "ERASE", "Fade out and start with an empty tape", colours::neon);
        tap   = &addSwitch (Brothers::swTap, "TAP LENGTH", "Tap twice: the time between the taps is the length", colours::neon);
        bars  = &addCombo (id::bars, "Length in bars", "Follow the tempo of the DAW or GuitaRack, or use the LENGTH knob");

        const auto n = colours::neon, v = colours::purple.brighter (0.3f), b = colours::royal;
        knobs = { &addKnob (id::length, "LENGTH", n, "Distance between the machines. Turning it bends the pitch, like moving a real one"),
                  &addKnob (id::regen, "REGENERATION", n, "How much is recorded again. At 100% only WEAR makes it fade"),
                  &addKnob (id::wear, "WEAR", v, "What every pass loses"),
                  &addKnob (id::wow, "WOW", v, "Uneven tape speed"),
                  &addKnob (id::hiss, "HISS", v, "Tape noise; it builds up too"),
                  &addKnob (id::split, "SPLIT", b, "A longer tape for the right side: left and right slowly move apart"),
                  &addKnob (id::cross, "CROSS", b, "Each pass comes back on the other side"),
                  &addKnob (id::dry, "GUITAR", colours::green, "Your guitar"),
                  &addKnob (id::wet, "TAPE", colours::green, "The second machine") };

        setResizable (true, true);
        setResizeLimits (980, 600, 2400, 1600);
        setSize (1100, 680);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        const std::pair<mysh::LearnButton*, int> all[] = { { on, 84 }, { rec, 84 }, { hold, 70 }, { half, 104 }, { erase, 70 }, { tap, 104 } };
        for (auto [b, width] : all)
            b->setBounds (row.removeFromLeft (width).reduced (2, 1));

        auto k = c.removeFromBottom (124);
        panels = { k };
        k.reduce (10, 8);
        bars->setBounds (k.removeFromRight (170).reduced (8, 0).withSizeKeepingCentre (154, 46));
        spread (k, knobs);
        c.removeFromBottom (8);
        view.setBounds (c);
    }

    void tick (float in) override       { view.update (in); }

private:
    MachinesView view;
    mysh::LearnButton *on, *rec, *hold, *half, *erase, *tap;
    mysh::LabelledCombo* bars;
    std::vector<Component*> knobs;
};

AudioProcessorEditor* Brothers::createEditor()   { return new BrothersEditor (*this); }
} // namespace brt

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new brt::Brothers(); }
