#include "Plugin.h"

namespace inq
{
using namespace brand;

static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    const auto db = [] (float x, int) { return (x > 0 ? "+" : "") + String (roundToInt (x)) + " dB"; };
    l.choice (id::source, "Sound", { "Guitar", "Synth follows the guitar", "Drone", "Major chord", "Minor chord", "Keys (MIDI)" }, srcGuitar);
    l.choice (id::wave, "Synth", { "Saw", "Pulse", "Choir" }, waveSaw);
    l.whole  (id::root, "Drone note", 28, 64, 45, [] (int x, int) { return MidiMessage::getMidiNoteName (x, true, true, 4); });
    l.whole  (id::octave, "Octave", -2, 2, 0, [] (int x, int) { return (x > 0 ? "+" : "") + String (x); });
    l.number (id::bands, "Bands", { 8.0f, 256.0f, 1.0f, 0.4f }, 32.0f, [] (float x, int) { return String (roundToInt (x)); });
    l.number (id::formant, "Formant", { -12.0f, 12.0f, 0.01f }, 0.0f, [] (float x, int) { return (x > 0 ? "+" : "") + String (x, 1) + " st"; });
    l.number (id::clarity, "Clarity", { 0.0f, 1.0f, 0.001f }, 0.75f, L::percent);
    l.number (id::tone, "Tone", { -1.0f, 1.0f, 0.001f }, 0.1f, [] (float x, int) { return std::abs (x) < 0.02f ? String ("flat") : (x < 0 ? "dark " : "bright ") + String (roundToInt (std::abs (x) * 100.0f)); });
    l.number (id::smooth, "Smooth", { 0.005f, 1.5f, 0.0001f, 0.3f }, 0.03f, L::seconds);
    l.number (id::consonants, "S and T", { 0.0f, 1.0f, 0.001f }, 0.5f, L::percent);
    l.number (id::dirt, "Dirt", { 0.0f, 1.0f, 0.001f }, 0.35f, L::percent);
    l.choice (id::voiceIn, "Voice comes from", { "Sidechain, or else input 2", "Sidechain", "Input 2 (right)", "Input 1 (left)" }, 0);
    l.number (id::voiceDb, "Voice gain", { -24.0f, 36.0f, 0.1f }, 0.0f, db);
    l.number (id::gate, "Gate", { -80.0f, -20.0f, 0.1f }, -50.0f, db);
    l.number (id::voiceOut, "Voice", { 0.0f, 1.5f, 0.001f }, 0.0f, L::percent);
    l.number (id::dry, "Guitar", { 0.0f, 1.5f, 0.001f }, 0.0f, L::percent);
    l.number (id::wet, "Vocoder", { 0.0f, 2.0f, 0.001f }, 1.0f, L::percent);
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::hold, "Hold", false);
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "The Grand Inquisitor";
    s.extension = "inqpreset";
    s.sidechain = true;
    s.switches = { { "Effect on/off", id::on, true }, { "HOLD", id::hold, true } };
    s.knobs = { id::bands, id::formant, id::clarity, id::tone, id::smooth, id::consonants, id::dirt, id::root, id::octave, id::voiceDb, id::gate, id::voiceOut, id::dry, id::wet };
    s.notInPresets = { id::voiceIn, id::voiceDb, id::gate };
    s.factory = {
        { "01 The guitar speaks",      {} },
        { "02 Old machine",            { { id::source, srcFollow }, { id::bands, 10 }, { id::clarity, 0.9f }, { id::smooth, 0.05f }, { id::wave, wavePulse } } },
        { "03 Why have you come",      { { id::source, srcMinor }, { id::root, 40 }, { id::wave, waveChoir }, { id::bands, 48 }, { id::smooth, 0.12f } } },
        { "04 Robot, one note",        { { id::source, srcDrone }, { id::root, 45 }, { id::bands, 20 }, { id::clarity, 1.0f } } },
        { "05 Choir from the keys",    { { id::source, srcKeys }, { id::wave, waveChoir }, { id::bands, 80 }, { id::smooth, 0.08f } } },
        { "06 Giant",                  { { id::source, srcFollow }, { id::octave, -1 }, { id::formant, -6 }, { id::bands, 40 }, { id::tone, -0.2f } } },
        { "07 Fuzz with a mouth",      { { id::dirt, 0.8f }, { id::bands, 24 }, { id::clarity, 0.9f }, { id::tone, 0.0f }, { id::consonants, 0.3f } } },
        { "08 Whispering guitar",      { { id::dry, 0.7f }, { id::wet, 0.7f }, { id::bands, 128 }, { id::clarity, 0.5f }, { id::smooth, 0.25f }, { id::consonants, 0.8f } } },
        { "09 Beatbox into a chord",   { { id::source, srcMajor }, { id::root, 45 }, { id::bands, 32 }, { id::smooth, 0.015f }, { id::consonants, 0.7f }, { id::voiceOut, 0.4f } } },
    };
    return s;
}

Inquisitor::Inquisitor() : PluginBase (describe(), parameters()) {}

void Inquisitor::prepareEngine (double sr, int block)
{
    work.setSize (3, jmax (64, block));
    engine.prepare (sr, block);
}

void Inquisitor::render (AudioBuffer<float>& io, int numIn)
{
    Settings s;
    s.source = roundToInt (value (id::source));     s.wave = roundToInt (value (id::wave));
    s.root = value (id::root);                      s.octave = roundToInt (value (id::octave));
    s.bands = roundToInt (value (id::bands));       s.formant = value (id::formant);
    s.clarity = value (id::clarity);                s.tone = value (id::tone);
    s.smooth = value (id::smooth);                  s.consonants = value (id::consonants);
    s.dirt = value (id::dirt);                      s.voiceDb = value (id::voiceDb);
    s.gateDb = value (id::gate);                    s.voiceOut = value (id::voiceOut);
    s.guitarOut = value (id::dry);                  s.wet = value (id::wet);
    s.on = switchOn (swOn); s.wetOnly = wetOnly();                         s.hold = switchOn (swHold);

    int from = roundToInt (value (id::voiceIn));
    if (from == voiceAuto) from = side != nullptr ? voiceSide : voiceRight;
    if (from == voiceSide && side == nullptr) from = -1;            // chosen, but not connected
    uiVoiceFrom = from;

    const int total = io.getNumSamples(), size = work.getNumSamples();

    for (int at = 0; at < total; at += size)
    {
        const int n = jmin (size, total - at);
        const int right = numIn > 1 && io.getNumChannels() > 1 ? 1 : 0;

        // the side the voice is on isn't guitar
        const int gl = from == voiceLeft ? right : 0, gr = from == voiceRight ? 0 : right;

        if (numIn > 0) { work.copyFrom (0, 0, io, gl, at, n); work.copyFrom (1, 0, io, gr, at, n); }
        else           { work.clear (0, 0, n); work.clear (1, 0, n); }

        work.clear (2, 0, n);
        if (from == voiceSide)
            for (int c = 0; c < side->getNumChannels(); ++c) work.addFrom (2, 0, *side, c, at, n, 1.0f / (float) side->getNumChannels());
        else if (from >= 0 && numIn > 0)
            work.copyFrom (2, 0, io, from == voiceRight ? right : 0, at, n);

        AudioBuffer<float> part (io.getArrayOfWritePointers(), jmin (2, io.getNumChannels()), at, n);
        engine.process (part, work.getReadPointer (0), work.getReadPointer (1), work.getReadPointer (2), s);
    }
}

//==============================================================================
// A dark cathedral. Every window is a band, and the voice is the light behind it.
class CathedralView final : public Component
{
public:
    explicit CathedralView (Inquisitor& p) : proc (p)      { setInterceptsMouseClicks (false, false); }

    void update()
    {
        voice = jmax (jmin (1.0f, proc.engine.uiVoice.exchange (0.0f) * 3.0f), voice * 0.85f);
        for (size_t i = 0; i < windows; ++i)
        {
            const int count = proc.engine.uiBands.load();
            const int a = (int) i * count / windows, b = jmax (a + 1, ((int) i + 1) * count / windows);
            float v = 0.0f;
            for (int k = a; k < jmin (b, count); ++k) v = jmax (v, proc.engine.uiBand[(size_t) k].load());
            light[i] += (v > light[i] ? 0.8f : 0.3f) * (jmin (1.0f, std::sqrt (v)) - light[i]);
        }
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        const bool on = proc.value (id::on) > 0.5f, hold = proc.value (id::hold) > 0.5f;
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);
        auto inner = r.reduced (20.0f, 10.0f);
        auto head = inner.removeFromTop (52.0f);
        auto* src = dynamic_cast<AudioParameterChoice*> (proc.params.getParameter (id::source));
        String title = src->getCurrentChoiceName();
        const int kind = src->getIndex();
        if (kind == srcDrone || kind == srcMajor || kind == srcMinor) title << "  in  " << MidiMessage::getMidiNoteName (roundToInt (proc.value (id::root)), true, true, 4);
        if (const int note = proc.engine.uiNote.load(); kind == srcFollow && note >= 0) title << "  " << MidiMessage::getMidiNoteName (note, true, true, 4);
        drawGlowText (g, title + (hold ? "   held" : ""), head, display (36.0f), ! on ? colours::dim : hold ? colours::amber : colours::neon, Justification::centredLeft, 0.3f);

        static const char* const froms[] = { "", "sidechain", "input 2", "input 1" };
        const int from = proc.uiVoiceFrom.load();
        g.setFont (ui (13.0f));
        g.setColour (from < 0 ? colours::red : voice > 0.05f ? colours::green : colours::dim);
        g.drawText (from < 0 ? String ("no sidechain connected") : String (voice > 0.05f ? "hears a voice on " : "listening to ") + froms[from], head, Justification::centredRight);

        const float bottom = inner.getBottom() - 16.0f, w = inner.getWidth() / (float) windows;

        for (int i = 0; i < windows; ++i)
        {
            // the nave: tallest in the middle
            const float t = ((float) i + 0.5f) / (float) windows * 2.0f - 1.0f;
            const float full = (bottom - inner.getY()) * (0.62f + 0.36f * std::sqrt (jmax (0.0f, 1.0f - t * t)));
            const Rectangle<float> box (inner.getX() + w * (float) i + 3.0f, bottom - full, w - 6.0f, full);
            const float arch = jmin (box.getWidth() * 1.25f, full * 0.4f), mid = box.getCentreX();
            Path p;                                             // a pointed arch
            p.startNewSubPath (box.getX(), box.getBottom());
            p.lineTo (box.getX(), box.getY() + arch);
            p.quadraticTo (box.getX(), box.getY() + arch * 0.35f, mid, box.getY());
            p.quadraticTo (box.getRight(), box.getY() + arch * 0.35f, box.getRight(), box.getY() + arch);
            p.lineTo (box.getRight(), box.getBottom());
            p.closeSubPath();

            static const Colour glass[] = { colours::purple.brighter (0.35f), colours::royal.brighter (0.25f), colours::neon, colours::green, colours::amber, colours::red };
            const float pos = (float) i / (float) (windows - 1) * 5.0f;
            const int gi = jmin (4, (int) pos);
            const auto c = glass[gi].interpolatedWith (glass[gi + 1], pos - (float) gi);
            const float v = on ? light[(size_t) i] : 0.0f;
            g.setColour (Colour (0xff121216));
            g.fillPath (p);

            if (v > 0.01f)
            {
                Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (p);
                const float y = box.getBottom() - v * full;
                g.setGradientFill (ColourGradient (c.withAlpha (0.25f + 0.7f * v), 0, y, c.withAlpha (0.18f + 0.3f * v), 0, box.getBottom(), false));
                g.fillRect (box.withTop (y));
            }

            g.setColour (c.withAlpha (0.18f + 0.7f * v));
            g.strokePath (p, PathStrokeType (1.4f));
            g.setColour (Colour (0xff121216).withAlpha (0.8f));       // lead between the glass
            for (float y = box.getBottom() - 26.0f; y > box.getY() + arch * 0.6f; y -= 26.0f) g.fillRect (box.getX() + 1.0f, y, box.getWidth() - 2.0f, 1.6f);
        }

        g.setOpacity (0.8f);
        g.drawImage (borderImage(), Rectangle<float> (inner.getX(), bottom + 1.0f, inner.getWidth(), 9.0f), RectanglePlacement::stretchToFit);
        g.setOpacity (1.0f);
        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

private:
    static constexpr int windows = 24;
    Inquisitor& proc;
    std::array<float, windows> light {};
    float voice = 0.0f;
};

class InquisitorEditor final : public mysh::EditorBase
{
public:
    explicit InquisitorEditor (Inquisitor& p) : EditorBase (p), view (p)
    {
        addAndMakeVisible (view);
        on   = &addSwitch (Inquisitor::swOn, "EFFECT", "On / off. Off: only the guitar", colours::neon);
        hold = &addSwitch (Inquisitor::swHold, "HOLD", "Keep the vowel you're singing now and play on", colours::amber);
        wave = &addChoices (id::wave, { "SAW", "PULSE", "CHOIR" }, { "Bright and full", "Hollow, nasal", "Four voices, wide" }, colours::purple.brighter (0.2f));
        src  = &addCombo (id::source, "Sound", "What your voice shapes.  Guitar: the guitar itself.  Synth follows the guitar: single notes.  Keys: hold a chord on a MIDI keyboard");
        from = &addCombo (id::voiceIn, "Voice comes from", "In GuitaRack: the mic on input 2 arrives by itself. In a DAW: the sidechain, or input 2 of the track");

        const auto n = colours::neon, v = colours::purple.brighter (0.3f), b = colours::royal, a = colours::amber, gr = colours::green;
        knobs = { &addKnob (id::bands, "BANDS", n, "8: an old machine. 32: clear words. 256: almost the voice itself"),
                  &addKnob (id::formant, "FORMANT", n, "The size of the speaker: down for a giant, up for a child", true),
                  &addKnob (id::clarity, "CLARITY", n, "Up: every vowel is filled, words are clearest. Down: more of the guitar's own tone"),
                  &addKnob (id::smooth, "SMOOTH", n, "How long a sound lingers"),
                  &addKnob (id::consonants, "S AND T", n, "Noise for consonants"),
                  &addKnob (id::tone, "TONE", n, "Dark / bright", true),
                  &addKnob (id::dirt, "DIRT", v, "Overtones for the guitar. A clean guitar has too few to speak clearly"),
                  &addKnob (id::root, "DRONE NOTE", v, "For the drone and the chords"),
                  &addKnob (id::octave, "OCTAVE", v, "For the synth and the keys", true),
                  &addKnob (id::voiceDb, "VOICE GAIN", gr, "Until the windows light up well"),
                  &addKnob (id::gate, "GATE", gr, "Quieter than this is silence. Turn it up if the band gets into the mic"),
                  &addKnob (id::voiceOut, "VOICE", b, "The voice itself"),
                  &addKnob (id::dry, "GUITAR", b, "The guitar itself"),
                  &addKnob (id::wet, "VOCODER", a, "The vocoder") };

        setResizable (true, true);
        setResizeLimits (1040, 620, 2400, 1600);
        setSize (1140, 720);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        on->setBounds (row.removeFromLeft (92).reduced (2, 1));
        hold->setBounds (row.removeFromLeft (76).reduced (2, 1));
        row.removeFromLeft (12);
        wave->setBounds (row.removeFromLeft (jmin (230, row.getWidth())));

        auto k = c.removeFromBottom (176);
        panels = { k };
        k.reduce (10, 6);
        spread (k.removeFromTop (48).withSizeKeepingCentre (jmin (620, k.getWidth()), 46), { src, from }, 8);
        spread (k.withTrimmedTop (4), knobs, 1);
        c.removeFromBottom (8);
        view.setBounds (c);
    }

    void tick (float) override      { view.update(); }

private:
    CathedralView view;
    mysh::LearnButton *on, *hold;
    mysh::ChoiceButtons* wave;
    mysh::LabelledCombo *src, *from;
    std::vector<Component*> knobs;
};

AudioProcessorEditor* Inquisitor::createEditor()   { return new InquisitorEditor (*this); }
} // namespace inq

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new inq::Inquisitor(); }
