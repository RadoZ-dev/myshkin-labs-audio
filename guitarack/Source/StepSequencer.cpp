#include "StepSequencer.h"

namespace rack
{
static const double beats[] = { 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 4.0 / 3.0, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0, 1.5, 0.75, 0.375 };

const StringArray& StepSequencer::rateNames()
{
    static const StringArray n { "4 bars", "2 bars", "1/1", "1/2", "1/4", "1/8", "1/16", "1/32",
                                 "1/2 triplet", "1/4 triplet", "1/8 triplet", "1/16 triplet", "1/4 dotted", "1/8 dotted", "1/16 dotted" };
    return n;
}

double StepSequencer::rateBeats (int r)     { return beats[jlimit (0, (int) std::size (beats) - 1, r)]; }

int StepSequencer::indexAt (int64 count) const
{
    const int n = jlimit (1, maxSteps, steps.load());
    const auto wrap = [] (int64 v, int m) { return (int) (((v % m) + m) % m); };

    switch (direction.load())
    {
        case backwards:  return n - 1 - wrap (count, n);
        case pingPong:   { if (n < 2) return 0; const int k = wrap (count, 2 * n - 2); return k < n ? k : 2 * n - 2 - k; }
        case randomStep: { auto h = (uint64) count * 0x9e3779b97f4a7c15ull; h ^= h >> 31; h *= 0xbf58476d1ce4e5b9ull; h ^= h >> 29; return (int) (h % (uint64) n); }
        default:         return wrap (count, n);
    }
}

float StepSequencer::valueAt (double beat, int* step) const
{
    const double pos = (beat - start) / rateBeats (rate.load()) + 1.0e-7;
    const auto count = (int64) std::floor (pos);
    const int i = indexAt (count);
    const float now = values[(size_t) i].load(), g = glide.load(), at = (float) (pos - (double) count);

    if (step != nullptr)
        *step = i;

    if (g > 0.001f && at < g)
    {
        const float before = values[(size_t) indexAt (count - 1)].load();
        return before + (now - before) * at / g;
    }

    return now;
}

std::unique_ptr<XmlElement> StepSequencer::toXml() const
{
    auto xml = std::make_unique<XmlElement> ("Sequencer");
    xml->setAttribute ("on", on.load());
    xml->setAttribute ("steps", steps.load());
    xml->setAttribute ("rate", rate.load());
    xml->setAttribute ("direction", direction.load());
    xml->setAttribute ("glide", (double) glide.load());
    xml->setAttribute ("notes", toNotes.load());
    StringArray v;
    for (auto& x : values) v.add (String (x.load(), 4));
    xml->setAttribute ("values", v.joinIntoString (" "));

    for (auto& t : targets)
    {
        auto* e = xml->createNewChildElement ("Target");
        e->setAttribute ("section", t->section);
        e->setAttribute ("slot", t->slot);
        e->setAttribute ("param", t->param);
        e->setAttribute ("lo", (double) t->lo.load());
        e->setAttribute ("hi", (double) t->hi.load());
        e->setAttribute ("rest", (double) t->rest.load());
    }

    return xml;
}

std::unique_ptr<StepSequencer> StepSequencer::fromXml (const XmlElement& xml)
{
    auto s = std::make_unique<StepSequencer>();
    s->on        = xml.getBoolAttribute ("on", true);
    s->steps     = jlimit (1, maxSteps, xml.getIntAttribute ("steps", 16));
    s->rate      = jlimit (0, rateNames().size() - 1, xml.getIntAttribute ("rate", 6));
    s->direction = jlimit (0, 3, xml.getIntAttribute ("direction", 0));
    s->glide     = (float) jlimit (0.0, 1.0, xml.getDoubleAttribute ("glide", 0.0));
    s->toNotes   = xml.getBoolAttribute ("notes", false);
    const auto v = StringArray::fromTokens (xml.getStringAttribute ("values"), " ", {});

    for (int i = 0; i < maxSteps; ++i)
        s->values[(size_t) i] = i < v.size() ? jlimit (0.0f, 1.0f, v[i].getFloatValue()) : 0.0f;

    for (auto* e : xml.getChildWithTagNameIterator ("Target"))
    {
        auto t = std::make_unique<SeqTarget>();
        t->section = e->getIntAttribute ("section");
        t->slot    = e->getIntAttribute ("slot");
        t->param   = e->getIntAttribute ("param");
        t->lo      = (float) jlimit (0.0, 1.0, e->getDoubleAttribute ("lo", 0.0));
        t->hi      = (float) jlimit (0.0, 1.0, e->getDoubleAttribute ("hi", 1.0));
        t->rest    = (float) e->getDoubleAttribute ("rest", -1.0);
        s->targets.push_back (std::move (t));
    }

    return s;
}
} // namespace rack
