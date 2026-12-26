#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <vector>

// White Nights: a Superego-style spectral freeze.
//
// A capture analyses a short window of the input (STFT), picks its partials (frequency +
// amplitude) and keeps the rest as a smooth noise "residual". That frozen picture is
// resynthesised for as long as you like (inverse-FFT additive synthesis + random-phase noise),
// so it can glide partial-by-partial into the next capture ("true gliss"), be layered,
// pitch-shifted, octaved, tilted and spread in stereo.
namespace frz
{
using namespace juce;

constexpr int maxPartials  = 96;               // per capture
constexpr int partialSlots = maxPartials * 2;  // a glide holds the old (fading) and new partials
constexpr int maxVoices    = 6;                // up to 4 layers + voices still fading out
constexpr int maxLayers    = 4;

enum Mode : int     { modeLatch = 0, modeMomentary, modeAuto };
enum LatchTap : int { tapNew = 0, tapRelease };
enum Command : int  { cmdFreeze = 0, cmdRelease, cmdHoldOn, cmdHoldOff };

struct Settings
{
    int   mode = modeLatch;
    int   latchTap = tapNew;
    float speed = 0.3f;        // fade in / out, seconds
    float gliss = 0.0f;        // seconds; 0 = crossfade between freezes
    int   layers = 1;
    float decay = 60.0f;       // seconds to -60 dB; >= 60 = forever
    float captureMs = 50.0f;
    float pitch = 0.0f;        // semitones
    float octDown = 0.0f, octUp = 0.0f;
    float tone = 0.0f;         // -1 dark .. +1 bright
    float drift = 0.25f;       // slow pitch wander of each partial
    float width = 0.5f;        // stereo spread
    float texture = 0.6f;      // level of the noisy part
    float autoDb = -40.0f;     // Auto mode: note detection threshold
    float dry = 1.0f, wet = 1.0f;
};

struct PartialView { float freq = 0.0f, amp = 0.0f; int colour = 0; };

class Engine
{
public:
    Engine() = default;

    void prepare (double sampleRate, int maxBlockSize);
    void reset();
    void process (AudioBuffer<float>& io, int numInputChannels, const Settings&);

    void post (Command);                    // UI / message thread
    void postFromAudioThread (Command);     // footswitch parameters, MIDI

    // status for the UI
    std::atomic<int>   layersActive { 0 };
    std::atomic<bool>  frozen { false }, capturing { false }, autoEngaged { false }, held { false };
    std::atomic<float> inputLevel { 0.0f }, wetLevel { 0.0f };

    struct Snapshot
    {
        std::array<PartialView, maxVoices * partialSlots * 3> partials;
        int numPartials = 0;
        std::array<float, 160> residual {};    // amplitude at 160 log-spaced points, 30 Hz .. 16 kHz
        double sampleRate = 48000.0;
    };

    bool readSnapshot (Snapshot&) const;    // UI thread; false if the audio thread was writing

    static float residualFreq (int i)       { return 30.0f * std::pow (16000.0f / 30.0f, (float) i / 159.0f); }

    int   fftSize() const                   { return N; }
    int64 getNow() const                    { return now; }

private:
    struct Partial
    {
        float f0 = 0, f1 = 0, a0 = 0, a1 = 0;     // glide from (f0, a0) to (f1, a1)
        float pan = 0;
        float phase = 0, phaseDown = 0, phaseUp = 0;
        float driftPhase = 0, driftRate = 0.2f;
    };

    struct Voice
    {
        bool  active = false, releasing = false;
        float gain = 0.0f, level = 1.0f;
        float glide = 1.0f, glideStep = 0.0f;
        int   numPartials = 0;
        std::array<Partial, partialSlots> p;
        std::vector<float> r0, r1;               // residual magnitude, glides r0 -> r1
        int   colour = 0;
        int64 born = 0;
    };

    struct Capture { int64 end = 0; bool used = false; };

    void handle (Command, const Settings&);
    void scheduleCapture (int64 startAt, const Settings&);
    void releaseAll();
    void runDueCaptures (const Settings&);
    bool analyse (int64 end);
    void applyCapture (const Settings&);
    void newVoice (const Settings&);
    void glideVoice (Voice&, const Settings&);
    void compact (Voice&);
    void synthesiseFrame (const Settings&);
    void addPartial (float freq, float amp, float phase, float gl, float gr);
    float kernel (float x) const;
    void boxSmooth (const std::vector<float>& src, std::vector<float>& dst, int radius);
    float toneGain (float f, float tone) const;
    static float smooth (float g)           { return g * g * (3.0f - 2.0f * g); }

    double sr = 48000.0;
    int N = 4096, H = 1024, order = 12, half = 2048;
    std::unique_ptr<dsp::FFT> fft;
    std::vector<float> hann, bh, kernelTable;
    std::vector<float> work, specL, specR, noiseL, noiseR, power, smoothPow, resAccum;
    std::vector<double> prefix;
    std::vector<float> hist;  int histMask = 0;
    std::vector<float> olaL, olaR;  int olaMask = 0;
    float ifftScale = 1.0f, olaNorm = 1.0f, residualGain = 1.0f;
    static constexpr int kernelRes = 256, kernelHalf = 5;

    // the capture being applied
    std::array<float, maxPartials> newF {}, newA {};
    int newCount = 0;
    std::vector<float> newR;
    std::array<Partial, partialSlots> tmp;

    std::array<Voice, maxVoices> voices;
    std::array<Capture, 4> pending;
    int64 now = 0;
    float pitchSmoothed = 0.0f;
    int colourCounter = 0;
    int lastMode = -1;

    // note detection (Auto)
    float envFast = 0, envSlow = 0, fastAtt = 0, fastRel = 0, slowAtt = 0, slowRel = 0;
    int64 lastOnset = -1000000;

    Random rng;

    AbstractFifo fifo { 64 };
    std::array<Command, 64> cmds {};
    SpinLock postLock;
    std::array<Command, 16> audioCmds {};
    int numAudioCmds = 0;

    mutable SpinLock snapLock;
    Snapshot snap;
};

} // namespace frz
