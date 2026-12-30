#include <juce_audio_utils/juce_audio_utils.h>
#include <cmath>
#include <functional>
#include <iostream>
#define private public
#include "PluginProcessor.h"
#include "PluginEditor.h"
#undef private
using namespace juce;
using namespace looper;

static int failures = 0;
#define CHECK(cond, msg) do { if (cond) std::cout << "  ok   " << (msg) << "\n"; else { std::cout << "  FAIL " << (msg) << "  (" #cond ")\n"; ++failures; } } while (0)

constexpr double SR = 48000.0;
constexpr int BS = 256;

struct Rig
{
    Engine e;
    Settings s;
    double hostBpm = 0, ppq = 0; bool playing = false;
    std::function<float (int64)> in = [] (int64) { return 0.0f; };
    std::vector<float> outL;      // last run's output
    Rig() { e.prepare (SR, BS); s.dryThrough = false; }

    void run (int64 samples)
    {
        outL.clear();
        AudioBuffer<float> b (2, BS);
        for (int64 done = 0; done < samples; done += BS)
        {
            for (int i = 0; i < BS; ++i)
            {
                const float v = in (e.now + i);
                b.setSample (0, i, v); b.setSample (1, i, v);
            }
            e.process (b, 2, nullptr, s, hostBpm, ppq, playing);
            if (playing) ppq += BS / SR * hostBpm / 60.0;
            for (int i = 0; i < BS; ++i) outL.push_back (b.getSample (0, i));
        }
    }
    void press (int k, Command c) { e.post (k, c); }
    Engine::Track& T (int k) { return e.tracks[(size_t) k]; }
};

static float sig (int64 t) { return 0.3f * std::sin ((float) t * 0.01f) + 0.0001f * (float) (t % 1000); }

int main()
{
    ScopedJuceInitialiser_GUI gui;

    std::cout << "First loop, playback, tempo guess\n";
    {
        Rig r; r.in = sig;
        r.press (0, cmdRecPlay); r.run (BS);
        CHECK (r.e.getState (0) == State::recording, "REC starts recording");
        r.run (2 * 48000 - BS);
        r.press (0, cmdRecPlay); r.run (BS);
        CHECK (r.e.getState (0) == State::playing, "second press: playing");
        const int L = r.e.getLength (0);
        CHECK (L == 96000, "length = time between presses (" + std::to_string (L) + ")");
        CHECK (std::abs (r.e.loopBpm - 120.0) < 0.5, "tempo guessed as 120 BPM (" + std::to_string (r.e.loopBpm) + ")");

        // recorded content == input
        bool same = true; const int64 st = r.T (0).recStart;
        for (int i = 0; i < L; i += 997) same &= std::abs (r.e.sample (0, 0, i) - sig (st + i)) < 1e-6f;
        CHECK (same, "loop holds what was played");

        // playback (input silent now): output = loop sample at position (away from the seam fade)
        r.in = [] (int64) { return 0.0f; };
        const int64 t0 = r.e.now; r.run (48000);
        bool play = true;
        for (int i = 1000; i < 40000; i += 113)
        {
            const int64 t = t0 + i; const int pos = (int) ((t - r.T (0).origin) % L);
            if (pos < 200 || pos > L - 200) continue;
            play &= std::abs (r.outL[(size_t) i] - r.e.sample (0, 0, pos)) < 1e-5f;
        }
        CHECK (play, "plays back in time with its origin");

        std::cout << "Reverse\n";
        r.s.track[0].reverse = true;
        const int64 t1 = r.e.now; r.run (48000);
        bool rev = true;
        for (int i = 1000; i < 40000; i += 113)
        {
            const int64 t = t1 + i; const int pos = (int) ((t - r.T (0).origin) % L);
            if (pos < 200 || pos > L - 200) continue;
            rev &= std::abs (r.outL[(size_t) i] - r.e.sample (0, 0, L - 1 - pos)) < 1e-5f;
        }
        CHECK (rev, "reverse plays the loop backwards");
        r.s.track[0].reverse = false;

        std::cout << "Overdub, undo, redo (also in reverse)\n";
        std::vector<float> before (L); for (int i = 0; i < L; ++i) before[(size_t) i] = r.e.sample (0, 0, i);
        r.in = [] (int64) { return 0.1f; };
        r.press (0, cmdRecPlay); r.run (BS);
        CHECK (r.e.getState (0) == State::overdubbing, "press while playing: overdub");
        r.run (L + 1000);
        r.press (0, cmdRecPlay); r.run (BS);
        r.in = [] (int64) { return 0.0f; };
        CHECK (r.e.getState (0) == State::playing, "press again: back to play");
        bool dub = true; for (int i = 0; i < L; i += 501) dub &= std::abs (r.e.sample (0, 0, i) - before[(size_t) i]) > 0.09f;
        CHECK (dub, "overdub added to the whole loop");
        r.press (0, cmdUndoRedo); r.run (BS);
        bool und = true; for (int i = 0; i < L; i += 501) und &= std::abs (r.e.sample (0, 0, i) - before[(size_t) i]) < 1e-6f;
        CHECK (und, "UNDO restores the loop exactly");
        r.press (0, cmdUndoRedo); r.run (BS);
        bool red = true; for (int i = 0; i < L; i += 501) red &= std::abs (r.e.sample (0, 0, i) - before[(size_t) i] - 0.1f) < 1e-3f || std::abs (r.e.sample (0, 0, i) - before[(size_t) i] - 0.2f) < 1e-3f;
        CHECK (red, "REDO brings the overdub back");
        r.press (0, cmdUndo); r.run (BS);

        // short overdub in reverse, then undo straight away (copy not finished yet)
        r.s.track[0].reverse = true;
        r.in = [] (int64) { return 0.25f; };
        r.press (0, cmdRecPlay); r.run (12000);
        r.press (0, cmdUndo); r.run (BS);
        r.in = [] (int64) { return 0.0f; };
        bool und2 = true; for (int i = 0; i < L; i += 37) und2 &= std::abs (r.e.sample (0, 0, i) - before[(size_t) i]) < 1e-6f;
        CHECK (und2, "UNDO in the middle of a reverse overdub restores everything");
        r.s.track[0].reverse = false;

        std::cout << "Second loop: Auto length = whole master loops\n";
        r.in = sig;
        r.press (1, cmdRecPlay); r.run (BS);
        const auto st1 = r.e.getState (1);
        CHECK (st1 == State::recording || st1 == State::armed, "loop 2 records (or waits for the bar)");
        r.run (48000 * 2);  // wait for the bar if quantized
        r.run ((int64) (1.3 * L));
        r.press (1, cmdRecPlay); r.run (BS);
        CHECK (r.e.getState (1) == State::finishing, "keeps recording to complete the loop");
        r.run (2 * L);
        CHECK (r.e.getState (1) == State::playing && r.e.getLength (1) == 2 * L,
               "loop 2 = exactly 2x loop 1 (" + std::to_string (r.e.getLength (1)) + ")");
        // tracks are phase aligned: loop 2 started on a loop-1 boundary
        CHECK ((r.T (1).origin - r.T (0).origin) % L == 0, "loop 2 starts on loop 1's bar line");

        std::cout << "Stop modes\n";
        r.press (1, cmdStop); r.run (2000);
        CHECK (r.e.getState (1) == State::stopped, "immediate stop");
        r.s.track[0].stopMode = stopLoopEnd;
        r.press (0, cmdStop); r.run (BS);
        CHECK (r.e.getState (0) == State::playing && r.e.status[0].stopAtEnd.load(), "loop-end stop waits");
        r.run (L + BS);
        CHECK (r.e.getState (0) == State::stopped, "...and stops at the end of the loop");
        r.s.track[0].stopMode = stopFadeOut; r.s.fadeSeconds = 0.5f;
        r.press (0, cmdRecPlay); r.run (BS);
        CHECK (r.e.getState (0) == State::playing, "PLAY restarts a stopped loop");
        r.run (5000);
        r.press (0, cmdStop); r.run (12000);
        CHECK (r.e.getState (0) == State::playing && r.T (0).gain < 0.9f, "fade-out is fading");
        r.run (20000);
        CHECK (r.e.getState (0) == State::stopped, "fade-out ends stopped");
    }

    std::cout << "Serial mode: switch at loop end\n";
    {
        Rig r; r.in = sig; r.s.playMode = modeSerial; r.s.switchMode = switchLoopEnd;
        r.press (0, cmdRecPlay); r.run (BS); r.run (96000 - BS); r.press (0, cmdRecPlay); r.run (BS);
        r.press (1, cmdRecPlay); r.run (96000 * 3);           // waits for bar, records
        r.press (1, cmdRecPlay); r.run (96000 * 2);
        CHECK (r.e.getState (1) == State::playing && r.e.getState (0) == State::stopped, "recording loop 2 stops loop 1 (serial)");
        const int L1 = r.e.getLength (1);
        r.press (0, cmdRecPlay); r.run (BS);
        CHECK (r.e.getState (0) == State::waiting && r.e.getState (1) == State::playing, "loop 1 waits for loop 2 to finish");
        r.run (L1 + BS);
        CHECK (r.e.getState (0) == State::playing && r.e.getState (1) == State::stopped, "switched at loop end");

        r.s.switchMode = switchImmediate;
        r.press (1, cmdRecPlay); r.run (BS * 2);
        CHECK (r.e.getState (1) == State::playing && r.e.getState (0) == State::stopped, "immediate switch");
    }

    std::cout << "Chain mode\n";
    {
        Rig r; r.in = sig; r.s.playMode = modeParallel;
        for (int k = 0; k < 2; ++k)
        {
            r.press (k, cmdRecPlay); r.run (BS); r.run (48000 * 3);
            r.press (k, cmdRecPlay); r.run (48000 * 4);
        }
        r.press (-1, cmdAllStartStop); r.run (BS);
        CHECK (r.e.getState (0) == State::stopped && r.e.getState (1) == State::stopped, "ALL STOP");
        r.s.playMode = modeChain; r.s.track[0].repeats = 2; r.s.track[1].repeats = 1;
        r.press (-1, cmdAllStartStop); r.run (BS);
        CHECK (r.e.getState (0) == State::playing && r.e.getState (1) == State::stopped, "chain starts with loop 1");
        const int L0 = r.e.getLength (0), L1 = r.e.getLength (1);
        r.run (L0 + 1000);
        CHECK (r.e.getState (0) == State::playing, "loop 1 plays its 2 repeats");
        r.run (L0);
        CHECK (r.e.getState (1) == State::playing && r.e.getState (0) == State::stopped, "then hands over to loop 2");
        r.run (L1);
        CHECK (r.e.getState (0) == State::playing && r.e.getState (1) == State::stopped, "and back to loop 1");
    }

    std::cout << "Stop a loop, play it again: in place\n";
    {
        // loop 1: 2 s. Loop 2: twice as long, pressed 50 ms late in the middle of loop 1. Loop 3: as long as loop 1.
        auto build = [&] (Rig& r)
        {
            r.in = sig;
            r.press (0, cmdRecPlay); r.run (BS * 750);  r.press (0, cmdRecPlay); r.run (BS * 384);
            r.press (1, cmdRecPlay); r.run (BS * 1480); r.press (1, cmdRecPlay); r.run (BS * 200);
            r.press (2, cmdRecPlay); r.run (BS * 900);  r.press (2, cmdRecPlay); r.run (BS * 1200);
        };
        auto mod = [] (int64 a, int64 m) { return ((a % m) + m) % m; };
        // where loops 2 and 3 are, compared with loop 1
        auto place = [&] (Rig& r, int k) { return mod (r.T (k).origin - r.T (0).origin, r.e.getLength (0)); };
        auto allPlay = [&] (Rig& r) { bool ok = true; for (int k = 0; k < 3; ++k) ok &= r.e.getState (k) == State::playing; return ok; };
        const int wait = BS * 1700;

        Rig ref; build (ref); const auto p1 = place (ref, 1), p2 = place (ref, 2);
        CHECK (allPlay (ref) && ref.e.getLength (1) % ref.e.getLength (0) == 0, "three loops");
        auto same = [&] (Rig& r) { return allPlay (r) && place (r, 1) == p1 && place (r, 2) == p2; };

        for (int k = 0; k < 3; ++k)
            for (bool quant : { true, false })
            {
                Rig r; build (r); r.s.track[(size_t) k].quantize = quant;
                r.press (k, cmdStop); r.run (BS * 333); r.press (k, cmdRecPlay); r.run (wait);
                CHECK (same (r), "loop " + std::to_string (k + 1) + " stopped and played, others running" + (quant ? "" : ", its Quantize off"));
            }
        for (int first = 0; first < 3; ++first)
        {
            Rig r; build (r);
            for (int k = 0; k < 3; ++k) { r.press (k, cmdStop); r.run (BS * 77); }
            r.run (BS * 500);
            for (int i = 0; i < 3; ++i) { r.press ((first + i) % 3, cmdRecPlay); r.run (BS * 411); }
            r.run (wait);
            CHECK (same (r), "all stopped one by one, played one by one, loop " + std::to_string (first + 1) + " first");
        }
        {
            Rig r; build (r); r.press (-1, cmdAllStartStop); r.run (BS * 555); r.press (-1, cmdAllStartStop); r.run (wait);
            CHECK (same (r), "ALL STOP, ALL START");
            r.press (1, cmdStop); r.run (BS * 100); r.press (1, cmdRecPlay); r.run (wait);
            CHECK (same (r), "...then one loop stopped and played");
        }
        {
            // a DAW at 120: loops recorded on its bars; then its playhead jumps while everything is stopped
            auto daw = [&] (Rig& r) { r.in = sig; r.hostBpm = 120; r.playing = true;
                r.press (0, cmdRecPlay); r.run (BS * 700); r.press (0, cmdRecPlay); r.run (BS * 600); r.press (1, cmdRecPlay); r.run (BS * 800); r.press (1, cmdRecPlay); r.run (BS * 800); };
            auto offBar = [&] (Rig& r) { const double b = r.ppq - (double) (r.e.getNow() - r.T (0).origin) / 24000.0; return std::abs (b - 4 * std::round (b / 4)); };
            Rig a; daw (a); const auto L = a.e.getLength (0); const auto rel = mod (a.T (1).origin - a.T (0).origin, L);
            CHECK (offBar (a) < 0.01, "DAW: recorded on its bars");
            for (bool all : { true, false })
            {
                Rig r; daw (r);
                if (all) r.press (-1, cmdAllStartStop); else { r.press (0, cmdStop); r.press (1, cmdStop); }
                r.run (BS * 40); r.ppq += 1.37; r.run (BS * 90);
                if (all) r.press (-1, cmdAllStartStop); else { r.press (1, cmdRecPlay); r.run (BS * 700); r.press (0, cmdRecPlay); }
                r.run (BS * 900);
                CHECK (r.e.getState (0) == State::playing && r.e.getState (1) == State::playing && offBar (r) < 0.01 && std::abs (mod (r.T (1).origin - r.T (0).origin + 100, L) - mod (rel + 100, L)) <= 2,
                       all ? "DAW moved, ALL START: on its bars, in place" : "DAW moved, one by one: on its bars, in place");
            }
        }
        {
            // Quantize off: comes back at once, not at the next bar
            Rig r; build (r); r.s.track[1].quantize = false; r.press (1, cmdStop); r.run (BS * 100); r.press (1, cmdRecPlay); r.run (BS);
            CHECK (r.e.getState (1) == State::playing, "Quantize off: back at once");
            // Loop sync off as well: from the top
            r.s.sync = false; r.press (1, cmdStop); r.run (BS * 100); const auto t = r.e.getNow(); r.press (1, cmdRecPlay); r.run (BS);
            CHECK (r.T (1).origin == t, "Loop sync off too: from the top");
        }
        {
            Rig r; build (r); r.s.playMode = modeSerial; r.press (1, cmdStop); r.press (2, cmdStop); r.run (BS * 50);
            r.press (1, cmdRecPlay); r.run (BS); const bool waits = r.e.getState (1) == State::waiting;
            r.press (0, cmdRecPlay); r.run (wait);
            CHECK (waits && r.e.getState (0) == State::playing && r.e.getState (1) == State::stopped, "Serial: changing your mind before the switch keeps one loop playing");
        }
        for (int mode : { (int) stopFadeOut, (int) stopLoopEnd })
        {
            Rig r; build (r); r.s.track[1].stopMode = mode;
            r.press (1, cmdStop); r.run (BS * 50); r.press (1, cmdRecPlay); r.run (wait * 2);
            CHECK (same (r) && r.T (1).gain == 1.0f, mode == stopFadeOut ? "PLAY during the fade-out: keeps playing" : "PLAY while waiting to stop at the loop end: keeps playing");
        }
    }

    std::cout << "The loop's clock, for GuitaRack\n";
    {
        for (double beats : { 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 })
        {
            const double g = Engine::guessBpm (beats * 0.6);
            CHECK (std::abs (g - 100.0) < 1e-6, std::to_string ((int) beats) + " beats at 100 BPM recognised");
        }
        bool inRange = true;
        for (double s = 0.05; s < 60.0; s += 0.01) { const double g = Engine::guessBpm (s); inRange &= g >= 70.0 && g < 140.0; }
        CHECK (inRange, "every loop length gives a tempo");

        Rig r; r.in = sig; double b = 0, beat = 0;
        r.run (BS * 7);
        CHECK (! r.e.getClock (b, beat), "no loop: no clock");
        r.press (0, cmdRecPlay); r.run (BS * 100);
        CHECK (! r.e.getClock (b, beat), "still recording the first loop: no clock");
        r.press (0, cmdRecPlay); r.run (BS);
        const int64 start = r.T (0).recStart; const double len = r.e.getLength (0);
        CHECK (r.e.getClock (b, beat) && std::abs (b * len / SR / 60.0 - std::round (b * len / SR / 60.0)) < 1e-9, "loop closed: a whole number of beats");
        r.run (BS * 1000); r.e.getClock (b, beat);
        CHECK (std::abs (beat - (double) (r.e.getNow() - start) / SR * b / 60.0) < 1e-9, "position counted from the start of the loop");
        r.press (0, cmdStop); r.run (BS * 50);
        CHECK (r.e.getClock (b, beat), "stopped loop keeps the tempo");
        r.press (0, cmdRecPlay); r.run (BS); r.e.getClock (b, beat);
        CHECK (std::abs (beat - BS / SR * b / 60.0) < 1e-9, "started again: from beat 0");
        r.press (0, cmdClear); r.run (BS);
        CHECK (! r.e.getClock (b, beat), "cleared: no clock");

        Rig m; m.in = sig; m.s.manualBpm = 60.0f; m.s.track[0].measure = meas1; m.press (0, cmdRecPlay); m.run (48000 * 5); m.e.getClock (b, beat);
        CHECK (std::abs (b - 60.0) < 1e-6, "length set to 1 bar: that's the tempo, no guessing");

        Rig h; h.in = sig; h.press (0, cmdRecPlay); h.run (BS * 200); h.press (0, cmdRecPlay); h.run (BS * 50);       // shorter than a bar
        h.press (1, cmdRecPlay); h.run (BS * 200);
        CHECK (h.e.getState (1) == State::recording && (h.T (1).recStart - h.T (0).recStart) % h.e.getLength (0) == 0, "short first loop: the next one starts on its repeat");
    }

    std::cout << "DAW tempo: fixed bars, one-shot, quantized start\n";
    {
        Rig r; r.in = sig; r.hostBpm = 120; r.playing = true; r.ppq = 0.5;   // half a beat into the bar
        r.s.track[0].measure = meas1;
        r.press (0, cmdRecPlay); r.run (BS);
        CHECK (r.e.getState (0) == State::armed, "waits for the next bar");
        r.run (96000);
        CHECK (r.e.getState (0) == State::finishing, "records from the bar line, 1 bar long");
        const double barStartPpq = 4.0;
        const int64 expectStart = (int64) std::llround ((barStartPpq - 0.5) * 24000.0);
        CHECK (std::abs (r.T (0).recStart - expectStart) <= 1, "recording starts exactly on the bar");
        r.run (96000);
        std::cout << "     state " << stateName (r.e.getState (0)) << " len " << r.e.getLength (0) << "\n";
        CHECK (r.e.getState (0) == State::playing && r.e.getLength (0) == 96000, "1 bar @120 = 96000 samples, stops by itself");

        r.s.track[1].oneShot = true;
        r.press (1, cmdRecPlay); r.run (96000 * 2);
        r.press (1, cmdRecPlay); r.run (96000 * 5);
        std::cout << "     state1 " << stateName (r.e.getState (1)) << " len " << r.e.getLength (1) << "\n";
        CHECK (r.e.getState (1) == State::stopped, "one-shot plays once and stops");
        r.press (1, cmdRecPlay); r.run (BS);
        CHECK (r.e.getState (1) == State::waiting || r.e.getState (1) == State::playing, "one-shot triggered again");
    }

    std::cout << "Plugin: footswitch params, MIDI learn, presets, state\n";
    {
        StarLooperProcessor p;
        p.setPlayConfigDetails (2, 2, SR, BS);
        p.prepareToPlay (SR, BS);
        AudioBuffer<float> b (2, BS); MidiBuffer m;
        auto block = [&] { b.clear(); p.processBlock (b, m); m.clear(); };

        auto* trig = p.params.getParameter (id::track (0, id::trigRecPlay));
        trig->setValueNotifyingHost (1.0f); block();
        CHECK (p.engine.getState (0) == State::recording, "footswitch parameter (toggle on) = REC");
        trig->setValueNotifyingHost (0.0f); block();
        CHECK (p.engine.getState (0) == State::empty, "toggle off = second press (cancelled: too short)");

        p.learn (1 * 4 + 0); m.addEvent (MidiMessage::controllerEvent (1, 20, 127), 0); block();
        CHECK (p.getMapping (4) >= 0 && p.learning() < 0, "MIDI learn: CC 20 -> loop 2 REC/PLAY");
        for (int i = 0; i < 200; ++i) block();
        m.addEvent (MidiMessage::controllerEvent (1, 20, 0), 0); block();
        CHECK (p.engine.getState (1) == State::recording, "CC 20 triggers loop 2");
        m.addEvent (MidiMessage::programChange (1, 3), 0); block();
        p.learn (StarLooperProcessor::actNext); m.addEvent (MidiMessage::programChange (1, 5), 0); block();

        // presets
        p.params.getParameter (id::playMode)->setValueNotifyingHost (1.0f);          // Chain
        p.params.getParameter (id::track (2, "reverse"))->setValueNotifyingHost (1.0f);
        CHECK (p.presets.save ("zz test"), "save preset");
        p.params.getParameter (id::playMode)->setValueNotifyingHost (0.0f);
        p.params.getParameter (id::track (2, "reverse"))->setValueNotifyingHost (0.0f);
        CHECK (p.presets.load ("zz test"), "load preset");
        CHECK (p.params.getRawParameterValue (id::playMode)->load() == 2.0f
               && p.params.getRawParameterValue (id::track (2, "reverse"))->load() > 0.5f, "preset restores play mode + reverse");
        CHECK (p.engine.getState (1) == State::recording, "loading a preset keeps the recorded loops going");
        CHECK (p.presets.names().size() >= 6, "factory presets present (" + std::to_string (p.presets.names().size()) + ")");

        m.addEvent (MidiMessage::programChange (1, 5), 0); block();
        Thread::sleep (10); p.timerCallback();
        CHECK (p.presets.current() != "zz test", "learned PC -> next preset (" + p.presets.current().toStdString() + ")");

        MemoryBlock mb; p.getStateInformation (mb);
        StarLooperProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
        CHECK (q.getMapping (4) == p.getMapping (4) && q.getMapping (StarLooperProcessor::actNext) >= 0, "MIDI map saved with the project");
        CHECK (q.params.getRawParameterValue (id::playMode)->load() == p.params.getRawParameterValue (id::playMode)->load(), "settings saved with the project");
        p.presets.remove ("zz test");

        {
            StarLooperProcessor s; s.setPlayConfigDetails (2, 2, SR, BS); s.prepareToPlay (SR, BS); AudioBuffer<float> sb (2, BS); MidiBuffer sm;
            auto cc = [&] (int v) { sm.addEvent (MidiMessage::controllerEvent (1, 24, v), 0); for (int i = 0; i < 40; ++i) { sb.clear(); s.processBlock (sb, sm); sm.clear(); } };
            s.learn (0); cc (127); cc (0); CHECK (s.engine.getState (0) == State::empty, "letting go after learning isn't a press");
            s.timerCallback(); CHECK (s.params.getRawParameterValue (id::fsMode)->load() == 1.0f, "momentary switch recognised while learning");
            s.presets.load (s.presets.names()[0]); CHECK (s.params.getRawParameterValue (id::fsMode)->load() == 1.0f, "a preset leaves the footswitch mode alone");
            cc (127); cc (0); CHECK (s.engine.getState (0) == State::recording, "one press: recording"); cc (127); cc (0); CHECK (s.engine.getState (0) == State::playing, "one press: playing");
        }

        {
            // GuitaRack's FX loop: the loops without the live guitar, even with Dry through on
            StarLooperProcessor s; s.setPlayConfigDetails (2, 2, SR, BS); s.prepareToPlay (SR, BS); AudioBuffer<float> sb (2, BS); MidiBuffer sm;
            auto level = [&] { for (int k = 0; k < 3; ++k) { for (int c = 0; c < 2; ++c) FloatVectorOperations::fill (sb.getWritePointer (c), 0.5f, BS); s.processBlock (sb, sm); } return sb.getMagnitude (0, BS); };
            const float dry = level(); s.fxLoop.setWetOnly (1); const float wet = level(); s.fxLoop.setWetOnly (0);
            CHECK (dry > 0.49f && wet == 0.0f && level() > 0.49f, "FX loop: no live guitar");
            Steinberg::TUID id; void* o = nullptr; std::memcpy (id, fxloop::interfaceId, 16); const bool a = s.queryIAudioProcessor (id, &o) == Steinberg::kResultOk && o != nullptr;
            std::memcpy (id, tempolink::interfaceId, 16); CHECK (a && s.queryIAudioProcessor (id, &o) == Steinberg::kResultOk && o != nullptr, "both links offered to GuitaRack");
        }

        std::cout << "Hold STOP to clear\n";
        {
            StarLooperProcessor h; h.setPlayConfigDetails (2, 2, SR, BS); h.prepareToPlay (SR, BS);
            AudioBuffer<float> hb (2, BS); MidiBuffer hm;
            auto run = [&] (double secs) { for (int i = 0; i < (int) (secs * SR / BS); ++i) { for (int s2 = 0; s2 < BS; ++s2) { hb.setSample (0, s2, 0.3f); hb.setSample (1, s2, 0.3f); } h.processBlock (hb, hm); hm.clear(); } };
            auto setP = [&] (const String& pid, float v) { auto* q = h.params.getParameter (pid); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
            setP (id::fsMode, 1);                                   // press only (momentary switches)
            auto record = [&] (int k) { h.engine.post (k, cmdRecPlay); run (1.0); h.engine.post (k, cmdRecPlay); run (0.2); };
            record (0); record (1);
            CHECK (h.engine.getState (0) == State::playing, "loop 1 playing");
            h.learn (1); hm.addEvent (MidiMessage::controllerEvent (1, 21, 127), 0); run (0.02);
            hm.addEvent (MidiMessage::controllerEvent (1, 21, 0), 0); run (0.02);      // finish learning (release)
            CHECK (h.getMapping (1) >= 0, "STOP 1 learned (CC 21)");
            h.engine.post (0, cmdRecPlay); run (0.05);
            if (h.engine.getState (0) == State::overdubbing) { h.engine.post (0, cmdRecPlay); run (0.05); }
            hm.addEvent (MidiMessage::controllerEvent (1, 21, 127), 0); run (0.3);
            hm.addEvent (MidiMessage::controllerEvent (1, 21, 0), 0); run (2.0);
            CHECK (h.engine.getState (0) == State::stopped, "short press: just stops");
            hm.addEvent (MidiMessage::controllerEvent (1, 21, 127), 0); run (1.0);
            CHECK (h.engine.getState (0) == State::stopped, "still holding (1.0 s < 1.5 s): not cleared yet");
            run (0.6);
            CHECK (h.engine.getState (0) == State::empty, "held 1.6 s: loop 1 cleared");
            CHECK (h.engine.getState (1) == State::playing, "loop 2 untouched");
            hm.addEvent (MidiMessage::controllerEvent (1, 21, 0), 0); run (0.1);

            // ALL START/STOP held via its footswitch parameter (Ableton MIDI Map)
            record (0);
            auto* all = h.params.getParameter (id::allStartStop);
            all->setValueNotifyingHost (1.0f); run (1.7); all->setValueNotifyingHost (0.0f); run (0.05);
            CHECK (h.engine.getState (0) == State::empty && h.engine.getState (1) == State::empty, "hold ALL START/STOP: everything cleared");

            // turned off
            record (0); setP (id::holdClear, 0);
            hm.addEvent (MidiMessage::controllerEvent (1, 21, 127), 0); run (2.0); hm.addEvent (MidiMessage::controllerEvent (1, 21, 0), 0); run (0.05);
            CHECK (h.engine.getState (0) == State::stopped, "hold-to-clear off: only stops");
            setP (id::holdClear, 1);

            // latching switches can't be held: nothing is cleared
            h.timerCallback(); setP (id::fsMode, 0); h.engine.post (0, cmdRecPlay); run (0.05);
            hm.addEvent (MidiMessage::controllerEvent (1, 21, 127), 0); run (2.0);
            CHECK (h.engine.getState (0) == State::stopped, "'Every change' mode: a toggle switch never clears");

            // notes always report release
            h.learn (StarLooperProcessor::actAll); hm.addEvent (MidiMessage::noteOn (1, 40, 1.0f), 0); run (0.02); hm.addEvent (MidiMessage::noteOff (1, 40), 0); run (0.02);
            hm.addEvent (MidiMessage::noteOn (1, 40, 1.0f), 0); run (1.7); hm.addEvent (MidiMessage::noteOff (1, 40), 0); run (0.05);
            CHECK (h.engine.getState (0) == State::empty, "note held on ALL: cleared");
        }

        // UI snapshot
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        for (int i = 0; i < 60; ++i) { block(); }
        p.engine.post (1, cmdRecPlay);  // finish loop 2
        for (int i = 0; i < 800; ++i) { for (int s = 0; s < BS; ++s) b.setSample (0, s, 0.3f * std::sin (s * 0.05f)); p.processBlock (b, m); }
        p.engine.post (0, cmdRecPlay); for (int i = 0; i < 300; ++i) { for (int s = 0; s < BS; ++s) b.setSample (0, s, 0.2f * std::sin (s * 0.03f)); p.processBlock (b, m); }
        p.params.getParameter (id::playMode)->setValueNotifyingHost (0.0f);
        dynamic_cast<StarLooperEditor*> (ed.get())->timerCallback();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        File::getSpecialLocation (File::tempDirectory).getChildFile ("starlooper.png").deleteFile();
        FileOutputStream os (File::getSpecialLocation (File::tempDirectory).getChildFile ("starlooper.png")); PNGImageFormat().writeImageToStream (img, os);

        auto* sle = dynamic_cast<StarLooperEditor*> (ed.get());
        CHECK (sle->exportButton.isEnabled(), "EXPORT LOOPS available when there are loops");
        ed->setSize (1100, 700); img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        const auto small = File::getSpecialLocation (File::tempDirectory).getChildFile ("starlooper-small.png"); small.deleteFile(); FileOutputStream os2 (small); PNGImageFormat().writeImageToStream (img, os2);
        for (int k = 0; k < numTracks; ++k) p.engine.post (k, cmdClear);
        block(); sle->timerCallback(); CHECK (! sle->exportButton.isEnabled(), "...and not without");
    }

    std::cout << "Exporting the loops\n";
    {
        const auto base = File::createTempFile ({}).getSiblingFile ("starlooper-export-test"); base.deleteRecursively();
        auto read = [] (const File& f, AudioBuffer<float>& into, double* rate = nullptr)
        {
            AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
            if (r == nullptr) return false;
            into.setSize ((int) r->numChannels, (int) r->lengthInSamples); r->read (&into, 0, into.getNumSamples(), 0, true, true);
            if (rate != nullptr) *rate = r->sampleRate;
            return r->numChannels == 2 && r->usesFloatingPointData;
        };
        // keeps the audio running, as a sound card would, until the exporter is done
        auto exportNow = [&] (LoopExporter& ex, Rig& r, std::function<void (int)> during = {})
        {
            ex.start (base); int i = 0;
            while (ex.isBusy()) { if (during) during (i); r.run (BS); ++i; Thread::sleep (1); }
            return ex.lastResult();
        };

        // loop 1: 2 s. Loop 2: 4 s, begun halfway loop 1, a bit late. Loop 3: 2 s, backwards
        Rig r; r.in = sig;
        auto rec = [&] (int k, int64 len) { r.press (k, cmdRecPlay); r.run (len); r.press (k, cmdRecPlay); r.run (BS); };
        rec (0, 96000);
        r.s.track[1].quantize = r.s.track[2].quantize = false; r.s.track[1].measure = r.s.track[2].measure = measFree;
        r.run (96000 - BS + 48000 + 2048); rec (1, 192000);
        r.run (5120); r.s.track[2].reverse = true; rec (2, 96000);
        r.press (0, cmdRecPlay); r.run (96256); r.press (0, cmdRecPlay); r.run (BS);      // an overdub on loop 1
        r.in = [] (int64) { return 0.0f; };

        LoopExporter ex (r.e);
        auto res = exportNow (ex, r);
        CHECK (res.error.isEmpty() && res.files == 3 && res.folder.getNumberOfChildFiles (File::findFiles) == 3, "three loops, three files  (" + res.error.toStdString() + ")");
        AudioBuffer<float> f[3]; double rate = 0; bool readable = true;
        for (int k = 0; k < 3; ++k) readable &= read (res.folder.getChildFile ("Loop " + String (k + 1) + " - 120 BPM.wav"), f[k], &rate);
        CHECK (readable && rate == SR, "named by loop and tempo, stereo, floating point, 48 kHz");
        CHECK (f[0].getNumSamples() == r.e.getLength (0) && f[1].getNumSamples() == r.e.getLength (1) && f[2].getNumSamples() == r.e.getLength (2), "exactly as long as the loops");
        CHECK (r.e.snap.loops[0].audio.getNumSamples() == 0 && r.e.snapPhase.load() == Engine::snapIdle, "memory given back");

        // the files side by side in a DAW = what ALL START plays
        r.press (-1, cmdAllStartStop); r.run (4800); r.press (-1, cmdAllStartStop); r.run (9 * 48000);
        float worst = 0, loudest = 0;
        for (int i = 1024; i < 8 * 48000; ++i)
        {
            float sum = 0; for (auto& x : f) sum += x.getSample (0, i % x.getNumSamples());
            worst = jmax (worst, std::abs (sum - r.outL[(size_t) i])); loudest = jmax (loudest, std::abs (sum));
        }
        CHECK (worst < 1e-4f && loudest > 0.3f, "files played together from the start = ALL START  (difference " + std::to_string (worst) + ")");

        // Level at zero doesn't silence a file, and nothing is cut off above 0 dB
        r.s.track[0].level = 0.0f; r.T (0).buf.applyGain (8.0f); res = exportNow (ex, r); read (res.folder.getChildFile ("Loop 1 - 120 BPM.wav"), f[0]);
        CHECK (f[0].getMagnitude (0, f[0].getNumSamples()) > 1.5f, "Level doesn't matter, overs are kept");
        CHECK (res.folder.getParentDirectory() == base && base.getNumberOfChildFiles (File::findDirectories) == 2, "every export gets a folder of its own");

        // loops replaced while they're being copied: whole old or whole new, never a mix
        for (int k = 0; k < 3; ++k) r.press (k, cmdClear);
        r.run (BS); r.s.track[2].reverse = false; r.s.track[0].level = 1.0f; r.in = [] (int64) { return 0.25f; };
        r.press (0, cmdRecPlay); r.run (50 * 48000); r.press (0, cmdRecPlay); r.run (BS);
        r.press (0, cmdRecPlay); r.run (51 * 48000); r.press (0, cmdRecPlay); r.run (BS);       // overdub: 0.5
        r.e.requestSnapshot(); r.run (10 * BS); CHECK (! r.e.snapshotReady(), "a long loop takes several blocks");
        r.press (0, cmdUndo); int blocks = 0; while (! r.e.snapshotReady() && blocks < 1000) { r.run (BS); ++blocks; }
        { AudioBuffer<float> x; LoopExporter::render (r.e.getSnapshot(), 0, x); bool same = true; for (int i = 200; i < x.getNumSamples() - 200; ++i) same &= x.getSample (0, i) == 0.25f; CHECK (same && blocks < 60, "UNDO meanwhile: the loop as it is after the undo"); }
        r.e.releaseSnapshot();
        r.e.requestSnapshot(); r.run (10 * BS); r.press (0, cmdClear); r.run (BS);
        CHECK (r.e.snapshotReady() && r.e.getSnapshot().loops[0].length == 0, "CLEAR meanwhile: nothing left of it"); r.e.releaseSnapshot();
        res = exportNow (ex, r); CHECK (res.files == 0 && res.error.isNotEmpty(), "no loops: says so");

        ex.start (base); while (ex.isBusy()) Thread::sleep (5);
        CHECK (ex.lastResult().error.contains ("any audio") && r.e.snapPhase.load() == Engine::snapIdle, "no audio running: says so, and can be tried again");
        base.deleteRecursively();

        StarLooperProcessor p; CHECK (p.exportFolder() == LoopExporter::defaultFolder(), "default folder");
        p.setExportFolder (base); MemoryBlock mb; p.getStateInformation (mb);
        StarLooperProcessor p2; p2.setStateInformation (mb.getData(), (int) mb.getSize()); CHECK (p2.exportFolder() == base, "the chosen folder is saved with the project");
    }

    std::cout << (failures == 0 ? "ALL PASSED\n" : "FAILURES: " + std::to_string (failures) + "\n");
    return failures;
}
