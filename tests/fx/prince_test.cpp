#include "fx_test.h"
using namespace prn;

static float peakIn (const std::vector<float>& x, double a, double b) { float m = 0; for (size_t i = (size_t) (a * 48000); i < std::min (x.size(), (size_t) (b * 48000)); ++i) m = std::max (m, std::abs (x[i])); return m; }

int main()
{
    ScopedJuceInitialiser_GUI gui;
    auto plain = [] (Rig<Prince>& r) { r.set (id::even, 0); r.set (id::attackCurve, 0); r.set (id::decayCurve, 0); };

    std::cout << "Envelope\n";
    {
        Rig<Prince> r; plain (r); r.set (id::attack, 1.0f); r.set (id::decay, 1.0f); r.rest (0.2); const double t0 = r.L.size() / 48000.0; r.play (sine (440, 2.6, 0.5f)); bool ok = true;
        for (double t : { 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75 }) ok &= std::abs (peakIn (r.L, t0 + t - 0.005, t0 + t + 0.005) - 0.5 * (t <= 1 ? t : 2 - t)) < 0.015;
        CHECK (ok, "1 s in, 1 s out, straight lines"); CHECK (peakIn (r.L, t0 + 2.05, t0 + 2.6) < 1e-6f, "then silence, although the note goes on");
        Rig<Prince> q; plain (q); q.set (id::attack, 0.3f); q.set (id::decay, 10); q.rest (0.1); q.play (sine (440, 15, 0.5f)); CHECK (peakIn (q.L, 14.5, 15) > 0.49f, "DECAY fully up: it stays");
        q.set (id::decay, 0.2f); q.play (sine (440, 0.5, 0.5f)); CHECK (peakIn (q.L, 15.4, 15.6) < 1e-6f, "...and leaves when you turn it down");
        CHECK (bend (0.5f, 0.75f) < 0.15f && bend (0.5f, -0.75f) > 0.85f && std::abs (bend (0.3f, 0) - 0.3f) < 1e-6f && bend (1, 1) == 1.0f && bend (0, -1) == 0.0f, "curves");
    }

    std::cout << "Picking\n";
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (double gap : { 0.5, 0.15 })
        {
            Rig<Prince> r (rate); r.rest (0.2); const int before = r.p.engine.uiNotes; const int notes = 20; std::vector<float> all;
            for (int i = 0; i < notes; ++i) { const auto x = pluck (40 + (i * 7) % 29, gap, 0.3f + 0.05f * (float) (i % 6), rate, i + 1); all.insert (all.end(), x.begin(), x.end()); }
            r.play (all); const int heard = r.p.engine.uiNotes - before;
            CHECK (heard == notes, String (heard) + " of 20 notes, " + String (gap, 2) + " s apart, at " + String (rate) + " Hz");
        }
    {
        Rig<Prince> r; r.rest (0.2); const int b0 = r.p.engine.uiNotes; for (int n : { 40, 45, 52, 64, 76 }) { auto x = pluck (n, 4.0, 0.6f); for (size_t i = 0; i < 9600; ++i) x[x.size() - 1 - i] *= (float) i / 9600.0f; r.play (x); r.rest (0.3); } CHECK (r.p.engine.uiNotes - b0 == 5, "long ringing notes start it once each (" + String (r.p.engine.uiNotes - b0) + " of 5)");
        // two strings ringing together beat against each other: that isn't picking
        const int b1 = r.p.engine.uiNotes; auto a = pluck (45, 4.0, 0.4f), c = pluck (52, 4.0, 0.4f, 48000, 5); for (size_t i = 0; i < a.size(); ++i) a[i] += c[i]; r.play (a); CHECK (r.p.engine.uiNotes - b1 == 1, "a double stop starts it once");
        r.rest (1); const int b2 = r.p.engine.uiNotes; Random rnd (3); std::vector<float> hiss (48000 * 3); for (auto& v : hiss) v = 0.002f * (rnd.nextFloat() * 2 - 1); r.play (hiss); CHECK (r.p.engine.uiNotes == b2, "background noise doesn't start it");
        // same note again while it rings, at a third of the volume difference a guitar has
        std::vector<float> same; for (int i = 0; i < 10; ++i) { const auto x = pluck (52, 0.35, 0.5f, 48000, i + 1); same.insert (same.end(), x.begin(), x.end()); } r.rest (0.5); const int b3 = r.p.engine.uiNotes; r.play (same); CHECK (r.p.engine.uiNotes - b3 == 10, "the same note picked again and again: " + String (r.p.engine.uiNotes - b3) + " of 10");
    }

    for (float level : { 0.04f, 0.9f }) for (int one : { 0, 1 })       // soft and loud, single notes and chords
    {
        Rig<Prince> r; r.rest (0.2); const int b = r.p.engine.uiNotes; std::vector<float> all; for (int i = 0; i < 12; ++i) { auto x = pluck (43 + (i * 5) % 12, 0.4, level * (one ? 0.4f : 1.0f), 48000, i + 1); if (one) for (int n : { 7, 12, 16 }) { const auto y = pluck (43 + (i * 5) % 12 + n, 0.4, level * 0.4f, 48000, i + n); for (size_t k = 0; k < x.size(); ++k) if (k >= (size_t) n * 40) x[k] += y[k - (size_t) n * 40]; } all.insert (all.end(), x.begin(), x.end()); } r.play (all);
        CHECK (r.p.engine.uiNotes - b == 12, String (one ? "12 strummed chords" : "12 single notes") + (level < 0.1f ? ", very soft: " : ", loud: ") + String (r.p.engine.uiNotes - b));
    }
    {   // fading out completely, then a soft note; and a noisy signal, like a hot amp sim
        Rig<Prince> r; r.rest (0.2); r.play (pluck (45, 3.0, 0.9f)); r.rest (0.5); const int b = r.p.engine.uiNotes; r.play (pluck (52, 0.5, 0.1f)); CHECK (r.p.engine.uiNotes - b == 1, "a soft note after a loud one");
        r.rest (4); const int c = r.p.engine.uiNotes; Random rnd (8); std::vector<float> all; for (int i = 0; i < 12; ++i) { auto x = pluck (43 + (i * 5) % 12, 0.4, 0.5f, 48000, i + 1); for (auto& v : x) v += 0.01f * (rnd.nextFloat() * 2 - 1); all.insert (all.end(), x.begin(), x.end()); } r.play (all); CHECK (r.p.engine.uiNotes - c == 12, "12 notes with hiss at -40 dB: " + String (r.p.engine.uiNotes - c));
    }
    {   // how soon? The envelope has to close before the pick comes out, 6 ms later
        Rig<Prince> r (48000, 16); r.play (pluck (45, 1.0, 0.5f)); double worst = 0; for (int n : { 40, 47, 52, 59, 64, 71 }) { const int b = r.p.engine.uiNotes; const auto x = pluck (n, 0.6, 0.6f, 48000, n); int at = 0; while (r.p.engine.uiNotes == b && at + 16 < (int) x.size()) { r.play ({ x.begin() + at, x.begin() + at + 16 }); at += 16; } worst = std::max (worst, at / 48.0); r.play ({ x.begin() + at - at % 16, x.end() }); }
        CHECK (worst < 5.0, "a note is noticed within " + String (worst, 1) + " ms");
    }

    std::cout << "The pick is gone\n";
    {
        auto leak = [&] (float hide) { Rig<Prince> r; plain (r); r.set (id::attack, 1.0f); r.set (id::decay, 10); r.set (id::hide, hide); r.play (pluck (45, 1.5, 0.5f)); r.rest (0.0); const double t = r.L.size() / 48000.0; r.play (pluck (52, 0.5, 0.8f, 48000, 9)); return peakIn (r.L, t + 0.0045, t + 0.05); };
        const float hidden = leak (1), through = leak (0); CHECK (hidden < 0.06f, "next note, first 50 ms: peak " + String (hidden, 3) + " (without hiding: " + String (through, 3) + ")");
        // no click from closing: the biggest jump between samples stays small
        Rig<Prince> r; plain (r); r.set (id::attack, 0.05f); r.set (id::decay, 10); r.play (sine (200, 1, 0.5f)); const size_t from = r.L.size(); r.p.tapped (Prince::swTrigger); r.play (sine (200, 0.3, 0.5f)); float jump = 0; for (size_t i = from + 1; i < r.L.size(); ++i) jump = std::max (jump, std::abs (r.L[i] - r.L[i - 1])); CHECK (jump < 0.03f, "starting again doesn't click");
    }

    std::cout << "Switches\n";
    {
        Rig<Prince> r; plain (r); r.set (id::attack, 0.2f); r.set (id::decay, 0.2f); r.set (id::listen, 0); r.rest (0.1); r.play (sine (440, 1, 0.5f)); CHECK (r.rms (0.8) < 1e-6, "PICKING off: nothing by itself");
        r.p.tapped (Prince::swTrigger); r.play (sine (440, 0.2, 0.5f)); CHECK (r.peak() > 0.45f, "TRIGGER"); r.play (sine (440, 1, 0.5f)); r.m.addEvent (MidiMessage::noteOn (1, 60, 1.0f), 0); const size_t n = r.L.size(); r.play (sine (440, 0.3, 0.5f)); CHECK (peakIn (r.L, n / 48000.0, n / 48000.0 + 0.25) > 0.45f, "a MIDI note");
        r.p.setPlayHead (&r.host); r.host.bpm = 90; r.set (id::attackSync, 5); r.set (id::decaySync, 3); const auto s = r.p.settings(); CHECK (std::abs (s.attack - 0.6667f) < 0.001f && std::abs (s.decay - 0.3333f) < 0.001f, "in time: a quarter and an eighth at 90 BPM");
    }
    {
        Rig<Prince> r; plain (r); r.set (id::attack, 0.001f); r.set (id::decay, 10); auto x = sine (220, 6, 0.5f); for (size_t i = 0; i < x.size(); ++i) x[i] *= (float) std::pow (0.1, (double) i / 48000 / 2); // -60 dB in 6 s
        r.play (x); const double fall = r.L.size() / 48000.0; const float dry = peakIn (r.L, fall - 3.1, fall - 3.0); r.set (id::even, 1); r.play (x); const double e2 = r.L.size() / 48000.0; const float even = peakIn (r.L, e2 - 3.1, e2 - 3.0); CHECK (even > 4 * dry && even < 0.6f, "EVEN: a faded string is " + String (even / dry, 1) + " times louder"); r.rest (3); CHECK (r.rms (1) < 1e-4, "...but silence stays silent");
        double worst = 0, quiet = 9; for (auto& f : Prince().spec.factory) { Rig<Prince> q; q.p.presets.load (f.name); for (int i = 0; i < 4; ++i) q.play (pluck (45 + 3 * i, 0.8, 0.95f)); worst = std::max (worst, (double) q.peak()); quiet = std::min (quiet, q.rms (3)); } CHECK (worst < 1.3 && quiet > 0.01, "presets, played hard: peak " + String (worst, 2) + ", quietest " + String (quiet, 3) + " rms");
        // fuzz: overtones yes, mirrored junk no
        Rig<Prince> f; plain (f); f.set (id::attack, 0.001f); f.set (id::decay, 10); f.set (id::fuzzOn, 1); f.set (id::fuzz, 0.7f); f.set (id::tone, 1); f.play (sine (3100, 1.5, 0.5f)); const double tone = f.amp (3100, 1), junk = std::max ({ f.amp (48000 - 13 * 3100, 1), f.amp (48000 - 14 * 3100, 1), f.amp (48000 - 15 * 3100, 1) }); Rig<Prince> g; plain (g); g.set (id::attack, 0.001f); g.set (id::decay, 10); g.set (id::fuzzOn, 1); g.play (sine (220, 1.5, 0.3f));
        CHECK (g.amp (660, 1) > 0.05 * g.amp (220, 1) && g.amp (440, 1) > 0.01 * g.amp (220, 1), "FUZZ: odd and even overtones"); CHECK (junk < 0.01 * tone, "mirror tones at " + String (20 * std::log10 (junk / tone), 0) + " dB");
    }
    commonChecks<Prince> (Prince::swOn, Prince::swFuzz, id::on, id::fuzzOn, id::attack);

    Rig<Prince> r; r.p.presets.load ("07 The candle goes out"); r.set (id::attack, 0.5f); std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* e = dynamic_cast<mysh::EditorBase*> (ed.get()); e->stopTimer();
    for (int n : { 45, 52, 57, 50 }) { const auto x = pluck (n, 1.3, 0.6f); for (size_t i = 0; i + 1600 <= (n == 50 ? 20800u : x.size()); i += 1600) { r.play ({ x.begin() + (long) i, x.begin() + (long) i + 1600 }); e->timerCallback(); } }
    saveImage (*ed, "prince.png");
    return finish();
}
