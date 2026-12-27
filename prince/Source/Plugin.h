#pragma once
#include "MyshkinPlugin.h"
#include "Tempo.h"
#include "Envelope.h"

namespace prn
{
namespace id
{
    inline const char* attack = "attack";       inline const char* decay = "decay";       inline const char* attackSync = "attackSync";
    inline const char* decaySync = "decaySync"; inline const char* attackCurve = "attackCurve"; inline const char* decayCurve = "decayCurve";
    inline const char* sens = "sensitivity";    inline const char* even = "even";         inline const char* hide = "hidePick";
    inline const char* fuzz = "fuzz";           inline const char* tone = "fuzzTone";     inline const char* fuzzLevel = "fuzzLevel";
    inline const char* blend = "blend";         inline const char* volume = "volume";     inline const char* on = "on";
    inline const char* fuzzOn = "fuzzOn";       inline const char* listen = "listen";     inline const char* trigger = "trigger";
}

class Prince final : public mysh::PluginBase
{
public:
    Prince();
    enum { swOn = 0, swFuzz, swListen, swTrigger };

    void prepareEngine (double sr, int) override            { engine.prepare (sr); }
    void render (AudioBuffer<float>&, int numIn) override;
    void tapped (int index) override                        { if (index == swTrigger) engine.trigger(); }
    void noteReceived (const MidiMessage& m) override       { if (m.isNoteOn()) engine.trigger(); }
    double getTailLengthSeconds() const override            { return 0.1; }
    AudioProcessorEditor* createEditor() override;

    Settings settings();                                    // as they are now, tempo included
    Engine engine;
    std::atomic<float> uiAttack { 0.6f }, uiDecay { 1.5f };
};
} // namespace prn
