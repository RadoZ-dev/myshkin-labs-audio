#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "TrackEngine.h"

namespace dbl
{

namespace id
{
    inline const char* active    = "active";
    inline const char* hold      = "hold";
    inline const char* input     = "input";
    inline const char* speed     = "speed";
    inline const char* pitchMode = "pitchMode";
    inline const char* bendRange = "bendRange";
    inline const char* legato    = "legato";
    inline const char* gate      = "gate";
    inline const char* pick      = "pick";
    inline const char* velSens   = "velSens";
    inline const char* transpose = "transpose";
    inline const char* lowest    = "lowest";
    inline const char* channel   = "channel";
    inline const char* tuning    = "tuning";
    inline const char* dynamics  = "dynamics";
    inline const char* dry       = "dry";
    inline const char* preview   = "preview";
    inline const char* fsMode    = "fsMode";
    inline const char* presetNext = "presetNext";
    inline const char* presetPrev = "presetPrev";
}

// the knobs, in screen order; MIDI CC learn works on these
inline const std::array<const char*, 7> knobIds { id::gate, id::pick, id::velSens, id::transpose, id::tuning, id::dry, id::preview };

inline constexpr int bendRanges[] = { 1, 2, 3, 5, 7, 12, 24, 48 };

// live switches, and settings that belong to the rig rather than to a sound: not stored in presets
inline bool isTrigger (const String& pid)
{
    return pid == id::presetNext || pid == id::presetPrev || pid == id::active || pid == id::hold || pid == id::input || pid == id::fsMode || pid == id::channel || pid == id::tuning;
}

inline AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    const int v = 1;

    auto choice = [&] (const char* pid, const String& name, StringArray items, int def)
    { layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid, v }, name, items, def)); };
    auto toggle = [&] (const char* pid, const String& name, bool def)
    { layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid, v }, name, def)); };
    auto number = [&] (const char* pid, const String& name, NormalisableRange<float> r, float def, std::function<String (float, int)> text)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { pid, v }, name, r, def,
                        AudioParameterFloatAttributes().withStringFromValueFunction (std::move (text))));
    };
    auto whole = [&] (const char* pid, const String& name, int lo, int hi, int def, std::function<String (int, int)> text)
    {
        layout.add (std::make_unique<AudioParameterInt> (ParameterID { pid, v }, name, lo, hi, def,
                        AudioParameterIntAttributes().withStringFromValueFunction (std::move (text))));
    };
    auto pct = [] (float x, int) { return String (roundToInt (x * 100.0f)) + "%"; };

    toggle (id::active, "Tracking on", true);
    toggle (id::hold, "Hold note", false);
    choice (id::input, "Input", { "In 1", "In 2", "In 1+2" }, inLeft);
    choice (id::speed, "Tracking", { "Fast", "Normal", "Safe" }, speedFast);
    choice (id::pitchMode, "Pitch", { "Bends", "Notes only" }, pitchBend);

    StringArray ranges;
    for (int r : bendRanges)
        ranges.add (String (r) + " st");
    choice (id::bendRange, "Bend range", ranges, 1);

    toggle (id::legato, "Legato", true);
    number (id::gate, "Gate", { -70.0f, -15.0f, 0.5f }, -45.0f, [] (float x, int) { return String (roundToInt (x)) + " dB"; });
    number (id::pick, "Pick sensitivity", { 0.0f, 1.0f, 0.01f }, 0.5f, pct);
    number (id::velSens, "Velocity", { 0.0f, 1.0f, 0.01f }, 0.7f, [] (float x, int) { return x < 0.005f ? String ("fixed") : String (roundToInt (x * 100.0f)) + "%"; });
    whole (id::transpose, "Transpose", -24, 24, 0, [] (int x, int) { return (x > 0 ? "+" : "") + String (x) + " st"; });
    whole (id::lowest, "Lowest note", 28, 52, 38, [] (int x, int) { return MidiMessage::getMidiNoteName (x, true, true, 4); });
    whole (id::channel, "MIDI channel", 1, 16, 1, [] (int x, int) { return String (x); });
    number (id::tuning, "Tuning", { 425.0f, 455.0f, 0.5f }, 440.0f, [] (float x, int) { return "A=" + (std::abs (x - std::round (x)) < 0.01f ? String (roundToInt (x)) : String (x, 1)); });
    choice (id::dynamics, "Send level as", { "Off", "Expression (CC 11)", "Mod wheel (CC 1)", "Brightness (CC 74)", "Aftertouch" }, dynOff);
    number (id::dry, "Guitar", { 0.0f, 1.5f, 0.01f }, 1.0f, pct);
    number (id::preview, "Test synth", { 0.0f, 1.0f, 0.01f }, 0.0f, [] (float x, int) { return x < 0.005f ? String ("off") : String (roundToInt (x * 100.0f)) + "%"; });
    choice (id::fsMode, "Footswitch mode", { "Toggle switches (every message)", "Momentary: press flips", "Momentary: only while held" }, 0);
    for (auto [pid, name] : { std::pair (id::presetNext, "Next preset"), std::pair (id::presetPrev, "Previous preset") })
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid, v }, name, false));

    return layout;
}

} // namespace dbl
