#pragma once
#include "MyshkinPlugin.h"
#include "Player.h"

namespace thm
{
namespace id
{
    inline const char* speed = "speed";     inline const char* spin = "spin";       inline const char* start = "start";
    inline const char* end = "end";         inline const char* wow = "wow";         inline const char* hiss = "hiss";
    inline const char* dry = "dry";         inline const char* wet = "wet";         inline const char* atEnd = "atEnd";
    inline const char* on = "on";           inline const char* play = "play";       inline const char* held = "held";
    inline const char* restart = "restart"; inline const char* prev = "prevTape";   inline const char* next = "nextTape";
    inline const char* reverse = "reverse"; inline const char* tape = "tape";
}

class Thumbelina final : public mysh::PluginBase
{
public:
    Thumbelina();
    enum { swOn = 0, swPlay, swHeld, swRestart, swPrev, swNext, swReverse };
    static constexpr int maxTapes = 64;

    void prepareEngine (double sr, int) override            { player.prepare (sr); }
    void render (AudioBuffer<float>&, int numIn) override;
    const char* guitarKnob() const override                 { return id::dry; }
    void tapped (int index) override;
    void onTimer() override;
    double getTailLengthSeconds() const override            { return std::numeric_limits<double>::infinity(); }
    AudioProcessorEditor* createEditor() override;
    void getStateInformation (MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- the list of tapes (message thread) ----
    struct Entry { String path; float start = 0.0f, end = 1.0f; };

    void add (const StringArray& filesOrFolders);           // ...and puts the first new one in
    void removeCurrent();
    std::vector<Entry> tapes() const                        { const ScopedLock sl (listLock); return list; }
    int  chosen() const                                     { return roundToInt (value (id::tape)) - 1; }
    void choose (int index)                                 { setParameter (id::tape, (float) (index + 1)); }
    std::shared_ptr<const Tape> loaded() const              { return current; }     // null while it's being read
    String wildcard() const                                 { return library.wildcard(); }

    Player player;

private:
    void stepTape (int delta);
    void keepRegion();                                      // start and end belong to the tape that's in
    void askForTapes();

    Library library;
    CriticalSection listLock;                               // some hosts save and load on other threads
    std::vector<Entry> list;
    std::shared_ptr<const Tape> current;
    String currentPath;                                     // what's in the machine, or was asked for
    int currentIndex = -1;
    bool waiting = false;
    std::atomic<int> tapeSteps { 0 };
};
} // namespace thm
