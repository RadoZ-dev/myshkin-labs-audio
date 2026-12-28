#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "LooperEngine.h"

namespace looper
{

// Parameter IDs. Everything is a plugin parameter, so Ableton (MIDI Map) or GuitaRack
// (MIDI learn on a parameter) can put any of it on a footswitch or pedal.
namespace id
{
    inline String track (int k, const char* name)  { return "t" + String (k + 1) + "_" + name; }

    inline const char* playMode   = "playMode";
    inline const char* switchMode = "switchMode";
    inline const char* sync       = "sync";
    inline const char* dry        = "dry";
    inline const char* autoRec    = "autoRec";
    inline const char* autoRecDb  = "autoRecDb";
    inline const char* fade       = "fade";
    inline const char* bpm        = "bpm";
    inline const char* loopsLevel = "loopsLevel";
    inline const char* fsMode     = "fsMode";
    inline const char* tempoSrc   = "tempoSrc";
    inline const char* holdClear  = "holdClear";
    inline const char* holdTime   = "holdTime";

    // footswitch triggers (not stored in presets)
    inline const char* allStartStop = "allStartStop";
    inline const char* presetNext   = "presetNext";
    inline const char* presetPrev   = "presetPrev";
    inline const char* trigRecPlay  = "recplay";
    inline const char* trigStop     = "stop";
    inline const char* trigClear    = "clear";
    inline const char* trigUndo     = "undo";
}

inline bool isTrigger (const String& pid)
{
    return pid == id::fsMode         // it belongs to your pedalboard, not to the sound
        || pid == id::allStartStop || pid == id::presetNext || pid == id::presetPrev
        || pid.endsWith ("_recplay") || pid.endsWith ("_stop") || pid.endsWith ("_clear") || pid.endsWith ("_undo");
}

inline AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    int v = 1;

    auto choice = [&] (const String& pid, const String& name, StringArray items, int def)
    { layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid, v }, name, items, def)); };
    auto toggle = [&] (const String& pid, const String& name, bool def)
    { layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid, v }, name, def)); };
    auto number = [&] (const String& pid, const String& name, NormalisableRange<float> r, float def, const String& suffix)
    { layout.add (std::make_unique<AudioParameterFloat> (ParameterID { pid, v }, name, r, def, AudioParameterFloatAttributes().withLabel (suffix))); };

    choice (id::playMode,   "Play mode", { "Parallel", "Serial", "Chain" }, modeParallel);
    choice (id::switchMode, "Serial switch", { "Immediately", "At loop end" }, switchLoopEnd);
    toggle (id::sync,       "Loop sync", true);
    toggle (id::dry,        "Dry through", true);
    toggle (id::autoRec,    "Auto record", false);
    number (id::autoRecDb,  "Auto record threshold", { -60.0f, -10.0f, 0.5f }, -36.0f, "dB");
    number (id::fade,       "Fade time", { 0.05f, 8.0f, 0.01f, 0.5f }, 1.0f, "s");
    number (id::bpm,        "Tempo (no loop yet)", { 40.0f, 240.0f, 0.1f }, 100.0f, "BPM");
    number (id::loopsLevel, "Loops level", { 0.0f, 1.5f, 0.01f }, 1.0f, "");
    toggle (id::holdClear,  "Hold STOP to clear", true);
    number (id::holdTime,   "Hold time", { 0.4f, 3.0f, 0.05f }, 1.5f, "s");
    choice (id::tempoSrc,   "Tempo", { "Auto: DAW, or first loop", "First loop always sets it" }, 0);
    choice (id::fsMode,     "Footswitch mode", { "Every change (toggle switches)", "Press only (momentary switches)" }, 0);

    for (int k = 0; k < numTracks; ++k)
    {
        const String n = "Loop " + String (k + 1) + " ";
        choice (id::track (k, "input"),     n + "input", { "In 1", "In 2", "In 1+2", "Stereo", "Sidechain" }, inFirst);
        number (id::track (k, "level"),     n + "level", { 0.0f, 2.0f, 0.01f }, 1.0f, "");
        number (id::track (k, "pan"),       n + "pan", { -1.0f, 1.0f, 0.01f }, 0.0f, "");
        toggle (id::track (k, "reverse"),   n + "reverse", false);
        toggle (id::track (k, "oneShot"),   n + "one-shot", false);
        choice (id::track (k, "measure"),   n + "length", { "Auto", "Free", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars" }, measAuto);
        choice (id::track (k, "recAction"), n + "after rec", { "Rec > Play", "Rec > Dub" }, recToPlay);
        choice (id::track (k, "startMode"), n + "start", { "Immediate", "Fade in" }, startImmediate);
        choice (id::track (k, "stopMode"),  n + "stop", { "Immediate", "At loop end", "Fade out" }, stopImmediate);
        toggle (id::track (k, "quantize"),  n + "quantize", true);
        layout.add (std::make_unique<AudioParameterInt> (ParameterID { id::track (k, "repeats"), v }, n + "chain repeats", 1, 16, 2));

        toggle (id::track (k, id::trigRecPlay), n + "REC/PLAY (footswitch)", false);
        toggle (id::track (k, id::trigStop),    n + "STOP (footswitch)", false);
        toggle (id::track (k, id::trigClear),   n + "CLEAR (footswitch)", false);
        toggle (id::track (k, id::trigUndo),    n + "UNDO/REDO (footswitch)", false);
    }

    toggle (id::allStartStop, "ALL START/STOP (footswitch)", false);
    toggle (id::presetNext,   "Next preset (footswitch)", false);
    toggle (id::presetPrev,   "Previous preset (footswitch)", false);
    return layout;
}

} // namespace looper
