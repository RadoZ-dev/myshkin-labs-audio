#include "fx_test.h"
using namespace brt;

static double peakBetween (const std::vector<float>& x, double a, double b) { float m = 0; for (size_t i = (size_t) (a * 48000); i < std::min (x.size(), (size_t) (b * 48000)); ++i) m = std::max (m, std::abs (x[i])); return m; }

int main()
{
    ScopedJuceInitialiser_GUI gui;
    auto clean = [] (Rig<Brothers>& r) { r.set (id::length, 1.0f); r.set (id::wow, 0); r.set (id::wear, 0); r.set (id::hiss, 0); r.set (id::wet, 1); };
    std::cout << "The tape comes round\n";
    {
        Rig<Brothers> r; clean (r); r.set (id::regen, 0.5f); r.play (sine (440, 0.2, 0.4f)); r.rest (3.8);
        const double a = peakBetween (r.L, 1.02, 1.18), b = peakBetween (r.L, 2.02, 2.18), c = peakBetween (r.L, 3.02, 3.18);
        CHECK (std::abs (a - 0.4) < 0.01 && std::abs (b / a - 0.5) < 0.03 && std::abs (c / b - 0.5) < 0.03, "after 1, 2, 3 s, half as loud each time (" + String (a, 3) + ", " + String (b, 3) + ", " + String (c, 3) + ")");
        CHECK (peakBetween (r.L, 0.25, 0.95) < 0.001, "silence in between");
    }
    {
        Rig<Brothers> r; clean (r); r.set (id::regen, 1.0f); r.set (id::wear, 0.7f); std::vector<float> x = sine (200, 0.5, 0.15f); auto y = sine (5000, 0.5, 0.15f); for (size_t i = 0; i < x.size(); ++i) x[i] += y[i];
        r.play (x); r.rest (0.5); r.rest (0.5); const double lo1 = r.amp (200, 0.4), hi1 = r.amp (5000, 0.4); r.rest (1.0); r.rest (1.0); const double lo3 = r.amp (200, 0.4), hi3 = r.amp (5000, 0.4);
        CHECK (hi3 / hi1 < 0.2 && lo3 / lo1 > 0.4, "WEAR: the highs go first");
    }
    std::cout << "Stays under control\n";
    {
        Rig<Brothers> r; clean (r); r.set (id::length, 0.5f); r.set (id::regen, 1.0f); r.set (id::hiss, 1); r.set (id::wow, 1); r.set (id::cross, 1); r.set (id::split, 1);
        for (int i = 0; i < 40; ++i) r.play (pluck (40 + i % 20, 0.5, 0.9f));
        CHECK (r.peak() < 3.0f && std::isfinite (r.rms (1)), "20 s of playing on top of each other at 100%: peak " + String (r.peak(), 2));
        r.rest (60); CHECK (r.rms (1) < 1.0, "a minute later: " + String (r.rms (1), 3) + " rms");
    }
    std::cout << "Switches\n";
    {
        Rig<Brothers> r; clean (r); r.set (id::wear, 0.5f); r.set (id::wow, 0.5f); r.set (id::regen, 0.6f); r.set (id::length, 0.7f); r.play (pluck (52, 0.6, 0.5f)); r.rest (0.1); r.set (id::hold, 1); r.rest (1.4);
        const size_t n = r.L.size(); r.rest (7.0); const size_t len = 33600; float diff = 0, top = 0; for (size_t i = n; i < n + len; ++i) { diff = std::max (diff, std::abs (r.L[i] - r.L[i + 9 * len])); top = std::max (top, std::abs (r.L[i])); }
        CHECK (diff == 0.0f && top > 0.05f, "HOLD: the tenth pass is the same as the first, bit for bit");
        r.p.tapped (Brothers::swErase); r.rest (0.2); r.rest (2.0); CHECK (r.rms (2.0) < 1e-6, "ERASE");
    }
    {
        Rig<Brothers> r; clean (r); r.set (id::regen, 1.0f); r.play (sine (440, 1.0, 0.3f)); r.rest (0.5); r.set (id::half, 1); r.rest (0.5); r.rest (0.5);
        CHECK (r.amp (220, 0.3) > 0.2 && r.amp (440, 0.3) < 0.03, "HALF SPEED: an octave down");
        CHECK (true, "tape speed shown: " + String (r.p.engine.uiSpeed.load(), 2)); r.rest (4); CHECK (std::abs (r.p.engine.uiSeconds.load() - 2.0f) < 0.01f, "...and twice as long");
        r.set (id::record, 0); const auto before = r.L.size(); r.set (id::half, 0); r.play (sine (1234, 3.0, 0.3f)); r.rest (3); juce::ignoreUnused (before);
        CHECK (r.amp (1234, 2.0) < 0.002, "RECORD off: solo over it, nothing sticks");
    }
    {
        Rig<Brothers> r; clean (r); r.p.tapped (Brothers::swTap); r.rest (2.5); r.p.tapped (Brothers::swTap); r.p.timerCallback(); CHECK (std::abs (r.p.value (id::length) - 2.5f) < 0.01f, "TAP LENGTH: 2.5 s");
        r.p.setPlayHead (&r.host); r.host.bpm = 96; r.set (id::bars, 3); r.rest (10); CHECK (std::abs (r.p.engine.uiSeconds.load() - 5.0f) < 0.01f, "two bars at 96 BPM: 5 s");
        Rig<Brothers> q; clean (q); q.set (id::cross, 1); q.p.engine.prepare (48000); AudioBuffer<float> b (2, 480); MidiBuffer m; std::vector<float> l, rr;
        for (int i = 0; i < 260; ++i) { b.clear(); if (i < 20) for (int k = 0; k < 480; ++k) b.setSample (0, k, 0.3f * (float) std::sin ((i * 480 + k) * 0.06)); q.p.processBlock (b, m); l.push_back (b.getMagnitude (0, 0, 480)); rr.push_back (b.getMagnitude (1, 0, 480)); }
        CHECK (l[110] > 0.2f && rr[110] < 0.01f && rr[210] > 0.15f && l[210] < 0.02f, "CROSS: left, then right");
    }
    commonChecks<Brothers> (Brothers::swOn, Brothers::swHalf, id::on, id::half, id::regen);

    Rig<Brothers> r; r.set (id::length, 2.5f); std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* e = dynamic_cast<mysh::EditorBase*> (ed.get()); e->stopTimer();
    for (int n : { 52, 55, 59, 64, 62, 57 }) { r.play (pluck (n, 0.5, 0.6f)); e->timerCallback(); }
    saveImage (*ed, "brothers.png");
    return finish();
}
