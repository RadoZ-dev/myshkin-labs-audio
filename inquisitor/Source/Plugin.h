#pragma once
#include "MyshkinPlugin.h"
#include "Vocoder.h"

namespace inq
{
namespace id
{
    inline const char* source = "source";       inline const char* wave = "wave";         inline const char* root = "root";
    inline const char* octave = "octave";       inline const char* bands = "bands";       inline const char* formant = "formant";
    inline const char* clarity = "clarity";     inline const char* tone = "tone";         inline const char* smooth = "smooth";
    inline const char* consonants = "consonants"; inline const char* dirt = "dirt";       inline const char* voiceIn = "voiceIn";
    inline const char* voiceDb = "voiceGain";   inline const char* gate = "gate";         inline const char* voiceOut = "voiceOut";
    inline const char* dry = "dry";             inline const char* wet = "wet";           inline const char* on = "on";
    inline const char* hold = "hold";
}

class Inquisitor final : public mysh::PluginBase
{
public:
    Inquisitor();
    enum { swOn = 0, swHold };
    enum { voiceAuto = 0, voiceSide, voiceRight, voiceLeft };

    void prepareEngine (double sr, int block) override;
    void render (AudioBuffer<float>&, int numIn) override;
    const char* guitarKnob() const override                 { return id::dry; }
    void noteReceived (const MidiMessage& m) override       { if (m.isNoteOn()) engine.noteOn (m.getNoteNumber()); else engine.noteOff (m.getNoteNumber()); }
    double getTailLengthSeconds() const override            { return 0.5; }
    AudioProcessorEditor* createEditor() override;

    Engine engine;
    std::atomic<int> uiVoiceFrom { voiceRight };

private:
    AudioBuffer<float> work;        // guitar left, right, voice
};
} // namespace inq
