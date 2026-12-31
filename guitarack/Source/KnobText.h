#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>

// Reads and writes knob values as the plugin's own text, for the faders of the step sequencers.
namespace rack
{
using namespace juce;

// "220 Hz", "1.25 kHz", "1,250 Hz" -> Hz, or 0 if the text isn't a frequency
float hertzIn (const String& text);

// "A3", "c#4", "Bb2" -> MIDI note (A4 = 69 = 440 Hz)
std::optional<int> noteIn (const String& text);

inline float noteHz (int note)      { return 440.0f * std::exp2 ((float) (note - 69) / 12.0f); }
inline int   noteAt (float hz)      { return roundToInt (69.0f + 12.0f * std::log2 (jmax (0.01f, hz) / 440.0f)); }

// Finds the position (0..1) of a knob for a value. Plugins only have to be able to say what a position
// means, not the other way round. Remembers what it saw, so make a new one if the plugin may have changed.
class KnobFinder
{
public:
    std::optional<float> find (AudioProcessorParameter&, const String& typed, const String& shownNow);
    std::optional<float> findHertz (AudioProcessorParameter&, float hz);

private:
    static std::optional<double> amount (const String& text);       // in Hz, seconds or as written
    static String textAt (AudioProcessorParameter&, float position);
    std::optional<float> findAmount (AudioProcessorParameter&, double wanted, const String& asText);

    static constexpr int points = 256;
    std::vector<std::optional<double>> seen;
    std::map<int, std::optional<float>> notes;
};
} // namespace rack
