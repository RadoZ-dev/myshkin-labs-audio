#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "TrackEngine.h"
#include <array>
#include <atomic>
#include <complex>
#include <vector>

// The Grand Inquisitor: a vocoder. It listens to how loud a voice is in every part of the spectrum and
// presses the same shape onto something else: your guitar, a drone, or a chord.
//
// The shape becomes a short filter, renewed about 190 times a second. The guitar itself is never cut
// into blocks, so it comes out without any delay; only the voice's shape follows some 10 ms behind.
namespace inq
{
using namespace juce;

enum Source : int { srcGuitar = 0, srcFollow, srcDrone, srcMajor, srcMinor, srcKeys, numSources };
enum Wave : int   { waveSaw = 0, wavePulse, waveChoir };

struct Settings
{
    int   source = srcGuitar;
    int   wave = waveSaw;
    float root = 45.0f;                 // drones: MIDI note
    int   octave = 0;                   // follow and keys
    int   bands = 24;                   // 8 .. 256
    float formant = 0.0f;               // semitones
    float clarity = 0.7f;               // 0 = the guitar keeps its own tone, 1 = everything fills every vowel
    float tone = 0.0f;                  // -1 dark .. 1 bright
    float smooth = 0.03f;               // seconds a band takes to close
    float consonants = 0.5f;            // noise for s, t, k
    float dirt = 0.3f;                  // overtones for the guitar, so there's something to shape
    float voiceDb = 0.0f, gateDb = -50.0f;
    float voiceOut = 0.0f, guitarOut = 0.0f, wet = 1.0f;
    bool  on = true, hold = false;
    bool  wetOnly = false;      // in an FX loop: leave the guitar out
};

class Fft
{
public:
    void prepare (int size);
    void run (std::complex<float>*) const;          // forwards, in place
    int size() const                                { return n; }
private:
    int n = 0;
    std::vector<std::complex<float>> twiddle;
    std::vector<int> reversed;
};

class Engine
{
public:
    static constexpr int maxBands = 256, taps = 512;

    void prepare (double sampleRate, int maxBlock);
    // io: guitar in, everything out. voice: one channel
    void process (AudioBuffer<float>& io, const float* guitarL, const float* guitarR, const float* voice, const Settings&);
    void noteOn (int note);                         // audio thread
    void noteOff (int note);

    std::array<std::atomic<float>, maxBands> uiBand {};
    std::atomic<int>   uiBands { 24 };
    std::atomic<float> uiVoice { 0.0f }, uiHiss { 0.0f };
    std::atomic<int>   uiNote { -1 };

private:
    struct Osc { double phase[4] { 0.0, 0.3, 0.6, 0.85 }; double note = -1.0, wanted = -1.0; float level = 0.0f, to = 0.0f; };
    void renew (const Settings&);
    void chord (const Settings&);
    void synth (float& l, float& r, const Settings&);
    float dirty (int ch, float x, double gain);
    void spectrum (const std::vector<float>& rec, std::vector<float>& power);
    void bandLevels (const std::vector<float>& power, int count, std::vector<float>& level) const;
    float centre (int band, int count) const;
    float at (const std::vector<float>& level, int count, float hz) const;

    double sr = 48000.0;
    Fft fft;
    int frame = 1024, hop = 256, hopCount = 0, recPos = 0;
    std::vector<float> window, voiceRec, carrierRec, voicePower, carrierPower, voiceNow, voiceBand, carrierBand, logGain;
    std::vector<std::complex<float>> work;
    std::array<std::array<float, taps>, 2> filter {};     // from [now] to [1 - now] within one hop
    int now = 0;
    std::vector<float> hist[2];
    int histPos = 0;
    float gate = 0.0f, hiss = 0.0f, hissNow = 0.0f, open = 0.0f;
    bool wasHeld = false;
    int lastBands = 0;

    std::array<Osc, 8> oscs;
    std::array<int, 8> keys {};
    int keyCount = 0, keysDown = 0, tick = 0;
    dbl::Engine tracker; dbl::Settings trackSettings; AudioBuffer<float> trackBuf; MidiBuffer trackMidi;
    float followed = 45.0f;

    struct Dirt { double last = 0, lastInt = 0; float dcX = 0, dcY = 0; };
    std::array<Dirt, 2> dirt;
    float guitarMix = 1.0f, wetG = 1.0f, voiceG = 0.0f, dryG = 0.0f, passG = 1.0f, onG = 1.0f, voiceGain = 1.0f;
    Random rng { 1880 };
};
} // namespace inq
