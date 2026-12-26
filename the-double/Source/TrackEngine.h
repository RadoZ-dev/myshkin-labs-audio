#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

// The Double: single-note guitar in, MIDI notes out.
//
// The guitar is filtered and decimated to about 12 kHz. Every 2 ms a normalised difference
// function (YIN / McLeod family) is computed over the *shortest window that can hold the note*:
// two periods. High notes are therefore known within a few ms of the pick, the low E after
// about 25-30 ms, which is simply how long two of its cycles take.
//
// A pick attack opens a fresh window, so the previous note never blurs into the new one.
// Smooth pitch movement becomes pitch bend; a sudden jump (hammer-on, pull-off, slide over a
// fret) becomes a new note. There is never more than one note on at a time.
namespace dbl
{
using namespace juce;

enum PitchMode : int  { pitchBend = 0, pitchNotes };
enum Speed : int      { speedFast = 0, speedNormal, speedSafe };
enum InputSel : int   { inLeft = 0, inRight, inBoth };
enum Dynamics : int   { dynOff = 0, dynExpression, dynModWheel, dynCutoff, dynPressure };

struct Settings
{
    bool  active = true;           // tracking on/off
    bool  hold = false;            // keep the current note, ignore the guitar
    int   input = inLeft;
    int   speed = speedFast;
    int   pitchMode = pitchBend;
    int   bendRange = 2;           // semitones; must match the synth
    bool  legato = true;           // hammer-ons overlap (mono synths glide instead of re-attacking)
    float gateDb = -45.0f;         // quieter than this = no note
    float pick = 0.5f;             // how easily a pick attack re-triggers, 0..1
    float velSens = 0.7f;          // 0 = always 100, 1 = full range
    int   transpose = 0;           // semitones
    int   lowestNote = 38;         // D2 = drop D; anything lower is ignored
    int   channel = 1;
    float tuning = 440.0f;
    int   dynamics = dynOff;       // send the guitar's level as a controller
    float dry = 1.0f;              // the guitar itself
    float preview = 0.0f;          // built-in test synth
};

class Engine
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();                                          // forgets the sound; a sounding note is released in the next block

    // io: guitar in, (dry guitar + test synth) out. MIDI is appended to `out`.
    void process (AudioBuffer<float>& io, int numInputChannels, const Settings&, MidiBuffer& out);

    // releases a sounding note (plugin bypassed)
    void flush (MidiBuffer& out);

    // status for the UI
    std::atomic<int>   uiNote { -1 };            // MIDI note being sent, -1 = none
    std::atomic<float> uiPitch { 0.0f };         // guitar pitch as a fractional MIDI note (before transpose), 0 = none
    std::atomic<float> uiLevel { 0.0f };         // peak input since last read
    std::atomic<int>   uiVelocity { 0 };
    std::atomic<uint32> uiNoteCount { 0 };       // +1 for every note-on

private:
    struct Estimate { float freq = 0.0f, diff = 2.0f; bool valid = false, early = false; };

    void hop (int samplePos, const Settings&, MidiBuffer&);
    Estimate analyse (int available, float expectedLag, bool settled) const;
    float differenceAt (int lag, int window) const;
    float refine (int lag) const;
    void noteOn (int note, float pitch, int pos, bool overlap, const Settings&, MidiBuffer&);
    void noteOff (int pos, MidiBuffer&);
    void sendBend (float semitones, int pos, bool force, const Settings&, MidiBuffer&);
    int  velocityFor (float peak, const Settings&) const;

    double sr = 48000.0, fs = 12000.0;           // audio rate, analysis rate
    int decim = 4, decimCount = 0;

    // filters (audio rate)
    std::array<IIRFilter, 2> lowpass;
    IIRFilter highpass, pickFilter;
    float pickEnv = 0.0f, pickRel = 0.0f;

    // analysis signal, stored twice so any window is contiguous
    std::vector<float> ring;
    int ringSize = 0, writePos = 0;
    const float* newest() const                  { return ring.data() + writePos + ringSize; }   // one past the newest sample
    mutable std::vector<float> nd;               // normalised difference per lag

    int hopSize = 24, hopCount = 0;
    int minLag = 8, maxLag = 200, minWindow = 60;

    // level: peak envelope, plus its recent history (per hop)
    float env = 0.0f, envRel = 0.0f, peakSinceOnset = 0.0f;
    static constexpr int histLen = 32;
    std::array<float, histLen> envHist {}, pickHist {};
    int histPos = 0;
    float at (const std::array<float, histLen>& h, int hopsAgo) const   { return h[(size_t) ((histPos - hopsAgo + 2 * histLen) % histLen)]; }

    // tracker state
    int  sinceOnset = 1 << 20;                   // analysis samples
    bool softAttack = false;
    int  steadyHops = 0, brokenHops = 0;
    bool pending = false;                        // an attack was heard, its pitch isn't known yet
    int  confirm = 0;
    float candidate = 0.0f;
    int  note = -1, sentNote = -1, sentChannel = 1;
    float lastPitch = 0.0f;                      // last trusted pitch (fractional MIDI note)
    float bendSmooth = 0.0f;
    int  lastBend = 8192, lastDyn = -1;
    int  hopsSinceNote = 0, lostHops = 0, quietHops = 0, dynCount = 0;
    float dynEnv = 0.0f;
    bool releaseAll = false;
    bool wasHeld = false;

    // test synth
    float synthFreq = 0.0f, synthTarget = 0.0f, synthPhase = 0.0f, synthAmp = 0.0f, synthGate = 0.0f, synthLp = 0.0f, synthLp2 = 0.0f;
    float lastDry = 1.0f, lastPreview = 0.0f;
    float bendForSynth = 0.0f;
};

} // namespace dbl
