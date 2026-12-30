#include "Plugin.h"

namespace net
{
using namespace brand;

static const StringArray tunings { "Overtones", "Stacked thirds", "Stacked fifths", "Chromatic", "Major", "Minor", "Sus 2 / 9", "Major 7", "Minor 7", "Guitar strings", "Played notes (MIDI)" };

static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    l.choice (id::tuningA, "Tuning A", tunings, tunFifths);
    l.choice (id::tuningB, "Tuning B", tunings, tunMajor);
    l.number (id::morph, "A to B", { 0.0f, 1.0f, 0.001f }, 0.0f, L::percent);
    l.whole  (id::root, "Lowest note", 28, 57, 40, [] (int x, int) { return MidiMessage::getMidiNoteName (x, true, true, 4); });
    l.number (id::fine, "Fine tune", { -50.0f, 50.0f, 0.1f }, 0.0f, [] (float x, int) { return (x > 0 ? "+" : "") + String (roundToInt (x)) + " ct"; });
    l.choice (id::model, "Made of", { "Strings", "Tubes", "Bars" }, modString);
    l.number (id::decay, "Decay", { 0.1f, 30.0f, 0.01f, 0.35f }, 4.0f, L::seconds);
    l.number (id::bright, "Brightness", { 0.0f, 1.0f, 0.001f }, 0.6f, L::percent);
    l.number (id::drift, "Drift", { 0.0f, 1.0f, 0.001f }, 0.25f, L::percent);
    l.number (id::spread, "Spread", { 0.0f, 1.0f, 0.001f }, 0.75f, L::percent);
    l.number (id::drive, "Push", { 0.0f, 1.0f, 0.001f }, 0.2f, L::percent);
    l.number (id::dry, "Guitar", { 0.0f, 1.5f, 0.001f }, 1.0f, L::percent);
    l.number (id::wet, "Strings", { 0.0f, 2.0f, 0.001f }, 0.8f, L::percent);
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::hold, "Hold", false);
    l.toggle (id::strum, "STRUM (footswitch)", false);
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "Netochka";
    s.extension = "netpreset";
    s.switches = { { "Effect on/off", id::on, true }, { "HOLD", id::hold, true }, { "STRUM", id::strum, false } };
    s.knobs = { id::morph, id::root, id::decay, id::bright, id::drift, id::drive, id::spread, id::fine, id::dry, id::wet };
    s.factory = {
        { "01 Stepfather's violin",    {} },
        { "02 Open sixth string",      { { id::tuningA, tunOvertones }, { id::decay, 7.0f }, { id::bright, 0.75f } } },
        { "03 Minor to major",         { { id::tuningA, tunMinor }, { id::tuningB, tunMajor }, { id::root, 45 }, { id::decay, 6.0f } } },
        { "04 Room full of guitars",   { { id::tuningA, tunOpen }, { id::decay, 3.0f }, { id::bright, 0.8f }, { id::drift, 0.4f }, { id::wet, 0.6f } } },
        { "05 Organ pipes",            { { id::model, modTube }, { id::tuningA, tunSus }, { id::decay, 2.5f }, { id::bright, 0.45f } } },
        { "06 Glass and metal",        { { id::model, modBar }, { id::tuningA, tunMaj7 }, { id::root, 52 }, { id::decay, 5.0f }, { id::bright, 0.7f } } },
        { "07 Chromatic fog",          { { id::tuningA, tunChromatic }, { id::decay, 9.0f }, { id::bright, 0.3f }, { id::drift, 0.6f }, { id::spread, 1.0f }, { id::wet, 0.6f } } },
        { "08 Chords from the keys",   { { id::tuningA, tunPlayed }, { id::decay, 8.0f }, { id::drive, 0.4f }, { id::dry, 0.8f } } },
    };
    return s;
}

Netochka::Netochka() : PluginBase (describe(), parameters()) {}

void Netochka::noteReceived (const MidiMessage& m)
{
    if (m.isNoteOn())        engine.noteOn (m.getNoteNumber());
    else if (m.isNoteOff())  engine.noteOff (m.getNoteNumber());
}

void Netochka::render (AudioBuffer<float>& io, int numIn)
{
    Settings s;
    s.tuningA = roundToInt (value (id::tuningA));   s.tuningB = roundToInt (value (id::tuningB));
    s.morph = value (id::morph);                    s.root = value (id::root);
    s.fine = value (id::fine);                      s.model = roundToInt (value (id::model));
    s.decay = value (id::decay);                    s.bright = value (id::bright);
    s.drift = value (id::drift);                    s.spread = value (id::spread);
    s.drive = value (id::drive);                    s.dry = value (id::dry);
    s.wet = value (id::wet);                        s.on = switchOn (swOn); s.wetOnly = wetOnly();
    s.hold = switchOn (swHold);
    engine.process (io, numIn, s);
}

//==============================================================================
// Eight strings stretched under the clouds; the ones that sing move and light up.
class StringsView final : public Component
{
public:
    explicit StringsView (Netochka& p) : proc (p)      { setInterceptsMouseClicks (false, false); }

    void update()
    {
        ++frame;
        for (size_t v = 0; v < numVoices; ++v)
        {
            const float now = jmin (1.0f, proc.engine.uiLevel[v].exchange (0.0f) * 2.2f);
            level[v] = jmax (now, level[v] * 0.88f);
        }
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        const bool on = proc.value (id::on) > 0.5f, hold = proc.value (id::hold) > 0.5f;
        const int model = roundToInt (proc.value (id::model));
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);

        g.setColour (Colours::white.withAlpha (0.07f));
        g.drawImageWithin (cloudImage (0), (int) (r.getWidth() * 0.62f), 10, (int) (r.getWidth() * 0.16f), (int) (r.getHeight() * 0.2f), RectanglePlacement::centred, true);
        g.drawImageWithin (cloudImage (1), (int) (r.getWidth() * 0.80f), 24, (int) (r.getWidth() * 0.13f), (int) (r.getHeight() * 0.16f), RectanglePlacement::centred, true);

        auto head = r.reduced (20.0f, 8.0f).removeFromTop (r.getHeight() * 0.18f);
        const float morph = proc.value (id::morph);
        auto name = [&] (const char* pid) { return dynamic_cast<AudioParameterChoice*> (proc.params.getParameter (pid))->getCurrentChoiceName(); };
        const String title = morph < 0.01f ? name (id::tuningA) : morph > 0.99f ? name (id::tuningB) : name (id::tuningA) + "  >  " + name (id::tuningB);
        drawGlowText (g, title + (hold ? "   held" : ""), head, display (jmin (40.0f, head.getHeight() * 0.8f)), ! on ? colours::dim : hold ? colours::amber : colours::neon, Justification::centredLeft, 0.3f);

        const auto field = r.reduced (24.0f, 0.0f).withTrimmedTop (r.getHeight() * 0.22f).withTrimmedBottom (16.0f);
        static const Colour palette[4] = { colours::green, colours::neon, colours::royal.brighter (0.35f), colours::purple.brighter (0.4f) };

        for (int v = 0; v < numVoices; ++v)
        {
            const float note = proc.engine.uiNote[(size_t) v].load();
            const float y = field.getBottom() - field.getHeight() * ((float) v + 0.5f) / (float) numVoices;
            const float x0 = field.getX() + 54.0f, x1 = field.getRight() - 6.0f;
            const float amp = level[(size_t) v] * field.getHeight() / (float) numVoices * 0.8f;
            const auto c = palette[v / 2].brighter ((v & 1) ? 0.2f : 0.0f);

            g.setColour (c.withAlpha (0.5f + 0.5f * level[(size_t) v]));
            g.setFont (ui (13.0f, true));
            g.drawText (MidiMessage::getMidiNoteName (roundToInt (note), true, true, 4), Rectangle<float> (field.getX(), y - 9.0f, 46.0f, 18.0f), Justification::centredRight);

            Path p;
            const int points = 90, humps = 1 + (v % 4);
            const float beat = std::cos ((float) frame * (0.9f + 0.13f * (float) v));

            for (int i = 0; i <= points; ++i)
            {
                const float t = (float) i / (float) points;
                // strings move everywhere, tubes are open at one end, bars bend in the middle
                const float shape = model == modTube ? std::sin (MathConstants<float>::halfPi * t * (float) (2 * humps - 1))
                                                     : std::sin (MathConstants<float>::pi * t * (float) humps);
                const Point<float> q (x0 + (x1 - x0) * t, y + amp * beat * shape);
                if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
            }

            const float thick = (model == modString ? 1.2f : model == modTube ? 5.0f : 3.2f) + 0.12f * (float) (numVoices - v);

            if (level[(size_t) v] > 0.03f && on)
            {
                g.setColour (c.withAlpha (0.22f * level[(size_t) v]));
                g.strokePath (p, PathStrokeType (thick + 9.0f));
            }

            g.setColour ((level[(size_t) v] > 0.03f ? c : colours::dim).withAlpha (0.35f + 0.65f * level[(size_t) v]));
            g.strokePath (p, PathStrokeType (thick));
        }

        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

private:
    Netochka& proc;
    std::array<float, numVoices> level {};
    int frame = 0;
};

class NetochkaEditor final : public mysh::EditorBase
{
public:
    explicit NetochkaEditor (Netochka& p) : EditorBase (p), view (p)
    {
        addAndMakeVisible (view);
        on    = &addSwitch (Netochka::swOn, "EFFECT", "On / off. The strings ring out", colours::neon);
        hold  = &addSwitch (Netochka::swHold, "HOLD", "The strings keep sounding and stop listening: play over them", colours::amber);
        strum = &addSwitch (Netochka::swStrum, "STRUM", "Strike all the strings", colours::neon);
        model = &addChoices (id::model, { "STRINGS", "TUBES", "BARS" }, { "Like the open strings of another guitar", "Hollow, only every other overtone", "Metal, bell-like" }, colours::purple.brighter (0.2f));
        a = &addCombo (id::tuningA, "Tuning A", "Played notes: hold a chord on a MIDI keyboard or the Launchpad and the strings tune to it");
        b = &addCombo (id::tuningB, "Tuning B", "Where A TO B goes");

        const auto n = colours::neon, v = colours::purple.brighter (0.3f), bl = colours::royal;
        knobs = { &addKnob (id::morph, "A TO B", colours::amber, "Every string glides from tuning A to tuning B. Good on an expression pedal"),
                  &addKnob (id::root, "LOWEST NOTE", n, "Set it to the key of the song"),
                  &addKnob (id::fine, "FINE", n, "If the band isn't at 440", true),
                  &addKnob (id::decay, "DECAY", n, "How long they ring"),
                  &addKnob (id::bright, "BRIGHTNESS", v, "How long the overtones last"),
                  &addKnob (id::drift, "DRIFT", v, "Slowly in and out of tune"),
                  &addKnob (id::drive, "PUSH", v, "How hard your guitar pushes them"),
                  &addKnob (id::spread, "SPREAD", bl, "Across the stereo field"),
                  &addKnob (id::dry, "GUITAR", bl, "Your guitar"),
                  &addKnob (id::wet, "STRINGS", bl, "The strings") };

        setResizable (true, true);
        setResizeLimits (980, 620, 2400, 1600);
        setSize (1100, 700);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        on->setBounds (row.removeFromLeft (92).reduced (2, 1));
        hold->setBounds (row.removeFromLeft (80).reduced (2, 1));
        strum->setBounds (row.removeFromLeft (80).reduced (2, 1));
        row.removeFromLeft (12);
        model->setBounds (row.removeFromLeft (jmin (260, row.getWidth())));

        auto k = c.removeFromBottom (124);
        panels = { k };
        k.reduce (10, 8);
        auto side = k.removeFromRight (190).reduced (8, 0);
        a->setBounds (side.removeFromTop (side.getHeight() / 2).withSizeKeepingCentre (side.getWidth(), 46));
        b->setBounds (side.withSizeKeepingCentre (side.getWidth(), 46));
        spread (k, knobs);
        c.removeFromBottom (8);
        view.setBounds (c);
    }

    void tick (float) override      { view.update(); }

private:
    StringsView view;
    mysh::LearnButton *on, *hold, *strum;
    mysh::ChoiceButtons* model;
    mysh::LabelledCombo *a, *b;
    std::vector<Component*> knobs;
};

AudioProcessorEditor* Netochka::createEditor()   { return new NetochkaEditor (*this); }
} // namespace net

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new net::Netochka(); }
