#include "Plugin.h"

namespace dmn
{
using namespace brand;

static String noteName (int note)       { return MidiMessage::getMidiNoteName (note, true, true, 4); }
static float noteToHz (int note)        { return 440.0f * std::exp2 ((float) (note - 69) / 12.0f); }
static constexpr int lowestNote = 24, highestNote = 110;        // C1 to D8

// the note a frequency is on, or 0 if it's between notes
static int noteAt (float hz)
{
    const float n = 69.0f + 12.0f * std::log2 (jmax (0.01f, hz) / 440.0f);
    const int note = roundToInt (n);
    return note >= lowestNote && note <= highestNote && std::abs (n - (float) note) < 0.06f ? note : 0;
}

static String freqText (float hz, int)
{
    auto t = mysh::Layout::hertz (hz, 0);

    if (const int note = noteAt (hz); note > 0)
        t << "  " << noteName (note);

    return t;
}

static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    l.choice (id::mode, "Mode", { "Ring", "Up", "Down", "Wide", "Shift" }, modeRing);
    l.choice (id::wave, "Wave", { "Sine", "Triangle", "Saw", "Square" }, waveSine);
    l.number (id::freq, "Frequency", { 0.5f, 5000.0f, 0.01f, 0.25f }, 220.0f, freqText);
    l.toggle (id::follow, "Follow", false);
    l.whole  (id::interval, "Interval", -24, 24, 12, [] (int x, int) { return (x > 0 ? "+" : "") + String (x) + " st"; });
    l.number (id::fine, "Fine", { -100.0f, 100.0f, 0.1f }, 0.0f, [] (float x, int) { return (x > 0.05f ? "+" : "") + String (x, 1) + " ct"; });
    l.number (id::glide, "Glide", { 0.0f, 1.0f, 0.001f, 0.5f }, 0.02f, L::seconds);
    l.number (id::lfoRate, "LFO rate", { 0.05f, 20.0f, 0.01f, 0.4f }, 2.0f, L::hertz);
    l.number (id::lfoDepth, "LFO depth", { 0.0f, 24.0f, 0.01f, 0.5f }, 0.0f, [] (float x, int) { return x < 0.01f ? String ("off") : String (x, x < 1.0f ? 2 : 1) + " st"; });
    l.number (id::touch, "Touch", { -1.0f, 1.0f, 0.01f }, 0.0f, [] (float x, int) { return std::abs (x) < 0.005f ? String ("off") : (x > 0 ? "up " : "down ") + String (roundToInt (std::abs (x) * 100.0f)); });
    l.number (id::spiral, "Spiral", { 0.0f, 0.97f, 0.001f }, 0.0f, L::percent);
    l.number (id::spiralMs, "Spiral time", { 1.0f, 1000.0f, 0.1f, 0.4f }, 90.0f, [] (float x, int) { return (x < 20.0f ? String (x, 1) : String (roundToInt (x))) + " ms"; });
    l.number (id::tone, "Tone", { 200.0f, 18000.0f, 1.0f, 0.35f }, 9000.0f, L::hertz);
    l.number (id::mix, "Mix", { 0.0f, 1.0f, 0.001f }, 0.6f, L::percent);
    l.number (id::level, "Level", { 0.0f, 2.0f, 0.001f }, 1.0f, L::percent);
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::tune, "TUNE (footswitch)", false);
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "Demons";
    s.extension = "dmpreset";
    s.switches = { { "Effect on/off", id::on, true }, { "FOLLOW", id::follow, true, true }, { "TUNE", id::tune, false } };
    s.knobs = { id::freq, id::interval, id::fine, id::glide, id::lfoRate, id::lfoDepth, id::touch, id::spiral, id::spiralMs, id::tone, id::mix, id::level };
    s.factory = {
        { "01 Bell that follows you",      { { id::follow, 1 }, { id::interval, 19 }, { id::mix, 0.45f }, { id::tone, 6000 } } },
        { "02 Classic clang",              { { id::freq, 311.0f }, { id::mix, 0.6f } } },
        { "03 Octave ghost",               { { id::follow, 1 }, { id::interval, 0 }, { id::mode, modeUp }, { id::mix, 0.5f }, { id::tone, 5000 } } },
        { "04 Slow stereo drift",          { { id::mode, modeWide }, { id::freq, 0.8f }, { id::mix, 0.5f } } },
        { "05 Rising spiral",              { { id::mode, modeUp }, { id::freq, 38.0f }, { id::spiral, 0.8f }, { id::spiralMs, 130 }, { id::mix, 0.5f }, { id::tone, 5000 } } },
        { "06 Falling into the well",      { { id::mode, modeDown }, { id::freq, 55.0f }, { id::spiral, 0.85f }, { id::spiralMs, 240 }, { id::mix, 0.55f }, { id::tone, 4000 } } },
        { "07 Robot tremolo",              { { id::freq, 11.0f }, { id::wave, waveSquare }, { id::mix, 1.0f } } },
        { "08 Possessed (touch)",          { { id::freq, 180.0f }, { id::touch, 0.8f }, { id::wave, waveSaw }, { id::mix, 0.6f }, { id::tone, 4500 } } },
        { "09 Whammy (map Interval)",      { { id::mode, modeShift }, { id::interval, 12 }, { id::mix, 1.0f }, { id::glide, 0.05f } } },
        { "10 Fifths climbing",            { { id::mode, modeShift }, { id::interval, 7 }, { id::spiral, 0.7f }, { id::spiralMs, 250 }, { id::mix, 0.5f }, { id::tone, 6000 } } },
    };
    return s;
}

Demons::Demons() : PluginBase (describe(), parameters()) {}

void Demons::render (AudioBuffer<float>& io, int numIn)
{
    Settings s;
    s.mode = roundToInt (value (id::mode));     s.wave = roundToInt (value (id::wave));
    s.freq = value (id::freq);                  s.follow = switchOn (swFollow);
    s.interval = value (id::interval);          s.fine = value (id::fine);
    s.glide = value (id::glide);                s.lfoRate = value (id::lfoRate);
    s.lfoDepth = value (id::lfoDepth);          s.touch = value (id::touch);
    s.spiral = value (id::spiral);              s.spiralMs = value (id::spiralMs);
    s.tone = value (id::tone);                  s.mix = value (id::mix);
    s.level = value (id::level);                s.on = switchOn (swOn);
    engine.process (io, numIn, s);
}

void Demons::onTimer()
{
    if (const float hz = engine.tunedHz.exchange (0.0f); hz > 0.0f)
        fixTone (hz);
}

void Demons::fixTone (float hz)
{
    setParameter (id::freq, hz);
    setParameter (id::fine, 0.0f);
    setParameter (id::follow, 0.0f);            // a fixed tone from now on
}

void Demons::chooseNote (int note)
{
    engine.tuneArmed = false;                   // or the next note you play would replace it
    fixTone (noteToHz (note));
}

//==============================================================================
// "Storm clouds race, storm clouds whirl": the site's cloud is your guitar. The tone tears two ghosts
// out of it, the sum above and the difference below, at the distance set by the frequency.
class StormView final : public Component
{
public:
    explicit StormView (Demons& d) : proc (d)
    {
        setInterceptsMouseClicks (false, false);

        for (int i = 0; i < 3; ++i)
            clouds[(size_t) i] = cloudImage (i);
    }

    void update (float in)
    {
        auto& e = proc.engine;
        guitar = jmax (jmin (1.0f, in * 2.5f), guitar * 0.86f);
        wet = jmax (jmin (1.0f, e.uiWet.exchange (0.0f) * 2.0f), wet * 0.88f);
        mode = roundToInt (proc.value (id::mode));
        follow = proc.value (id::follow) > 0.5f;
        armed = e.tuneArmed.load();
        on = proc.value (id::on) > 0.5f;
        carrier = e.uiCarrier.load();
        note = e.uiNote.load();
        spiral = proc.value (id::spiral);
        spin += 0.02f + 0.02f * std::log2 (1.0f + (mode == modeShift ? 100.0f : carrier));
        repaint();
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
        g.reduceClipRegion (getLocalBounds().reduced (2));

        // log scale for the distance: 1 Hz = together, 2 kHz = far apart
        const float hz = mode == modeShift ? 40.0f * std::abs (std::log2 (jmax (0.01f, carrier))) * 6.0f : carrier;
        const float apart = jlimit (0.0f, 1.0f, std::log10 (1.0f + hz) / 3.3f) * r.getHeight() * 0.30f;
        const auto c = Point<float> (r.getX() + r.getWidth() * 0.36f, r.getCentreY());
        const float size = jmin (r.getHeight() * 0.62f, r.getWidth() * 0.34f);

        // the tone: a string of light across the storm
        const auto toneColour = armed ? colours::amber : follow ? colours::green : colours::neon;
        const float cycles = jlimit (1.0f, 60.0f, 2.0f + 3.0f * std::log2 (1.0f + hz / 20.0f));
        Path wave;

        for (float x = r.getX(); x <= r.getRight(); x += 2.0f)
        {
            const float t = (x - r.getX()) / r.getWidth();
            const float env = 6.0f + 26.0f * wet;
            const float y = c.y + env * std::sin (MathConstants<float>::twoPi * cycles * t + spin * 4.0f) * std::sin (MathConstants<float>::pi * t);
            if (x == r.getX()) wave.startNewSubPath (x, y); else wave.lineTo (x, y);
        }

        g.setColour (toneColour.withAlpha (on ? 0.12f + 0.12f * wet : 0.05f));
        g.strokePath (wave, PathStrokeType (7.0f));
        g.setColour (toneColour.withAlpha (on ? 0.55f : 0.15f));
        g.strokePath (wave, PathStrokeType (1.6f));

        // spiral: echoes of the ghosts, further and further away
        const bool up = mode != modeDown && (mode != modeShift || carrier >= 1.0f), down = mode == modeRing || mode == modeDown || mode == modeWide || (mode == modeShift && carrier < 1.0f);
        const float shake = 5.0f * wet;
        const int echoes = 1 + roundToInt (spiral * 4.0f);

        for (int k = echoes; k >= 1; --k)
        {
            const float a = (on ? 0.25f + 0.75f * wet : 0.08f) * std::pow (0.5f + 0.4f * spiral, (float) (k - 1)), s = size * std::pow (0.88f, (float) (k - 1));
            const float side = mode == modeWide ? size * 0.35f : 0.0f;
            const Point<float> jitter (shake * std::sin (spin * 9.0f + (float) k), shake * std::cos (spin * 7.0f));
            if (up)   ghost (g, clouds[1], c + Point<float> (-side, -apart * (float) k) + jitter, s, colours::red.withAlpha (a), false);
            if (down) ghost (g, clouds[2], c + Point<float> (side, apart * (float) k) - jitter, s, colours::purple.brighter (0.25f).withAlpha (a), true);
        }

        ghost (g, clouds[0], c, size, Colours::white.withAlpha (0.45f + 0.55f * guitar), false);

        // what the tone is doing, in words
        auto text = r.withTrimmedLeft (r.getWidth() * 0.62f).reduced (10.0f, r.getHeight() * 0.18f);
        String big, small;

        if (mode == modeShift)
        {
            const float st = 12.0f * std::log2 (jmax (0.01f, carrier));
            big = (st > 0.05f ? "+" : "") + (std::abs (st - std::round (st)) < 0.02f ? String (roundToInt (st)) : String (st, 1));
            small = "semitones";
        }
        else
        {
            big = carrier < 10.0f ? String (carrier, 2) : carrier < 100.0f ? String (carrier, 1) : carrier < 1000.0f ? String (roundToInt (carrier)) : String (carrier / 1000.0f, 2) + "k";
            small = "Hz";
        }

        if (armed)          { big = "TUNE"; small = "play the note"; }
        else if (follow && mode != modeShift)
            small = note > 0.0f ? "Hz, following " + MidiMessage::getMidiNoteName (roundToInt (note), true, true, 4) : "play a note to follow";

        drawGlowText (g, big, text.removeFromTop (text.getHeight() * 0.7f), display (jmin (92.0f, r.getHeight() * 0.36f)),
                      on ? toneColour : colours::dim, Justification::centred, 0.25f + 0.35f * wet);
        g.setColour (colours::dim);
        g.setFont (ui (14.0f));
        g.drawText (small, text.removeFromTop (22.0f), Justification::centred);
    }

private:
    static void ghost (Graphics& g, const Image& im, Point<float> c, float size, Colour col, bool upsideDown)
    {
        const float k = size / (float) im.getWidth();
        auto t = AffineTransform::translation (-0.5f * (float) im.getWidth(), -0.5f * (float) im.getHeight()).scaled (k, upsideDown ? -k : k).translated (c.x, c.y);
        g.setColour (col);
        g.drawImageTransformed (im, t, true);
    }

    Demons& proc;
    std::array<Image, 3> clouds;
    float guitar = 0, wet = 0, carrier = 220, note = 0, spiral = 0, spin = 0;
    int mode = 0;
    bool follow = false, armed = false, on = true;
};

//==============================================================================
class DemonsEditor final : public mysh::EditorBase
{
public:
    explicit DemonsEditor (Demons& p) : EditorBase (p), demons (p), view (p)
    {
        addAndMakeVisible (view);
        on     = &addSwitch (Demons::swOn, "EFFECT", "On / off. A spiral rings out when you switch it off", colours::neon);
        follow = &addSwitch (Demons::swFollow, "FOLLOW", "The tone follows the notes you play, at the interval you set, so the clang stays in key", colours::green);
        tune   = &addSwitch (Demons::swTune, "TUNE", "Then play one note: the tone is tuned to it and stays there", colours::amber);
        wave   = &addChoices (id::wave, { "SINE", "TRI", "SAW", "SQR" }, { "Purest", "A little edge", "Rough", "Hollow and harsh; at low frequencies it chops" }, colours::neon);
        mode   = &addChoices (id::mode, { "RING", "UP", "DOWN", "WIDE", "SHIFT" },
                              { "Ring modulator: sum and difference together", "Only the sum: every frequency moves up by the same number of Hz",
                                "Only the difference: everything moves down", "Sum on the left, difference on the right",
                                "Ordinary pitch shifter: intervals stay in tune" }, colours::red);

        const auto n = colours::neon, p1 = colours::purple.brighter (0.3f), r = colours::red, b = colours::royal;
        knobs = { &addKnob (id::freq, "FREQUENCY", n, "The tone, when it isn't following. Great on an expression pedal"),
                  &addKnob (id::interval, "INTERVAL", n, "FOLLOW: distance from your note to the tone. SHIFT: how far to shift", true),
                  &addKnob (id::fine, "FINE", n, "Slight detune: slow beating", true),
                  &addKnob (id::glide, "GLIDE", n, "How smoothly the tone moves to a new note"),
                  &addKnob (id::lfoRate, "LFO RATE", p1, "How fast the tone wobbles"),
                  &addKnob (id::lfoDepth, "LFO DEPTH", p1, "How far the tone wobbles"),
                  &addKnob (id::touch, "TOUCH", p1, "Playing harder pushes the tone up or down", true),
                  &addKnob (id::spiral, "SPIRAL", r, "Feeds the result back in, so every echo is shifted again"),
                  &addKnob (id::spiralMs, "SPIRAL TIME", r, "Time between the turns of the spiral"),
                  &addKnob (id::tone, "TONE", b, "Low-pass on the effect"),
                  &addKnob (id::mix, "MIX", b, "Guitar against effect"),
                  &addKnob (id::level, "LEVEL", b, "Volume of the effect") };

        // the note menu shows and sets FREQUENCY; it isn't a parameter of its own
        for (int octave = 1; octave <= 8; ++octave)
        {
            PopupMenu notes;
            for (int note = 12 * (octave + 1); note < 12 * (octave + 2) && note <= highestNote; ++note)
                notes.addItem (note, noteName (note));

            const auto* strings = octave == 2 ? "   (E and A strings)" : octave == 3 ? "   (D, G and B strings)" : octave == 4 ? "   (high E string)" : "";
            noteBox.getRootMenu()->addSubMenu ("Octave " + String (octave) + strings, notes);
        }

        noteBox.setTooltip ("Choose the note of the tone. Turns FOLLOW off and sets FINE to 0");
        noteBox.setJustificationType (Justification::centred);
        noteBox.onChange = [this, &p] { if (const int note = noteBox.getSelectedId(); note > 0) p.chooseNote (note); };
        addAndMakeVisible (noteBox);
        showNote();

        setResizable (true, true);
        setResizeLimits (960, 640, 2400, 1600);
        setSize (1100, 720);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        on->setBounds (row.removeFromLeft (92).reduced (2, 1));
        follow->setBounds (row.removeFromLeft (92).reduced (2, 1));
        tune->setBounds (row.removeFromLeft (76).reduced (2, 1));
        row.removeFromLeft (14);
        wave->setBounds (row.removeFromLeft (jmin (230, row.getWidth())));

        auto k = c.removeFromBottom (236);
        panels = { k };
        k.reduce (10, 8);
        spread (k.removeFromTop (k.getHeight() / 2), { knobs.begin(), knobs.begin() + 6 });
        spread (k, { knobs.begin() + 6, knobs.end() });
        c.removeFromBottom (8);
        mode->setBounds (c.removeFromBottom (40));
        c.removeFromBottom (6);
        view.setBounds (c);
        noteBox.setBounds (c.withTrimmedLeft (roundToInt ((float) c.getWidth() * 0.62f)).removeFromBottom (roundToInt ((float) c.getHeight() * 0.10f) + 30)
                            .removeFromTop (30).withSizeKeepingCentre (170, 30));
    }

    void tick (float in) override       { view.update (in); showNote(); }

private:
    void showNote()
    {
        const bool following = demons.value (id::follow) > 0.5f, shift = roundToInt (demons.value (id::mode)) == modeShift;
        noteBox.setEnabled (! shift);           // SHIFT has no tone
        noteBox.setTextWhenNothingSelected (following ? "Follows you" : "Choose a note");
        noteBox.setSelectedId (following ? 0 : noteAt (demons.value (id::freq)), dontSendNotification);
    }

    Demons& demons;
    ComboBox noteBox;
    StormView view;
    mysh::LearnButton *on, *follow, *tune;
    mysh::ChoiceButtons *wave, *mode;
    std::vector<Component*> knobs;
};

AudioProcessorEditor* Demons::createEditor()    { return new DemonsEditor (*this); }

} // namespace dmn

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new dmn::Demons(); }
