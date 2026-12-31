#pragma once
#include "MyshkinPlugin.h"
#include "Suppressor.h"

namespace sonya
{
using namespace juce;

namespace id
{
    inline const char* mode = "mode";           inline const char* depth = "depth";       inline const char* detail = "detail";
    inline const char* attack = "attack";       inline const char* release = "release";
    inline const char* detailLow = "detailLow"; inline const char* attackLow = "attackLow";   inline const char* releaseLow = "releaseLow";
    inline const char* detailHigh = "detailHigh"; inline const char* attackHigh = "attackHigh"; inline const char* releaseHigh = "releaseHigh";
    inline const char* stereo = "stereo";       inline const char* link = "link";         inline const char* focus = "focus";
    inline const char* maxCut = "maxCut";       inline const char* trim = "wetTrim";      inline const char* mix = "mix";
    inline const char* out = "out";             inline const char* quality = "quality";
    inline const char* on = "on";               inline const char* delta = "delta";       inline const char* key = "sidechain";
    inline const char* keyListen = "sidechainListen"; inline const char* live = "live";   inline const char* linear = "linear";
    inline const char* ab = "ab";

    enum { bandType = 0, bandOn, bandFreq, bandDepth, bandQ, bandSlope, bandFocus, bandFields };
    const char* band (int index, int field);        // "b1type", "b1freq" ...
}

class Sonya final : public mysh::PluginBase
{
public:
    Sonya();
    enum { swOn = 0, swDelta, swKey, swKeyListen, swLive, swLinear, swAB };

    void prepareEngine (double sr, int maxBlock) override;
    void render (AudioBuffer<float>&, int numIn) override;
    void tapped (int index) override                        { if (index == swAB) ++swapRequests; }
    void onTimer() override;
    double getTailLengthSeconds() const override            { return 0.1; }
    AudioProcessorEditor* createEditor() override;
    void getStateInformation (MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    Settings settings() const;                              // as they are now
    Band band (int index) const;
    int addBand (int type, float hz, float depthDb);        // -1: all eight are in use
    void removeBand (int index);

    // message thread. A and B each have their own steps to undo
    void swapAB();
    void copyToOther()                      { other.values = snapshot(); }
    void undo()                             { travel (mine.back, mine.forward); }
    void redo()                             { travel (mine.forward, mine.back); }
    bool canUndo() const                    { return ! mine.back.empty(); }
    bool canRedo() const                    { return ! mine.forward.empty(); }
    bool isB() const                        { return onB; }

    Suppressor engine;
    std::atomic<int> listenBand { -1 };                     // while the headphones are held; not saved
    std::atomic<bool> listenDelta { true }, keyMissing { false };
    bool showMore = true;                                   // the window as it was left: the panel on the right,
    int uiBand = -1;                                        // and the chosen band

private:
    using Values = std::vector<float>;
    struct Side { Values values; std::vector<Values> back, forward; };

    Values snapshot() const;
    void apply (const Values&);
    void travel (std::vector<Values>& from, std::vector<Values>& to);
    void updateLatency();
    void settle();                                          // take the settings as they are: no undo step

    std::vector<RangedAudioParameter*> sound;               // what A / B and undo are about
    std::vector<std::atomic<float>*> raw;                   // values, in the order of `rawIds`
    std::array<std::array<std::atomic<float>*, id::bandFields>, Settings::maxBands> rawBands {};
    Side mine, other;
    Values settled, lastSeen;
    int quiet = 0;
    bool onB = false;
    std::atomic<int> swapRequests { 0 };
    AudioBuffer<float> work;
};
} // namespace sonya
