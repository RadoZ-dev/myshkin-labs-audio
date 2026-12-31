#include "Tape.h"

namespace thm
{
std::shared_ptr<const Tape> Tape::read (AudioFormatManager& formats, const String& path, const std::function<bool()>& stop)
{
    auto t = std::make_shared<Tape>();
    t->path = path;
    const File f (path);

    if (! f.existsAsFile())
    {
        t->error = "not found";
        return t;
    }

    std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (f));

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels == 0 || reader->lengthInSamples <= 0)
    {
        t->error = "can't be read";
        return t;
    }

    t->rate = reader->sampleRate;
    const int64 most = (int64) (maxMinutes * 60.0 * t->rate);
    const int n = (int) jmin (most, reader->lengthInSamples);
    t->cut = reader->lengthInSamples > most;
    t->audio.setSize (2, n);

    for (int pos = 0; pos < n; pos += 65536)
    {
        if (stop())
            return {};

        // a mono file comes back on both sides
        if (! reader->read (&t->audio, pos, jmin (65536, n - pos), pos, true, true))
        {
            t->error = "can't be read";
            return t;
        }
    }

    for (int c = 0; c < columns; ++c)
    {
        const int a = (int) ((int64) n * c / columns), b = (int) ((int64) n * (c + 1) / columns);
        t->peaks[(size_t) c] = b > a ? t->audio.getMagnitude (a, b - a) : 0.0f;
    }

    // one broken sample in a float file would stay in the effects after it
    for (int ch = 0; ch < 2; ++ch)
        for (auto *x = t->audio.getWritePointer (ch), *end = x + n; x != end; ++x)
            if (! std::isfinite (*x))
                *x = 0.0f;

    return t;
}

Library::Library() : Thread ("Thumbelina tapes")
{
    formats.registerBasicFormats();
}

Library::~Library()     { stopThread (10000); }

void Library::want (const StringArray& paths)
{
    std::vector<std::shared_ptr<const Tape>> dead;          // freed after the lock is
    bool missing = false;

    {
        const ScopedLock sl (lock);
        wanted = paths;

        for (auto i = tapes.begin(); i != tapes.end();)
        {
            if (wanted.contains (i->first))     { ++i; continue; }
            dead.push_back (i->second);
            i = tapes.erase (i);
        }

        for (auto& p : wanted)
            missing = missing || tapes.count (p) == 0;
    }

    if (missing)
    {
        if (! isThreadRunning())
            startThread();

        notify();
    }
}

std::shared_ptr<const Tape> Library::get (const String& path) const
{
    const ScopedLock sl (lock);
    const auto i = tapes.find (path);
    return i != tapes.end() ? i->second : nullptr;
}

void Library::run()
{
    while (! threadShouldExit())
    {
        String next;

        {
            const ScopedLock sl (lock);

            for (auto& p : wanted)
                if (tapes.count (p) == 0)
                {
                    next = p;
                    break;
                }
        }

        if (next.isEmpty())
        {
            wait (-1);
            continue;
        }

        auto tape = Tape::read (formats, next, [this, &next]
        {
            const ScopedLock sl (lock);
            return threadShouldExit() || ! wanted.contains (next);
        });

        const ScopedLock sl (lock);

        if (tape != nullptr && wanted.contains (next))
            tapes[next] = std::move (tape);
    }
}
} // namespace thm
