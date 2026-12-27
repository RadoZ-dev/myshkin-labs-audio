#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <complex>
#include <vector>

// Prince: hears every note you pick and gives it another beginning and another end. One envelope for
// everything: a new note starts it again.
namespace prn
{
using namespace juce;

struct Settings
{
    float attack = 0.6f, decay = 1.5f;              // seconds
    bool  stay = false;                             // no decay: the note stays open until the next one
    float attackCurve = 0.4f, decayCurve = 0.0f;    // -1 = moves first, waits later .. 1 = waits first
    float sensitivity = 0.5f;
    float even = 0.4f;                              // holds up the level of a fading string
    bool  listen = true;                            // picking starts the envelope
    bool  hidePick = true;                          // 6 ms later, but the pick is never heard
    bool  fuzzOn = false;
    float fuzz = 0.5f, fuzzTone = 0.5f, fuzzLevel = 0.7f;
    float blend = 1.0f, volume = 1.0f;
    bool  on = true;
};

// x and the result both 0..1
float bend (float x, float curve);

class Engine
{
public:
    void prepare (double sampleRate);
    void process (AudioBuffer<float>& io, int numIn, const Settings&);
    void trigger()                          { triggerWanted = true; }       // audio thread

    std::atomic<float> uiEnv { 0.0f }, uiLevel { 0.0f }, uiTime { 0.0f };   // uiTime: seconds since the note
    std::atomic<int>   uiNotes { 0 };

private:
    enum Stage { closed = 0, ducking, rising, falling, open };
    bool heardPick (const Settings&);
    double step (const Settings&);

    struct Fuzz { double last = 0, lastInt = 0; float hpX = 0, hpY = 0, lp = 0, dcX = 0, dcY = 0; };
    float dirty (Fuzz&, float x, double gain, float tone) const;

    double sr = 48000.0;
    std::vector<float> late[2];
    int latePos = 0;

    // picking: how much of the spectrum got louder within the last 4 ms
    static constexpr int bins = 256, back = 3;
    float change();
    int frame = 512, hop = 64, hopCount = 0, recPos = 0, magPos = 0;
    std::vector<float> rec, window;
    std::vector<std::complex<float>> fft, twiddle;
    std::vector<int> reversed;
    std::array<std::array<float, bins>, back + 1> mags {};
    float envAll = 0, fallAll = 0, usual = 0.5f;           // usual: how loud you've been playing lately
    std::array<float, 32> levels {};
    int levelPos = 0;
    bool armed = true;
    int sincePick = 1 << 30;

    Stage stage = closed;
    double env = 0.0, pos = 0.0, sinceNote = 0.0;
    bool triggerWanted = false;

    std::array<Fuzz, 2> fz;
    float evenEnv = 0.0f, evenGain = 1.0f, wetMix = 0.0f, dryMix = 1.0f, vol = 1.0f, fuzzMix = 0.0f, lateMix = 1.0f;
};
} // namespace prn
