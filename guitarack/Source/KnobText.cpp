#include "KnobText.h"

namespace rack
{
float hertzIn (const String& text)
{
    const int unit = text.indexOfIgnoreCase ("hz");
    auto number = text.substring (0, jmax (0, unit)).trim();
    const bool kilo = number.endsWithIgnoreCase ("k");
    if (kilo) number = number.dropLastCharacters (1).trim();

    if (number.isEmpty() || ! number.containsOnly ("0123456789.,"))
        return 0.0f;

    const bool thousands = number.containsChar ('.') || (! kilo && number.fromLastOccurrenceOf (",", false, false).length() == 3);
    return number.replace (",", thousands ? "" : ".").getFloatValue() * (kilo ? 1000.0f : 1.0f);
}

std::optional<int> noteIn (const String& typed)
{
    const auto t = typed.trim().toLowerCase();
    const int letter = t.isEmpty() ? -1 : String ("c d ef g a b").indexOfChar (t[0]);
    if (letter < 0 || t[0] == ' ') return {};

    int at = 1, note = letter;
    if (t[at] == '#')      { ++note; ++at; }
    else if (t[at] == 'b') { --note; ++at; }

    const auto octave = t.substring (at);
    if (octave.isEmpty() || octave.length() > 2 || ! octave.trimCharactersAtStart ("-").containsOnly ("0123456789") || octave == "-")
        return {};

    note += 12 * (octave.getIntValue() + 1);
    return note >= 0 && note <= 127 ? std::optional<int> (note) : std::nullopt;
}

String KnobFinder::textAt (AudioProcessorParameter& p, float position)
{
    auto t = p.getText (jlimit (0.0f, 1.0f, position), 32).trim();
    const auto unit = p.getLabel().trim();
    return unit.isNotEmpty() && t.containsAnyOf ("0123456789") && t.containsOnly ("+-0123456789., ") ? t + " " + unit : t;
}

std::optional<double> KnobFinder::amount (const String& text)
{
    if (const float hz = hertzIn (text); hz > 0.0f)
        return (double) hz;

    const auto t = text.trim().replace (",", ".").replace (String::fromUTF8 ("\xe2\x88\x92"), "-");
    const auto number = t.initialSectionContainingOnly ("+-.0123456789");
    if (! number.containsAnyOf ("0123456789")) return {};
    const auto unit = t.substring (number.length()).trim().toLowerCase();
    return number.getDoubleValue() * (unit == "ms" ? 0.001 : unit == "k" ? 1000.0 : 1.0);
}

std::optional<float> KnobFinder::findAmount (AudioProcessorParameter& p, double wanted, const String& asText)
{
    if (seen.empty())
        for (int i = 0; i <= points; ++i)
            seen.push_back (amount (textAt (p, (float) i / (float) points)));

    const auto error = [&] (float x) { const auto a = amount (textAt (p, x)); return a ? std::abs (*a - wanted) : 1.0e30; };
    std::optional<float> best;
    double bestError = 1.0e30;
    const auto offer = [&] (float x) { if (const double e = error (x); e < bestError) { bestError = e; best = x; } };

    for (int i = 0; i <= points; ++i)
        if (const auto a = seen[(size_t) i]; a && std::abs (*a - wanted) < bestError)
        {
            bestError = std::abs (*a - wanted);
            best = (float) i / (float) points;
        }

    // between the two points around it: the middle of the stretch where the text says this value
    for (int i = 0; i < points; ++i)
    {
        const auto a = seen[(size_t) i], b = seen[(size_t) i + 1];
        if (! a || ! b || *a == *b || wanted < jmin (*a, *b) || wanted > jmax (*a, *b)) continue;

        const bool rising = *b > *a;
        const auto edge = [&] (bool past)
        {
            float lo = (float) i / (float) points, hi = (float) (i + 1) / (float) points;
            for (int k = 0; k < 16; ++k)
            {
                const float mid = 0.5f * (lo + hi);
                const auto m = amount (textAt (p, mid));
                const double d = m ? (rising ? *m - wanted : wanted - *m) : -1.0;
                (d > 1.0e-6 || (! past && d > -1.0e-6) ? hi : lo) = mid;
            }
            return 0.5f * (lo + hi);
        };
        const float from = edge (false), to = edge (true);
        offer (0.5f * (from + to));
        offer (from);
        offer (to);
        break;
    }

    // The plugin's own answer is more exact than its rounded text, but many get units wrong: check it.
    if (const float own = p.getValueForText (asText); own >= 0.0f && own <= 1.0f && error (own) <= bestError * 1.0001 + 1.0e-9)
        best = own;

    return best;
}

std::optional<float> KnobFinder::findHertz (AudioProcessorParameter& p, float hz)
{
    const int note = noteAt (hz);
    if (std::abs (noteHz (note) - hz) > hz * 1.0e-5f)
        return findAmount (p, hz, String (hz, 3));

    if (const auto known = notes.find (note); known != notes.end())
        return known->second;

    return notes[note] = findAmount (p, hz, String (hz, 3));
}

std::optional<float> KnobFinder::find (AudioProcessorParameter& p, const String& typedText, const String& shownNow)
{
    const auto typed = typedText.trim();
    if (typed.isEmpty()) return {};

    const bool frequency = hertzIn (shownNow) > 0.0f;

    if (frequency)
        if (const auto note = noteIn (typed))
            return findHertz (p, noteHz (*note));

    // names first: Square, Off, 1/8 ...
    std::optional<float> starts;
    for (int i = 0; i <= points; ++i)
    {
        const float x = (float) i / (float) points;
        const auto t = textAt (p, x);
        if (t.equalsIgnoreCase (typed))
        {
            int last = i;       // the middle of its stretch, away from the neighbours
            while (last < points && textAt (p, (float) (last + 1) / (float) points).equalsIgnoreCase (typed)) ++last;
            return last == points ? 1.0f : i == 0 ? 0.0f : 0.5f * (x + (float) last / (float) points);
        }
        if (! starts && ! CharacterFunctions::isDigit (typed[0]) && typed[0] != '-' && typed[0] != '+' && t.startsWithIgnoreCase (typed)) starts = x;
    }

    if (starts)
        return find (p, textAt (p, *starts), shownNow);

    auto full = typed;
    if (typed.containsOnly ("+-0123456789., "))         // no unit: Hz, or the unit on the fader now
        full = frequency ? typed + " Hz" : typed + " " + shownNow.trim().trimCharactersAtStart ("+-0123456789., ");
    else if (frequency && typed.endsWithIgnoreCase ("k"))
        full = typed + "Hz";

    const auto wanted = amount (full);
    if (! wanted) return {};
    return frequency ? findHertz (p, (float) *wanted) : findAmount (p, *wanted, full);
}
} // namespace rack
