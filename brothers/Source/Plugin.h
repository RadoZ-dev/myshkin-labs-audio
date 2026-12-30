#pragma once
#include "MyshkinPlugin.h"
#include "Tempo.h"
#include "TapeLoop.h"

namespace brt
{
namespace id
{
    inline const char* length = "length";   inline const char* bars = "bars";    inline const char* regen = "regen";
    inline const char* wear = "wear";       inline const char* wow = "wow";      inline const char* hiss = "hiss";
    inline const char* split = "split";     inline const char* cross = "cross";  inline const char* dry = "dry";
    inline const char* wet = "wet";         inline const char* on = "on";        inline const char* record = "record";
    inline const char* hold = "hold";       inline const char* half = "half";    inline const char* erase = "erase";
    inline const char* tap = "tap";
}

class Brothers final : public mysh::PluginBase
{
public:
    Brothers();
    enum { swOn = 0, swRecord, swHold, swHalf, swErase, swTap };

    void prepareEngine (double sr, int) override            { engine.prepare (sr); }
    void render (AudioBuffer<float>&, int numIn) override;
    const char* guitarKnob() const override                 { return id::dry; }
    void tapped (int index) override;
    void onTimer() override;
    double getTailLengthSeconds() const override            { return 30.0; }
    AudioProcessorEditor* createEditor() override;

    Engine engine;

private:
    int64 samples = 0;
    mysh::Taps taps { 0.3, Engine::maxSeconds };
    std::atomic<float> tappedSeconds { 0.0f };
};
} // namespace brt
