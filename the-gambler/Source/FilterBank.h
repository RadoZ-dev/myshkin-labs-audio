#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

// The Gambler: eight resonant filters in a row, and a dealer who decides which of them open on each
// step. Every filter has its own envelope, so a held chord turns into a moving pattern.
namespace gmb
{
using namespace juce;

inline constexpr int numBands = 8, maxSteps = 16;

enum PatternId { patPoly = 14, patRoulette = 15, numPatterns = 16 };
extern const char* const patternNames[numPatterns];

struct Settings
{
    int   bank = 0;                     // 0 guitar, 1 bass, 2 voice
    int   pattern = 0;
    int   seed = 1;                     // for Roulette
    float beatsPerStep = 0.5f;
    float swing = 0.0f;                 // 0..1 (1 = triplet feel)
    float luck = 0.0f;                  // chance that a step is dealt differently
    float shape = 0.0f;                 // 0 = plucked, 1 = swells into the next step
    float decay = 0.6f;                 // in steps
    float resonance = 0.4f;
    float shift = 0.0f;                 // semitones, all filters
    float lfoRate = 0.2f, lfoDepth = 0.0f;
    float drive = 0.0f, spread = 0.5f, mix = 1.0f, output = 1.0f;
    std::array<float, numBands> level { 1, 1, 1, 1, 1, 1, 1, 1 };
    bool  on = true, deal = true;       // deal off: all filters stay open (a fixed filter bank)
};

// which filters open on step k (bit 0 = lowest)
int maskFor (int pattern, int seed, int64 k);
int lengthOf (int pattern);
float frequencyOf (int bank, int band);

class Engine
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (AudioBuffer<float>& io, int numIn, const Settings&, double bpm, double beat);

    std::array<std::atomic<float>, numBands> uiEnv {};
    std::atomic<int> uiStep { 0 };

private:
    struct Svf { float a = 0, b = 0; };
    void update (const Settings&);
    void deal (const Settings&, int64 step, double stepSamples);

    double sr = 48000.0, ownBeat = 0.0, lfoPhase = 0.0;
    std::array<std::array<Svf, 2>, numBands> filt {};
    std::array<float, numBands> g {}, a1 {}, k {}, env {}, gainL {}, gainR {};
    std::array<int, numBands> rise {};
    std::array<float, numBands> riseStep {};
    float fall = 0.0f, openMix = 0.0f, wetMix = 0.0f, outGain = 1.0f, driveNow = 1.0f, makeup = 1.0f;
    int64 lastStep = -1;
    int tick = 0;
    bool rolling = false;
    Random rng { 20 };
};
} // namespace gmb
