#pragma once
#include "MyshkinPlugin.h"
#include "RingEngine.h"

namespace dmn
{

namespace id
{
    inline const char* mode = "mode";          inline const char* wave = "wave";          inline const char* freq = "freq";
    inline const char* follow = "follow";      inline const char* interval = "interval";  inline const char* fine = "fine";
    inline const char* glide = "glide";        inline const char* lfoRate = "lfoRate";    inline const char* lfoDepth = "lfoDepth";
    inline const char* touch = "touch";        inline const char* spiral = "spiral";      inline const char* spiralMs = "spiralMs";
    inline const char* tone = "tone";          inline const char* mix = "mix";            inline const char* level = "level";
    inline const char* on = "on";              inline const char* tune = "tune";
}

class Demons final : public mysh::PluginBase
{
public:
    Demons();
    enum { swOn = 0, swFollow, swTune };

    void prepareEngine (double sr, int block) override              { engine.prepare (sr, block); }
    void render (AudioBuffer<float>&, int numIn) override;
    void tapped (int index) override                                { if (index == swTune) engine.requestTune(); }
    void onTimer() override;
    void chooseNote (int midiNote);         // from the note menu
    double getTailLengthSeconds() const override                    { return 6.0; }
    AudioProcessorEditor* createEditor() override;

    Engine engine;

private:
    void fixTone (float hz);
};

} // namespace dmn
