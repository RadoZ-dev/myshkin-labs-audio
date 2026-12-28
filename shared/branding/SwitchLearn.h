#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

// Finds out, while a footswitch is being learned, whether it's a momentary one.
//
// A latching switch sends one CC per press: 127, next time 0. A momentary one sends two: 127 when
// pressed, 0 when let go. Treating those the same makes every press count twice: on, and straight off
// again. So after a switch is learned, a 0 that follows at once is the foot coming up, not a press.
namespace mysh
{
class SwitchLearn
{
public:
    // audio thread, every block
    void advance (int numSamples)               { if (left > 0) left -= numSamples; }

    // audio thread: this message has just been learned
    void learned (const juce::MidiMessage& m, int newKey, double sampleRate)
    {
        const bool pressed = m.isController() && m.getControllerValue() >= 64;
        key = newKey;
        left = pressed ? (juce::int64) (0.7 * sampleRate) : 0;     // short: pressing a latching switch twice takes longer
    }

    // audio thread: true = the learned switch being let go for the first time; not for anybody else
    bool isRelease (const juce::MidiMessage& m, int k)
    {
        if (left <= 0 || k != key)
            return false;

        left = 0;

        if (! m.isController() || m.getControllerValue() >= 64)
            return false;

        momentary = true;
        return true;
    }

    // Any thread. True from that moment until the message thread has changed the footswitch mode.
    bool foundMomentary() const                 { return momentary.load(); }

    // message thread
    template <typename SetMode> void apply (bool isEveryMessage, SetMode&& setMode)
    {
        if (momentary.load())
        {
            if (isEveryMessage) setMode();
            momentary = false;
        }
    }

private:
    int key = -1;
    juce::int64 left = 0;
    std::atomic<bool> momentary { false };
};
} // namespace mysh
