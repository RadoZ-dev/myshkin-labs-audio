#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "FreezeEngine.h"

namespace frz
{

namespace id
{
    inline const char* mode     = "mode";
    inline const char* latchTap = "latchTap";
    inline const char* speed    = "speed";
    inline const char* gliss    = "gliss";
    inline const char* layers   = "layers";
    inline const char* decay    = "decay";
    inline const char* capture  = "capture";
    inline const char* pitch    = "pitch";
    inline const char* octDown  = "octDown";
    inline const char* octUp    = "octUp";
    inline const char* tone     = "tone";
    inline const char* drift    = "drift";
    inline const char* width    = "width";
    inline const char* texture  = "texture";
    inline const char* autoDb   = "autoDb";
    inline const char* dry      = "dry";
    inline const char* wet      = "wet";
    inline const char* fsMode   = "fsMode";

    // footswitches (not stored in presets)
    inline const char* freeze  = "freeze";
    inline const char* release = "release";
    inline const char* presetNext = "presetNext";
    inline const char* presetPrev = "presetPrev";
}

// the knobs, in screen order; MIDI CC learn works on these
inline const std::array<const char*, 15> knobIds { id::speed, id::gliss, id::layers, id::decay, id::capture, id::autoDb,
                                                   id::pitch, id::octDown, id::octUp, id::tone, id::drift, id::width,
                                                   id::texture, id::dry, id::wet };

inline bool isTrigger (const String& pid)    { return pid == id::fsMode || pid == id::freeze || pid == id::release || pid == id::presetNext || pid == id::presetPrev; }

inline AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    const int v = 1;

    auto choice = [&] (const char* pid, const String& name, StringArray items, int def)
    { layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid, v }, name, items, def)); };
    auto toggle = [&] (const char* pid, const String& name)
    { layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid, v }, name, false)); };
    auto number = [&] (const char* pid, const String& name, NormalisableRange<float> r, float def,
                       std::function<String (float, int)> text)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { pid, v }, name, r, def,
                        AudioParameterFloatAttributes().withStringFromValueFunction (std::move (text))));
    };

    auto secs = [] (float x, int) { return x < 1.0f ? String (roundToInt (x * 1000.0f)) + " ms" : String (x, 2) + " s"; };
    auto pct  = [] (float x, int) { return String (roundToInt (x * 100.0f)) + "%"; };

    choice (id::mode, "Mode", { "Latch", "Momentary", "Auto" }, modeLatch);
    choice (id::latchTap, "Latch: tap again", { "New freeze", "Release" }, tapNew);
    number (id::speed, "Speed (fade)", { 0.005f, 8.0f, 0.001f, 0.3f }, 0.3f, secs);
    number (id::gliss, "Gliss", { 0.0f, 4.0f, 0.001f, 0.5f }, 0.0f,
            [] (float x, int) { return x < 0.005f ? String ("off") : (x < 1.0f ? String (roundToInt (x * 1000.0f)) + " ms" : String (x, 2) + " s"); });
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { id::layers, v }, "Layers", 1, maxLayers, 1));
    number (id::decay, "Decay", { 0.5f, 60.0f, 0.01f, 0.4f }, 60.0f,
            [] (float x, int) { return x >= 59.9f ? String (CharPointer_UTF8 ("\xe2\x88\x9e")) : String (x, 1) + " s"; });
    number (id::capture, "Capture", { 20.0f, 300.0f, 1.0f, 0.6f }, 50.0f, [] (float x, int) { return String (roundToInt (x)) + " ms"; });
    number (id::pitch, "Pitch", { -24.0f, 24.0f, 0.01f }, 0.0f,
            [] (float x, int) { return (x > 0.005f ? "+" : "") + String (x, std::abs (x - std::round (x)) < 0.01f ? 0 : 2) + " st"; });
    number (id::octDown, "Octave down", { 0.0f, 1.0f, 0.001f }, 0.0f, pct);
    number (id::octUp, "Octave up", { 0.0f, 1.0f, 0.001f }, 0.0f, pct);
    number (id::tone, "Tone", { -1.0f, 1.0f, 0.001f }, 0.0f,
            [] (float x, int) { return std::abs (x) < 0.01f ? String ("flat") : (x < 0 ? "dark " : "bright ") + String (roundToInt (std::abs (x) * 100.0f)); });
    number (id::drift, "Drift", { 0.0f, 1.0f, 0.001f }, 0.25f, pct);
    number (id::width, "Width", { 0.0f, 1.0f, 0.001f }, 0.5f, pct);
    number (id::texture, "Texture", { 0.0f, 1.0f, 0.001f }, 0.6f, pct);
    number (id::autoDb, "Auto sensitivity", { -60.0f, -10.0f, 0.1f }, -40.0f, [] (float x, int) { return String (x, 0) + " dB"; });
    number (id::dry, "Dry", { 0.0f, 1.5f, 0.001f }, 1.0f, pct);
    number (id::wet, "Wet", { 0.0f, 2.0f, 0.001f }, 1.0f, pct);
    choice (id::fsMode, "Footswitch mode", { "Every change (toggle switches)", "Press only (momentary switches)" }, 0);

    toggle (id::freeze, "FREEZE (footswitch)");
    toggle (id::release, "RELEASE (footswitch)");
    for (auto [pid, name] : { std::pair (id::presetNext, "Next preset"), std::pair (id::presetPrev, "Previous preset") })
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid, v }, name, false));

    return layout;
}

} // namespace frz
