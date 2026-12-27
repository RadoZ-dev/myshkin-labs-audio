#include "fx_test.h"
using namespace net;

// where the spectrum peaks near f, in cents
static double cents (const Rig<Netochka>& r, double f, double secs)
{
    double best = 0, at = 0; for (double c = -40; c <= 40; c += 1.0) { const double a = r.amp (f * std::pow (2.0, c / 1200), secs); if (a > best) { best = a; at = c; } } return at;
}

int main()
{
    ScopedJuceInitialiser_GUI gui;
    std::cout << "Tuning\n";
    for (int model = 0; model < 3; ++model)
        for (double rate : { 44100.0, 96000.0 })
        {
            double worst = 0;
            for (int root : { 28, 40, 52, 57 })
            {
                Rig<Netochka> r (rate); r.set (id::model, (float) model); r.set (id::tuningA, tunFifths); r.set (id::root, (float) root); r.set (id::drift, 0); r.set (id::decay, 12); r.set (id::dry, 0); r.set (id::spread, 0); r.set (id::bright, 0.5f);
                r.rest (0.05); r.p.tapped (Netochka::swStrum); r.rest (0.4); r.rest (2.0);
                for (int v : { 0, 1, 2, 3 }) worst = std::max (worst, std::abs (cents (r, 440 * std::pow (2.0, (root + Engine::semitone (tunFifths, v) - 69) / 12.0), 2.0)));
            }
            const char* names[] = { "strings", "tubes", "bars" };
            CHECK (worst <= 3.0, String (names[model]) + " at " + String (rate) + " Hz: within " + String (worst, 0) + " cents");
        }
    std::cout << "Sympathy\n";
    for (int model = 0; model < 3; ++model)
    {
        auto answer = [&] (int note) { Rig<Netochka> r; r.set (id::model, (float) model); r.set (id::tuningA, tunFifths); r.set (id::drift, 0); r.set (id::decay, 6); r.set (id::dry, 0); r.play (sine (440 * std::pow (2.0, (note - 69) / 12.0), 1.0, 0.3f)); r.rest (0.6); return r.rms (0.4); };
        const double yes = answer (54), no = answer (49);      // F#3 is in the tuning (E B F# ...), C#3 isn't
        CHECK (yes > 0.05 && yes > 3.0 * no, String ("model ") + String (model) + ": a note it knows rings " + String (yes / no, 1) + " times louder");
    }
    {
        Rig<Netochka> r; r.set (id::tuningA, tunOvertones); r.set (id::drift, 0); r.set (id::decay, 3); r.set (id::dry, 0); r.set (id::bright, 1); r.play (pluck (40, 0.5)); r.rest (1); const double a = r.amp (82.41, 0.5); r.rest (1.5); const double b = r.amp (82.41, 0.5);
        const double t60 = 1.5 * 60.0 / (20 * std::log10 (a / b)); CHECK (std::abs (t60 - 3.0) < 0.5, "DECAY 3 s: " + String (t60, 2) + " s");
        r.play (pluck (40, 0.5)); r.set (id::hold, 1); r.rest (2); const double h1 = r.rms (0.5); r.rest (10); CHECK (r.rms (0.5) > h1 * 0.5, "HOLD: still there after 10 s");
    }
    {
        Rig<Netochka> r; r.set (id::tuningA, tunMinor); r.set (id::tuningB, tunMajor); r.rest (0.2); const float a = r.p.engine.uiNote[3]; r.set (id::morph, 1); r.rest (0.05); const float mid = r.p.engine.uiNote[3]; r.rest (0.6);
        CHECK (std::abs (a - 55) < 0.01f && mid > 55.1f && mid < 55.95f && std::abs (r.p.engine.uiNote[3] - 56) < 0.02f, "A TO B glides from minor to major");
        r.set (id::morph, 0); r.set (id::tuningA, tunPlayed); for (int n : { 50, 57, 65 }) r.m.addEvent (MidiMessage::noteOn (1, n, 0.8f), 0); r.rest (0.6);
        CHECK (std::abs (r.p.engine.uiNote[0] - 50) < 0.02f && std::abs (r.p.engine.uiNote[1] - 57) < 0.02f && std::abs (r.p.engine.uiNote[2] - 65) < 0.02f && std::abs (r.p.engine.uiNote[3] - 62) < 0.02f, "a chord on the keys tunes the strings");
        for (int n : { 50, 57, 65 }) r.m.addEvent (MidiMessage::noteOff (1, n), 0); r.rest (0.3); CHECK (std::abs (r.p.engine.uiNote[0] - 50) < 0.02f, "...and they remember it");
        r.p.learn (Netochka::swStrum); r.m.addEvent (MidiMessage::noteOn (1, 90, 1.0f), 0); r.rest (0.1); r.m.addEvent (MidiMessage::noteOff (1, 90), 0); r.rest (0.1); r.m.addEvent (MidiMessage::noteOn (1, 90, 1.0f), 0); r.rest (0.5);
        CHECK (std::abs (r.p.engine.uiNote[0] - 50) < 0.02f, "a note learned as a footswitch isn't a chord");
    }
    {
        double worst = 0, quiet = 9;
        for (auto& f : Netochka().spec.factory) { Rig<Netochka> r; r.p.presets.load (f.name); r.set (id::dry, 0); for (int i = 0; i < 6; ++i) r.play (pluck (40 + 5 * i, 0.5, 0.95f)); worst = std::max (worst, (double) r.peak()); quiet = std::min (quiet, r.rms (2)); }
        CHECK (worst < 1.1 && quiet > 0.02, "presets, played hard: strings peak at most " + String (worst, 2) + ", quietest " + String (quiet, 3) + " rms");
        Rig<Netochka> r; r.set (id::decay, 30); r.set (id::drive, 1); r.set (id::hold, 0); r.set (id::dry, 0); r.set (id::tuningA, tunOvertones); r.set (id::wet, 1); r.play (sine (82.41, 20, 0.9f)); CHECK (r.peak() < 1.1f && std::isfinite (r.rms (1)), "20 s of its own note at full push: peak " + String (r.peak(), 2));
    }
    commonChecks<Netochka> (Netochka::swOn, Netochka::swHold, id::on, id::hold, id::morph);

    Rig<Netochka> r; std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* e = dynamic_cast<mysh::EditorBase*> (ed.get()); e->stopTimer();
    r.p.tapped (Netochka::swStrum); for (int i = 0; i < 9; ++i) { r.play (pluck (47, 0.033, 0.6f)); e->timerCallback(); }
    saveImage (*ed, "netochka.png");
    return finish();
}
