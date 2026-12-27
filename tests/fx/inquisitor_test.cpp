#include "fx_test.h"
using namespace inq;

// a voice: glottal pulses through formants ("ah", "ee", "oo"), or noise for an s
static std::vector<float> vowel (char v, double f0, double secs, float level = 0.3f, double sr = 48000.0)
{
    const double F[3][3] = { { 730, 1090, 2440 }, { 270, 2290, 3010 }, { 300, 870, 2240 } }; const int w = v == 'a' ? 0 : v == 'e' ? 1 : 2;
    std::vector<float> x ((size_t) (secs * sr)); double ph = 0, z[3][2] {}; Random r (4); float peak = 1e-6f;
    for (auto& o : x)
    {
        ph += f0 / sr; double in = 0; if (ph >= 1) { ph -= 1; in = 1; } if (v == 's') in = r.nextFloat() * 2 - 1; double y = 0;
        if (v == 's') { const double c = in - z[0][0]; z[0][0] = in; const double d = c - z[0][1]; z[0][1] = c; y = d; }
        else for (int k = 0; k < 3; ++k) { const double bw = 80 + 40 * k, R = std::exp (-M_PI * bw / sr), a1 = 2 * R * std::cos (2 * M_PI * F[w][k] / sr), y0 = in * (1 - R) + a1 * z[k][0] - R * R * z[k][1]; z[k][1] = z[k][0]; z[k][0] = y0; y += y0 * (k == 0 ? 1.0 : 0.6); }
        o = (float) y; peak = std::max (peak, std::abs (o));
    }
    for (auto& o : x) o *= level / peak; return x;
}
static std::vector<float> saw (double f, double secs, float a = 0.3f, double sr = 48000.0) { std::vector<float> x ((size_t) (secs * sr)); for (size_t i = 0; i < x.size(); ++i) { double s = 0; for (int k = 1; k * f < 12000; ++k) s += std::sin (2 * M_PI * k * f * (double) i / sr) / k; x[i] = a * 0.6f * (float) s; } return x; }

// guitar left, voice right
struct Duo : Rig<Inquisitor>
{
    using Rig::Rig;
    void both (const std::vector<float>& g, const std::vector<float>& v)
    {
        for (size_t i = 0; i < v.size(); i += (size_t) bs) { for (int k = 0; k < bs; ++k) { b.setSample (0, k, i + (size_t) k < g.size() ? g[i + (size_t) k] : 0); b.setSample (1, k, i + (size_t) k < v.size() ? v[i + (size_t) k] : 0); } p.processBlock (b, m); m.clear(); host.beat += bs / sr * 2; for (int k = 0; k < bs; ++k) { L.push_back (b.getSample (0, k)); R.push_back (b.getSample (1, k)); } }
    }
    double around (double f, double width, double secs) const { double s = 0; for (double q = f - width; q <= f + width; q += 10) { const double a = amp (q, secs); s += a * a; } return std::sqrt (s); }
};

int main()
{
    ScopedJuceInitialiser_GUI gui;
    std::cout << "It speaks\n";
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        double r1[3] {}, r2[3] {}; int n = 0;
        for (char v : { 'a', 'e', 'o' }) { Duo d (rate); d.set (id::clarity, 1); d.set (id::tone, 0); d.set (id::dirt, 0); d.both (saw (110, 1, 0.3f, rate), vowel (v, 140, 1.0, 0.3f, rate)); r1[n] = d.around (730, 60, 0.5) / d.around (300, 60, 0.5); r2[n++] = d.around (2290, 100, 0.5) / d.around (870, 80, 0.5); }
        std::cout << "       730/300 Hz: " << r1[0] << " " << r1[1] << " " << r1[2] << ",  2290/870 Hz: " << r2[0] << " " << r2[1] << " " << r2[2] << "\n"; CHECK (r1[0] > 2.5 * r1[1] && r1[0] > 2.5 * r1[2] && r2[1] > 3 * r2[0] && r2[1] > 3 * r2[2], "ah, ee and oo come out of the guitar at " + String (rate) + " Hz");
    }
    {
        Duo d; d.set (id::dirt, 0); d.set (id::clarity, 1); d.both (saw (110, 1), vowel ('a', 147, 1)); CHECK (d.amp (110 * 6, 0.5) > 6 * d.amp (147 * 5, 0.5), "the pitch is the guitar's, not the singer's");
        const double level = d.rms (0.5); double v = 0; const auto x = vowel ('a', 147, 1); for (size_t i = 24000; i < 48000; ++i) v += x[i] * x[i]; v = std::sqrt (v / 24000); CHECK (level > 0.4 * v && level < 2.5 * v, "as loud as the voice: " + String (20 * std::log10 (level / v), 1) + " dB");
        Duo q; q.both (saw (110, 1), std::vector<float> (48000)); CHECK (q.rms (0.8) < 1e-5, "nobody speaks: silence"); Duo e; e.both ({}, vowel ('a', 147, 1)); CHECK (e.rms (0.5) < 0.02, "nobody plays: next to nothing");
    }
    {   // how late? Voice starts at 0.5 s
        Duo d; d.set (id::dirt, 0); auto v = vowel ('a', 140, 1.0); for (size_t i = 0; i < 24000; ++i) v[i] = 0; d.both (saw (110, 1), v); float top = 0; for (size_t i = 40000; i < 48000; ++i) top = std::max (top, std::abs (d.L[i])); size_t at = 24000; while (at < 48000 && std::abs (d.L[at]) < 0.4f * top) ++at; CHECK (at < 24000 + 1200, "the mouth opens within " + String ((at - 24000) / 48.0, 0) + " ms");
        // the guitar itself isn't delayed: a click during a held vowel comes out at once
        Duo c; c.set (id::dirt, 0); c.set (id::clarity, 0); c.both (saw (110, 0.6), vowel ('a', 140, 0.6)); c.set (id::hold, 1); c.both ({}, std::vector<float> (24000)); auto g = std::vector<float> (4800); g[2400] = 0.9f; const size_t from = c.L.size(); c.both (g, std::vector<float> (4800)); size_t k = from; while (k < c.L.size() && std::abs (c.L[k]) < 1e-3f) ++k; CHECK (k - from >= 2400 && k - from < 2448, "the guitar comes out after " + String ((k - from - 2400) / 48.0, 2) + " ms");
    }

    std::cout << "Controls\n";
    {
        // a high voice has gaps between its overtones: many bands show them, few don't
        auto edge = [] (float bands) { Duo d; d.set (id::dirt, 0); d.set (id::clarity, 1); d.set (id::bands, bands); d.set (id::tone, 0); d.both (saw (50, 1), vowel ('a', 300, 1)); return (d.amp (600, 0.6) + d.amp (900, 0.6)) / (d.amp (450, 0.6) + d.amp (750, 0.6)); };
        const double few = edge (8), many = edge (256); CHECK (many > 2 * few, "BANDS: 256 draw a finer picture than 8 (" + String (many, 1) + " : " + String (few, 1) + ")");
        auto peakAt = [] (float st) { Duo d; d.set (id::dirt, 0); d.set (id::clarity, 1); d.set (id::formant, st); d.set (id::bands, 64); d.set (id::tone, 0); d.both (saw (55, 1), vowel ('a', 110, 1)); double best = 0, f = 0; for (int k = 5; k < 40; ++k) if (const double a = d.around (55 * k, 60, 0.5); a > best) { best = a; f = 55 * k; } return f; };
        const double mid = peakAt (0), up = peakAt (7), down = peakAt (-7); CHECK (up > 1.25 * mid && down < 0.8 * mid, "FORMANT: the mouth's resonance moves (" + String (down, 0) + ", " + String (mid, 0) + ", " + String (up, 0) + " Hz)");
        auto sss = [] (float amount) { Duo d; d.set (id::consonants, amount); d.set (id::source, srcDrone); d.both ({}, vowel ('s', 100, 1)); double s = 0; for (double f = 110 * 46 + 55; f < 8000; f += 110) { const double a = d.amp (f, 0.5); s += a * a; } return std::sqrt (s); };
        CHECK (sss (1) > 1.5 * sss (0), "S AND T: an s hisses");
        Duo h; h.set (id::dirt, 0); h.set (id::clarity, 1); h.both (saw (110, 0.8), vowel ('a', 140, 0.8)); h.set (id::hold, 1); h.both (saw (110, 4), vowel ('e', 140, 4)); CHECK (h.around (730, 60, 0.5) > 2 * h.around (300, 60, 0.5) && h.rms (0.5) > 0.02, "HOLD: still an ah, whatever you sing now");
    }

    std::cout << "Synth\n";
    {
        auto freq = [] (int src, std::vector<float> g, std::vector<double> yes, std::vector<double> no) { Duo d; d.set (id::source, (float) src); d.set (id::root, 45); d.set (id::clarity, 1); d.set (id::bands, 32); d.set (id::consonants, 0); if (src == srcKeys) for (int n : { 57, 61, 64 }) d.m.addEvent (MidiMessage::noteOn (1, n, 1.0f), 0); d.both (g, vowel ('a', 97, 1.5)); double lo = 9, hi = 0; for (double f : yes) lo = std::min (lo, d.amp (f, 0.8)); for (double f : no) hi = std::max (hi, d.amp (f, 0.8)); return lo > 3 * hi; };
        auto hz = [] (double n) { return 440 * std::pow (2.0, (n - 69) / 12); };
        CHECK (freq (srcMajor, {}, { hz (45) * 6, hz (61) * 2, hz (64) * 2 }, { hz (60) * 2 + 6 }), "major chord"); CHECK (freq (srcMinor, {}, { hz (60) * 2, hz (64) * 2 }, { hz (61) * 2 }), "minor chord"); CHECK (freq (srcKeys, {}, { hz (57) * 3, hz (61) * 3, hz (64) * 2 }, { hz (60) * 3 }), "a chord from the keys");
        CHECK (freq (srcFollow, pluck (52, 1.5, 0.5f), { hz (52) * 4, hz (52) * 5 }, { hz (45) * 6.5, hz (52) * 4.5 }), "follows the guitar's note");
    }

    std::cout << "Where the voice comes from\n";
    {
        Inquisitor p; AudioProcessor::BusesLayout l; l.inputBuses.add (AudioChannelSet::stereo()); l.inputBuses.add (AudioChannelSet::stereo()); l.outputBuses.add (AudioChannelSet::stereo()); CHECK (p.setBusesLayout (l), "takes a sidechain"); l.inputBuses.getReference (1) = AudioChannelSet::mono(); CHECK (p.checkBusesLayoutSupported (l), "...also a mono one");
        p.setRateAndBufferSizeDetails (48000, 256); p.prepareToPlay (48000, 256); p.stopTimer(); AudioBuffer<float> b (4, 256); MidiBuffer m; const auto g = saw (110, 1), v = vowel ('a', 140, 1); float with = 0, without = 0;
        for (int pass = 0; pass < 2; ++pass) for (size_t i = 0; i + 256 <= g.size(); i += 256) { b.clear(); for (int k = 0; k < 256; ++k) { b.setSample (0, k, g[i + (size_t) k]); b.setSample (1, k, g[i + (size_t) k]); if (pass == 0) { b.setSample (2, k, v[i + (size_t) k]); b.setSample (3, k, v[i + (size_t) k]); } } p.processBlock (b, m); if (i > 24000) (pass == 0 ? with : without) = std::max (pass == 0 ? with : without, b.getMagnitude (0, 0, 256)); }
        CHECK (with > 0.05f && without < 1e-4f && p.uiVoiceFrom == Inquisitor::voiceSide, "the sidechain wins when it's connected; the guitar's right side isn't mistaken for a voice");
        Rig<Inquisitor> alone; alone.set (id::voiceIn, Inquisitor::voiceSide); alone.play (sine (300, 0.5)); CHECK (alone.p.uiVoiceFrom == -1 && alone.rms (0.3) < 1e-5, "sidechain chosen but not connected: silent, and it says so");
    }
    {
        double worst = 0, quiet = 9; for (auto& f : Inquisitor().spec.factory) { Duo d; d.p.presets.load (f.name); d.m.addEvent (MidiMessage::noteOn (1, 57, 1.0f), 0); d.m.addEvent (MidiMessage::noteOn (1, 64, 1.0f), 0); d.both (pluck (45, 1, 0.9f), vowel ('a', 120, 1, 0.9f)); d.both (pluck (50, 1, 0.9f), vowel ('s', 120, 1, 0.9f)); d.both (pluck (52, 1, 0.9f), vowel ('e', 160, 1, 0.9f)); worst = std::max (worst, (double) d.peak()); quiet = std::min (quiet, d.rms (0.8)); }
        CHECK (worst < 2.0 && quiet > 0.01, "presets, shouted: peak " + String (worst, 2) + ", quietest " + String (quiet, 3) + " rms");
    }
    commonChecks<Inquisitor> (Inquisitor::swOn, Inquisitor::swHold, id::on, id::hold, id::clarity);

    Duo r; r.p.presets.load ("03 Why have you come"); std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor()); auto* e = dynamic_cast<mysh::EditorBase*> (ed.get()); e->stopTimer();
    const auto v = vowel ('a', 130, 0.4, 0.6f), g = pluck (45, 0.4, 0.5f); for (size_t i = 0; i + 1600 <= v.size(); i += 1600) { r.both ({ g.begin() + (long) i, g.begin() + (long) i + 1600 }, { v.begin() + (long) i, v.begin() + (long) i + 1600 }); e->timerCallback(); }
    saveImage (*ed, "inquisitor.png");
    return finish();
}
