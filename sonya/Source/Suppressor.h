#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <complex>
#include <array>
#include <atomic>
#include <vector>
#include "Fft.h"

// Dynamic resonance suppressor. Three FFTs of different length (long for the lows, short for the highs)
// give one spectrum on a logarithmic grid. What sticks out of its surroundings becomes a cut in dB, and
// the cuts become one time-varying filter: minimum phase, or linear phase.
//
// The filter adds no delay of its own: its first part runs sample by sample, the rest through an FFT.
// The studio mode delays the audio so the filter can see ahead; the live mode doesn't.
namespace sonya
{
enum BandType { bandNone = 0, bandLowCut, bandLowShelf, bandBell, bandHighShelf, bandHighCut, bandPass, bandReject, bandTilt, numBandTypes };

struct Band
{
    int type = bandNone;
    bool on = true;
    float freq = 1000.0f, depth = 0.0f, q = 1.0f;
    int slope = 1;                                  // cuts only: 6, 12, 24, 48 dB per octave
    float focus = 0.0f;                             // -1 left / mid only, +1 right / side only
    bool operator== (const Band&) const = default;

    bool isCut() const      { return type == bandLowCut || type == bandHighCut; }
    bool hasDepth() const   { return ! isCut() && type != bandReject; }
    float response (float hz) const;                // dB added to the sensitivity
    float region (float hz) const;                  // 0..1, what "listen" plays
    float forChannel (int ch) const                 { return juce::jlimit (0.0f, 1.0f, ch == 0 ? 1.0f - focus : 1.0f + focus); }
};

struct Settings
{
    static constexpr int maxBands = 8;
    bool on = true, hard = false, delta = false, midSide = false, key = false, keyListen = false;
    bool live = true, linear = false;               // live: no delay
    int quality = 0;                                // 0..2, how often the filter moves
    float depth = 3, detail = 5, attack = 3, release = 3;       // 0..10
    float detailTilt[2] {}, attackTilt[2] {}, releaseTilt[2] {}; // lows, highs: -10..10, added to the above
    float link = 1.0f, focus = 0.0f, maxCut = 40.0f, trimDb = 0.0f, mix = 1.0f, outDb = 0.0f;
    std::array<Band, maxBands> bands;
    int listen = -1;                                // band
    bool listenDelta = true;
};

class Suppressor
{
public:
    // the grid: 48 points per octave from 20 Hz
    static constexpr int points = 480;
    static float gridHz (float k)       { return 20.0f * std::exp2 (k / 48.0f); }
    static float gridPos (float hz)     { return 48.0f * std::log2 (hz / 20.0f); }

    void prepare (double sampleRate);
    int latency (const Settings&) const;

    // in place. key may be null: then it listens to the audio itself
    void process (float* left, float* right, const float* keyLeft, const float* keyRight, int n, const Settings&);

    // for the screen, in dB
    std::array<std::atomic<float>, points> uiSpectrum;
    std::array<std::array<std::atomic<float>, points>, 2> uiCut;

private:
    struct Structure
    {
        bool midSide = false, live = true, linear = false; int quality = 0;
        bool operator== (const Structure&) const = default;
    };

    // one resolution of the analysis
    struct Eye
    {
        struct Shape { std::vector<float> window; std::vector<int> first, count, offset; std::vector<float> weight; };
        RealFft fft;
        std::array<Shape, 2> shapes;                // studio (symmetric), live (leans to the newest samples)
    };

    // a filter that changes every hop: two overlapping windows of input, each with its own filter
    struct Channel
    {
        struct Frame { std::vector<float> input, head, tailRe, tailIm; };
        std::array<Frame, 2> frames;
        std::vector<float> out;                     // output still to come
        std::array<float, points> power {}, smooth {}, cut {}, curve {};
    };

    static Structure structureOf (const Settings&);
    int lookahead (const Structure& s) const        { return s.live ? 0 : 2304 * scale; }
    int latency (const Structure& s) const          { return lookahead (s) + (s.linear ? taps / 2 : 0); }
    void restart (const Structure&);
    void startFrame (const Settings&);
    void analyse (const Settings&);
    void updateBands (const Settings&);
    void updateShapes (const Settings&);
    void decide (Channel&, int ch, const Settings&);
    void makeFilter (const std::array<float, points>& db, Channel::Frame&);
    void finishFrame (Channel&, int frame);
    static void blur (std::array<float, points>& x, const std::array<float, points>& coefficient);

    double sr = 48000.0;
    int scale = 1, taps = 2048, hop = 256, hopPos = 0, newest = 0;
    Structure now;
    std::array<Eye, 3> eyes;
    std::array<float, points> mid2 {}, high3 {};    // how much of the second / third eye
    std::array<Channel, 2> channels;
    RealFft filterFft, tailFft;
    std::vector<float> window, magRe, magIm, time, time2, sumRe, sumIm, binFrac;
    std::vector<int> binPoint;

    // rings of input and key
    std::array<std::vector<float>, 2> audio, keys;
    int mask = 0, outPos = 0, warmUp = 0;
    juce::int64 clock = 0, lastDifferent = 0;
    bool fresh = true, starting = true;

    // values per grid point that depend on the knobs
    std::array<float, points> fine {}, wide {}, broad {}, attackC {}, releaseC {}, steady {}, margin {}, thresholdTilt {};
    std::array<std::array<float, points>, 2> sensitivity {};
    std::array<float, points> region {};
    std::array<Band, Settings::maxBands> knownBands; int knownListen = -2;
    std::array<float, 12> knownKnobs {};

    juce::SmoothedValue<float> fade, onAmount, mix, trim, out, deltaAmount, keyAmount;
};
} // namespace sonya
