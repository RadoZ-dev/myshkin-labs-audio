#include "Plugin.h"

namespace prn
{
using namespace brand;

static const StringArray syncNames { "Free (knob)", "1/32", "1/16", "1/8", "1/8 dotted", "1/4", "1/4 dotted", "1/2", "1 bar", "2 bars" };
static const double syncBeats[] = { 0.0, 0.125, 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 4.0, 8.0 };
static constexpr float endless = 9.95f;

static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    const auto curve = [] (float x, int) { return std::abs (x) < 0.03f ? String ("straight") : (x < 0 ? "early " : "late ") + String (roundToInt (std::abs (x) * 100.0f)); };
    l.number (id::attack, "Attack", { 0.001f, 5.0f, 0.0001f, 0.32f }, 0.6f, L::seconds);
    l.number (id::decay, "Decay", { 0.01f, 10.0f, 0.0001f, 0.35f }, 1.5f, [] (float x, int) { return x > endless ? String ("stays") : L::seconds (x, 0); });
    l.choice (id::attackSync, "Attack in time", syncNames, 0);
    l.choice (id::decaySync, "Decay in time", syncNames, 0);
    l.number (id::attackCurve, "Attack curve", { -1.0f, 1.0f, 0.001f }, 0.35f, curve);
    l.number (id::decayCurve, "Decay curve", { -1.0f, 1.0f, 0.001f }, 0.0f, curve);
    l.number (id::sens, "Sensitivity", { 0.0f, 1.0f, 0.001f }, 0.5f, L::percent);
    l.number (id::even, "Even", { 0.0f, 1.0f, 0.001f }, 0.4f, L::percent);
    l.choice (id::hide, "Pick noise", { "Let it through", "Hide it (6 ms later)" }, 1);
    l.number (id::fuzz, "Fuzz", { 0.0f, 1.0f, 0.001f }, 0.45f, L::percent);
    l.number (id::tone, "Fuzz tone", { 0.0f, 1.0f, 0.001f }, 0.5f, L::percent);
    l.number (id::fuzzLevel, "Fuzz level", { 0.0f, 1.5f, 0.001f }, 0.8f, L::percent);
    l.number (id::blend, "Blend", { 0.0f, 1.0f, 0.001f }, 1.0f, L::percent);
    l.number (id::volume, "Volume", { 0.0f, 2.0f, 0.001f }, 1.0f, L::percent);
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::fuzzOn, "Fuzz on", false);
    l.toggle (id::listen, "Picking starts it", true);
    l.toggle (id::trigger, "TRIGGER (footswitch)", false);
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "Prince";
    s.extension = "prnpreset";
    s.switches = { { "Effect on/off", id::on, true }, { "FUZZ", id::fuzzOn, true, true }, { "PICKING starts it", id::listen, true, true }, { "TRIGGER", id::trigger, false } };
    s.knobs = { id::attack, id::decay, id::attackCurve, id::decayCurve, id::sens, id::even, id::fuzz, id::tone, id::fuzzLevel, id::blend, id::volume };
    s.factory = {
        { "01 Out of nowhere",         { { id::decay, 10.0f } } },
        { "02 Backwards tape",         { { id::attack, 0.45f }, { id::attackCurve, 0.75f }, { id::decay, 0.03f }, { id::even, 0.7f } } },
        { "03 Bowed",                  { { id::attack, 0.18f }, { id::attackCurve, 0.1f }, { id::decay, 2.5f }, { id::decayCurve, 0.4f }, { id::fuzzOn, 1 }, { id::fuzz, 0.4f }, { id::tone, 0.3f }, { id::even, 0.7f } } },
        { "04 Short of breath",        { { id::attack, 0.001f }, { id::decay, 0.12f }, { id::decayCurve, 0.1f }, { id::even, 0.0f }, { id::hide, 0 } } },
        { "05 Plucked, not picked",    { { id::attack, 0.008f }, { id::attackCurve, 0.0f }, { id::decay, 0.45f }, { id::decayCurve, -0.5f }, { id::even, 0.2f } } },
        { "06 A quarter late",         { { id::attackSync, 5 }, { id::attackCurve, 0.6f }, { id::decaySync, 5 }, { id::even, 0.6f } } },
        { "07 The candle goes out",    { { id::attack, 1.6f }, { id::decay, 4.0f }, { id::decayCurve, 0.5f }, { id::even, 0.8f } } },
        { "08 Shadow behind you",      { { id::attack, 0.9f }, { id::decay, 10.0f }, { id::blend, 0.5f }, { id::even, 0.6f } } },
        { "09 Fuzz from far away",     { { id::attack, 1.0f }, { id::attackCurve, 0.6f }, { id::decay, 10.0f }, { id::fuzzOn, 1 }, { id::fuzz, 0.8f }, { id::tone, 0.6f }, { id::even, 0.5f } } },
    };
    return s;
}

Prince::Prince() : PluginBase (describe(), parameters()) {}

Settings Prince::settings()
{
    Settings s;
    s.attack = value (id::attack);              s.decay = value (id::decay);
    s.stay = s.decay > endless;
    const int a = roundToInt (value (id::attackSync)), d = roundToInt (value (id::decaySync));

    if (a > 0 || d > 0)
    {
        const double beat = 60.0 / mysh::Clock::read (getPlayHead(), true, 120.0).bpm;
        if (a > 0) s.attack = (float) (syncBeats[jlimit (0, 9, a)] * beat);
        if (d > 0) { s.decay = (float) (syncBeats[jlimit (0, 9, d)] * beat); s.stay = false; }
    }

    s.attackCurve = value (id::attackCurve);    s.decayCurve = value (id::decayCurve);
    s.sensitivity = value (id::sens);           s.even = value (id::even);
    s.hidePick = value (id::hide) > 0.5f;       s.fuzz = value (id::fuzz);
    s.fuzzTone = value (id::tone);              s.fuzzLevel = value (id::fuzzLevel);
    s.blend = value (id::blend);                s.volume = value (id::volume);
    s.on = switchOn (swOn);                     s.fuzzOn = switchOn (swFuzz);
    s.listen = switchOn (swListen);
    return s;
}

void Prince::render (AudioBuffer<float>& io, int numIn)
{
    const auto s = settings();
    uiAttack = s.attack;
    uiDecay = s.stay ? -1.0f : s.decay;
    engine.process (io, numIn, s);
}

//==============================================================================
// The prince appears with every note and leaves with it. Beside him: the way he comes and goes.
class CourtView final : public Component
{
public:
    explicit CourtView (Prince& p) : proc (p)
    {
        setInterceptsMouseClicks (false, false);
        cat = catImage();
    }

    void update()
    {
        const float e = proc.engine.uiEnv.load();
        shown += 0.5f * (e - shown);
        history[(size_t) head] = { e, jmin (1.0f, proc.engine.uiLevel.exchange (0.0f) * 1.3f) };
        head = (head + 1) % (int) history.size();
        if (const int n = proc.engine.uiNotes.load(); n != notes) { notes = n; flash = 1.0f; }
        flash *= 0.82f;
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        const bool on = proc.value (id::on) > 0.5f, fuzz = proc.value (id::fuzzOn) > 0.5f;
        const auto accent = ! on ? colours::dim : fuzz ? colours::amber : colours::neon;
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);
        auto inner = r.reduced (20.0f, 14.0f);

        // ---- the cat with the crown ----
        const auto left = inner.removeFromLeft (jmin (inner.getHeight() * 0.95f, inner.getWidth() * 0.34f));
        const float size = jmin (left.getWidth(), left.getHeight() * 0.78f);
        const auto face = Rectangle<float> (size, size * 0.8f).withCentre ({ left.getCentreX(), left.getY() + left.getHeight() * 0.60f });
        const float here = on ? shown : 0.0f;

        if (here > 0.02f)
        {
            const auto halo = face.expanded (size * 0.16f);
            g.setGradientFill (ColourGradient (accent.withAlpha (0.30f * here), halo.getCentre(), accent.withAlpha (0.0f), { halo.getRight(), halo.getCentreY() }, true));
            g.fillEllipse (halo);
        }

        g.setOpacity (0.07f + 0.93f * here);
        g.drawImage (cat, face, RectanglePlacement::centred);
        g.setOpacity (1.0f);

        // the crown stays: a prince is a prince, also when he isn't there
        Path crown;
        const float cw = size * 0.50f, ch = size * 0.22f, cx = face.getCentreX() - cw * 0.5f, cy = face.getY() - ch * 0.72f - 5.0f * flash;
        const Point<float> pts[] = { { 0.02f, 1.0f }, { -0.03f, 0.22f }, { 0.24f, 0.62f }, { 0.37f, 0.04f }, { 0.52f, 0.60f }, { 0.68f, 0.0f }, { 0.79f, 0.63f }, { 1.04f, 0.2f }, { 0.97f, 0.97f } };
        for (int i = 0; i < (int) std::size (pts); ++i)
        {
            const Point<float> p (cx + pts[i].x * cw, cy + pts[i].y * ch);
            if (i == 0) crown.startNewSubPath (p); else crown.lineTo (p);
        }
        crown.closeSubPath();
        const auto gold = colours::amber.withAlpha (on ? 0.45f + 0.55f * jmax (here, flash) : 0.25f);
        g.setColour (gold.withMultipliedAlpha (0.25f));
        g.strokePath (crown, PathStrokeType (9.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (gold);
        g.strokePath (crown, PathStrokeType (3.2f, PathStrokeType::curved, PathStrokeType::rounded));

        // ---- the envelope ----
        inner.removeFromLeft (24.0f);
        auto title = inner.removeFromTop (44.0f);
        const float a = proc.uiAttack.load(), d = proc.uiDecay.load();
        const auto text = [] (float s) { return mysh::Layout::seconds (s, 0); };
        drawGlowText (g, text (a) + " in,  " + (d < 0 ? String ("then stays") : text (d) + " out"), title, display (34.0f), accent, Justification::centredLeft, 0.3f);

        auto low = inner.removeFromBottom (inner.getHeight() * 0.32f);
        const auto field = inner.reduced (0.0f, 8.0f);
        const float ac = proc.value (id::attackCurve), dc = proc.value (id::decayCurve), tail = d < 0 ? jmax (0.4f, a) : d;
        // very different times still both get room: compare their square roots
        const float wa = std::sqrt (a + 0.002f), wd = std::sqrt (tail + 0.002f), split = jlimit (0.06f, 0.94f, wa / (wa + wd));
        Path hill;
        hill.startNewSubPath (field.getX(), field.getBottom());

        for (int i = 0; i <= 160; ++i)
        {
            const float x = (float) i / 160.0f;
            const float y = x < split ? bend (x / split, ac) : d < 0 ? 1.0f : 1.0f - bend ((x - split) / (1.0f - split), dc);
            hill.lineTo (field.getX() + field.getWidth() * x, field.getBottom() - field.getHeight() * y);
        }

        Path filled (hill);
        filled.lineTo (field.getRight(), field.getBottom());
        filled.closeSubPath();
        g.setGradientFill (ColourGradient (accent.withAlpha (0.28f), 0, field.getY(), colours::purple.withAlpha (0.10f), 0, field.getBottom(), false));
        g.fillPath (filled);
        g.setColour (accent.withAlpha (0.25f));
        g.strokePath (hill, PathStrokeType (8.0f, PathStrokeType::curved));
        g.setColour (accent);
        g.strokePath (hill, PathStrokeType (2.6f, PathStrokeType::curved));

        // where the note is now
        const float t = proc.engine.uiTime.load();

        if (on && (shown > 0.01f || t < a))
        {
            const float x = t < a ? split * t / jmax (0.001f, a) : jmin (1.0f, split + (1.0f - split) * (t - a) / jmax (0.003f, tail));
            const Point<float> p (field.getX() + field.getWidth() * x, field.getBottom() - field.getHeight() * proc.engine.uiEnv.load());
            g.setColour (Colours::white.withAlpha (0.25f));
            g.fillEllipse (Rectangle<float> (22.0f, 22.0f).withCentre (p));
            g.setColour (Colours::white);
            g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre (p));
        }

        // ---- what has been heard lately ----
        low.removeFromTop (6.0f);
        const int n = (int) history.size();

        for (int i = 0; i < n; ++i)
        {
            const auto h = history[(size_t) ((head + i) % n)];
            const float x = low.getX() + low.getWidth() * ((float) i + 0.5f) / (float) n;
            g.setColour (accent.withAlpha (0.25f + 0.6f * h.second));
            g.fillRect (Rectangle<float> (low.getWidth() / (float) n - 1.0f, jmax (1.0f, h.second * low.getHeight())).withCentre ({ x, low.getCentreY() }));
        }

        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

private:
    Prince& proc;
    Image cat;
    std::array<std::pair<float, float>, 180> history {};    // 6 s
    int head = 0, notes = 0;
    float shown = 0.0f, flash = 0.0f;
};

class PrinceEditor final : public mysh::EditorBase
{
public:
    explicit PrinceEditor (Prince& p) : EditorBase (p), view (p)
    {
        addAndMakeVisible (view);
        on     = &addSwitch (Prince::swOn, "EFFECT", "On / off", colours::neon);
        fuzz   = &addSwitch (Prince::swFuzz, "FUZZ", "Fuzz in front of the envelope: for bowed and synth-like sounds", colours::amber);
        listen = &addSwitch (Prince::swListen, "PICKING", "On: every picked note starts the envelope. Off: only TRIGGER and MIDI notes do", colours::green);
        trig   = &addSwitch (Prince::swTrigger, "TRIGGER", "Start the envelope now, without picking", colours::neon);
        aSync  = &addCombo (id::attackSync, "Attack in time", "A note length at the tempo of the DAW or GuitaRack, instead of the ATTACK knob");
        dSync  = &addCombo (id::decaySync, "Decay in time", "A note length at the tempo of the DAW or GuitaRack, instead of the DECAY knob");
        hide   = &addCombo (id::hide, "Pick noise", "Hide it: Prince works 6 ms late, so the pick is gone before you can hear it. Let it through: no delay, best for short, percussive settings");

        const auto n = colours::neon, v = colours::purple.brighter (0.3f), b = colours::royal, a = colours::amber, gr = colours::green;
        knobs = { &addKnob (id::attack, "ATTACK", n, "How long a note takes to arrive. Good on an expression pedal"),
                  &addKnob (id::attackCurve, "CURVE", n, "Early: rises at once. Late: waits, then rushes in, like tape played backwards", true),
                  &addKnob (id::decay, "DECAY", v, "How long it takes to leave. Fully up it stays until the next note"),
                  &addKnob (id::decayCurve, "CURVE", v, "Early: drops at once. Late: holds, then drops", true),
                  &addKnob (id::sens, "SENSITIVITY", gr, "How easily a note counts as new. Too many starts: turn it down. Missed notes: turn it up"),
                  &addKnob (id::even, "EVEN", gr, "Holds up a fading string, so slow swells still get loud"),
                  &addKnob (id::fuzz, "FUZZ", a, "Amount of fuzz"),
                  &addKnob (id::tone, "TONE", a, "Fuzz tone"),
                  &addKnob (id::fuzzLevel, "LEVEL", a, "Fuzz volume"),
                  &addKnob (id::blend, "BLEND", b, "Guitar / Prince"),
                  &addKnob (id::volume, "VOLUME", b, "Overall volume") };

        setResizable (true, true);
        setResizeLimits (980, 600, 2400, 1600);
        setSize (1100, 690);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        on->setBounds (row.removeFromLeft (92).reduced (2, 1));
        fuzz->setBounds (row.removeFromLeft (74).reduced (2, 1));
        listen->setBounds (row.removeFromLeft (92).reduced (2, 1));
        trig->setBounds (row.removeFromLeft (92).reduced (2, 1));

        auto k = c.removeFromBottom (176);
        panels = { k };
        k.reduce (10, 6);
        spread (k.removeFromTop (48).withSizeKeepingCentre (jmin (700, k.getWidth()), 46), { aSync, dSync, hide }, 8);
        spread (k.withTrimmedTop (4), knobs, 1);
        c.removeFromBottom (8);
        view.setBounds (c);
    }

    void tick (float) override      { view.update(); }

private:
    CourtView view;
    mysh::LearnButton *on, *fuzz, *listen, *trig;
    mysh::LabelledCombo *aSync, *dSync, *hide;
    std::vector<Component*> knobs;
};

AudioProcessorEditor* Prince::createEditor()   { return new PrinceEditor (*this); }
} // namespace prn

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new prn::Prince(); }
