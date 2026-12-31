#include "fx_test.h"
#include "Drawing.h"
using namespace thm;

static File dir() { auto d = File::getSpecialLocation (File::tempDirectory).getChildFile ("thumbelina-test"); d.createDirectory(); return d; }

template <class F> static String write (const String& name, double rate, double secs, F f, int channels = 1)
{
    const auto file = dir().getChildFile (name); file.deleteFile(); const int n = (int) (rate * secs); AudioBuffer<float> b (channels, n);
    for (int c = 0; c < channels; ++c) for (int i = 0; i < n; ++i) b.setSample (c, i, (float) f (i / rate, c));
    std::unique_ptr<AudioFormat> fmt; if (name.endsWith (".flac")) fmt = std::make_unique<FlacAudioFormat>(); else if (name.endsWith (".aif")) fmt = std::make_unique<AiffAudioFormat>(); else fmt = std::make_unique<WavAudioFormat>();
    std::unique_ptr<OutputStream> os = file.createOutputStream();
    auto w = fmt->createWriterFor (os, AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24)); w->writeFromAudioSampleBuffer (b, 0, n); w.reset(); return file.getFullPathName();
}
static auto tone (double f, double a = 0.5) { return [=] (double t, int) { return a * std::sin (2 * M_PI * f * t); }; }

using R = Rig<Thumbelina>;
static void settle (R& r)       // what the plugin's timer and its loader do, until the tape is in
{
    for (int i = 0; i < 400; ++i) { r.p.timerCallback(); if (! r.p.waiting && r.p.loaded() != nullptr) break; Thread::sleep (5); }
    r.rest (0.003); r.p.timerCallback();
}
static float biggestStep (const std::vector<float>& x, size_t from) { float m = 0; for (size_t i = std::max<size_t> (from, 1); i < x.size(); ++i) m = std::max (m, std::abs (x[i] - x[i - 1])); return m; }

int main()
{
    ScopedJuceInitialiser_GUI gui;
    const auto a440 = write ("440.wav", 48000, 2.0, tone (440)), low = write ("220.flac", 44100, 2.0, tone (220)), high = write ("1000.aif", 48000, 1.0, tone (1000));
    std::cout << "Playing\n";
    {
        R r; r.p.add ({ a440 }); settle (r); r.rest (0.3); CHECK (r.rms (0.2) == 0.0, "silent until PLAY");
        CHECK (r.p.loaded() != nullptr && r.p.loaded()->length() == 96000, "loaded");
        // a tape at its own speed is a copy, and a loop of it stays in place for good
        Random rnd (3); const auto noise = write ("noise.wav", 48000, 0.5, [&] (double, int) { return rnd.nextDouble() - 0.5; });
        R q; q.p.add ({ noise }); settle (q); q.set (id::play, 1); const size_t z = q.L.size(); q.rest (20.4); const auto* x = q.p.loaded()->audio.getReadPointer (0); double worst = 0;
        for (size_t i = 1500; i < 20 * 48000; ++i) if (i % 24000 > 1500) worst = std::max (worst, (double) std::abs (q.L[z + i] - x[i % 24000]));
        CHECK (worst < 1e-5, "40 rounds of a loop: the same samples at the same places (" + String (worst, 7) + ")");
        r.set (id::play, 1); r.rest (0.5); CHECK (std::abs (r.amp (440, 0.3) - 0.5) < 0.01, "440 Hz comes out as 440 Hz");
        r.set (id::speed, 12); r.rest (0.5); CHECK (std::abs (r.amp (880, 0.3) - 0.5) < 0.02 && r.amp (440, 0.3) < 0.01, "+12: an octave up");
        r.set (id::speed, -12); r.rest (0.5); CHECK (std::abs (r.amp (220, 0.3) - 0.5) < 0.02, "-12: an octave down"); r.set (id::speed, 0);
    }
    {
        R r; r.p.add ({ low }); settle (r); r.set (id::play, 1); r.rest (0.6); CHECK (std::abs (r.amp (220, 0.4) - 0.5) < 0.01, "FLAC at 44.1 kHz, played at 48: right pitch");
        R q (96000, 256); q.p.add ({ low }); settle (q); q.set (id::play, 1); q.rest (0.6); CHECK (std::abs (q.amp (220, 0.4) - 0.5) < 0.01, "...and at 96");
        const auto hiss = write ("15k.wav", 48000, 2.0, tone (15000)); R h; h.p.add ({ hiss }); settle (h); h.set (id::speed, 12); h.set (id::play, 1); h.rest (1.0); CHECK (h.rms (0.5) < 0.01, "15 kHz at double speed disappears instead of folding back (" + String (h.rms (0.5), 5) + ")");
        const auto two = write ("stereo.wav", 48000, 1.0, [] (double t, int c) { return 0.4 * std::sin (2 * M_PI * (c == 0 ? 300 : 700) * t); }, 2); R s; s.p.add ({ two }); settle (s); s.set (id::play, 1); s.rest (0.6);
        CHECK (s.amp (300, 0.4) > 0.38 && s.amp (700, 0.4) < 0.01 && s.amp (700, 0.4, true) > 0.38, "stereo stays stereo");
    }
    std::cout << "No clicks\n";
    {
        // 440 Hz at 0.5 moves 0.029 per sample by itself
        R r; const auto odd = write ("odd.wav", 48000, 0.70057, tone (440)); r.p.add ({ odd }); settle (r); size_t z = r.L.size(); r.set (id::play, 1); r.rest (3.0); CHECK (biggestStep (r.L, z) < 0.06f, "a loop that doesn't fit: biggest step " + String (biggestStep (r.L, z), 3));
        z = r.L.size(); for (int i = 0; i < 12; ++i) { r.p.tapped (Thumbelina::swRestart); r.rest (0.0713); } CHECK (biggestStep (r.L, z) < 0.06f, "FROM THE TOP again and again: " + String (biggestStep (r.L, z), 3)); r.p.timerCallback();
        z = r.L.size(); for (int i = 0; i < 12; ++i) { r.set (id::play, (float) (i % 2)); r.rest (0.0371); } r.set (id::play, 1); CHECK (biggestStep (r.L, z) < 0.06f, "PLAY on and off");
        z = r.L.size(); for (int i = 0; i < 12; ++i) { r.set (id::reverse, (float) (i % 2)); r.rest (0.0371); } CHECK (biggestStep (r.L, z) < 0.06f, "BACKWARDS on and off");
        r.p.add ({ low }); z = r.L.size(); settle (r); r.rest (0.2); CHECK (biggestStep (r.L, z) < 0.06f && r.amp (220, 0.1) > 0.4, "another tape while playing");
        CHECK (r.peak() < 1.05f, "never louder than it should be: " + String (r.peak(), 3));
    }
    std::cout << "At the end, and footswitches\n";
    {
        R r; r.p.add ({ a440, low, high }); CHECK (r.p.tapes().size() == 3 && r.p.chosen() == 0, "three tapes, the first one in"); settle (r);
        r.set (id::atEnd, 1); r.set (id::play, 1); r.rest (1.9); CHECK (r.rms (0.1) > 0.3, "still playing"); r.rest (0.3); r.p.timerCallback(); CHECK (r.p.value (id::play) < 0.5f, "Stop: PLAY goes off by itself"); r.rest (0.2); CHECK (r.rms (0.1) < 1e-6, "and it's quiet");
        r.set (id::play, 1); r.rest (0.3); CHECK (r.rms (0.1) > 0.3 && r.p.player.uiPosition.load() < 0.2f, "PLAY again: from the top"); r.set (id::play, 0); r.rest (0.5); const float at = r.p.player.uiPosition.load(); r.set (id::play, 1); r.rest (0.1); CHECK (r.p.player.uiPosition.load() > at, "PAUSE goes on from where it was");
        // retriggered in the moment it ends
        r.p.player.seek (0.999f); r.rest (0.05); r.p.tapped (Thumbelina::swRestart); r.rest (0.01); r.p.timerCallback(); r.rest (0.2); CHECK (r.p.value (id::play) > 0.5f && r.rms (0.1) > 0.3, "FROM THE TOP just after the end isn't lost");
        r.p.tapped (Thumbelina::swNext); settle (r); r.rest (0.3); CHECK (r.p.chosen() == 1 && r.amp (220, 0.2) > 0.45, "TAPE AFTER: the second one, playing"); r.p.tapped (Thumbelina::swPrev); r.p.tapped (Thumbelina::swPrev); settle (r); r.rest (0.3); CHECK (r.p.chosen() == 2 && r.amp (1000, 0.2) > 0.45, "TAPE BEFORE twice: round to the last");
        r.set (id::atEnd, 2); r.set (id::tape, 2); settle (r); for (int i = 0; i < 40; ++i) { r.rest (0.0533); r.p.timerCallback(); } settle (r); r.rest (0.2); CHECK (r.p.chosen() == 2 && r.amp (1000, 0.1) > 0.45, "Next tape: goes on by itself");
        R one; one.p.add ({ high }); settle (one); one.set (id::atEnd, 2); one.set (id::play, 1); for (int i = 0; i < 60; ++i) { one.rest (0.05); one.p.timerCallback(); } one.rest (0.1); CHECK (one.amp (1000, 0.1) > 0.4, "...and with one tape, round and round");
        // held
        r.set (id::play, 0); r.set (id::atEnd, 0); r.set (id::tape, 1); settle (r); r.rest (0.3); r.p.learn (Thumbelina::swHeld); r.cc (40, 127); r.rest (0.3); r.cc (40, 0); r.rest (0.3); CHECK (r.rms (0.1) < 1e-6, "WHILE HELD learned");
        r.cc (40, 127); r.rest (0.3); CHECK (r.rms (0.1) > 0.3 && r.p.player.uiPosition.load() < 0.2f, "held: plays from the top"); r.cc (40, 0); r.rest (0.2); CHECK (r.rms (0.1) < 1e-6, "let go: stops");
    }
    std::cout << "Tape\n";
    {
        R r; r.p.add ({ a440 }); settle (r); r.set (id::spin, 1.0f); r.set (id::play, 1); r.rest (0.5); CHECK (std::abs (r.p.player.uiSpeed.load() - 0.5f) < 0.01f, "SPIN: half speed after half the time"); r.rest (1.0); CHECK (std::abs (r.amp (440, 0.3) - 0.5) < 0.01, "then the right pitch");
        r.set (id::reverse, 1); r.rest (1.0); CHECK (std::abs (r.p.player.uiSpeed.load()) < 0.02f, "turning round takes it through a stop"); r.rest (1.2); CHECK (r.p.player.uiSpeed.load() == -1.0f, "and off backwards"); size_t z = r.L.size(); r.set (id::play, 0); r.rest (1.5); CHECK (r.rms (0.2) < 1e-6 && biggestStep (r.L, z) < 0.04f, "winds down to nothing");
        const auto ramp = write ("ramp.wav", 48000, 1.0, [] (double t, int) { return t < 0.5 ? 0.5 * std::sin (2 * M_PI * 300 * t) : 0.5 * std::sin (2 * M_PI * 900 * t); }); R q; q.p.add ({ ramp }); settle (q); q.set (id::reverse, 1); q.p.tapped (Thumbelina::swRestart); q.p.timerCallback(); q.rest (0.4); CHECK (q.amp (900, 0.3) > 0.45, "BACKWARDS from the top starts at the end"); q.rest (0.5); CHECK (q.amp (300, 0.3) > 0.45, "...and reaches the beginning");
        q.set (id::reverse, 0); q.set (id::end, 0.4f); q.rest (0.1); q.rest (2.0); CHECK (q.amp (300, 1.0) > 0.44 && q.amp (900, 1.0) < 0.01, "START and END: only that part");
        R w; w.p.add ({ a440 }); settle (w); w.set (id::wow, 1); w.set (id::play, 1); w.rest (3.0); CHECK (w.amp (440, 2.0) < 0.35 && w.rms (1.0) > 0.33 && w.peak() < 0.6f, "WOW bends the pitch, not the level");
        R h; h.p.add ({ a440 }); settle (h); h.set (id::hiss, 1); h.set (id::end, 0); h.set (id::start, 0); h.rest (0.5); CHECK (h.rms (0.2) == 0.0, "HISS: none while the tape stands still"); h.set (id::end, 1); h.set (id::play, 1); h.rest (0.5); double c = 0; for (double f : { 3000.0, 5100.0, 7300.0 }) c += h.amp (f, 0.4); CHECK (c > 1e-4, "...and some when it runs");
    }
    std::cout << "Tapes that aren't there, and saving\n";
    {
        const auto text = dir().getChildFile ("not-a-tape.wav"); text.replaceWithText ("hello"); const auto gone = write ("gone.wav", 48000, 0.2, tone (100)); File (gone).deleteFile();
        R r; r.p.add ({ a440, text.getFullPathName(), gone, high, dir().getChildFile ("notes.txt").getFullPathName() }); CHECK (r.p.tapes().size() == 4, "a text file isn't a tape"); settle (r); r.set (id::start, 0.25f); r.set (id::end, 0.75f);
        r.set (id::play, 1); r.set (id::tape, 2); settle (r); r.rest (0.2); CHECK (r.p.loaded()->error.isNotEmpty() && r.rms (0.1) < 1e-6, "a broken file: silence and a message"); r.set (id::tape, 3); settle (r); CHECK (r.p.loaded()->error == "not found", "a missing one: says so");
        r.p.tapped (Thumbelina::swNext); settle (r); r.rest (0.2); CHECK (r.p.chosen() == 3 && r.amp (1000, 0.1) > 0.45, "goes on to one that works"); CHECK (r.p.value (id::start) == 0.0f && r.p.value (id::end) == 1.0f, "a new tape is whole");
        r.set (id::end, 0.5f); r.set (id::tape, 1); settle (r); CHECK (std::abs (r.p.value (id::start) - 0.25f) < 1e-4f && std::abs (r.p.value (id::end) - 0.75f) < 1e-4f, "START and END come back with their tape");
        MemoryBlock mb; r.p.getStateInformation (mb); R q; q.p.setStateInformation (mb.getData(), (int) mb.getSize()); q.rest (0.1); settle (q); CHECK (q.p.tapes().size() == 4 && q.p.chosen() == 0 && std::abs (q.p.value (id::start) - 0.25f) < 1e-4f && std::abs (q.p.tapes()[3].end - 0.5f) < 1e-4f, "the list, the choice and the parts are saved");
        q.rest (0.3); CHECK (q.p.value (id::play) < 0.5f && q.rms (0.2) == 0.0, "a saved rig doesn't start talking by itself"); q.set (id::play, 1); q.rest (0.3); CHECK (q.amp (440, 0.2) > 0.45, "PLAY, and it does");
        q.p.removeCurrent(); settle (q); CHECK (q.p.tapes().size() == 3, "Remove"); for (int i = 0; i < 3; ++i) q.p.removeCurrent(); q.p.timerCallback(); q.rest (0.1); q.p.timerCallback(); q.rest (0.2); CHECK (q.p.tapes().empty() && q.rms (0.1) < 1e-6, "all gone: quiet");
        // two presets, one tape: a preset is a way of playing, not a tape
        r.p.presets.load ("06 Giant"); CHECK (r.p.chosen() == 0 && std::abs (r.p.value (id::start) - 0.25f) < 1e-4f && r.p.value (id::speed) == -7.0f, "a preset leaves the tape alone");
        StringArray many; for (int i = 0; i < 80; ++i) many.add (a440); R m; m.p.add (many); CHECK (m.p.tapes().size() == Thumbelina::maxTapes, "64 tapes at most");
        // hammering it from two threads
        R s; s.p.add ({ a440, low, high }); std::atomic<bool> done { false }; std::thread audio ([&] { while (! done) s.rest (0.01); }); s.set (id::play, 1); for (int i = 0; i < 600; ++i) { s.set (id::tape, (float) (1 + i * 7 % 3)); s.p.timerCallback(); if (i % 50 == 0) { MemoryBlock x; s.p.getStateInformation (x); s.p.setStateInformation (x.getData(), (int) x.getSize()); s.set (id::play, 1); } if (i % 90 == 0) { s.p.removeCurrent(); s.p.add ({ low }); } Thread::sleep (1); } done = true; audio.join(); CHECK (s.peak() < 1.2f, "600 tape changes while it plays: peak " + String (s.peak(), 2));
    }
    if (const File mp3 ("/tmp/thumbelina.mp3"); mp3.existsAsFile())     // no encoder in JUCE: only where one was made by hand
    { R r; r.p.add ({ mp3.getFullPathName() }); settle (r); r.set (id::play, 1); r.rest (0.8); CHECK (std::abs (r.amp (440, 0.4) - 0.5) < 0.03, "MP3"); }

    commonChecks<Thumbelina> (Thumbelina::swOn, Thumbelina::swReverse, id::on, id::reverse, id::speed);
    { R r; r.p.add ({ a440 }); settle (r); r.set (id::wow, 1); r.set (id::hiss, 1); r.set (id::play, 1); const auto t = Time::getMillisecondCounterHiRes(); r.rest (10); std::cout << "  info CPU while playing: " << (Time::getMillisecondCounterHiRes() - t) / 100.0 << "% of one core\n"; }

    // pictures
    {
        const auto speech = write ("Radio Belgrade 1958.wav", 48000, 14.0, [] (double t, int) { const double word = std::pow (std::abs (std::sin (t * 2.1) * std::sin (t * 0.77 + 1)), 0.7) * (std::fmod (t, 3.1) < 2.6 ? 1 : 0.03); return 0.75 * word * std::sin (2 * M_PI * 140 * t + 2 * std::sin (t * 40)); });
        R r; r.p.add ({ speech, low }); r.set (id::tape, 1); std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* e = dynamic_cast<mysh::EditorBase*> (ed.get()); e->stopTimer(); settle (r);
        e->timerCallback(); saveImage (*ed, "thumbelina-stopped.png"); r.set (id::start, 0.12f); r.set (id::end, 0.83f); r.set (id::play, 1); for (int i = 0; i < 90; ++i) { r.rest (0.06); e->timerCallback(); } saveImage (*ed, "thumbelina-playing.png");
        ed->setSize (1060, 600); e->timerCallback(); saveImage (*ed, "thumbelina-small.png");
        R z; std::unique_ptr<AudioProcessorEditor> e2 (z.p.createEditor()); dynamic_cast<mysh::EditorBase*> (e2.get())->timerCallback(); saveImage (*e2, "thumbelina-empty.png");
    }
    {
        Image icon (Image::ARGB, 512, 512, true);
        {
            Graphics g (icon); g.setColour (brand::colours::background); g.fillRoundedRectangle (0, 0, 512, 512, 110);
            drawWalnut (g, { 138, 268 }, 190, -0.25f, 0.6f); drawWalnut (g, { 374, 268 }, 190, 0.35f, 0.6f); drawFlower (g, { 256, 440 }, 400, 1.0f, 0.7f, 0.0f);
            Path wave; for (int i = 0; i <= 380; i += 4) { const float y = 446.0f + 9.0f * std::sin ((float) i * 0.075f) * (1.0f - (float) i / 520.0f); if (i == 0) wave.startNewSubPath (66.0f, y); else wave.lineTo (66.0f + (float) i, y); }
            g.setColour (brand::colours::green); g.strokePath (wave, PathStrokeType (9.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("thumbelina-icon.png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (icon, os);
    }
    dir().deleteRecursively();
    return finish();
}
