#pragma once
#include <juce_core/juce_core.h>
#include <cmath>
#include <vector>

// A plucked string (Karplus-Strong) for tests, so no recordings are needed.
inline std::vector<float> pluck (double midiNote, double seconds, float level = 0.4f, double sr = 48000.0, int seed = 1)
{
    const double period = sr / (440.0 * std::pow (2.0, (midiNote - 69.0) / 12.0)) - 0.5;    // the averaging filter adds half a sample
    const int len = (int) period;
    const float frac = (float) (period - len);
    std::vector<float> line ((size_t) len + 2), out ((size_t) (seconds * sr));
    juce::Random r (seed);
    float smooth = 0.0f, peak = 1.0e-6f;
    for (auto& v : line) { smooth += 0.35f * ((r.nextFloat() * 2 - 1) - smooth); v = smooth; }
    size_t p = 0; const size_t n = line.size();
    for (auto& o : out)
    {
        const float a = line[(p + n - (size_t) len) % n], b = line[(p + n - (size_t) len - 1) % n];
        const float y = a + frac * (b - a);
        static thread_local float last = 0.0f;
        if (&o == &out[0]) last = 0.0f;
        const float v = 0.998f * 0.5f * (y + last);
        last = y;
        line[p] = v; p = (p + 1) % n;
        o = v; peak = std::max (peak, std::abs (v));
    }
    for (auto& o : out) o *= level / peak;
    return out;
}
