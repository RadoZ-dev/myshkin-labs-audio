#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <complex>
#include <vector>

// Raskol ("split"): records a loop and says nothing. When you stop, the loop has been cut where your
// notes begin, into at most sixteen pieces, one for each pad. A piece sounds only while its pad is
// held, and it may come out faster, slower, an octave away or backwards.
namespace rsk
{
using namespace juce;

inline constexpr int maxSlices = 16;

struct Settings
{
    bool  on = true;
    bool  wetOnly = false;      // in an FX loop: leave the guitar out
    bool  equal = false;                // false = cut at transients
    int   slices = 16;                  // most pieces (equal: exactly this many)
    float sensitivity = 0.5f;
    bool  waitForNote = true;           // recording starts with the first note

    bool  repeat = true;                // while the pad is held: again and again, or once
    bool  rerollEveryPass = false;
    float glitch = 0.5f;                // how often something happens
    float fast = 0.5f, slow = 0.3f, octave = 0.5f, reverse = 0.5f;     // how likely each kind is
    int   maxTimes = 8;                 // fastest / slowest: 2..16 times
    bool  glitchLoop = false;           // glitches also when the whole loop plays

    float pitch = 0.0f;                 // semitones, everything
    float spread = 0.4f;
    float dry = 1.0f, wet = 1.0f;
};

struct Glitch
{
    float speed = 1.0f;                 // 1/16 .. 16
    int   octave = 0;                   // adds a voice an octave up or down
    bool  reverse = false;
    bool any() const                    { return speed != 1.0f || octave != 0 || reverse; }
};

class Engine
{
public:
    static constexpr double maxSeconds = 30.0;

    void prepare (double sampleRate);

    void process (AudioBuffer<float>& io, int numIn, const Settings&, bool recording, bool playForwards, bool playBackwards);
    void padDown (int slice)            { if (isPositiveAndBelow (slice, maxSlices)) { padHeld[(size_t) slice] = true; padEdge[(size_t) slice] = true; } }
    void padUp (int slice)              { if (isPositiveAndBelow (slice, maxSlices)) padHeld[(size_t) slice] = false; }
    bool full() const                   { return isFull.load(); }        // the tape ran out while recording

    // screen
    static constexpr int columns = 480;
    struct View
    {
        std::array<float, columns> wave {};
        std::array<float, maxSlices> start {};      // 0..1
        int count = 0;
        double seconds = 0.0;
        uint32 version = 0;
    };
    bool readView (View&) const;
    struct PadView { std::atomic<bool> playing { false }; std::atomic<float> pos { 0 }, speed { 1 }; std::atomic<int> octave { 0 }; std::atomic<bool> reverse { false }; };
    std::array<PadView, maxSlices + 1> uiPads;      // the last one is the whole loop
    std::atomic<int> uiState { 0 };                 // 0 empty, 1 waiting for a note, 2 recording, 3 ready
    std::atomic<float> uiRecSeconds { 0.0f };

    // for tests
    int sliceCount() const              { return takes[(size_t) live].count; }
    int sliceStart (int i) const        { return takes[(size_t) live].cut[(size_t) i]; }
    int loopLength() const              { return takes[(size_t) live].length; }

private:
    struct Take
    {
        std::vector<float> ch[2];
        std::vector<float> low, high;               // energy per hop
        std::vector<float> change;                  // how much the spectrum changed, per frame step
        int length = 0, count = 0;
        std::array<int, maxSlices + 1> cut {};      // cut[count] = end
    };

    struct Voice
    {
        bool active = false, held = false;
        int from = 0, to = 0;
        double phase = 0.0;                         // 0 .. to - from, in the direction of travel
        Glitch g;
        float gain = 0.0f, panL = 1.0f, panR = 1.0f;
        int slot = 0, slotLeft = 0;                 // whole loop with glitches
        bool backwards = false, done = false;
    };

    static constexpr int hop = 64, frame = 512, frameStep = 128;
    float spectrumChange (const Take&, int end);
    void startRecording();
    void record (float l, float r);
    void finishRecording (const Settings&);
    void cut (Take&, const Settings&);
    void publish (const Take&);
    Glitch roll (const Settings&);
    void start (Voice&, int slice, const Settings&);
    void startSlot (Voice&, const Settings&);
    bool render (Voice&, float& l, float& r, const Settings&, float ratio, bool whole);     // false = finished
    float read (const std::vector<float>&, double pos, double speed, int from, int to) const;

    double sr = 48000.0;
    int capacity = 0;
    std::array<Take, 2> takes;
    int live = 0;                                   // the one that plays; the other one records
    bool wasRecording = false, armed = false, rolling = false;
    int wasForwards = 0, wasBackwards = 0;
    std::atomic<bool> isFull { false };

    std::vector<float> pre[2];                      // the last few ms before the first note
    int prePos = 0;
    float eLow = 0, eHigh = 0, hpX = 0, hpY = 0;
    int hopCount = 0;
    std::array<std::array<float, frame / 2>, 3> mags {};
    int magPos = 0;
    std::array<std::complex<float>, frame> fft {};
    std::array<std::complex<float>, frame / 2> twiddle {};
    std::array<float, frame> window {};

    std::array<std::atomic<bool>, maxSlices> padHeld {}, padEdge {};     // the screen's pads press these too
    std::array<Voice, maxSlices + 1> voices;
    float dryGain = 1.0f, wetGain = 1.0f;
    int cutSlices = -1; bool cutEqual = false; float cutSens = -1.0f;
    Random rng { 1866 };

    mutable SpinLock viewLock;
    View view;
};
} // namespace rsk
