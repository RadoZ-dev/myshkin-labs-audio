#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

// Netochka: eight tuned strings (or tubes, or metal bars) standing next to your amp. Nobody plucks
// them: they start to sing by themselves whenever your guitar plays something they know.
namespace net
{
using namespace juce;

inline constexpr int numVoices = 8;

enum Tuning { tunOvertones = 0, tunThirds, tunFifths, tunChromatic, tunMajor, tunMinor, tunSus, tunMaj7, tunMin7, tunOpen, tunPlayed, numTunings };
enum Model  { modString = 0, modTube, modBar };

struct Settings
{
    int   tuningA = tunFifths, tuningB = tunMajor;
    float morph = 0.0f;                 // 0 = A, 1 = B; every string glides
    float root = 40.0f;                 // MIDI note of the lowest string
    float fine = 0.0f;                  // cents
    int   model = modString;
    float decay = 4.0f;                 // seconds
    float bright = 0.6f;
    float drift = 0.15f;                // slow detuning, never the same
    float spread = 0.7f;
    float drive = 0.0f;                 // into the strings
    float dry = 1.0f, wet = 0.7f;
    bool  on = true, hold = false;
    bool  wetOnly = false;      // in an FX loop: leave the guitar out
};

class Engine
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (AudioBuffer<float>& io, int numIn, const Settings&);

    void strum()                        { strumWanted = true; }     // audio thread
    void noteOn (int note);                                         // audio thread: "Played notes"
    void noteOff (int note);

    static float semitone (int tuning, int voice);

    std::array<std::atomic<float>, numVoices> uiLevel {}, uiNote {};

private:
    struct Voice
    {
        std::vector<float> line;
        double delay = 100.0;
        float note = 0.0f, lp = 0.0f, a = 1.0f, fb = 0.0f, inGain = 0.0f, sign = 1.0f;
        float dcX = 0, dcY = 0, gl = 0.7f, gr = 0.7f, peak = 0;
        std::array<std::array<double, 2>, 4> bar {};     // double: low notes at high sample rates need it
        std::array<double, 4> c1 {}, c2 {}, b {};
        int burst = 0, burstWait = 0;
        float driftTo = 0, driftNow = 0;
        int driftLeft = 0;
        bool tuned = false;
    };

    void update (Voice&, int index, const Settings&);
    float targetNote (int index, const Settings&) const;
    float played (int index) const;

    double sr = 48000.0;
    int mask = 0, w = 0, tick = 0, lastModel = -1;
    std::array<Voice, numVoices> voices;
    std::array<int, numVoices> chord {};
    int chordSize = 0, held = 0;
    bool strumWanted = false;
    float hpX = 0, hpY = 0, inGate = 1.0f, wetGain = 0.0f, dryGain = 1.0f, limiter = 1.0f, modelFade = 1.0f;
    Random rng { 3 };
};
} // namespace net
