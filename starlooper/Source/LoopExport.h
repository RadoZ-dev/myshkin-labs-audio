#pragma once
#include "LooperEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace looper
{

// Saves every loop as a WAV file of its own. The loops keep playing: the audio thread makes a copy
// (Engine::requestSnapshot), and this thread writes it to disk.
class LoopExporter final : private Thread
{
public:
    explicit LoopExporter (Engine& e) : Thread ("StarLooper export"), engine (e) {}
    ~LoopExporter() override            { stopThread (10000); }

    static File defaultFolder();        // Music / Myshkin Labs / StarLooper loops

    // message thread. The files go into a new folder with the date and time, inside this one.
    void start (const File& baseFolder);
    bool isBusy() const                 { return busy.load(); }

    struct Result { int files = 0; File folder; String error; };
    Result lastResult() const           { const ScopedLock sl (lock); return result; }
    std::atomic<uint32> finished { 0 };         // goes up when an export is done or has failed

    // One loop the way it sounds: in the direction you hear, starting at its start position, and with the
    // same tiny fade where the loop's ends meet. Without Level and Pan.
    static void render (const Engine::Snapshot&, int track, AudioBuffer<float>& dest);

private:
    void run() override;
    Result exportNow();

    Engine& engine;
    File base;
    CriticalSection lock;
    Result result;
    std::atomic<bool> busy { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoopExporter)
};

} // namespace looper
