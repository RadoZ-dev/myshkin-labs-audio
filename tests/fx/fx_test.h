#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#define private public
#include "Plugin.h"
#undef private
#include "../the-double/pluck.h"
using namespace juce;

static int failures = 0;
#define CHECK(c, m) do { if (c) std::cout << "  ok   " << (m) << "\n"; else { std::cout << "  FAIL " << (m) << "\n"; ++failures; } } while (0)

struct Host : AudioPlayHead
{
    double bpm = 120, beat = 0; bool playing = true;
    Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (bpm); i.setPpqPosition (beat); i.setIsPlaying (playing); return i; }
};

template <class P> struct Rig
{
    P p; double sr; int bs; AudioBuffer<float> b; MidiBuffer m; std::vector<float> L, R; Host host;
    explicit Rig (double rate = 48000.0, int block = 128) : sr (rate), bs (block), b (2, block)
    { p.setPlayConfigDetails (2, 2, sr, bs); p.prepareToPlay (sr, bs); p.stopTimer(); }
    void set (const char* pid, float v)     { p.setParameter (pid, v); }
    void play (const std::vector<float>& x)
    {
        for (size_t i = 0; i < x.size(); i += (size_t) bs)
        {
            for (int k = 0; k < bs; ++k) { const float v = i + (size_t) k < x.size() ? x[i + (size_t) k] : 0.0f; b.setSample (0, k, v); b.setSample (1, k, v); }
            p.processBlock (b, m); m.clear(); host.beat += bs / sr * host.bpm / 60.0;
            for (int k = 0; k < bs; ++k) { L.push_back (b.getSample (0, k)); R.push_back (b.getSample (1, k)); }
        }
    }
    void rest (double s)                    { play (std::vector<float> ((size_t) (s * sr))); }
    void cc (int num, int val)              { m.addEvent (MidiMessage::controllerEvent (1, num, val), 0); rest (0.003); }
    double rms (double lastSeconds) const   { const size_t n = (size_t) (lastSeconds * sr); double q = 0; for (size_t i = L.size() - n; i < L.size(); ++i) q += L[i] * L[i] + R[i] * R[i]; return std::sqrt (q / (2.0 * (double) n)); }
    float peak() const                      { float m2 = 0; for (auto v : L) m2 = std::max (m2, std::abs (v)); for (auto v : R) m2 = std::max (m2, std::abs (v)); return m2; }
    // level of one frequency over the last `seconds`
    double amp (double f, double seconds, bool right = false) const
    {
        const auto& x = right ? R : L; const size_t n = (size_t) (seconds * sr), from = x.size() - n; double c = 0, s = 0;
        for (size_t i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * (double) i / (double) n), a = 2 * M_PI * f * (double) i / sr; c += w * x[from + i] * std::cos (a); s += w * x[from + i] * std::sin (a); }
        return 4 * std::sqrt (c * c + s * s) / (double) n;
    }
};

inline std::vector<float> sine (double f, double secs, float a = 0.5f, double sr = 48000.0)
{
    std::vector<float> v ((size_t) (secs * sr));
    for (size_t i = 0; i < v.size(); ++i) v[i] = a * (float) std::sin (2 * M_PI * f * (double) i / sr);
    return v;
}

// what every plugin built on MyshkinPlugin must do
template <class P> void commonChecks (int onSwitch, int stateSwitch, const char* onId, const char* stateId, const char* knobId)
{
    std::cout << "Shared: footswitches, pedals, presets, state\n";
    Rig<P> r; auto& p = r.p;
    CHECK (p.presets.names().size() >= p.spec.factory.size(), "factory presets");

    bool loadsAll = true;
    for (auto& f : p.spec.factory)
    {
        loadsAll &= p.presets.load (f.name);
        for (auto& [pid, v] : f.values)
            loadsAll &= p.params.getParameter (pid) != nullptr && std::abs (p.value (pid) - v) <= std::abs (v) * 0.01f + 0.011f;
    }
    CHECK (loadsAll, "every factory preset loads the values it names");

    p.setParameter (stateId, 0);
    p.learn (stateSwitch); r.cc (30, 127);
    CHECK (p.getMapping (stateSwitch) >= 0 && ! p.switchOn (stateSwitch), "footswitch learned");
    r.rest (1.0); r.cc (30, 0); CHECK (p.switchOn (stateSwitch), "acts at once");
    p.timerCallback(); CHECK (p.value (stateId) > 0.5f, "...and the button follows");
    p.setParameter ("fsMode", 2); r.cc (30, 127); r.cc (30, 0); p.timerCallback(); CHECK (p.value (stateId) < 0.5f, "'only while held' lets go");
    p.setParameter ("fsMode", 1); r.cc (30, 127); r.cc (30, 0); p.timerCallback(); CHECK (p.value (stateId) > 0.5f, "'press flips': one press, one flip");
    p.setParameter (stateId, 0);

    // a momentary switch on a plugin that expects latching ones: learning it notices the release
    p.setParameter ("fsMode", 0); r.rest (0.003); p.learn (stateSwitch); r.cc (32, 127); r.rest (0.2); r.cc (32, 0);
    CHECK (! p.switchOn (stateSwitch), "letting go after learning isn't a press");
    r.cc (32, 127); r.cc (32, 0); CHECK (p.switchOn (stateSwitch), "one press, one flip, even before the screen follows");
    p.timerCallback(); CHECK (p.value ("fsMode") == 1.0f && p.value (stateId) > 0.5f, "footswitch mode set to momentary by itself");
    r.rest (0.5); r.cc (32, 127); r.rest (0.2); r.cc (32, 0); p.timerCallback(); CHECK (p.value (stateId) < 0.5f, "...and the next press flips it back");
    p.setParameter ("fsMode", 2); p.learn (stateSwitch); r.cc (32, 127); r.cc (32, 0); p.timerCallback(); CHECK (p.value ("fsMode") == 2.0f, "a mode you chose yourself stays");
    p.setParameter ("fsMode", 0); p.learn (stateSwitch); r.cc (30, 127); r.rest (1.0); r.cc (30, 0); p.timerCallback(); CHECK (p.value ("fsMode") == 0.0f && p.value (stateId) > 0.5f, "a latching switch is still one");
    p.setParameter ("fsMode", 1); p.setParameter (stateId, 0);

    const int knob = p.knobTarget (knobId);
    p.learn (knob); r.cc (11, 64); r.cc (11, 127); p.timerCallback();
    CHECK (std::abs (p.params.getParameter (knobId)->getValue() - 1.0f) < 0.001f, "expression pedal moves a knob");

    p.learn (p.nextTarget()); r.cc (31, 127); const auto before = p.presets.current(); r.cc (31, 0); r.cc (31, 127); p.timerCallback();
    CHECK (p.presets.current() != before, "footswitch steps through presets");

    // Program Changes: as MIDI, and as a DAW delivers them to a VST3
    const auto all = p.presets.names();
    r.m.addEvent (MidiMessage::programChange (1, 2), 0); r.rest (0.003); p.timerCallback();
    CHECK (p.presets.current() == all[2] && p.getCurrentProgram() == 2, "Program Change 2 loads the third preset");
    p.setCurrentProgram (0); p.timerCallback(); CHECK (p.presets.current() == all[0] && p.getProgramName (0) == all[0], "a DAW's program parameter does the same");
    p.setCurrentProgram (100); p.timerCallback(); CHECK (p.presets.current() == all[0], "a number without a preset changes nothing");
    p.learn (stateSwitch); r.m.addEvent (MidiMessage::programChange (1, 1), 0); r.rest (0.003); const bool was = p.switchOn (stateSwitch);
    r.m.addEvent (MidiMessage::programChange (1, 1), 0); r.rest (0.003); p.timerCallback(); CHECK (p.presets.current() == all[0] && p.switchOn (stateSwitch) != was, "a Program Change learned as a footswitch isn't a preset");
    p.setParameter (stateId, 0); p.setParameter (mysh::nextId, 1); r.rest (0.003); p.timerCallback(); CHECK (p.presets.current() == all[1], "'Next preset' as a parameter"); p.setParameter (mysh::nextId, 0); r.rest (0.003); p.timerCallback();

    p.presets.load (p.spec.factory[1].name);
    MemoryBlock mb; p.getStateInformation (mb); P q; q.setStateInformation (mb.getData(), (int) mb.getSize()); bool same = true;
    for (int i = 0; i < p.getParameters().size(); ++i) same &= std::abs (p.getParameters()[i]->getValue() - q.getParameters()[i]->getValue()) < 0.001f;
    CHECK (same && q.getMapping (stateSwitch) == p.getMapping (stateSwitch) && q.getMapping (knob) == p.getMapping (knob), "everything saved with the project");

    {
        double worst = 0;
        for (auto& f : p.spec.factory)
        {
            Rig<P> c; c.p.presets.load (f.name); const auto x = pluck (45, 5.0); c.play (x); const auto t = Time::getMillisecondCounterHiRes(); c.play (x);
            worst = std::max (worst, (Time::getMillisecondCounterHiRes() - t) / 50.0);
        }
        std::cout << "  info CPU, heaviest preset: " << worst << "% of one core\n";
    }
    Rig<P> off; off.set (onId, 0); off.rest (0.3); const size_t from = off.L.size(); const auto x = sine (330, 0.5); off.play (x); float diff = 0;
    for (size_t i = 0; i < x.size(); ++i) diff = std::max (diff, std::abs (off.L[from + i] - x[i]));
    CHECK (diff < 0.001f && onSwitch >= 0, "switched off, the guitar passes through untouched");

    if (p.guitarKnob() != nullptr)          // GuitaRack's FX loop: the plugin's own sound, never the guitar
    {
        Steinberg::TUID id; std::memcpy (id, fxloop::interfaceId, 16); void* link = nullptr;
        for (bool on : { false, true })
        {
            Rig<P> w; w.set (onId, on); w.set ("wet", 0); w.set (p.guitarKnob(), 1);
            CHECK (w.p.queryIAudioProcessor (id, &link) == Steinberg::kResultOk && link != nullptr, "FX loop: offered to GuitaRack");
            static_cast<fxloop::IFxLoop*> (link)->setWetOnly (1); w.rest (0.5); const size_t a = w.L.size(); w.play (x); float loud = 0;
            for (size_t i = a; i < w.L.size(); ++i) loud = std::max (loud, std::abs (w.L[i]));
            CHECK (loud < 0.001f, String ("FX loop: no guitar, ") + (on ? "GUITAR up" : "switched off"));
            static_cast<fxloop::IFxLoop*> (link)->setWetOnly (0); w.rest (0.5); w.play (x); CHECK (w.amp (330, 0.3) > 0.45, "...and back without a loop");
        }
    }
}

inline void saveImage (AudioProcessorEditor& ed, const char* file)
{
    const auto img = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
    const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile (file);
    f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os);
}

inline int finish()     { std::cout << (failures ? "FAILURES " + std::to_string (failures) : std::string ("ALL PASSED")) << "\n"; return failures; }
