#include "fx_test.h"
using namespace ug;

int main()
{
    ScopedJuceInitialiser_GUI gui;
    std::vector<float> riff; for (int n : { 45, 52, 57, 60, 64, 60, 57, 52 }) { auto x = pluck (n, 0.5, 0.5f); riff.insert (riff.end(), x.begin(), x.end()); }
    const char* names[] = { "Orbit", "Slide", "Tunnel", "Haze", "Strum", "Arp", "Shuffle", "Stutter", "Interrupt" };

    std::cout << "All 9 modes x 4 variations: audible, never too loud, quiet again afterwards\n";
    for (int mode = 0; mode < numModes; ++mode)
    {
        bool audible = true, safe = true, ends = true;
        for (int v = 0; v < 4; ++v)
        {
            Rig<Underground> r; r.p.setPlayHead (&r.host); r.set (id::mode, (float) mode); r.set (id::variation, (float) v); r.set (id::dry, 0); r.set (id::wet, 1); r.set (id::activity, 0.8f);
            r.rest (0.3); r.L.clear(); r.R.clear(); r.play (riff); audible &= r.rms (3.5) > 0.015; r.rest (25); ends &= r.rms (1) < 0.001; safe &= r.peak() < 1.01f;
        }
        CHECK (audible && safe && ends, String (names[mode]) + (audible ? "" : " (silent)") + (safe ? "" : " (too loud)") + (ends ? "" : " (never ends)"));
    }

    std::cout << "In time\n";
    for (double rate : { 44100.0, 48000.0 })
    {
        // Arp at full activity: every grain must begin on a step of the host's clock
        Rig<Underground> r (rate, 97); r.host.bpm = 97; r.p.setPlayHead (&r.host);
        r.set (id::mode, modeArp); r.set (id::activity, 1); r.set (id::repeats, 1); r.set (id::step, 6);
        r.rest (0.2); r.play (pluck (57, 0.5, 0.5f, rate)); double worst = 0; int seen = 0, last = 0;
        for (int i = 0; i < 2000; ++i)
        {
            r.rest (0.002);
            for (auto& g : r.p.engine.grains) if (g.active && g.wait == 0 && g.id > last) { last = g.id; ++seen; const double steps = (r.host.beat - g.age / rate * r.host.bpm / 60.0) * 4.0; worst = std::max (worst, std::abs (steps - std::round (steps)) / 4.0 * 60.0 / r.host.bpm * 1000.0); }
        }
        CHECK (seen > 15 && worst < 0.1, String (rate) + " Hz: " + String (seen) + " grains, at most " + String (worst, 3) + " ms off the beat");
    }

    std::cout << "Hold, tap, pitch\n";
    {
        Rig<Underground> r; r.set (id::mode, modeTunnel); r.set (id::dry, 0); r.set (id::wet, 1); r.set (id::tempoSrc, 1); r.rest (0.2); r.play (pluck (57, 0.8, 0.5f));
        r.set (id::hold, 1); r.rest (1); const double a = r.rms (1); r.rest (60); const double b = r.rms (1);
        CHECK (a > 0.005 && b > 0.6 * a && b < 1.6 * a, "HOLD keeps the drone for a minute (" + String (a, 3) + " > " + String (b, 3) + ")");
        r.play (pluck (78, 1.0, 0.5f)); const double high = r.amp (739.99, 0.5), low = r.amp (220, 0.5) + r.amp (110, 0.5);
        CHECK (high < 0.2 * low, "what you play during HOLD isn't picked up");
        r.set (id::hold, 0); r.rest (25); CHECK (r.rms (1) < 0.001, "letting go ends it");

        for (int i = 0; i < 5; ++i) { r.p.tapped (Underground::swTap); r.rest (0.6); } r.p.timerCallback();
        CHECK (std::abs (r.p.value (id::bpm) - 100.0f) < 1.0f && r.p.value (id::tempoSrc) > 0.5f, "tapping every 0.6 s = " + String (r.p.value (id::bpm), 1) + " BPM");
    }
    {
        Rig<Underground> r; r.set (id::mode, modeStrum); r.set (id::pitch, 12); r.set (id::drift, 0); r.set (id::dry, 0); r.set (id::wet, 1); r.set (id::activity, 1); r.set (id::repeats, 1); r.set (id::tone, 18000); r.set (id::shape, 1);
        r.rest (0.2); r.play (sine (330, 1.0)); r.rest (0.3); r.play (sine (330, 1.5)); CHECK (r.amp (660, 0.5) > 5 * r.amp (330, 0.5), "PITCH +12 plays an octave up");
    }

    commonChecks<Underground> (Underground::swOn, Underground::swHold, id::on, id::hold, id::size);

    Rig<Underground> r; r.p.setPlayHead (&r.host); r.set (id::activity, 1); r.set (id::repeats, 0.8f); r.set (id::variation, 1);
    std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* e = dynamic_cast<mysh::EditorBase*> (ed.get()); e->stopTimer();
    r.rest (0.3); for (int k = 0; k < 2; ++k) for (size_t i = 0; i + 1600 <= riff.size(); i += 1600) { r.play ({ riff.begin() + (long) i, riff.begin() + (long) i + 1600 }); e->timerCallback(); }
    saveImage (*ed, "underground.png");
    return finish();
}
