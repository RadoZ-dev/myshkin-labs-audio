#include "LoopExport.h"

namespace looper
{

File LoopExporter::defaultFolder()
{
    return File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Myshkin Labs").getChildFile ("StarLooper loops");
}

void LoopExporter::start (const File& baseFolder)
{
    if (busy.exchange (true))
        return;

    stopThread (1000);                  // the last one is finished, its thread may just be ending
    base = baseFolder;
    startThread();
}

void LoopExporter::run()
{
    const auto r = exportNow();

    {
        const ScopedLock sl (lock);
        result = r;
    }

    busy = false;
    ++finished;
}

LoopExporter::Result LoopExporter::exportNow()
{
    Result r;
    engine.requestSnapshot();

    for (int i = 0; i < 300 && ! engine.snapshotReady() && ! threadShouldExit(); ++i)
        wait (10);

    if (! engine.snapshotReady())
    {
        engine.cancelSnapshot();
        r.error = "StarLooper isn't getting any audio at the moment, so it can't read its loops.\n\n"
                  "Check that the audio device is on (or, in a DAW or GuitaRack, that the plugin is), then try again.";
        return r;
    }

    const auto& snap = engine.getSnapshot();
    const auto folder = base.getChildFile (Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S")).getNonexistentSibling();

    // 100 BPM, 99.43 BPM
    String tempo;

    if (snap.bpm > 0.0)
    {
        tempo = String (snap.bpm, 2);
        tempo = " - " + (tempo.endsWith (".00") ? tempo.dropLastCharacters (3) : tempo) + " BPM";
    }

    AudioBuffer<float> audio;

    for (int k = 0; k < numTracks && r.error.isEmpty() && ! threadShouldExit(); ++k)
    {
        if (snap.loops[(size_t) k].length <= 0)
            continue;

        render (snap, k, audio);

        const auto file = folder.getChildFile ("Loop " + String (k + 1) + tempo + ".wav");
        folder.createDirectory();
        std::unique_ptr<OutputStream> stream = file.createOutputStream();
        std::unique_ptr<AudioFormatWriter> wav;

        // floating point: a loop with many overdubs can go over 0 dB, and this way nothing is cut off
        if (stream != nullptr)
            wav = WavAudioFormat().createWriterFor (stream, AudioFormatWriterOptions()
                                                              .withSampleRate (snap.sampleRate)
                                                              .withNumChannels (2)
                                                              .withBitsPerSample (32)
                                                              .withSampleFormat (AudioFormatWriterOptions::SampleFormat::floatingPoint));

        const bool ok = wav != nullptr && wav->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()) && wav->flush();
        wav.reset();

        if (ok && file.getSize() >= (int64) audio.getNumSamples() * 8)
            ++r.files;
        else
            r.error = "Could not write " + file.getFullPathName() + "\n\nIs the disk full, or the folder read-only?";
    }

    engine.releaseSnapshot();
    r.folder = folder;

    if (r.files == 0 && r.error.isEmpty())
        r.error = "There are no loops to export.";

    return r;
}

void LoopExporter::render (const Engine::Snapshot& snap, int k, AudioBuffer<float>& dest)
{
    const auto& loop = snap.loops[(size_t) k];
    const int L = loop.length;
    dest.setSize (2, L, false, false, true);

    for (int ch = 0; ch < 2; ++ch)
    {
        const float* in = loop.audio.getReadPointer (ch);
        float* out = dest.getWritePointer (ch);

        for (int i = 0, pos = loop.start; i < L; ++i)
        {
            out[i] = in[loop.reverse ? L - 1 - pos : pos] * Engine::seamGain (pos, L, snap.seamFade);

            if (++pos == L)
                pos = 0;
        }
    }
}

} // namespace looper
