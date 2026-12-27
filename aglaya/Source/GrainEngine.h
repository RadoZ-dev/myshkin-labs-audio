#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

// Aglaya: a micro-loop and grain engine that keeps the last ~20 seconds of your playing and
// digs pieces of it up again, in time.
//
// Everything you hear is made of "grains": short pieces of the buffer, each with its own place,
// length, speed and position in the stereo field. A mode is only a way of deciding which grain comes next.
// Pick attacks mark where notes begin, so grains start on notes and not in the middle of them.
namespace aglaya
{
using namespace juce;

enum Mode : int
{
    modeOrbit = 0, modeSlide, modeTunnel,       // micro-loops
    modeHaze, modeStrum, modeArp,               // grains
    modeShuffle, modeStutter, modeInterrupt,    // glitch
    numModes
};

struct Settings
{
    int   mode = modeOrbit;
    int   variation = 0;            // 0..3
    float beatsPerStep = 0.5f;      // step length in quarter notes
    float activity = 0.5f;          // how much happens
    float size = 1.0f;              // grain length, 1 = one step
    float repeats = 0.5f;           // how long things go on
    float shape = 0.4f;             // 0 = soft swells, 1 = hard cuts
    float pitch = 0.0f;             // semitones, all grains
    float reverse = 0.0f;           // chance of playing backwards
    float drift = 0.2f;             // small random detune
    float spread = 0.7f;
    float tone = 9000.0f;
    float dry = 1.0f, wet = 0.8f;
    bool  on = true, hold = false;
};

struct GrainView { float age = 0, speed = 1, level = 0, pan = 0; int id = 0; };     // age: seconds behind "now"

class Engine
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();

    // beat: song position in quarter notes, or < 0 to run on our own clock
    void process (AudioBuffer<float>& io, int numInputChannels, const Settings&, double bpm, double beat);

    static constexpr int maxGrains = 64;
    struct Snapshot { std::array<GrainView, maxGrains> grains; int count = 0; float wet = 0, in = 0; int onsets = 0; float beat = 0; };
    bool readSnapshot (Snapshot&) const;
    double bufferSeconds() const                { return size / sr; }

private:
    struct Grain
    {
        bool active = false;
        double pos = 0;             // absolute position in the recording
        double rate = 1, rateMul = 1;
        int wait = 0, age = 0, len = 0, fade = 1;
        float gl = 0, gr = 0;
        int id = 0;
    };

    struct Loop
    {
        bool active = false;
        double start = 0, len = 0;
        float speed = 1, glide = 0, gain = 1, keep = 1, pan = 0;
        bool flip = false;          // glide turns round on every pass
        int  passes = 0;
        double next = 0;            // clock time of the next pass
        double overlap = 1;         // 1 = end to end, 0.5 = passes overlap by half
        int id = 0;
    };

    void tick (const Settings&, double stepSamples);
    void step (int64 index, int wait, const Settings&, double S);
    void newNote (const Settings&, double S);
    void grain (double start, double len, float speed, float glideSemis, float gain, float pan, int wait, const Settings&, int id = 0, float shape = -1.0f);
    void addLoop (double start, double len, float speed, float glide, float gain, float pan, const Settings&, double overlap = 1.0);
    void clearLoops (double fadeSeconds);
    float randomPan (const Settings& s)         { return (rng.nextFloat() * 2.0f - 1.0f) * s.spread; }
    float read (int ch, double pos) const;
    double note (int back) const                { return notes[(size_t) ((noteCount - 1 - back + 64 * 8) % 8)]; }

    double sr = 48000.0;
    int size = 0, mask = 0;
    std::vector<float> buf[2];
    int64 w = 0;                    // samples recorded so far (stands still in HOLD)
    int64 clock = 0;                // samples played so far

    std::array<Grain, maxGrains> grains;
    std::array<Loop, 8> loops;
    std::array<double, 8> notes {};
    int noteCount = 0, stepsSinceNote = 1 << 20, loopTurn = 0, nextId = 1;
    double pendingNote = -1.0;

    // attacks
    static constexpr int tickSize = 32, histLen = 64;
    std::array<float, histLen> hist {};
    int histPos = 0, tickCount = 0;
    float env = 0, envRel = 0;
    int64 lastAttack = -1000000;

    double beatPos = 0.0;           // running position, quarter notes
    int64 lastStep = -1;
    double hazeDebt = 0.0;
    std::array<int, 8> order { 0, 1, 2, 3, 4, 5, 6, 7 };
    double phraseStart = 0.0;
    float duck = 1.0f, duckTarget = 1.0f;
    int64 duckUntil = 0;
    int duckWait = 0;
    float lp[2][2] {}, fbL = 0, fbR = 0, gIn = 1, dryS = 1, wetS = 0.8f, dcX[2] {}, dcY[2] {};
    bool rolling = false;
    int lastMode = -1;
    Random rng;

    mutable SpinLock snapLock;
    Snapshot snap;
    float wetPeak = 0, inPeak = 0;
};

} // namespace aglaya
