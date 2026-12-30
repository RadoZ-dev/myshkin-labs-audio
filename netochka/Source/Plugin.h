#pragma once
#include "MyshkinPlugin.h"
#include "Resonators.h"

namespace net
{
namespace id
{
    inline const char* tuningA = "tuningA"; inline const char* tuningB = "tuningB"; inline const char* morph = "morph";
    inline const char* root = "root";       inline const char* fine = "fine";       inline const char* model = "model";
    inline const char* decay = "decay";     inline const char* bright = "bright";   inline const char* drift = "drift";
    inline const char* spread = "spread";   inline const char* drive = "drive";     inline const char* dry = "dry";
    inline const char* wet = "wet";         inline const char* on = "on";           inline const char* hold = "hold";
    inline const char* strum = "strum";
}

class Netochka final : public mysh::PluginBase
{
public:
    Netochka();
    enum { swOn = 0, swHold, swStrum };

    void prepareEngine (double sr, int) override            { engine.prepare (sr); }
    void render (AudioBuffer<float>&, int numIn) override;
    const char* guitarKnob() const override                 { return id::dry; }
    void tapped (int index) override                        { if (index == swStrum) engine.strum(); }
    void noteReceived (const MidiMessage&) override;
    double getTailLengthSeconds() const override            { return 20.0; }
    AudioProcessorEditor* createEditor() override;

    Engine engine;
};
} // namespace net
