#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace rack
{
using namespace juce;

// Records what comes out of GuitaRack to a WAV file, for as long as you like.
// The audio thread only fills a buffer; a thread of its own writes it to disk.
class SessionRecorder
{
public:
    SessionRecorder() = default;
    ~SessionRecorder();

    static File defaultFolder();        // Music / Myshkin Labs / Recordings
    File folder = defaultFolder();

    // ---- message thread ------------------------------------------------------------
    bool start (double sampleRate);     // false: see message()
    void stop (const String& why = {});
    void service (double sampleRate);   // from a timer: footswitch presses, disk space

    bool   isRecording() const          { return recording.load(); }
    double getSampleRate() const        { return rate.load(); }
    double seconds() const              { return (double) samples.load() / jmax (1.0, rate.load()); }
    File   getFile() const              { const ScopedLock sl (control); return file; }
    String message() const              { const ScopedLock sl (control); return text; }
    std::atomic<uint32> messageCount { 0 };     // changes with every new message

    // ---- audio thread --------------------------------------------------------------
    void write (const AudioBuffer<float>&, int numChannels);

    // One switch starts and stops. Latching switches (on / off) and momentary ones (press / release) both
    // work: a release right after the press isn't a stop.
    void footswitch (bool down, double timeSeconds);

private:
    void say (const String&);

    CriticalSection control;            // start / stop / messages; never taken by the audio thread
    File file;
    String text;
    uint32 lastDiskCheck = 0;

    TimeSliceThread thread { "GuitaRack recorder" };
    std::unique_ptr<AudioFormatWriter::ThreadedWriter> writer;
    SpinLock writerLock;                // held for a moment while `active` changes
    AudioFormatWriter::ThreadedWriter* active = nullptr;

    std::atomic<bool>   recording { false };
    std::atomic<int64>  samples { 0 }, dropped { 0 };
    std::atomic<double> rate { 48000.0 };

    std::atomic<int> wanted { -1 };     // from the footswitch: 1 start, 0 stop, -1 nothing
    bool   momentary = false, startedByPress = false;       // audio thread
    double lastDown = -10.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SessionRecorder)
};

} // namespace rack
