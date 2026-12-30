#pragma once
#include "MyshkinPlugin.h"
#include "SliceLooper.h"

namespace rsk
{
namespace id
{
    inline const char* cutMode = "cutMode";     inline const char* slices = "slices";       inline const char* sens = "sensitivity";
    inline const char* wait = "wait";           inline const char* held = "held";           inline const char* reroll = "reroll";
    inline const char* glitch = "glitch";       inline const char* fast = "fast";           inline const char* slow = "slow";
    inline const char* octave = "octave";       inline const char* reverse = "reverse";     inline const char* times = "times";
    inline const char* glitchLoop = "glitchLoop"; inline const char* pitch = "pitch";       inline const char* spread = "spread";
    inline const char* dry = "dry";             inline const char* wet = "wet";             inline const char* pads = "pads";
    inline const char* on = "on";               inline const char* rec = "rec";             inline const char* play = "play";
    inline const char* back = "back";
}

enum PadLayout { padsDrum = 0, padsProgrammer, padsXY };
enum PadJob { jobPlay = 100, jobBack, jobRec };

// slice 0..15, a PadJob, or -1
int padFor (int layout, int note);
int noteFor (int layout, int pad);

class Raskol final : public mysh::PluginBase
{
public:
    Raskol();
    enum { swOn = 0, swRec, swPlay, swBack };

    void prepareEngine (double sr, int) override            { engine.prepare (sr); }
    void render (AudioBuffer<float>&, int numIn) override;
    const char* guitarKnob() const override                 { return id::dry; }
    void noteReceived (const MidiMessage&) override;
    void onTimer() override;
    double getTailLengthSeconds() const override            { return 0.0; }
    AudioProcessorEditor* createEditor() override;

    Engine engine;
};
} // namespace rsk
