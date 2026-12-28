#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#define private public
#include "PluginProcessor.h"
#include "PluginEditor.h"
#undef private
#include "pluck.h"
using namespace juce; using namespace dbl;
static int failures = 0;
#define CHECK(c, m) do { if (c) std::cout << "  ok   " << m << "\n"; else { std::cout << "  FAIL " << m << "\n"; ++failures; } } while (0)

struct Ev { double ms; int note; int vel; };
struct Rig
{
    TheDoubleProcessor p; double sr; int bs; AudioBuffer<float> b; MidiBuffer m; int64 t = 0;
    std::vector<Ev> on, off; std::vector<int> bends, ccs; int held = 0, maxHeld = 0; float peakOut = 0;
    explicit Rig (double rate = 48000.0, int block = 64) : sr (rate), bs (block), b (2, block)
    { p.setPlayConfigDetails (2, 2, sr, bs); p.prepareToPlay (sr, bs); p.stopTimer(); set (id::dry, 0); }
    void set (const char* pid, float v) { auto* q = p.params.getParameter (pid); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    float get (const char* pid) { return p.params.getRawParameterValue (pid)->load(); }
    void forget() { on.clear(); off.clear(); bends.clear(); ccs.clear(); maxHeld = held; peakOut = 0; }
    void play (const std::vector<float>& x)
    {
        for (size_t i = 0; i < x.size(); i += (size_t) bs)
        {
            for (int k = 0; k < bs; ++k) { const float v = i + (size_t) k < x.size() ? x[i + (size_t) k] : 0.0f; b.setSample (0, k, v); b.setSample (1, k, 0.0f); }
            p.processBlock (b, m); peakOut = std::max (peakOut, b.getMagnitude (0, bs));
            for (auto e : m)
            {
                const auto q = e.getMessage(); const double ms = 1000.0 * (double) (t + e.samplePosition) / sr;
                if (q.isNoteOn()) { on.push_back ({ ms, q.getNoteNumber(), q.getVelocity() }); ++held; }
                else if (q.isNoteOff()) { off.push_back ({ ms, q.getNoteNumber(), 0 }); --held; }
                else if (q.isPitchWheel()) bends.push_back (q.getPitchWheelValue());
                else if (q.isController()) ccs.push_back (q.getControllerNumber() * 1000 + q.getControllerValue());
                maxHeld = std::max (maxHeld, held);
            }
            m.clear(); t += bs;
        }
    }
    void silence (double s) { play (std::vector<float> ((size_t) (s * sr))); }
};

int main()
{
    ScopedJuceInitialiser_GUI gui;

    std::cout << "Every note from low E to the 22nd fret, at 44.1, 48 and 96 kHz\n";
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        Rig r (rate, 128); int good = 0, total = 0;
        for (int n = 40; n <= 86; ++n)
        {
            r.forget(); r.play (pluck (n, 0.35, 0.4f, rate, n)); r.silence (0.1); ++total;
            good += r.on.size() == 1 && r.on[0].note == n && r.held == 0;
        }
        CHECK (good >= total - 1, String (rate) + " Hz: " + String (good) + "/" + String (total) + " exactly one right note each, all released");
    }

    std::cout << "Playing\n";
    {
        Rig r;
        r.play (pluck (57, 0.4, 0.5f)); r.silence (0.2);
        const int loud = r.on.empty() ? 0 : r.on[0].vel;
        r.forget(); r.play (pluck (57, 0.4, 0.04f)); r.silence (0.2);
        CHECK (! r.on.empty() && r.on[0].vel < loud - 25, "softer picking = lower velocity (" + String (r.on.empty() ? -1 : r.on[0].vel) + " vs " + String (loud) + ")");
        r.set (id::velSens, 0); r.forget(); r.play (pluck (57, 0.4, 0.04f)); r.silence (0.2);
        CHECK (! r.on.empty() && r.on[0].vel == 100, "velocity knob at zero = always 100");

        r.set (id::transpose, -12); r.forget(); r.play (pluck (57, 0.3)); r.silence (0.2);
        CHECK (r.on.size() == 1 && r.on[0].note == 45, "transpose -12");
        r.set (id::transpose, 0);

        r.forget(); r.play (pluck (28.0, 0.5)); r.silence (0.2);
        CHECK (r.held == 0, "a note below the lowest one leaves nothing hanging");
        r.forget(); r.silence (1.0);
        CHECK (r.on.empty(), "silence plays nothing");

        r.set (id::dynamics, dynExpression); r.forget(); r.play (pluck (57, 1.0)); r.silence (0.2);
        CHECK (r.ccs.size() > 5 && r.ccs.front() / 1000 == 11 && r.ccs.back() < r.ccs[r.ccs.size() / 3], "level sent as CC 11, falling as the string fades");
        r.set (id::dynamics, dynOff);

        r.set (id::preview, 1); r.forget(); r.play (pluck (57, 0.4)); 
        CHECK (r.peakOut > 0.03f, "test synth can be heard");
        r.set (id::preview, 0); r.silence (0.5);
        r.set (id::dry, 1); r.forget(); r.play (pluck (57, 0.2, 0.4f));
        CHECK (std::abs (r.peakOut - 0.4f) < 0.01f, "guitar passes through unchanged");
        r.set (id::dry, 0); r.silence (0.3);
    }

    std::cout << "Switches\n";
    {
        Rig r; auto& p = r.p;
        r.play (pluck (52, 0.3)); CHECK (r.held == 1, "note sounding");
        r.set (id::hold, 1); r.play (pluck (64, 0.4)); r.silence (0.3);
        CHECK (r.held == 1 && r.on.size() == 1, "HOLD: first note stays, the solo over it plays no synth");
        r.set (id::hold, 0); r.silence (0.05);
        CHECK (r.held == 0, "HOLD off: released");
        r.play (pluck (52, 0.3)); r.set (id::active, 0); r.play (pluck (55, 0.1));
        CHECK (r.held == 0, "tracking off in the middle of a note: released"); r.set (id::active, 1); r.silence (0.3);

        r.play (pluck (52, 0.3)); r.m.clear(); p.processBlockBypassed (r.b, r.m); int offs = 0; for (auto e : r.m) offs += e.getMessage().isNoteOff(); r.m.clear();
        CHECK (offs == 1, "host bypass in the middle of a note: released"); r.held = 0; r.silence (0.3);
        r.play (pluck (52, 0.3)); p.reset(); r.silence (0.05);
        CHECK (r.held == 0, "reset in the middle of a note: released"); r.silence (0.3);

        p.learn (TheDoubleProcessor::actHold); r.m.addEvent (MidiMessage::controllerEvent (1, 22, 127), 0); r.silence (0.01);
        CHECK (p.getMapping (TheDoubleProcessor::actHold) >= 0 && r.ccs.empty(), "HOLD learned CC 22, and the switch isn't passed to the synth");
        r.silence (1.0); r.play (pluck (52, 0.3));
        r.m.addEvent (MidiMessage::controllerEvent (1, 22, 0), 0); r.silence (0.5);
        CHECK (r.held == 1, "footswitch holds at once, before the screen catches up");
        p.timerCallback(); CHECK (r.get (id::hold) > 0.5f, "...and the button follows");
        r.m.addEvent (MidiMessage::controllerEvent (1, 22, 127), 0); r.silence (0.05); p.timerCallback();
        CHECK (r.held == 0 && r.get (id::hold) < 0.5f, "next press lets go");
        r.set (id::fsMode, 2); r.play (pluck (52, 0.3)); r.m.addEvent (MidiMessage::controllerEvent (1, 22, 0), 0); r.silence (0.002);
        r.m.addEvent (MidiMessage::controllerEvent (1, 22, 127), 0); r.silence (0.4); CHECK (r.held == 1, "'only while held': pressed");
        r.m.addEvent (MidiMessage::controllerEvent (1, 22, 0), 0); r.silence (0.05); p.timerCallback(); CHECK (r.held == 0, "'only while held': let go");

        r.set (id::fsMode, 0); r.set (id::hold, 0); r.silence (0.05); p.learn (TheDoubleProcessor::actHold);
        for (int i = 0; i < 2; ++i) { r.m.addEvent (MidiMessage::controllerEvent (1, 23, 127), 0); r.silence (0.2); r.m.addEvent (MidiMessage::controllerEvent (1, 23, 0), 0); r.silence (0.05); p.timerCallback(); CHECK (r.get (id::fsMode) == 1.0f && (r.get (id::hold) > 0.5f) == (i == 1), (i == 0 ? "momentary switch recognised while learning" : "one press, one flip")); }
        r.set (id::hold, 0); r.silence (0.05); p.learn (TheDoubleProcessor::actHold); r.m.addEvent (MidiMessage::controllerEvent (1, 22, 127), 0); r.silence (1.0);

        std::cout << "Presets and state\n";
        CHECK (p.presets.names().size() >= 6, "factory presets");
        r.set (id::channel, 5); r.set (id::tuning, 442); p.presets.load ("03 Bass, octave down");
        CHECK (r.get (id::transpose) == -12.0f && r.get (id::speed) == 0.0f, "preset loaded");
        CHECK (r.get (id::channel) == 5.0f && r.get (id::tuning) == 442.0f, "tuning and channel belong to the rig, presets leave them alone");
        MemoryBlock mb; p.getStateInformation (mb); TheDoubleProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
        CHECK (q.getMapping (TheDoubleProcessor::actHold) == p.getMapping (TheDoubleProcessor::actHold)
               && q.params.getRawParameterValue (id::transpose)->load() == -12.0f, "footswitches and settings saved with the project");
    }

    std::cout << "Screenshot\n";
    {
        Rig r; r.set (id::dry, 1);
        std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* te = dynamic_cast<TheDoubleEditor*> (ed.get()); te->stopTimer();
        for (int n : { 52, 55, 57, 59, 62, 64, 62, 59, 57, 60 }) { const auto x = pluck (n, 0.42); for (size_t i = 0; i + 1600 <= x.size(); i += 1600) { r.play ({ x.begin() + (long) i, x.begin() + (long) i + 1600 }); te->timerCallback(); } }
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("thedouble.png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os);
    }
    std::cout << (failures ? "FAILURES " + std::to_string (failures) : std::string ("ALL PASSED")) << "\n";
    return failures;
}
