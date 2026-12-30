#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <vector>

// Brothers: one tape running through two machines. The first records, the second plays what the first
// recorded a few seconds ago, and sends it back to be recorded again, a little more worn every time.
namespace brt
{
using namespace juce;

struct Settings
{
    float seconds = 4.0f;           // distance between the machines
    float regen = 0.75f;            // how much is recorded again
    float wear = 0.35f;             // what every pass loses: highs, lows, edges
    float wow = 0.2f;               // uneven speed
    float hiss = 0.1f;
    float split = 0.0f;             // right side's tape is longer: the sides drift apart
    float cross = 0.0f;             // each pass moves to the other side
    float dry = 1.0f, wet = 0.9f;
    bool  on = true, record = true, hold = false, half = false;
    bool  wetOnly = false;      // in an FX loop: leave the guitar out
};

class Engine
{
public:
    static constexpr double maxSeconds = 16.0;

    void prepare (double sampleRate);
    void process (AudioBuffer<float>& io, int numIn, const Settings&);
    void erase()                            { eraseWanted = true; }

    // for the screen: tape level at `where` (0 = record head, 1 = play head)
    static constexpr int columns = 160;
    std::array<std::atomic<float>, columns> uiTape {};
    std::atomic<float> uiSpeed { 1.0f }, uiSeconds { 4.0f }, uiWet { 0.0f };

private:
    struct Side
    {
        std::vector<float> tape;
        double delay = 0.0;
        float lp = 0, lp2 = 0, hp = 0, hpIn = 0, flutter = 0;
        double wowPhase = 0.0, wowPhase2 = 0.0;
        float bend = 0.0f;
    };

    float read (const Side&, double delay) const;

    double sr = 48000.0;
    int mask = 0;
    int64 w = 0, blankBefore = 0;           // nothing older than this can be heard
    Side sides[2];
    std::atomic<bool> eraseWanted { false };
    float erasing = 1.0f, recGain = 1.0f, onGain = 1.0f, wetGain = 0.9f, dryGain = 1.0f, holdMix = 0.0f, bendDepth = 0.0f, freshGain = 1.0f;
    float hissLp[2] {}, peakHold = 0.0f;
    std::vector<float> peaks;               // one per `peakStep` samples of tape
    static constexpr int peakStep = 512;
    Random rng { 7 };
};
} // namespace brt
