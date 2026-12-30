#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>

// The looper itself: three tracks, no GUI code. The plugin feeds it audio, the
// current parameter values and the host tempo; the UI sends button presses through
// a lock-free command queue and reads the status atomics.
namespace looper
{
using namespace juce;

constexpr int numTracks = 3;
constexpr double maxLoopSeconds = 60.0;

enum class State : int
{
    empty = 0,      // nothing recorded
    armed,          // waiting to record (next bar/loop, or auto-record threshold)
    recording,      // first pass
    finishing,      // still recording until the length snaps to the loop/bar grid
    playing,
    overdubbing,
    stopped,        // has a loop, silent
    waiting         // has a loop, waiting to start (quantize / serial switch)
};

enum InputSource  { inFirst = 0, inSecond, inBoth, inStereo, inSidechain };
enum Measure      { measAuto = 0, measFree, meas1, meas2, meas4, meas8, meas16 };
enum RecAction    { recToPlay = 0, recToDub };
enum StartMode    { startImmediate = 0, startFadeIn };
enum StopMode     { stopImmediate = 0, stopLoopEnd, stopFadeOut };
enum PlayMode     { modeParallel = 0, modeSerial, modeChain };
enum SwitchMode   { switchImmediate = 0, switchLoopEnd };

enum Command : int { cmdRecPlay = 0, cmdStop, cmdClear, cmdUndoRedo, cmdUndo, cmdRedo, cmdAllStartStop };

// Current parameter values, copied from the plugin's parameters once per block.
struct TrackSettings
{
    int   input = inFirst;
    float level = 1.0f;         // 0..2
    float pan = 0.0f;           // -1..1
    bool  reverse = false;
    bool  oneShot = false;
    int   measure = measAuto;
    int   recAction = recToPlay;
    int   startMode = startImmediate;
    int   stopMode = stopImmediate;
    bool  quantize = true;
    int   repeats = 1;          // chain mode: passes before moving to the next track
};

struct Settings
{
    std::array<TrackSettings, numTracks> track;
    int   playMode = modeParallel;
    int   switchMode = switchLoopEnd;
    bool  sync = true;
    bool  dryThrough = true;
    bool  autoRecord = false;
    float autoRecordDb = -36.0f;
    float fadeSeconds = 1.0f;
    float manualBpm = 100.0f;   // used for fixed-bar lengths when no host tempo and no loop yet
    float loopsLevel = 1.0f;
};

// What the UI shows.
struct TrackStatus
{
    std::atomic<int>   state { 0 };
    std::atomic<float> progress { 0.0f };       // 0..1 position in the loop
    std::atomic<float> seconds { 0.0f };        // loop length (or recorded so far)
    std::atomic<bool>  canUndo { false }, canRedo { false };
    std::atomic<bool>  stopAtEnd { false };
    std::atomic<float> level { 0.0f };
};

class Engine
{
public:
    Engine();

    void prepare (double sampleRate, int maxBlockSize);     // allocates (message thread)
    void reset();                                           // clears all loops

    // audio thread
    void process (AudioBuffer<float>& io, int numMainIn, const AudioBuffer<float>* sidechain,
                  const Settings&, double hostBpm, double hostPpq, bool hostPlaying);

    // The loops' own clock, for GuitaRack to follow: position in quarter notes right after the last
    // process() call. False while there's no loop. Audio thread.
    bool getClock (double& bpmOut, double& beatOut) const;

    // UI / message thread: queue a button press (track -1 for global commands)
    void post (int track, Command);

    // audio thread (footswitch parameters): handled at the start of the next process() call
    void postFromAudioThread (int track, Command);

    // A copy of all loops, for exporting them while they play. The audio thread makes it, a bit per block:
    // request, wait until it's ready, use it, release it. One user at a time, never the audio thread.
    struct Snapshot
    {
        struct Loop
        {
            AudioBuffer<float> audio;
            int    length = 0;          // 0 = no loop
            int    start = 0;           // position to begin at, so that the loops fit together as they play
            bool   reverse = false;
            int    copied = 0;
            uint32 version = 0;
        };

        std::array<Loop, numTracks> loops;
        double bpm = 0.0, sampleRate = 48000.0;
        int    seamFade = 96;
    };

    void requestSnapshot();                                 // allocates
    bool snapshotReady() const              { return snapPhase.load (std::memory_order_acquire) == snapReady; }
    const Snapshot& getSnapshot() const     { return snap; }
    void releaseSnapshot();
    void cancelSnapshot();                                  // no audio came: forget the request

    // the short fade in and out where a loop's ends meet
    static float seamGain (int pos, int length, int fade)
    {
        return jmin (1.0f, (float) jmin (pos, length - 1 - pos) / (float) fade + 0.02f);
    }

    std::array<TrackStatus, numTracks> status;
    std::atomic<float> bpm { 0.0f };            // tempo in use (0 = none yet)
    std::atomic<int>   bpmSource { 0 };         // 0 none, 1 host, 2 from first loop, 3 manual
    std::atomic<float> inputLevel { 0.0f };
    std::atomic<int>   chainTrack { -1 };

    // for tests
    int    getLength (int t) const          { return tracks[(size_t) t].length; }
    State  getState (int t) const           { return tracks[(size_t) t].state; }
    float  sample (int t, int ch, int i) const { return tracks[(size_t) t].buf.getSample (ch, i); }
    int64  getNow() const                   { return now; }

private:
    struct Track
    {
        AudioBuffer<float> buf, undo;
        int    length = 0;
        int64  origin = 0;          // time at which loop position 0 plays
        int64  recStart = 0;
        int64  recTarget = -1;      // finishing: stop recording here
        int64  actionAt = -1;       // armed / waiting: when to start
        State  state = State::empty;
        float  gain = 0.0f, gainTarget = 0.0f, gainStep = 1.0f;
        bool   stopWhenSilent = false;
        bool   stopAfterRecord = false;
        float  lastL = 0.0f, lastR = 0.0f;      // smoothed level x pan
        bool   stopAtLoopEnd = false;
        bool   startWithFade = false;
        bool   alignToGrid = true;
        int64  lastPass = 0;
        int    passesDone = 0;

        // undo: before overdubbing a sample, its old value is copied to `undo`
        bool   undoValid = false, redoValid = false;
        bool   copying = false;
        int    copyStart = 0, copyDir = 1, copied = 0;

        uint32 version = 0;         // changes when the loop is replaced: recorded, cleared, undone
    };

    struct Cmd { int track; Command cmd; };

    void handle (int track, Command, const Settings&, int64 t);
    void handleRecPlay (int k, const Settings&, int64 t);
    void handleStop (int k, const Settings&, int64 t, bool forceImmediate = false);
    void startPlayback (int k, const Settings&, int64 t, bool fromTop);
    void scheduleStart (int k, const Settings&, int64 t);
    void beginRecording (int k, const Settings&, int64 t);
    void stopRecording (int k, const Settings&, int64 t, bool thenStop);
    static double guessBpm (double loopSeconds);
    void finalizeRecording (int k, const Settings&, int64 t);
    void beginOverdub (int k, int64 t, bool reverse);
    void finishUndoCopy (int k);
    void copyUndo (Track&, int needed);
    void ensureCopied (Track&, int idx, int dir);
    void processChunk (AudioBuffer<float>& io, int offset, int n, int numMainIn,
                       const AudioBuffer<float>* side, const Settings&);
    void clearTrack (int k);
    void undo (int k);
    void redo (int k);
    void allStartStop (const Settings&, int64 t);
    void onLoopWrap (int k, const Settings&, int64 t);

    void beginSnapshotOf (int k, const Settings&);
    void continueSnapshot (const Settings&, int blockSize);

    double gridUnit (const Settings&) const;
    int64 downbeat (int k, const Settings&) const;
    bool  onGrid (int k, const Settings&) const;
    void  moveLoops (int lead, const Settings&, int64 t);
    int64 quantize (int64 t, const Settings&, bool trackQuantize) const;
    bool  anyRunning() const;
    int   nextNonEmpty (int after) const;
    int   readIndex (const Track&, int64 t, bool reverse) const;
    double barSamples (const Settings&) const;

    std::array<Track, numTracks> tracks;
    double sr = 48000.0;
    int capacity = 0;
    int64 now = 0;

    int   masterTrack = -1;
    int   masterLen = 0;
    int64 gridOrigin = 0;
    bool  gridValid = false;
    double hostBpm = 0.0, loopBpm = 0.0;
    bool  hostGrid = false;
    int   chainIndex = -1;
    float autoRecLin = 0.0f;
    int   seamFade = 96;

    enum { snapIdle = 0, snapRequested, snapCopying, snapReady };
    std::atomic<int> snapPhase { snapIdle };
    Snapshot snap;

    AbstractFifo fifo { 256 };
    std::array<Cmd, 256> cmds;
    SpinLock postLock;
    std::array<Cmd, 32> audioCmds;
    int numAudioCmds = 0;
    AudioBuffer<float> scratchIn, scratchSide, scratchOut;

    JUCE_DECLARE_NON_COPYABLE (Engine)
};

String stateName (State);

} // namespace looper
