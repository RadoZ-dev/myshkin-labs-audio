#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#define private public
#include "PluginProcessor.h"
#include "PluginEditor.h"
#undef private
using namespace juce; using namespace frz;
static int failures = 0;
#define CHECK(c, m) do { if (c) std::cout << "  ok   " << m << "\n"; else { std::cout << "  FAIL " << m << "\n"; ++failures; } } while (0)
constexpr double SR = 48000; constexpr int BS = 256;
int main() {
  ScopedJuceInitialiser_GUI gui;
  WhiteNightsProcessor p; p.setPlayConfigDetails (2, 2, SR, BS); p.prepareToPlay (SR, BS);
  AudioBuffer<float> b (2, BS); MidiBuffer m; int64 t = 0;
  double base = 196;
  auto block = [&] (bool sound) { for (int i=0;i<BS;++i){ float v = sound ? 0.25f*(float)(std::sin(2*M_PI*base*t/SR)+0.5*std::sin(2*M_PI*base*1.5*t/SR)+0.3*std::sin(2*M_PI*base*2*t/SR)+0.2*std::sin(2*M_PI*base*3*t/SR)+0.12*std::sin(2*M_PI*base*4*t/SR)+0.08*std::sin(2*M_PI*base*5*t/SR)+0.05*std::sin(2*M_PI*base*6.02*t/SR)) : 0.0f; ++t; b.setSample(0,i,v); b.setSample(1,i,v);} p.processBlock (b, m); m.clear(); };
  auto secs = [&] (double s, bool sound) { for (int i=0;i<(int)(s*SR/BS);++i) block (sound); };
  auto setP = [&] (const char* pid, float v) { auto* q = p.params.getParameter (pid); q->setValueNotifyingHost (q->convertTo0to1 (v)); };

  std::cout << "Footswitch parameters\n";
  secs (0.3, true);
  p.params.getParameter (id::freeze)->setValueNotifyingHost (1.0f); secs (0.2, true);
  CHECK (p.engine.frozen.load(), "FREEZE parameter freezes (latch)");
  p.params.getParameter (id::release)->setValueNotifyingHost (1.0f); secs (0.5, false);
  CHECK (! p.engine.frozen.load(), "RELEASE parameter releases");
  setP (id::mode, modeMomentary); secs (0.1, true);
  p.params.getParameter (id::freeze)->setValueNotifyingHost (0.0f); block (true);
  CHECK (! p.engine.frozen.load(), "momentary: switch up = not frozen");
  p.params.getParameter (id::freeze)->setValueNotifyingHost (1.0f); secs (0.2, true);
  CHECK (p.engine.frozen.load() && p.engine.held.load(), "momentary: switch down = frozen");
  p.params.getParameter (id::freeze)->setValueNotifyingHost (0.0f); secs (0.6, false);
  CHECK (! p.engine.frozen.load(), "momentary: switch up = released");
  setP (id::mode, modeLatch);

  std::cout << "MIDI learn\n";
  p.learn (WhiteNightsProcessor::actFreeze); m.addEvent (MidiMessage::controllerEvent (1, 30, 127), 0); block (true);
  CHECK (p.getMapping (0) >= 0, "FREEZE learned CC 30");
  secs (1.0, true);
  m.addEvent (MidiMessage::controllerEvent (1, 30, 0), 0); secs (0.2, true);
  CHECK (p.engine.frozen.load(), "CC 30 freezes");
  { auto* rel = p.params.getParameter (id::release); rel->setValueNotifyingHost (rel->getValue() > 0.5f ? 0.0f : 1.0f); secs (1.5, true); CHECK (! p.engine.frozen.load(), "released"); }
  p.learn (WhiteNightsProcessor::actFreeze);
  for (int i = 0; i < 2; ++i) { m.addEvent (MidiMessage::controllerEvent (1, 30, 127), 0); secs (0.2, true); m.addEvent (MidiMessage::controllerEvent (1, 30, 0), 0); secs (0.2, true); p.timerCallback();
    CHECK (p.params.getRawParameterValue (id::fsMode)->load() == 1.0f && p.engine.frozen.load() == (i == 1), (i == 0 ? "momentary switch recognised while learning" : "one press, one freeze")); }
  { WhiteNightsProcessor f; f.setPlayConfigDetails (2, 2, SR, BS); f.prepareToPlay (SR, BS);
    auto level = [&] { AudioBuffer<float> x (2, BS); MidiBuffer none; for (int k = 0; k < 40; ++k) { for (int c = 0; c < 2; ++c) FloatVectorOperations::fill (x.getWritePointer (c), 0.5f, BS); f.processBlock (x, none); } return x.getMagnitude (0, BS); };
    const float dry = level(); f.fxLoop.setWetOnly (1); const float wet = level(); f.fxLoop.setWetOnly (0); CHECK (dry > 0.4f && wet < 0.01f, "FX loop: no guitar"); }
  p.learn (WhiteNightsProcessor::knobBase + 6); m.addEvent (MidiMessage::controllerEvent (1, 11, 64), 0); block (false);
  CHECK (p.getMapping (WhiteNightsProcessor::knobBase + 6) >= 0, "PITCH knob learned CC 11 (expression pedal)");
  m.addEvent (MidiMessage::controllerEvent (1, 11, 127), 0); block (false); p.timerCallback();
  CHECK (std::abs (p.params.getRawParameterValue (id::pitch)->load() - 24.0f) < 0.01f, "pedal toe down = +24 st");
  m.addEvent (MidiMessage::controllerEvent (1, 11, 0), 0); block (false); p.timerCallback();
  CHECK (std::abs (p.params.getRawParameterValue (id::pitch)->load() + 24.0f) < 0.01f, "pedal heel down = -24 st");
  setP (id::pitch, 0);

  std::cout << "Presets and state\n";
  CHECK (p.presets.names().size() >= 7, "factory presets (" + std::to_string (p.presets.names().size()) + ")");
  setP (id::layers, 3); setP (id::gliss, 1.2f);
  CHECK (p.presets.save ("zz test"), "save");
  setP (id::layers, 1); setP (id::gliss, 0);
  CHECK (p.presets.load ("zz test") && p.params.getRawParameterValue (id::layers)->load() == 3.0f
         && std::abs (p.params.getRawParameterValue (id::gliss)->load() - 1.2f) < 0.01f, "load restores layers + gliss");
  CHECK (p.engine.frozen.load(), "loading a preset doesn't kill the freeze");
  p.presets.remove ("zz test");
  MemoryBlock mb; p.getStateInformation (mb);
  WhiteNightsProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
  CHECK (q.getMapping (0) == p.getMapping (0) && q.getMapping (WhiteNightsProcessor::knobBase + 6) >= 0, "MIDI maps saved with the project");

  std::cout << "Screenshot\n";
  p.presets.load ("05 Octave choir"); setP (id::layers, 3);
  p.engine.post (cmdRelease); secs (1.0, false);
  for (int i = 0; i < 3; ++i) { secs (0.3, true); p.engine.post (cmdFreeze); secs (0.15, true); base *= 1.26; } secs (0.6, false);
  std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
  auto* we = dynamic_cast<WhiteNightsEditor*> (ed.get());
  for (int i = 0; i < 3; ++i) { secs (0.05, false); we->timerCallback(); }
  auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
  File::getSpecialLocation (File::tempDirectory).getChildFile ("whitenights.png").deleteFile(); FileOutputStream os (File::getSpecialLocation (File::tempDirectory).getChildFile ("whitenights.png")); PNGImageFormat().writeImageToStream (img, os);
  std::cout << (failures ? "FAILURES " + std::to_string (failures) : std::string ("ALL PASSED")) << "\n";
  return failures;
}
