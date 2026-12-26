#include "fx_test.h"
using namespace dmn;

int main()
{
    ScopedJuceInitialiser_GUI gui;
    std::cout << "Frequencies: 440 Hz guitar, 100 Hz tone\n";
    auto make = [] (Rig<Demons>& r, int mode) { r.set (id::mode, (float) mode); r.set (id::freq, 100); r.set (id::mix, 1); r.set (id::tone, 18000); r.play (sine (440, 2.0)); };
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        Rig<Demons> r (rate); r.set (id::mode, modeUp); r.set (id::freq, 100); r.set (id::mix, 1); r.set (id::tone, 18000); r.play (sine (440, 2.0, 0.5f, rate));
        CHECK (r.amp (540, 1) > 0.45 && r.amp (340, 1) < 0.005 && r.amp (440, 1) < 0.005, "UP at " + String (rate) + " Hz: only 540 Hz comes out");
    }
    { Rig<Demons> r; make (r, modeDown); CHECK (r.amp (340, 1) > 0.45 && r.amp (540, 1) < 0.005, "DOWN: only 340 Hz"); }
    { Rig<Demons> r; make (r, modeRing); CHECK (r.amp (340, 1) > 0.3 && r.amp (540, 1) > 0.3 && r.amp (440, 1) < 0.005, "RING: 340 and 540 Hz, no 440"); }
    { Rig<Demons> r; make (r, modeWide); CHECK (r.amp (540, 1) > 0.45 && r.amp (340, 1) < 0.005 && r.amp (340, 1, true) > 0.45 && r.amp (540, 1, true) < 0.005, "WIDE: sum left, difference right"); }
    { Rig<Demons> r; r.set (id::interval, 7); make (r, modeShift); CHECK (r.amp (659.26, 1) > 0.4 && r.amp (440, 1) < 0.01, "SHIFT +7: 659 Hz, a fifth up"); }

    std::cout << "Follow and tune\n";
    {
        Rig<Demons> r; r.set (id::follow, 1); r.set (id::interval, 12); bool ok = true;
        for (int n : { 40, 47, 52, 57, 64, 69, 76 }) { r.play (pluck (n, 0.5)); ok &= std::abs (r.p.engine.uiCarrier.load() / (440.0 * std::pow (2.0, (n + 12 - 69) / 12.0)) - 1.0) < 0.006; r.rest (0.1); }
        CHECK (ok, "FOLLOW: the tone stays an octave above every note, low E to high E");
        r.set (id::follow, 0); r.p.tapped (Demons::swTune); r.rest (0.2); r.p.timerCallback();
        CHECK (std::abs (r.p.value (id::freq) - 220.0f) < 0.5f, "TUNE waits for a note");
        r.play (pluck (59, 0.4)); r.p.timerCallback();
        CHECK (std::abs (r.p.value (id::freq) - 246.94f) < 0.5f && ! r.p.engine.tuneArmed.load(), "...then tunes the tone to it (B3)");
    }

    std::cout << "Spiral stays under control\n";
    for (int mode = 0; mode < 5; ++mode)
    {
        Rig<Demons> r; r.set (id::mode, (float) mode); r.set (id::spiral, 0.97f); r.set (id::wave, waveSquare); r.set (id::mix, 1); r.set (id::interval, 5); r.set (id::lfoDepth, 12); r.set (id::touch, 1);
        r.play (pluck (45, 1.0, 0.95f)); r.rest (3); const double early = r.rms (1); r.rest (16);
        CHECK (r.peak() < 1.15f && r.rms (1) < 0.05 && std::isfinite (early), String ("mode ") + String (mode) + ": peak " + String (r.peak(), 2) + ", dies away");
    }

    commonChecks<Demons> (Demons::swOn, Demons::swFollow, id::on, id::follow, id::freq);

    Rig<Demons> r; r.set (id::mode, modeRing); r.set (id::follow, 1); r.set (id::interval, 7); r.set (id::spiral, 0.45f);
    std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* e = dynamic_cast<mysh::EditorBase*> (ed.get()); e->stopTimer();
    const auto x = pluck (52, 0.6, 0.6f); for (size_t i = 0; i + 1600 <= 12800; i += 1600) { r.play ({ x.begin() + (long) i, x.begin() + (long) i + 1600 }); e->timerCallback(); }
    saveImage (*ed, "demons.png");
    return finish();
}
