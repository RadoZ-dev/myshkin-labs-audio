#pragma once
#include "MyshkinPlugin.h"
#include "GrainEngine.h"

namespace aglaya
{

namespace id
{
    inline const char* mode = "mode";          inline const char* variation = "variation"; inline const char* step = "step";
    inline const char* tempoSrc = "tempoSrc";  inline const char* bpm = "bpm";              inline const char* activity = "activity";
    inline const char* size = "size";          inline const char* repeats = "repeats";      inline const char* shape = "shape";
    inline const char* pitch = "pitch";        inline const char* reverse = "reverse";      inline const char* drift = "drift";
    inline const char* spread = "spread";      inline const char* tone = "tone";            inline const char* dry = "dry";
    inline const char* wet = "wet";            inline const char* on = "on";                inline const char* hold = "hold";
    inline const char* tap = "tap";
}

class Aglaya final : public mysh::PluginBase
{
public:
    Aglaya();
    enum { swOn = 0, swHold, swTap };

    void prepareEngine (double sr, int block) override      { engine.prepare (sr, block); }
    void render (AudioBuffer<float>&, int numIn) override;
    const char* guitarKnob() const override                 { return id::dry; }
    void tapped (int index) override;
    void onTimer() override;
    double getTailLengthSeconds() const override            { return 10.0; }
    AudioProcessorEditor* createEditor() override;

    Engine engine;
    std::atomic<float> uiBpm { 120.0f };
    std::atomic<bool>  uiFromHost { false };

private:
    int64 samples = 0, lastTap = -1;
    double tapSum = 0.0;
    int tapCount = 0;
    std::atomic<float> tappedBpm { 0.0f };
};

} // namespace aglaya
