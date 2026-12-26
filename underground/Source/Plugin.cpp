#include "Plugin.h"

namespace ug
{
using namespace brand;

static const char* const stepNames[] = { "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/32" };
static const float stepBeats[] = { 4.0f, 2.0f, 1.0f, 2.0f / 3.0f, 0.5f, 1.0f / 3.0f, 0.25f, 0.125f };

static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    l.choice (id::mode, "Mode", { "Orbit", "Slide", "Tunnel", "Haze", "Strum", "Arp", "Shuffle", "Stutter", "Interrupt" }, modeOrbit);
    l.choice (id::variation, "Variation", { "A", "B", "C", "D" }, 0);
    l.choice (id::step, "Step", StringArray (stepNames, (int) std::size (stepNames)), 4);
    l.choice (id::tempoSrc, "Tempo", { "From host", "Own / tap" }, 0);
    l.number (id::bpm, "Own tempo", { 40.0f, 240.0f, 0.1f }, 110.0f, [] (float x, int) { return String (x, 1) + " BPM"; });
    l.number (id::activity, "Activity", { 0.0f, 1.0f, 0.001f }, 0.5f, L::percent);
    l.number (id::size, "Size", { 0.1f, 4.0f, 0.001f, 0.45f }, 1.0f, [] (float x, int) { return String (x, 2) + " x"; });
    l.number (id::repeats, "Repeats", { 0.0f, 1.0f, 0.001f }, 0.5f, [] (float x, int) { return x > 0.97f ? String (CharPointer_UTF8 ("\xe2\x88\x9e")) : String (roundToInt (x * 100.0f)) + "%"; });
    l.number (id::shape, "Shape", { 0.0f, 1.0f, 0.001f }, 0.4f, [] (float x, int) { return x < 0.05f ? String ("swell") : x > 0.95f ? String ("cut") : String (roundToInt (x * 100.0f)) + "%"; });
    l.whole  (id::pitch, "Pitch", -24, 24, 0, [] (int x, int) { return (x > 0 ? "+" : "") + String (x) + " st"; });
    l.number (id::reverse, "Reverse", { 0.0f, 1.0f, 0.001f }, 0.0f, L::percent);
    l.number (id::drift, "Drift", { 0.0f, 1.0f, 0.001f }, 0.2f, L::percent);
    l.number (id::spread, "Spread", { 0.0f, 1.0f, 0.001f }, 0.7f, L::percent);
    l.number (id::tone, "Tone", { 200.0f, 18000.0f, 1.0f, 0.35f }, 9000.0f, L::hertz);
    l.number (id::dry, "Guitar", { 0.0f, 1.5f, 0.001f }, 1.0f, L::percent);
    l.number (id::wet, "Effect", { 0.0f, 2.0f, 0.001f }, 0.8f, L::percent);
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::hold, "Hold", false);
    l.toggle (id::tap, "TAP TEMPO (footswitch)", false);
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "Underground";
    s.extension = "ugpreset";
    s.switches = { { "Effect on/off", id::on, true }, { "HOLD", id::hold, true }, { "TAP TEMPO", id::tap, false } };
    s.knobs = { id::activity, id::size, id::repeats, id::shape, id::pitch, id::reverse, id::drift, id::spread, id::tone, id::dry, id::wet, id::bpm };
    s.notInPresets = { id::tempoSrc, id::bpm };
    s.factory = {
        { "01 Orbiting notes",         {} },
        { "02 Octave satellites",      { { id::variation, 1 }, { id::activity, 0.8f }, { id::repeats, 0.65f }, { id::wet, 0.7f } } },
        { "03 Melting tape",           { { id::mode, modeSlide }, { id::variation, 1 }, { id::step, 2 }, { id::shape, 0.2f }, { id::tone, 5000 } } },
        { "04 Tunnel drone",           { { id::mode, modeTunnel }, { id::repeats, 0.8f }, { id::activity, 0.6f }, { id::drift, 0.4f }, { id::tone, 4500 } } },
        { "05 Morning haze",           { { id::mode, modeHaze }, { id::variation, 1 }, { id::activity, 0.6f }, { id::size, 1.6f }, { id::repeats, 0.6f }, { id::spread, 1.0f }, { id::shape, 0.0f } } },
        { "06 Low clouds",             { { id::mode, modeHaze }, { id::variation, 2 }, { id::activity, 0.45f }, { id::size, 2.5f }, { id::repeats, 0.75f }, { id::shape, 0.0f }, { id::tone, 2500 } } },
        { "07 Memory of a riff",       { { id::mode, modeStrum }, { id::activity, 0.9f }, { id::repeats, 0.6f }, { id::step, 4 } } },
        { "08 Climbing fifths",        { { id::mode, modeArp }, { id::activity, 0.9f }, { id::step, 6 }, { id::shape, 0.6f }, { id::repeats, 0.55f } } },
        { "09 Backwards sentences",    { { id::mode, modeShuffle }, { id::reverse, 0.7f }, { id::activity, 0.8f }, { id::repeats, 0.3f } } },
        { "10 Broken record",          { { id::mode, modeStutter }, { id::activity, 0.55f }, { id::shape, 0.8f }, { id::repeats, 0.2f }, { id::step, 2 }, { id::wet, 1.0f } } },
        { "11 The past interrupts",    { { id::mode, modeInterrupt }, { id::variation, 2 }, { id::activity, 0.6f }, { id::shape, 0.7f }, { id::wet, 1.0f }, { id::step, 2 } } },
    };
    return s;
}

Underground::Underground() : PluginBase (describe(), parameters()) {}

void Underground::tapped (int index)
{
    if (index != swTap)
        return;

    const double gap = lastTap >= 0 ? (double) (samples - lastTap) / jmax (1.0, getSampleRate()) : 10.0;

    if (gap < 0.2)                      // switch bounce
        return;

    lastTap = samples;

    if (gap > 2.0) { tapSum = 0.0; tapCount = 0; return; }

    if (tapCount >= 4) { tapSum *= 0.75; tapCount = 3; }
    tapSum += gap;
    ++tapCount;
    tappedBpm = (float) jlimit (40.0, 240.0, 60.0 * tapCount / tapSum);
}

void Underground::onTimer()
{
    if (const float b = tappedBpm.exchange (0.0f); b > 0.0f)
    {
        setParameter (id::bpm, b);
        setParameter (id::tempoSrc, 1.0f);      // you tapped, so you want your own tempo
    }
}

void Underground::render (AudioBuffer<float>& io, int numIn)
{
    Settings s;
    s.mode = roundToInt (value (id::mode));             s.variation = roundToInt (value (id::variation));
    s.beatsPerStep = stepBeats[(size_t) jlimit (0, (int) std::size (stepBeats) - 1, roundToInt (value (id::step)))];
    s.activity = value (id::activity);                  s.size = value (id::size);
    s.repeats = value (id::repeats);                    s.shape = value (id::shape);
    s.pitch = value (id::pitch);                        s.reverse = value (id::reverse);
    s.drift = value (id::drift);                        s.spread = value (id::spread);
    s.tone = value (id::tone);                          s.dry = value (id::dry);
    s.wet = value (id::wet);                            s.on = switchOn (swOn);
    s.hold = switchOn (swHold);

    double bpm = value (id::bpm), beat = -1.0;
    bool fromHost = false;

    if (value (id::tempoSrc) < 0.5f)
        if (auto* ph = getPlayHead())
            if (const auto pos = ph->getPosition())
                if (const auto b = pos->getBpm(); b.hasValue() && *b > 0.0)
                {
                    bpm = *b;
                    fromHost = true;

                    if (const auto q = pos->getPpqPosition(); q.hasValue() && pos->getIsPlaying() && *q >= 0.0)
                        beat = *q;
                }

    uiBpm = (float) bpm;
    uiFromHost = fromHost;
    engine.process (io, numIn, s, bpm, beat);
    samples += io.getNumSamples();
}

//==============================================================================
// Above the hand-drawn line stands the house, where you play. Below it lies what you played: every
// grain being dug up shows as a streak of light, older ones further left, faster ones higher up.
class CellarView final : public Component
{
public:
    explicit CellarView (Underground& p) : proc (p)
    {
        setInterceptsMouseClicks (false, false);
    }

    void update (float in)
    {
        if (proc.engine.readSnapshot (snap))
        {
            if (snap.onsets != lastOnsets) { lastOnsets = snap.onsets; flash = 1.0f; }

            for (int i = 0; i < snap.count; ++i)
                sparks[(size_t) (next++ % (int) sparks.size())] = { snap.grains[(size_t) i], 1.0f };
        }

        for (auto& s : sparks) s.life *= 0.80f;
        const bool hold = proc.value (id::hold) > 0.5f;
        history[(size_t) head] = hold ? history[(size_t) ((head + (int) history.size() - 1) % (int) history.size())] : jmin (1.0f, in * 2.0f);
        if (! hold) head = (head + 1) % (int) history.size();
        flash *= 0.85f;
        light = jmax (jmin (1.0f, in * 2.5f), light * 0.88f);
        repaint();
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const bool hold = proc.value (id::hold) > 0.5f, on = proc.value (id::on) > 0.5f;
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);
        const float ground = r.getY() + r.getHeight() * 0.40f;

        {
            Graphics::ScopedSaveState ss (g);
            Path clip; clip.addRoundedRectangle (r.reduced (1.0f), 12.0f); g.reduceClipRegion (clip);
            g.setGradientFill (ColourGradient (Colour (0xff101014), 0, ground, Colour (0xff17121f), 0, r.getBottom(), false));
            g.fillRect (r.withTop (ground));

            // what's buried: the recent past as a faint wave, now on the right
            const auto cellar = r.withTop (ground + 10.0f).reduced (14.0f, 6.0f);
            const int n = (int) history.size();
            g.setColour ((hold ? colours::amber : colours::dim).withAlpha (0.16f));

            for (int i = 0; i < n; ++i)
            {
                const float h = history[(size_t) ((head + i) % n)] * cellar.getHeight() * 0.8f;
                const float x = cellar.getX() + cellar.getWidth() * (float) i / (float) n;
                g.fillRect (Rectangle<float> (cellar.getWidth() / (float) n - 1.0f, jmax (1.0f, h)).withCentre ({ x, cellar.getCentreY() }));
            }

            // grains
            static const Colour palette[] = { colours::neon, colours::purple.brighter (0.4f), colours::green, colours::royal.brighter (0.2f), colours::amber };

            for (auto& s : sparks)
            {
                if (s.life < 0.04f || s.g.age < 0.0f || s.g.age > seconds) continue;
                const float x = cellar.getRight() - cellar.getWidth() * s.g.age / seconds;
                const float speed = jmax (0.1f, std::abs (s.g.speed));
                const float y = cellar.getCentreY() - cellar.getHeight() * 0.21f * jlimit (-2.0f, 2.0f, std::log2 (speed)) + s.g.pan * cellar.getHeight() * 0.09f;
                const auto c = palette[(size_t) (s.g.id % 5)].withAlpha (jlimit (0.0f, 1.0f, s.life * (0.25f + 0.9f * s.g.level)));
                const float tail = (s.g.speed < 0 ? 1.0f : -1.0f) * (10.0f + 10.0f * speed);
                g.setColour (c.withMultipliedAlpha (0.25f));
                g.drawLine (x, y, x + tail, y, 10.0f);
                g.setColour (c);
                g.drawLine (x, y, x + tail * 0.7f, y, 3.0f);
                g.setColour (Colours::white.withAlpha (c.getFloatAlpha() * 0.9f));
                g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withCentre ({ x, y }));
            }

            g.setColour (colours::dim.withAlpha (0.55f));
            g.setFont (ui (11.0f));
            g.drawText (String (roundToInt (seconds)) + " s ago", cellar.withTop (cellar.getBottom() - 14.0f), Justification::bottomLeft);
            g.drawText (hold ? "held" : "now", cellar.withTop (cellar.getBottom() - 14.0f), Justification::bottomRight);
        }

        // the ground, the house, the clouds
        g.setOpacity (0.95f);
        g.drawImage (borderImage(), Rectangle<float> (r.getX() + 6.0f, ground - 7.0f, r.getWidth() - 12.0f, 14.0f), RectanglePlacement::stretchToFit);
        const float hh = r.getHeight() * 0.34f;
        const auto house = Rectangle<float> (hh * 0.9f, hh).withPosition (r.getRight() - hh * 0.9f - 26.0f, ground - hh + 3.0f);
        const float lit = jmax (light, flash);

        if (lit > 0.03f)
        {
            const auto o = house.expanded (hh * 0.35f);
            const auto c = hold ? colours::amber : colours::neon;
            g.setGradientFill (ColourGradient (c.withAlpha (0.35f * lit), o.getCentre(), c.withAlpha (0.0f), { o.getRight(), o.getCentreY() }, true));
            g.fillEllipse (o);
        }

        g.setOpacity (1.0f);
        g.drawImage (houseImage(), house, RectanglePlacement::centred);
        g.setColour (Colours::white.withAlpha (0.10f));
        g.drawImageWithin (cloudImage (0), (int) (r.getX() + r.getWidth() * 0.46f), (int) (r.getY() + 14.0f), (int) (hh * 0.9f), (int) (hh * 0.5f), RectanglePlacement::centred, true);
        g.drawImageWithin (cloudImage (2), (int) (r.getX() + r.getWidth() * 0.66f), (int) (r.getY() + 30.0f), (int) (hh * 0.6f), (int) (hh * 0.4f), RectanglePlacement::centred, true);

        // mode and tempo
        auto text = r.reduced (20.0f, 0.0f).withBottom (ground - 8.0f).withTrimmedTop (8.0f);
        auto* mode = dynamic_cast<AudioParameterChoice*> (proc.params.getParameter (id::mode));
        drawGlowText (g, mode->getCurrentChoiceName() + (hold ? "  held" : ""), text.removeFromTop (text.getHeight() * 0.62f), display (jmin (56.0f, r.getHeight() * 0.2f)),
                      ! on ? colours::dim : hold ? colours::amber : colours::neon, Justification::centredLeft, 0.25f + 0.3f * flash);
        g.setColour (colours::dim);
        g.setFont (ui (13.0f));
        g.drawText (String (proc.uiBpm.load(), 1) + (proc.uiFromHost.load() ? " BPM from host" : " BPM"), text, Justification::topLeft);

        const int beat = (int) snap.beat;
        for (int i = 0; i < 4; ++i)
        {
            g.setColour (i == beat ? colours::neon : colours::panelHi.brighter (0.2f));
            g.fillEllipse (text.getX() + 150.0f + 14.0f * (float) i, text.getY() + 5.0f, 7.0f, 7.0f);
        }

        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

private:
    static constexpr float seconds = 8.0f;
    struct Spark { GrainView g; float life = 0.0f; };
    Underground& proc;
    Engine::Snapshot snap;
    std::array<Spark, 400> sparks {};
    std::array<float, 240> history {};          // 8 s at 30 fps
    int next = 0, head = 0, lastOnsets = 0;
    float flash = 0, light = 0;
};

//==============================================================================
class UndergroundEditor final : public mysh::EditorBase
{
public:
    explicit UndergroundEditor (Underground& p) : EditorBase (p), view (p)
    {
        addAndMakeVisible (view);
        on   = &addSwitch (Underground::swOn, "EFFECT", "On / off. What's already playing rings out", colours::neon);
        hold = &addSwitch (Underground::swHold, "HOLD", "Stop recording and keep digging in what's there, for as long as you like; play over it", colours::amber);
        tap  = &addSwitch (Underground::swTap, "TAP", "Tap the tempo (switches Tempo to your own)", colours::neon);
        step = &addCombo (id::step, "Step", "The rhythmic unit everything is built from");
        src  = &addCombo (id::tempoSrc, "Tempo", "From host: Ableton's or GuitaRack's tempo.  Own / tap: the OWN TEMPO knob and the TAP switch");

        loops  = &addChoices (id::mode, { "ORBIT", "SLIDE", "TUNNEL", "HAZE", "STRUM", "ARP", "SHUFFLE", "STUTTER", "INTERRUPT" },
                              { "Micro-loops: every note becomes a small loop, each at its own speed and length",
                                "Micro-loops: every pass glides up or down in pitch",
                                "Micro-loops: the newest note turns into a drone",
                                "Grains: a cloud from the last few seconds",
                                "Grains: your last few notes, one per step",
                                "Grains: the newest note climbs through octaves and fifths",
                                "Glitch: the last eight steps in another order",
                                "Glitch: slivers of what you play now, repeated fast",
                                "Glitch: the past cuts in and silences the guitar for a moment" }, colours::purple.brighter (0.2f), 9);
        letters = &addChoices (id::variation, { "A", "B", "C", "D" },
                               { "Plain", "Usually brighter, or the other way round", "Usually lower, or random", "The wildest" }, colours::green);

        const auto n = colours::neon, v = colours::purple.brighter (0.3f), b = colours::royal;
        knobs = { &addKnob (id::activity, "ACTIVITY", n, "How much happens: more loops, denser clouds, fewer gaps"),
                  &addKnob (id::size, "SIZE", n, "Length of the pieces, compared with one step"),
                  &addKnob (id::repeats, "REPEATS", n, "How long things go on; fully up they never stop"),
                  &addKnob (id::shape, "SHAPE", n, "From soft swells to hard cuts"),
                  &addKnob (id::pitch, "PITCH", v, "Shift every piece", true),
                  &addKnob (id::reverse, "REVERSE", v, "How often a piece plays backwards"),
                  &addKnob (id::drift, "DRIFT", v, "A little out of tune, differently every time"),
                  &addKnob (id::spread, "SPREAD", v, "Across the stereo field"),
                  &addKnob (id::tone, "TONE", b, "Low-pass on the effect"),
                  &addKnob (id::dry, "GUITAR", b, "Your guitar"),
                  &addKnob (id::wet, "EFFECT", b, "The pieces"),
                  &addKnob (id::bpm, "OWN TEMPO", colours::green, "Used when Tempo is set to your own") };

        setResizable (true, true);
        setResizeLimits (980, 680, 2400, 1600);
        setSize (1100, 760);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        on->setBounds (row.removeFromLeft (92).reduced (2, 1));
        hold->setBounds (row.removeFromLeft (92).reduced (2, 1));
        tap->setBounds (row.removeFromLeft (70).reduced (2, 1));
        row.removeFromLeft (12);
        letters->setBounds (row.removeFromLeft (jmin (170, row.getWidth())));

        auto k = c.removeFromBottom (228);
        panels = { k };
        k.reduce (10, 8);
        auto side = k.removeFromRight (190).reduced (8, 0);
        spread (k.removeFromTop (k.getHeight() / 2), { knobs.begin(), knobs.begin() + 6 });
        spread (k, { knobs.begin() + 6, knobs.end() });
        step->setBounds (side.removeFromTop (side.getHeight() / 2).withSizeKeepingCentre (side.getWidth(), 46));
        src->setBounds (side.withSizeKeepingCentre (side.getWidth(), 46));

        c.removeFromBottom (8);
        loops->setBounds (c.removeFromBottom (40));
        c.removeFromBottom (6);
        view.setBounds (c);
    }

    void tick (float in) override       { view.update (in); }

private:
    CellarView view;
    mysh::LearnButton *on, *hold, *tap;
    mysh::LabelledCombo *step, *src;
    mysh::ChoiceButtons *loops, *letters;
    std::vector<Component*> knobs;
};

AudioProcessorEditor* Underground::createEditor()   { return new UndergroundEditor (*this); }

} // namespace ug

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new ug::Underground(); }
