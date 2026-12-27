#include "fx_test.h"
using namespace gmb;

int main()
{
    ScopedJuceInitialiser_GUI gui;
    std::cout << "Filters\n";
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        bool ok = true; double lo = 9, hi = 0;
        for (int b = 0; b < numBands; ++b)      // only this filter up: its frequency passes, two octaves away hardly anything does
        {
            Rig<Gambler> r (rate); r.set (id::deal, 0); r.set (id::mix, 1); r.set (id::drive, 0); r.set (id::spread, 0);
            for (int k = 0; k < numBands; ++k) r.set (id::level[(size_t) k], k == b ? 1.0f : 0.0f);
            const double f = frequencyOf (0, b); r.play (sine (f, 0.8, 0.2f, rate)); const double in = r.amp (f, 0.4) / 0.2;
            r.play (sine (f * 4, 0.8, 0.2f, rate)); const double out = r.amp (f * 4, 0.4) / 0.2;
            lo = std::min (lo, in); hi = std::max (hi, in); ok &= out < in * 0.12;
        }
        CHECK (ok && hi / lo < 1.02 && lo > 1.0, "eight equal filters at " + String (rate) + " Hz, gain " + String (lo, 2));
    }

    std::cout << "Pattern in time\n";
    for (bool playing : { true, false })
    {
        Rig<Gambler> r; r.host.playing = playing; r.p.setPlayHead (&r.host); r.set (id::pattern, 0); r.set (id::step, 1); r.set (id::decay, 0.3f); r.set (id::mix, 1);
        // a sound with everything in it; look which filter is open in the middle of every beat
        Random rnd (1); std::vector<float> x (48000 * 4); for (auto& v : x) v = rnd.nextFloat() * 0.4f - 0.2f;
        bool ok = true; int seen = 0;
        for (size_t i = 0; i + 128 <= x.size(); i += 128)
        {
            r.play ({ x.begin() + (long) i, x.begin() + (long) i + 128 });
            const double beat = (double) (i + 128) / 24000.0;       // 120 BPM
            if (beat - std::floor (beat) > 0.05 && beat - std::floor (beat) < 0.15)
            {
                int top = 0; for (int b = 1; b < numBands; ++b) if (r.p.engine.uiEnv[(size_t) b] > r.p.engine.uiEnv[(size_t) top]) top = b;
                ok &= top == (int) std::floor (beat) % 8; ++seen;
            }
        }
        CHECK (ok && seen > 20, playing ? "Climb: one filter per beat, locked to the DAW" : "...and at the DAW's tempo while it's stopped");
    }
    {
        Rig<Gambler> r; r.set (id::pattern, 7); r.set (id::step, 1); r.set (id::decay, 0.3f); r.set (id::shape, 1); r.set (id::tempoSrc, 1); r.set (id::bpm, 120);
        r.play (sine (440, 0.05)); const float a = r.p.engine.uiEnv[3]; r.play (sine (440, 0.4)); const float b = r.p.engine.uiEnv[3];
        CHECK (a < 0.2f && b > 0.85f, "SHAPE: swells into the next step");
        bool same = true, differs = false; for (int k = 0; k < 16; ++k) { same &= maskFor (patRoulette, 5, k) == maskFor (patRoulette, 5, k + 16); differs |= maskFor (patRoulette, 5, k) != maskFor (patRoulette, 6, k); }
        CHECK (same && differs, "Roulette: every number is a pattern of its own, and it repeats");
        r.p.tapped (Gambler::swSpin); r.p.timerCallback(); CHECK (roundToInt (r.p.value (id::pattern)) == patRoulette, "SPIN deals a new one");
        r.set (id::tempoSrc, 0); r.p.tapped (Gambler::swTap); r.rest (0.5); r.p.tapped (Gambler::swTap); r.rest (0.5); r.p.tapped (Gambler::swTap); r.p.timerCallback();
        CHECK (std::abs (r.p.value (id::bpm) - 120.0f) < 1.5f && r.p.value (id::tempoSrc) > 0.5f, "TAP TEMPO");
    }
    {
        double worst = 0, quiet = 9;
        for (auto& f : Gambler().spec.factory) { Rig<Gambler> r; r.p.presets.load (f.name); r.play (pluck (45, 1.5, 0.9f)); worst = std::max (worst, (double) r.peak()); quiet = std::min (quiet, r.rms (1.4)); }
        CHECK (worst < 1.25 && quiet > 0.01, "presets: peak at most " + String (worst, 2) + ", quietest " + String (quiet, 3) + " rms");
    }
    commonChecks<Gambler> (Gambler::swOn, Gambler::swDeal, id::on, id::deal, id::shift);

    Rig<Gambler> r; r.p.presets.load ("03 Roulettenburg");
    std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* e = dynamic_cast<mysh::EditorBase*> (ed.get()); e->stopTimer();
    const auto x = pluck (45, 0.6, 0.6f); for (size_t i = 0; i + 1600 <= 16000; i += 1600) { r.play ({ x.begin() + (long) i, x.begin() + (long) i + 1600 }); e->timerCallback(); }
    saveImage (*ed, "gambler.png");
    return finish();
}
