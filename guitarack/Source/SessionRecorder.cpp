#include "SessionRecorder.h"

namespace rack
{

constexpr int64 minFreeBytes = 300 * 1024 * 1024;

SessionRecorder::~SessionRecorder()
{
    stop();
    thread.stopThread (5000);
}

File SessionRecorder::defaultFolder()
{
    return File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Myshkin Labs").getChildFile ("Recordings");
}

void SessionRecorder::say (const String& s)
{
    text = s;
    ++messageCount;
}

bool SessionRecorder::start (double sampleRate)
{
    const ScopedLock sl (control);

    if (recording.load())
        return true;

    if (const auto r = folder.createDirectory(); r.failed())
    {
        say ("Can't record: could not make the folder " + folder.getFullPathName());
        return false;
    }

    // 0 can also mean "don't know", so let that one try
    if (const auto space = folder.getBytesFreeOnVolume(); space > 0 && space < minFreeBytes)
    {
        say ("Can't record: the disk is almost full");
        return false;
    }

    const auto target = folder.getChildFile (Time::getCurrentTime().formatted ("GuitaRack %Y-%m-%d %H-%M-%S") + ".wav")
                              .getNonexistentSibling();
    std::unique_ptr<OutputStream> stream = target.createOutputStream (1 << 17);

    std::unique_ptr<AudioFormatWriter> wav;

    if (stream != nullptr)
        wav = WavAudioFormat().createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                                                  .withNumChannels (2)
                                                                                  .withBitsPerSample (24));
    if (wav == nullptr)
    {
        say ("Can't record: could not write to " + target.getFullPathName());
        return false;
    }

    if (! thread.isThreadRunning())
        thread.startThread();

    writer = std::make_unique<AudioFormatWriter::ThreadedWriter> (wav.release(), thread, (int) (sampleRate * 8.0));
    writer->setFlushInterval ((int) (sampleRate * 5.0));    // after a crash or power cut, all but the last seconds is playable

    file = target;
    samples = 0;
    dropped = 0;
    rate = sampleRate;
    lastDiskCheck = Time::getMillisecondCounter();

    {
        const SpinLock::ScopedLockType l (writerLock);
        active = writer.get();
    }

    recording = true;
    say ("Recording to " + target.getFullPathName());
    return true;
}

void SessionRecorder::stop (const String& why)
{
    const ScopedLock sl (control);

    if (! recording.load())
        return;

    {
        const SpinLock::ScopedLockType l (writerLock);
        active = nullptr;
    }

    writer.reset();                     // writes what's left and completes the file
    recording = false;

    const int secs = roundToInt (seconds());
    String s = (why.isEmpty() ? String() : why + "  ") + "Saved " + file.getFullPathName()
             + "  (" + String (secs / 60) + ":" + String (secs % 60).paddedLeft ('0', 2) + ")";

    if (file.getSize() < samples.load() * 6)
        s = why + "  The recording is incomplete, the disk may have failed: " + file.getFullPathName();
    else if (dropped.load() > 0)
        s << "  - " << String ((double) dropped.load() / rate.load(), 1) << " s are missing: the disk was too slow";

    say (s.trimStart());
}

void SessionRecorder::service (double sampleRate)
{
    if (const int w = wanted.exchange (-1); w == 1)
        start (sampleRate);
    else if (w == 0)
        stop();

    if (recording.load() && Time::getMillisecondCounter() - lastDiskCheck > 5000)
    {
        lastDiskCheck = Time::getMillisecondCounter();

        if (const auto space = getFile().getBytesFreeOnVolume(); space > 0 && space < minFreeBytes)
            stop ("Stopped recording: the disk is almost full.");
    }
}

//==============================================================================
void SessionRecorder::write (const AudioBuffer<float>& b, int numChannels)
{
    if (! recording.load() || numChannels <= 0)
        return;

    const SpinLock::ScopedTryLockType l (writerLock);

    if (! l.isLocked() || active == nullptr)
        return;

    const int n = b.getNumSamples();
    const float* chans[2] = { b.getReadPointer (0), b.getReadPointer (numChannels > 1 ? 1 : 0) };

    if (active->write (chans, n))  samples += n;
    else                           dropped += n;
}

void SessionRecorder::footswitch (bool down, double now)
{
    const int w = wanted.load();
    const bool on = w >= 0 ? w == 1 : recording.load();

    if (down)
    {
        lastDown = now;
        startedByPress = ! on;

        if (! on)            wanted = 1;
        else if (momentary)  wanted = 0;
        // else: a latching switch that's catching up with the mouse. If it's a momentary one, its release tells
    }
    else if (on)
    {
        if (momentary)
            return;

        if (now - lastDown < 1.0)
        {
            momentary = true;

            if (! startedByPress)
                wanted = 0;
        }
        else
        {
            wanted = 0;
        }
    }
}

} // namespace rack
