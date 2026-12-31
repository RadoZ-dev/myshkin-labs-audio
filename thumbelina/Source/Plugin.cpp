#include "Plugin.h"

namespace thm
{
static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    l.number (id::speed, "Tape speed", { -24.0f, 24.0f, 0.01f }, 0.0f, [] (float x, int)
    {
        const auto times = String (std::pow (2.0f, x / 12.0f), 2) + "x";

        if (std::abs (x) < 0.005f)
            return times;

        return times + (x > 0.0f ? "  +" : "  ") + (std::abs (x - std::round (x)) < 0.005f ? String (roundToInt (x)) : String (x, 1));
    });
    l.number (id::spin, "Spin", { 0.0f, 4.0f, 0.001f, 0.5f }, 0.0f, [] (float x, int n) { return x <= 0.005f ? String ("at once") : L::seconds (x, n); });
    l.number (id::start, "Start", { 0.0f, 1.0f, 0.00001f }, 0.0f, [] (float x, int) { return String (x * 100.0f, 1) + "%"; });
    l.number (id::end, "End", { 0.0f, 1.0f, 0.00001f }, 1.0f, [] (float x, int) { return String (x * 100.0f, 1) + "%"; });
    l.number (id::wow, "Wow", { 0.0f, 1.0f, 0.001f }, 0.0f, L::percent);
    l.number (id::hiss, "Hiss", { 0.0f, 1.0f, 0.001f }, 0.0f, L::percent);
    l.number (id::dry, "Input", { 0.0f, 1.5f, 0.001f }, 1.0f, L::percent);
    l.number (id::wet, "Tape", { 0.0f, 1.5f, 0.001f }, 1.0f, L::percent);
    l.choice (id::atEnd, "At the end", { "Loop", "Stop", "Next tape" }, 0);
    l.whole (id::tape, "Tape number", 1, Thumbelina::maxTapes, 1, [] (int v, int) { return String (v); });
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::play, "Play", false);
    l.toggle (id::held, "Play while held", false);
    l.toggle (id::reverse, "Backwards", false);
    l.toggle (id::restart, "FROM THE TOP (footswitch)", false);
    l.toggle (id::prev, "TAPE BEFORE (footswitch)", false);
    l.toggle (id::next, "TAPE AFTER (footswitch)", false);
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "Thumbelina";
    s.extension = "thmpreset";
    s.switches = { { "Effect on/off", id::on, true }, { "PLAY", id::play, true }, { "WHILE HELD", id::held, true, false, true },
                   { "FROM THE TOP", id::restart, false }, { "TAPE BEFORE", id::prev, false }, { "TAPE AFTER", id::next, false },
                   { "BACKWARDS", id::reverse, true } };
    s.knobs = { id::speed, id::spin, id::start, id::end, id::wow, id::hiss, id::dry, id::wet };
    s.notInPresets = { id::start, id::end, id::tape };          // these belong to the tapes
    s.factory = {
        { "01 As recorded",      {} },
        { "02 One phrase",       { { id::atEnd, 1 } } },
        { "03 One after another", { { id::atEnd, 2 } } },
        { "04 Old radio",        { { id::wow, 0.35f }, { id::hiss, 0.55f } } },
        { "05 Very small voice", { { id::speed, 7.0f } } },
        { "06 Giant",            { { id::speed, -7.0f }, { id::wow, 0.1f } } },
        { "07 Heavy reels",      { { id::spin, 1.6f }, { id::wow, 0.15f } } },
        { "08 Tired batteries",  { { id::speed, -2.0f }, { id::spin, 2.5f }, { id::wow, 0.9f }, { id::hiss, 0.4f } } },
    };
    return s;
}

Thumbelina::Thumbelina() : PluginBase (describe(), parameters()) {}

void Thumbelina::render (AudioBuffer<float>& io, int numIn)
{
    Settings s;
    s.semitones = value (id::speed);    s.spin = value (id::spin);      s.start = value (id::start);    s.end = value (id::end);
    s.wow = value (id::wow);            s.hiss = value (id::hiss);      s.dry = value (id::dry);        s.wet = value (id::wet);
    s.atEnd = (AtEnd) jlimit (0, 2, roundToInt (value (id::atEnd)));
    s.on = switchOn (swOn);             s.play = switchOn (swPlay);     s.held = switchOn (swHeld);
    s.reverse = switchOn (swReverse);   s.wetOnly = wetOnly();
    player.process (io, numIn, s);
}

void Thumbelina::tapped (int index)
{
    if (index == swRestart)
    {
        player.restart();
        setSwitch (swPlay, true);
    }

    if (index == swPrev)  --tapeSteps;
    if (index == swNext)  ++tapeSteps;
}

//==============================================================================
void Thumbelina::add (const StringArray& paths)
{
    StringArray files;

    for (auto& p : paths)
    {
        if (const File f (p); f.isDirectory())
        {
            auto inside = f.findChildFiles (File::findFiles, false, library.wildcard());
            inside.sort();

            for (auto& i : inside)
                files.add (i.getFullPathName());
        }
        else if (WildcardFileFilter (library.wildcard(), {}, {}).isFileSuitable (f))
        {
            files.add (p);
        }
    }

    int first = -1;

    {
        const ScopedLock sl (listLock);

        for (auto& f : files)
            if ((int) list.size() < maxTapes)
            {
                if (first < 0) first = (int) list.size();
                list.push_back ({ f });
            }
    }

    if (first >= 0)
        choose (first);

    askForTapes();
}

void Thumbelina::removeCurrent()
{
    const int i = chosen();
    int left = 0;

    {
        const ScopedLock sl (listLock);

        if (! isPositiveAndBelow (i, (int) list.size()))
            return;

        list.erase (list.begin() + i);
        left = (int) list.size();
        currentIndex = -1;                      // whatever is there now, take it from the list again
    }

    if (i >= left && left > 0)
        choose (left - 1);

    askForTapes();
}

void Thumbelina::stepTape (int delta)
{
    const auto all = tapes();
    const int n = (int) all.size();

    if (n == 0)
        return;

    int i = jlimit (0, n - 1, chosen());

    for (int tries = 0; tries < n; ++tries)     // past the ones that can't be read
    {
        i = ((i + delta) % n + n) % n;
        const auto t = library.get (all[(size_t) i].path);

        if (t == nullptr || t->error.isEmpty())
            break;
    }

    if (i == chosen())      player.restart();   // the only one
    else                    choose (i);
}

void Thumbelina::keepRegion()
{
    const ScopedLock sl (listLock);

    if (isPositiveAndBelow (currentIndex, (int) list.size()) && list[(size_t) currentIndex].path == currentPath)
    {
        list[(size_t) currentIndex].start = value (id::start);
        list[(size_t) currentIndex].end = value (id::end);
    }
}

void Thumbelina::askForTapes()
{
    const auto all = tapes();
    const int n = (int) all.size(), i = chosen();
    StringArray want;

    if (isPositiveAndBelow (i, n))
        for (int d : { 0, 1, n - 1 })           // the next and the one before, so they come at once
            want.addIfNotAlreadyThere (all[(size_t) ((i + d) % n)].path);

    library.want (want);
}

void Thumbelina::onTimer()
{
    player.clean();

    if (player.stopped.exchange (false))
        setParameter (id::play, 0.0f);

    if (player.wantsNext.exchange (false))
        stepTape (1);

    if (const int steps = tapeSteps.exchange (0); steps != 0)
        stepTape (steps);

    // ---- is the right tape in? ----
    const auto all = tapes();
    const int i = chosen();
    const bool there = isPositiveAndBelow (i, (int) all.size());
    const String path = there ? all[(size_t) i].path : String();

    if (i != currentIndex || path != currentPath)
    {
        if (currentIndex >= 0)
            keepRegion();

        const bool nothing = path.isEmpty() && currentPath.isEmpty();
        currentIndex = i;
        currentPath = path;
        askForTapes();

        if (! nothing)
        {
            const auto entry = there ? tapes()[(size_t) i] : Entry();
            player.holdRegion();
            setParameter (id::start, entry.start);
            setParameter (id::end, entry.end);
            current = nullptr;
            waiting = there;

            if (! there)
                player.insert (nullptr);
        }
    }

    if (waiting)
        if (auto t = library.get (currentPath))
        {
            current = t;
            waiting = false;
            player.insert (std::move (t));
        }
}

//==============================================================================
void Thumbelina::getStateInformation (MemoryBlock& dest)
{
    if (! waiting)
        keepRegion();

    XmlElement xml ("Tapes");

    for (auto& t : tapes())
    {
        auto* e = xml.createNewChildElement ("T");
        e->setAttribute ("path", t.path);
        e->setAttribute ("start", (double) t.start);
        e->setAttribute ("end", (double) t.end);
    }

    params.state.setProperty ("tapes", xml.toString (XmlElement::TextFormat().singleLine().withoutHeader()), nullptr);
    PluginBase::getStateInformation (dest);
}

void Thumbelina::setStateInformation (const void* data, int size)
{
    PluginBase::setStateInformation (data, size);
    std::vector<Entry> read;

    if (const auto xml = parseXML (params.state["tapes"].toString()))
        for (auto* e : xml->getChildIterator())
            if ((int) read.size() < maxTapes)
                read.push_back ({ e->getStringAttribute ("path"), (float) e->getDoubleAttribute ("start", 0.0), (float) e->getDoubleAttribute ("end", 1.0) });

    {
        const ScopedLock sl (listLock);
        list = std::move (read);
        currentIndex = -1;                      // the timer puts the tape in
    }

    // a rig that starts talking by itself when it's opened is no fun on a stage
    setParameter (id::play, 0.0f);
    setParameter (id::held, 0.0f);
}
} // namespace thm

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new thm::Thumbelina(); }
