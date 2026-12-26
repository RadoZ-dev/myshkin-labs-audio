#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>
#include "TrackEngine.h"

// Demons: ring modulator and frequency shifter in the spirit of the EHX Ring Thing.
//
// RING multiplies the guitar by a tone (sum and difference frequencies). UP and DOWN keep only one
// of the two, using a pair of phase-shifting networks 90 degrees apart (single-sideband modulation).
// WIDE sends the sums left and the differences right. SHIFT is an ordinary pitch shifter.
// The tone can stand still, be tuned to a note you play, or follow every note at an interval, which
// keeps the clang in key. SPIRAL feeds the result back through a short delay, so it shifts again and again.
namespace dmn
{
using namespace juce;

enum Mode : int { modeRing = 0, modeUp, modeDown, modeWide, modeShift };
enum Wave : int { waveSine = 0, waveTriangle, waveSaw, waveSquare };

struct Settings
{
    int   mode = modeRing, wave = waveSine;
    float freq = 220.0f;            // Hz, when not following
    bool  follow = false;
    float interval = 0.0f;          // semitones, for follow and SHIFT
    float fine = 0.0f;              // cents
    float glide = 0.03f;            // seconds
    float lfoRate = 1.0f, lfoDepth = 0.0f;      // Hz, semitones
    float touch = 0.0f;             // -1..1: playing harder moves the tone by up to 2 octaves
    float spiral = 0.0f, spiralMs = 80.0f;
    float tone = 12000.0f;          // low-pass on the effect
    float mix = 0.7f, level = 1.0f;
    bool  on = true;
    float tuning = 440.0f;
};

class Engine
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();
    void process (AudioBuffer<float>& io, int numInputChannels, const Settings&);
    void requestTune()                      { tuneArmed = true; }       // audio thread

    std::atomic<bool>  tuneArmed { false };
    std::atomic<float> tunedHz { 0.0f };    // set once when TUNE has heard a note; the UI takes it
    std::atomic<float> uiCarrier { 220.0f }, uiNote { 0.0f }, uiWet { 0.0f }, uiEnv { 0.0f };

private:
    // two chains of all-pass filters whose outputs stay 90 degrees apart (O. Niemitalo's coefficients)
    struct Hilbert
    {
        struct Section { double c = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0; double tick (double x) { const double y = c * (x + y2) - x2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; } };
        std::array<Section, 4> a, b;
        double last = 0;
        Hilbert();
        void reset();
        void tick (float x, float& i, float& q);
    };

    struct Channel
    {
        Hilbert hilbert;
        std::vector<float> loop, shift;     // spiral delay, pitch shifter
        float lp1 = 0, lp2 = 0, dcX = 0, dcY = 0;
    };

    float shifter (Channel&, float in);

    double sr = 48000.0;
    std::array<Channel, 2> ch;
    dbl::Engine tracker;
    dbl::Settings trackSettings;
    AudioBuffer<float> trackBuf;
    MidiBuffer trackMidi;

    int loopPos = 0, loopMask = 0, shiftPos = 0, shiftMask = 0;
    double phase = 0.0, lfoPhase = 0.0;
    float logFreq = 0.0f;                   // smoothed carrier, log2 Hz
    float heardNote = 0.0f;                 // last pitch heard, MIDI note
    float env = 0.0f, loopDelay = 0.0f, ampOn = 1.0f, mixS = 0.7f, levelS = 1.0f;
    float shiftPhase = 0.0f, shiftWindow = 1920.0f, shiftRatio = 1.0f;
    static constexpr int maxHarmonics = 15;
    std::array<float, maxHarmonics> harm {}, harmTarget {};
};

} // namespace dmn
