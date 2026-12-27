#include "fx_test.h"
using namespace rsk;

int main()
{
    ScopedJuceInitialiser_GUI gui;
    auto note = [] (Rig<Raskol>& r, int n, bool on) { r.m.addEvent (on ? MidiMessage::noteOn (1, n, 1.0f) : MidiMessage::noteOff (1, n), 0); r.rest (0.003); };
    // eight plucked notes, `gap` seconds apart
    auto riff = [] (Rig<Raskol>& r, double gap, int count = 8) { for (int i = 0; i < count; ++i) r.play (pluck (45 + (i * 5) % 17, gap, 0.6f)); };
    auto fresh = [&] (Rig<Raskol>& r) { r.set (id::glitch, 0); r.set (id::dry, 0); r.set (id::spread, 0); };

    std::cout << "Recording and cutting\n";
    for (double gap : { 0.5, 0.25, 0.14 })
    {
        Rig<Raskol> r; fresh (r); r.set (id::rec, 1); r.rest (0.7); riff (r, gap); const auto end = r.L.size(); r.set (id::rec, 0); r.rest (1.0); juce::ignoreUnused (end);
        CHECK (r.peak() < 1e-6f, "says nothing while recording, and nothing afterwards");
        bool ok = r.p.engine.sliceCount() == 8; double worst = 0;
        const double real = std::ceil (gap * 48000 / 128) * 128 / 48000;         // the test plays whole blocks; recording starts 6 ms early
        double late = -1; for (int i = 0; ok && i < 8; ++i) { const double e = r.p.engine.sliceStart (i) / 48000.0 - 0.006 - i * real; late = std::max (late, e); worst = std::max (worst, std::abs (e)); }
        CHECK (ok && worst < 0.009 && late < 0.001, "8 notes, " + String (gap, 2) + " s apart: " + String (r.p.engine.sliceCount()) + " pieces, cut within " + String (worst * 1000, 1) + " ms, never late");
        CHECK (std::abs (r.p.engine.loopLength() / 48000.0 - 8 * gap) < 0.03, "the silence before the first note isn't recorded");
    }
    {
        Rig<Raskol> r; fresh (r); r.set (id::rec, 1); riff (r, 0.2, 30); r.set (id::rec, 0); r.rest (0.1); CHECK (r.p.engine.sliceCount() == 16, "30 notes: never more than 16 pieces");
        r.set (id::slices, 5); r.rest (0.1); CHECK (r.p.engine.sliceCount() == 5, "PIECES 5: cut again without playing again");
        r.set (id::cutMode, 1); r.set (id::slices, 8); r.rest (0.1); bool even = r.p.engine.sliceCount() == 8; for (int i = 0; i < 8; ++i) even &= std::abs (r.p.engine.sliceStart (i) - r.p.engine.loopLength() * i / 8) <= 1; CHECK (even, "equal parts");
        Rig<Raskol> q; fresh (q); q.set (id::rec, 1); q.play (sine (220, 2)); q.set (id::rec, 0); q.rest (0.1); CHECK (q.p.engine.sliceCount() == 1, "one long note: one piece");
        q.set (id::rec, 1); q.play (sine (220, 31)); q.p.timerCallback(); CHECK (q.p.value (id::rec) < 0.5f, "stops by itself after 30 s"); q.rest (0.1); CHECK (std::abs (q.p.engine.loopLength() / 48000.0 - 30.0) < 0.01, "...and keeps them");
    }

    std::cout << "Pads\n";
    for (int layout = 0; layout < 3; ++layout)
    {
        Rig<Raskol> r; fresh (r); r.set (id::pads, (float) layout); r.set (id::rec, 1); riff (r, 0.3); r.set (id::rec, 0); r.rest (0.1);
        bool ok = true;
        for (int i = 0; i < 8; ++i)
        {
            note (r, noteFor (layout, i), true); r.rest (0.2); ok &= r.rms (0.15) > 0.02 && r.p.engine.uiPads[(size_t) i].playing;
            const double f = 440 * std::pow (2.0, (45 + (i * 5) % 17 - 69) / 12.0); ok &= r.amp (f, 0.15) > 0.03;
            note (r, noteFor (layout, i), false); r.rest (0.1); r.rest (0.1); ok &= r.rms (0.1) < 1e-6;
        }
        CHECK (ok, "pad layout " + String (layout) + ": every pad plays its own note, only while it's held");
        note (r, noteFor (layout, 12), true); r.rest (0.1); r.rest (0.1); CHECK (r.rms (0.1) < 1e-6, "a pad without a piece is silent"); note (r, noteFor (layout, 12), false);
        note (r, noteFor (layout, jobPlay), true); r.rest (0.2); const double p = r.rms (0.15); note (r, noteFor (layout, jobPlay), false); r.p.timerCallback(); r.rest (0.1); r.rest (0.1); CHECK (p > 0.02 && r.rms (0.1) < 1e-6, "PLAY pad");
        note (r, noteFor (layout, jobRec), true); note (r, noteFor (layout, jobRec), false); r.p.timerCallback(); CHECK (r.p.value (id::rec) > 0.5f, "REC pad");
    }
    {
        Rig<Raskol> r; fresh (r); r.set (id::rec, 1); riff (r, 0.3); r.set (id::rec, 0); r.rest (0.1); r.set (id::held, 0); note (r, 36, true); r.rest (0.5); r.rest (0.3); CHECK (r.rms (0.2) < 1e-6, "'Play once' stops at the end"); note (r, 36, false);
        r.set (id::held, 1); note (r, 36, true); r.rest (1.0); CHECK (r.rms (0.2) > 0.02, "'Repeat' goes on"); note (r, 36, false);
        note (r, 36, true); note (r, 38, true); note (r, 41, true); r.rest (0.1); CHECK (r.p.engine.uiPads[0].playing && r.p.engine.uiPads[2].playing && r.p.engine.uiPads[5].playing && r.peak() < 1.3f, "several pads at once"); for (int n : { 36, 38, 41 }) note (r, n, false);
    }

    std::cout << "Whole loop\n";
    {
        Rig<Raskol> r; fresh (r); const auto x = [] { std::vector<float> v; for (int i = 0; i < 6; ++i) { auto p = pluck (45 + 3 * i, 0.25, 0.6f); v.insert (v.end(), p.begin(), p.end()); } return v; }();
        r.set (id::wait, 0); r.set (id::rec, 1); r.play (x); r.set (id::rec, 0); r.rest (0.1); const int len = r.p.engine.loopLength(); r.set (id::play, 1); auto from = r.L.size(); r.rest (1.3); float diff = 0; for (size_t i = 1000; i < 60000; ++i) diff = std::max (diff, std::abs (r.L[from + i] - x[i]));
        CHECK (diff < 0.001f, "PLAY: exactly what you played"); r.set (id::play, 0); r.rest (0.1); r.rest (0.1); CHECK (r.rms (0.1) < 1e-6, "...only while it's held");
        r.set (id::back, 1); from = r.L.size(); r.rest (1.3); diff = 0; for (size_t i = 1000; i < 60000; ++i) diff = std::max (diff, std::abs (r.L[from + i] - r.p.engine.takes[(size_t) r.p.engine.live].ch[0][(size_t) len - 1 - i])); CHECK (diff < 0.001f, "BACKWARDS: exactly that, from the end"); r.set (id::back, 0); r.rest (0.1);
        r.set ("fsMode", 0); r.p.learn (Raskol::swPlay); r.cc (50, 127); r.cc (50, 0); r.cc (50, 127); r.p.timerCallback(); r.rest (0.2); const double on = r.rms (0.1); r.cc (50, 0); r.p.timerCallback(); r.rest (0.1); r.rest (0.1); CHECK (on > 0.01 && r.rms (0.1) < 1e-6, "PLAY on a footswitch is momentary in every footswitch mode");
        r.set (id::glitchLoop, 1); r.set (id::glitch, 1); r.set (id::times, 16); r.set (id::play, 1); r.rest (6); CHECK (r.rms (5) > 0.02 && r.peak() < 1.3f, "GLITCH IT TOO: peak " + String (r.peak(), 2)); r.set (id::play, 0);
    }

    std::cout << "Dice\n";
    {
        Rig<Raskol> r; Settings s; s.glitch = 1; s.maxTimes = 16; int fast = 0, slow = 0, oct = 0, rev = 0, none = 0; float lo = 1, hi = 1; bool whole = true;
        for (int i = 0; i < 20000; ++i) { const auto g = r.p.engine.roll (s); fast += g.speed > 1; slow += g.speed < 1; oct += g.octave != 0; rev += g.reverse; none += ! g.any(); lo = std::min (lo, g.speed); hi = std::max (hi, g.speed); const float t = g.speed >= 1 ? g.speed : 1 / g.speed; whole &= std::abs (t - std::round (t)) < 1e-4f; }
        CHECK (fast > 2000 && slow > 2000 && oct > 2000 && rev > 2000 && none == 0 && hi == 16.0f && lo == 1.0f / 16 && whole, "faster and slower by 2 to 16 times, octaves, reverse: all turn up");
        s.glitch = 0.25f; none = 0; for (int i = 0; i < 20000; ++i) none += ! r.p.engine.roll (s).any(); CHECK (std::abs (none / 20000.0 - 0.75) < 0.02, "GLITCH 25%: three of four pieces stay clean");
        s.glitch = 1; s.fast = s.slow = s.octave = 0; bool only = true; for (int i = 0; i < 500; ++i) { const auto g = r.p.engine.roll (s); only &= g.reverse && g.speed == 1 && g.octave == 0; } CHECK (only, "only REVERSE turned up: only reverse");
        // heard, not only rolled
        Rig<Raskol> q; fresh (q); q.set (id::cutMode, 1); q.set (id::slices, 2); q.set (id::wait, 0); q.set (id::rec, 1); q.play (sine (300, 2.0, 0.4f)); q.set (id::rec, 0); q.rest (0.1); q.set (id::glitch, 1); q.set (id::slow, 0); q.set (id::octave, 0); q.set (id::reverse, 0); q.set (id::times, 2);
        note (q, 36, true); q.rest (0.45); CHECK (q.amp (600, 0.3) > 0.3 && q.amp (300, 0.3) < 0.01, "x 2: 300 Hz comes out as 600 Hz"); note (q, 36, false);
        q.set (id::fast, 0); q.set (id::slow, 1); note (q, 36, true); q.rest (0.45); CHECK (q.amp (150, 0.3) > 0.3, "/ 2: as 150 Hz"); note (q, 36, false);
        q.set (id::slow, 0); q.set (id::octave, 1); note (q, 36, true); q.rest (0.45); CHECK (q.amp (300, 0.3) > 0.2 && std::max (q.amp (600, 0.3), q.amp (150, 0.3)) > 0.2, "octave: both at once"); note (q, 36, false);
    }
    commonChecks<Raskol> (Raskol::swOn, Raskol::swRec, id::on, id::rec, id::glitch);

    Rig<Raskol> r; std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* e = dynamic_cast<mysh::EditorBase*> (ed.get()); e->stopTimer();
    r.set (id::rec, 1); r.rest (0.1); riff (r, 0.3, 11); r.set (id::rec, 0); r.rest (0.1); r.set (id::glitch, 1); note (r, 38, true); note (r, 43, true); r.rest (0.05); e->timerCallback(); e->timerCallback();
    saveImage (*ed, "raskol.png");
    return finish();
}
