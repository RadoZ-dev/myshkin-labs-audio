#pragma once
#include "MyshkinPlugin.h"
#include "Tempo.h"
#include "FilterBank.h"

namespace gmb
{
namespace id
{
    inline const char* bank = "bank";       inline const char* pattern = "pattern";  inline const char* seed = "seed";
    inline const char* step = "step";       inline const char* swing = "swing";      inline const char* luck = "luck";
    inline const char* shape = "shape";     inline const char* decay = "decay";      inline const char* reso = "resonance";
    inline const char* shift = "shift";     inline const char* lfoRate = "lfoRate";  inline const char* lfoDepth = "lfoDepth";
    inline const char* drive = "drive";     inline const char* spread = "spread";    inline const char* mix = "mix";
    inline const char* output = "output";   inline const char* tempoSrc = "tempoSrc"; inline const char* bpm = "bpm";
    inline const char* on = "on";           inline const char* deal = "deal";        inline const char* spin = "spin";
    inline const char* tap = "tap";
    inline const std::array<const char*, numBands> level { "level1", "level2", "level3", "level4", "level5", "level6", "level7", "level8" };
}

class Gambler final : public mysh::PluginBase
{
public:
    Gambler();
    enum { swOn = 0, swDeal, swSpin, swTap };

    void prepareEngine (double sr, int) override            { engine.prepare (sr); }
    void render (AudioBuffer<float>&, int numIn) override;
    void tapped (int index) override;
    void onTimer() override;
    double getTailLengthSeconds() const override            { return 1.0; }
    AudioProcessorEditor* createEditor() override;

    Engine engine;
    std::atomic<float> uiBpm { 120.0f };
    std::atomic<bool>  uiFromHost { false };

private:
    int64 samples = 0;
    mysh::Taps taps { 0.2, 2.0 };
    std::atomic<float> tappedBpm { 0.0f };
    std::atomic<bool> spinWanted { false };
    Random rng;
};
} // namespace gmb
