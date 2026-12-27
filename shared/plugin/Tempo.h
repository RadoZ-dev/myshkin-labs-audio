#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// Tempo for the rhythmic plugins: the host's clock when it has one, or your own tempo and taps.
namespace mysh
{
struct Clock
{
    double bpm = 120.0;
    double beat = -1.0;         // song position in quarter notes, or < 0 when nothing is playing
    bool fromHost = false;

    static Clock read (juce::AudioPlayHead* ph, bool useHost, double ownBpm)
    {
        Clock c;
        c.bpm = ownBpm;

        if (useHost && ph != nullptr)
            if (const auto pos = ph->getPosition())
                if (const auto b = pos->getBpm(); b.hasValue() && *b > 0.0)
                {
                    c.bpm = *b;
                    c.fromHost = true;

                    if (const auto q = pos->getPpqPosition(); q.hasValue() && pos->getIsPlaying() && *q >= 0.0)
                        c.beat = *q;
                }

        return c;
    }
};

// Averages the last few taps. Times in seconds; returns the average gap, or 0 if there isn't one yet.
class Taps
{
public:
    explicit Taps (double shortest, double longest) : lo (shortest), hi (longest) {}

    double tap (double now)
    {
        const double gap = last >= 0.0 ? now - last : 1.0e9;

        if (gap < lo)                               // switch bounce
            return 0.0;

        last = now;

        if (gap > hi) { sum = 0.0; count = 0; return 0.0; }
        if (count >= 4) { sum *= 0.75; count = 3; }

        sum += gap;
        return sum / ++count;
    }

private:
    double lo, hi, last = -1.0, sum = 0.0;
    int count = 0;
};
} // namespace mysh
