#pragma once
#include "Tape.h"

// Thumbelina: one tape machine. Speed and pitch go together, it can take its time to start and stop,
// and it never clicks: every jump on the tape is smoothed over without moving anything in time.
namespace thm
{
enum class AtEnd { loop = 0, stop, next };

struct Settings
{
    float semitones = 0.0f;         // tape speed: +12 = twice as fast
    float spin = 0.0f;              // seconds from standing still to full speed
    float start = 0.0f, end = 1.0f; // of the whole tape
    float wow = 0.0f, hiss = 0.0f;
    float dry = 1.0f, wet = 1.0f;
    AtEnd atEnd = AtEnd::loop;
    bool  on = true, play = false, held = false, reverse = false;
    bool  wetOnly = false;          // in an FX loop: leave the input out
};

class Player
{
public:
    Player();
    void prepare (double sampleRate);
    void process (AudioBuffer<float>& io, int numIn, const Settings&);
    void restart()                                  { restartWanted = true; }       // any thread
    void seek (float where)                         { seekTo = where; }             // 0 .. 1 of the whole tape

    // ---- message thread: swap the tape. It's heard from its start point, if the machine is running ----
    void holdRegion()                               { regionHeld = true; }          // before you set start and end for the next one
    void insert (std::shared_ptr<const Tape>);
    void clean();                                   // frees the last one; call it now and then

    // ---- answers, cleared by whoever reads them ----
    std::atomic<bool> stopped { false };            // reached the end in AtEnd::stop
    std::atomic<bool> wantsNext { false };          // ...or in AtEnd::next

    // for the screen
    std::atomic<float> uiPosition { 0.0f }, uiSpeed { 0.0f }, uiLevel { 0.0f };

private:
    static constexpr int taps = 32, phases = 256, bands = 6;
    void read (double pos, double rate, float& l, float& r) const;
    void jumpTo (double pos)                        { position = pos; jumped = true; }

    double sr = 48000.0;
    std::vector<float> kernels;                     // bands x (phases + 1) x taps

    SpinLock handover;                              // guards incoming, retired and fresh
    std::shared_ptr<const Tape> incoming, retired;
    bool fresh = false;
    std::shared_ptr<const Tape> tape;               // audio thread's own

    std::atomic<bool> restartWanted { false }, regionHeld { false };
    std::atomic<float> seekTo { -1.0f };
    float startAt = 0.0f, endAt = 1.0f;
    double position = 0.0;
    float motor = 0.0f;                             // -1 = full speed backwards .. 1 = full speed
    float speed = 1.0f, wetGain = 1.0f, dryGain = 1.0f, runGain = 0.0f;
    bool finished = false, wasPlaying = false, wasHeld = false, jumped = false, first = true;
    float last[2] {}, step[2] {}, stepCoeff = 0.99f;    // what's left of a jump, dying away
    double wowPhase = 0.0, flutterPhase = 0.0;
    float drift = 0.0f, driftTo = 0.0f, hissLp[2] {};
    int driftCount = 0;
    Random rng { 11 };
};
} // namespace thm
