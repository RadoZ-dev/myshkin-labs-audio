#include "Plugin.h"

namespace sonya
{
using namespace brand;

const char* id::band (int index, int field)
{
    static const auto names = []
    {
        static const char* const fields[] = { "type", "on", "freq", "depth", "q", "slope", "focus" };
        std::array<std::array<std::string, bandFields>, Settings::maxBands> n;
        for (size_t b = 0; b < n.size(); ++b)
            for (size_t f = 0; f < bandFields; ++f)
                n[b][f] = "b" + std::to_string (b + 1) + fields[f];
        return n;
    }();
    return names[(size_t) index][(size_t) field].c_str();
}

static const StringArray bandNames { "(none)", "Low cut", "Low shelf", "Bell", "High shelf", "High cut", "Bandpass", "Band reject", "Tilt" };
static const StringArray slopeNames { "6 dB/oct", "12 dB/oct", "24 dB/oct", "48 dB/oct" };

static String signedNumber (float x, int places)    { return (x > 0 ? "+" : "") + String (x, places); }
static String decibels (float x, int)               { return signedNumber (std::abs (x) < 0.05f ? 0.0f : x, 1) + " dB"; }
static String plain (float x, int)                  { return String (x, 1); }

static String sideText (float x, const char* low, const char* high)
{
    return std::abs (x) < 0.005f ? String ("both") : String (roundToInt (std::abs (x) * 100.0f)) + "% " + (x < 0 ? low : high);
}

// 6300, 6.3k, 6k3 and 6.3 kHz are all the same
static float hertzFromText (const String& text)
{
    auto t = text.toLowerCase().replaceCharacter (',', '.').retainCharacters ("0123456789.k");
    const int k = t.indexOfChar ('k');
    if (k < 0) return t.getFloatValue();
    if (k < t.length() - 1 && ! t.substring (0, k).containsChar ('.')) return (t.substring (0, k) + "." + t.substring (k + 1)).getFloatValue() * 1000.0f;
    return t.substring (0, k).getFloatValue() * 1000.0f;
}

static NormalisableRange<float> hertzRange()
{
    return { 20.0f, 20000.0f, [] (float a, float b, float t) { return a * std::pow (b / a, t); },
                              [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
                              [] (float a, float b, float v) { return jlimit (a, b, v); } };
}

static mysh::Layout parameters()
{
    mysh::Layout l;
    using L = mysh::Layout;
    const NormalisableRange<float> ten { 0.0f, 10.0f, 0.01f }, tilt { -10.0f, 10.0f, 0.01f };
    const auto tiltText = [] (float x, int) { return std::abs (x) < 0.05f ? String ("0") : signedNumber (x, 1); };

    l.choice (id::mode, "Mode", { "Soft", "Hard" }, 0);
    l.number (id::depth, "Depth", ten, 3.0f, plain);
    l.number (id::detail, "Detail", ten, 5.0f, plain);
    l.number (id::attack, "Attack", ten, 3.0f, plain);
    l.number (id::release, "Release", ten, 3.0f, plain);
    l.number (id::detailLow, "Detail, lows", tilt, 0.0f, tiltText);
    l.number (id::attackLow, "Attack, lows", tilt, 0.0f, tiltText);
    l.number (id::releaseLow, "Release, lows", tilt, 0.0f, tiltText);
    l.number (id::detailHigh, "Detail, highs", tilt, 0.0f, tiltText);
    l.number (id::attackHigh, "Attack, highs", tilt, 0.0f, tiltText);
    l.number (id::releaseHigh, "Release, highs", tilt, 0.0f, tiltText);
    l.choice (id::stereo, "Stereo", { "Left / right", "Mid / side" }, 0);
    l.number (id::link, "Link", { 0.0f, 1.0f, 0.001f }, 1.0f, L::percent);
    l.number (id::focus, "Focus", { -1.0f, 1.0f, 0.001f }, 0.0f, [] (float x, int) { return sideText (x, "L / M", "R / S"); });
    l.number (id::maxCut, "Max cut", { 0.5f, 40.0f, 0.1f, 0.5f }, 40.0f, [] (float x, int) { return x > 39.9f ? String ("no limit") : String (x, 1) + " dB"; });
    l.number (id::trim, "Wet trim", { -18.0f, 18.0f, 0.1f }, 0.0f, decibels);
    l.number (id::mix, "Mix", { 0.0f, 1.0f, 0.001f }, 1.0f, L::percent);
    l.number (id::out, "Out", { -24.0f, 24.0f, 0.1f }, 0.0f, decibels);
    l.choice (id::quality, "Quality", { "Normal", "High", "Ultra" }, 0);
    l.toggle (id::on, "Effect on", true);
    l.toggle (id::delta, "Delta", false);
    l.toggle (id::key, "Sidechain", false);
    l.toggle (id::keyListen, "Hear the sidechain", false);
    l.toggle (id::live, "Live (no delay)", true);
    l.toggle (id::linear, "Linear phase", false);
    l.toggle (id::ab, "A / B", false);

    for (int b = 0; b < Settings::maxBands; ++b)
    {
        const String n = "Band " + String (b + 1) + " ";
        l.choice (id::band (b, id::bandType), n + "shape", bandNames, bandNone);
        l.toggle (id::band (b, id::bandOn), n + "on", true);
        l.layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id::band (b, id::bandFreq), 1 }, n + "frequency", hertzRange(), 1000.0f,
                          AudioParameterFloatAttributes().withStringFromValueFunction (L::hertz).withValueFromStringFunction (hertzFromText)));
        l.number (id::band (b, id::bandDepth), n + "depth", { -20.0f, 20.0f, 0.1f }, 0.0f, decibels);
        l.number (id::band (b, id::bandQ), n + "Q", { 0.1f, 12.0f, 0.01f, 0.4f }, 1.0f, [] (float x, int) { return String (x, 2); });
        l.choice (id::band (b, id::bandSlope), n + "slope", slopeNames, 1);
        l.number (id::band (b, id::bandFocus), n + "focus", { -1.0f, 1.0f, 0.001f }, 0.0f, [] (float x, int) { return sideText (x, "L / M", "R / S"); });
    }
    return l;
}

static mysh::Spec describe()
{
    mysh::Spec s;
    s.folder = "Sonya";
    s.extension = "sonyapreset";
    s.sidechain = true;
    s.switches = { { "Effect on/off", id::on, true }, { "DELTA", id::delta, true }, { "SIDECHAIN", id::key, true, true }, { "Hear the sidechain", id::keyListen, true },
                   { "LIVE", id::live, true }, { "LINEAR", id::linear, true }, { "A / B", id::ab, false } };
    s.knobs = { id::depth, id::detail, id::attack, id::release, id::detailLow, id::attackLow, id::releaseLow, id::detailHigh, id::attackHigh, id::releaseHigh,
                id::link, id::focus, id::maxCut, id::trim, id::mix, id::out };
    for (int b = 0; b < Settings::maxBands; ++b)
        for (int f : { id::bandFreq, id::bandDepth })
            s.knobs.push_back (id::band (b, f));

    s.notInPresets = { id::quality };          // a preset change on stage mustn't change the delay or the load
    s.factory = {
        { "01 Quiet down",                  {} },
        { "02 Clean guitar without ice",    { { id::depth, 4 }, { id::detail, 5.5f }, { "b1type", bandPass }, { "b1freq", 3400 }, { "b1q", 0.7f } } },
        { "03 Fizz on the gain",            { { id::depth, 5 }, { id::detail, 7 }, { id::attack, 2 }, { "b1type", bandLowCut }, { "b1freq", 1800 }, { "b2type", bandHighShelf }, { "b2freq", 5000 }, { "b2depth", 4 } } },
        { "04 Cello with less piezo",       { { id::depth, 5 }, { id::detail, 4.5f }, { id::attack, 2 }, { id::release, 4 }, { "b1type", bandBell }, { "b1freq", 2200 }, { "b1depth", 5 }, { "b1q", 0.8f }, { "b2type", bandLowCut }, { "b2freq", 250 } } },
        { "05 Boomy room",                  { { id::depth, 5 }, { id::detail, 6 }, { id::release, 5 }, { "b1type", bandHighCut }, { "b1freq", 350 } } },
        { "06 Feedback watch",              { { id::depth, 8 }, { id::detail, 10 }, { id::attack, 3.5f }, { id::release, 7 }, { id::maxCut, 18 } } },
        { "07 Voice with a softer S",       { { id::depth, 5 }, { id::detail, 3 }, { id::attack, 0.5f }, { id::release, 2 }, { "b1type", bandPass }, { "b1freq", 6800 }, { "b1q", 1.0f } } },
        { "08 Make room for a voice",       { { id::mode, 1 }, { id::key, 1 }, { id::depth, 5 }, { id::detail, 1 }, { id::attack, 3 }, { id::release, 5 }, { id::maxCut, 6 }, { "b1type", bandPass }, { "b1freq", 1500 }, { "b1q", 0.4f } } },
        { "09 Beatbox without the ring",    { { id::mode, 1 }, { id::depth, 5 }, { id::detail, 7 }, { id::attack, 5 }, { id::release, 3 }, { id::maxCut, 12 } } },
        { "10 Whole mix barely touched",    { { id::depth, 1.5f }, { id::detail, 3.5f }, { id::attack, 4 }, { id::release, 5 }, { id::maxCut, 2.5f }, { "b1type", bandLowCut }, { "b1freq", 200 } } },
    };
    return s;
}

//==============================================================================
static const char* const rawIds[] = { id::mode, id::depth, id::detail, id::attack, id::release, id::detailLow, id::detailHigh, id::attackLow, id::attackHigh,
                                      id::releaseLow, id::releaseHigh, id::stereo, id::link, id::focus, id::maxCut, id::trim, id::mix, id::out, id::quality };

Sonya::Sonya() : PluginBase (describe(), parameters())
{
    for (auto* pid : rawIds)
        raw.push_back (params.getRawParameterValue (pid));

    for (int b = 0; b < Settings::maxBands; ++b)
        for (int f = 0; f < id::bandFields; ++f)
            rawBands[(size_t) b][(size_t) f] = params.getRawParameterValue (id::band (b, f));

    const StringArray notSound { id::on, id::delta, id::keyListen, id::live, id::linear, id::quality, id::ab, mysh::fsModeId, mysh::nextId, mysh::prevId };
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p); rp != nullptr && ! notSound.contains (rp->getParameterID()))
            sound.push_back (rp);

    settle();
    other.values = settled;
}

void Sonya::prepareEngine (double sr, int maxBlock)
{
    work.setSize (4, jmax (64, maxBlock));
    engine.prepare (sr);
    updateLatency();
}

Band Sonya::band (int i) const
{
    const auto& r = rawBands[(size_t) i];
    Band b;
    b.type  = roundToInt (r[id::bandType]->load());
    b.on    = r[id::bandOn]->load() > 0.5f;
    b.freq  = r[id::bandFreq]->load();
    b.depth = r[id::bandDepth]->load();
    b.q     = r[id::bandQ]->load();
    b.slope = roundToInt (r[id::bandSlope]->load());
    b.focus = r[id::bandFocus]->load();
    return b;
}

Settings Sonya::settings() const
{
    size_t i = 0;
    const auto next = [&] { return raw[i++]->load(); };
    Settings s;
    s.hard = next() > 0.5f;
    s.depth = next();           s.detail = next();          s.attack = next();      s.release = next();
    s.detailTilt[0] = next();   s.detailTilt[1] = next();   s.attackTilt[0] = next(); s.attackTilt[1] = next();
    s.releaseTilt[0] = next();  s.releaseTilt[1] = next();
    s.midSide = next() > 0.5f;
    s.link = next();            s.focus = next();
    s.maxCut = next();          s.trimDb = next();          s.mix = next();         s.outDb = next();
    s.quality = roundToInt (next());
    if (s.maxCut > 39.9f) s.maxCut = 100.0f;

    for (int b = 0; b < Settings::maxBands; ++b)
        s.bands[(size_t) b] = band (b);

    s.on = switchOn (swOn);     s.delta = switchOn (swDelta);
    s.key = switchOn (swKey);   s.keyListen = switchOn (swKeyListen);
    s.live = switchOn (swLive); s.linear = switchOn (swLinear);
    s.listen = listenBand.load();
    s.listenDelta = listenDelta.load();
    return s;
}

void Sonya::render (AudioBuffer<float>& io, int numIn)
{
    auto s = settings();
    keyMissing = s.key && side == nullptr;
    if (side == nullptr) s.key = false;

    const int total = io.getNumSamples(), size = work.getNumSamples(), outs = jmin (2, io.getNumChannels());

    for (int at = 0; at < total; at += size)
    {
        const int n = jmin (size, total - at);

        for (int c = 0; c < 2; ++c)
        {
            if (numIn > 0) work.copyFrom (c, 0, io, jmin (c, jmin (numIn, outs) - 1), at, n);
            else           work.clear (c, 0, n);

            if (s.key)     work.copyFrom (2 + c, 0, *side, jmin (c, side->getNumChannels() - 1), at, n);
        }

        engine.process (work.getWritePointer (0), work.getWritePointer (1), s.key ? work.getReadPointer (2) : nullptr, s.key ? work.getReadPointer (3) : nullptr, n, s);

        for (int c = 0; c < outs; ++c)
            io.copyFrom (c, at, work, c, 0, n);
    }
}

void Sonya::updateLatency()
{
    if (const int l = engine.latency (settings()); l != getLatencySamples())
        setLatencySamples (l);
}

//==============================================================================
int Sonya::addBand (int type, float hz, float depthDb)
{
    for (int b = 0; b < Settings::maxBands; ++b)
        if (band (b).type == bandNone)
        {
            const float values[] = { (float) type, 1.0f, hz, depthDb, 1.0f, 1.0f, 0.0f };
            for (int f = id::bandFields; --f >= 0;)         // the shape last: then it's all there at once
                setParameter (id::band (b, f), values[f]);
            return b;
        }
    return -1;
}

void Sonya::removeBand (int b)      { setParameter (id::band (b, id::bandType), (float) bandNone); }

Sonya::Values Sonya::snapshot() const
{
    Values v;
    for (auto* p : sound) v.push_back (p->getValue());
    return v;
}

void Sonya::apply (const Values& v)
{
    for (size_t i = 0; i < jmin (v.size(), sound.size()); ++i)
        if (std::abs (sound[i]->getValue() - v[i]) > 1.0e-6f)
            sound[i]->setValueNotifyingHost (v[i]);
    settle();
}

void Sonya::settle()
{
    settled = lastSeen = snapshot();
    quiet = 0;
}

void Sonya::travel (std::vector<Values>& from, std::vector<Values>& to)
{
    if (const auto here = snapshot(); here != settled)      // something still moving counts as a step
    {
        if (&from == &mine.forward) { mine.back.push_back (settled); settle(); from.clear(); return; }
        from.push_back (settled);
        settled = here;
    }

    if (from.empty())
        return;

    to.push_back (settled);
    const auto v = from.back();
    from.pop_back();
    apply (v);
}

void Sonya::swapAB()
{
    mine.values = snapshot();
    std::swap (mine, other);
    onB = ! onB;
    apply (mine.values);
}

void Sonya::onTimer()
{
    updateLatency();

    if (swapRequests.exchange (0) % 2 == 1)
        swapAB();

    if (auto v = snapshot(); v != lastSeen)
    {
        lastSeen = std::move (v);
        quiet = 0;
    }
    else if (lastSeen != settled && ++quiet > 20)           // still for a third of a second: that was one step
    {
        mine.back.push_back (settled);
        if (mine.back.size() > 100) mine.back.erase (mine.back.begin());
        mine.forward.clear();
        settle();
    }
}

void Sonya::getStateInformation (MemoryBlock& dest)
{
    MemoryBlock whole;
    PluginBase::getStateInformation (whole);

    if (auto xml = getXmlFromBinary (whole.getData(), (int) whole.getSize()))
    {
        StringArray v;
        for (auto x : other.values) v.add (String (x, 6));
        xml->setAttribute ("otherSide", v.joinIntoString (" "));
        xml->setAttribute ("onB", onB);
        copyXmlToBinary (*xml, dest);
    }
}

void Sonya::setStateInformation (const void* data, int size)
{
    PluginBase::setStateInformation (data, size);

    if (auto xml = getXmlFromBinary (data, size))
    {
        const auto v = StringArray::fromTokens (xml->getStringAttribute ("otherSide"), " ", {});
        settle();
        mine = {};
        other = {};
        other.values = settled;
        if (v.size() == (int) sound.size())
            for (int i = 0; i < v.size(); ++i) other.values[(size_t) i] = v[i].getFloatValue();
        onB = xml->getBoolAttribute ("onB");
        updateLatency();
    }
}
} // namespace sonya

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new sonya::Sonya(); }
