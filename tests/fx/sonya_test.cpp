#include "fx_test.h"
using namespace sonya;

static double toDb (double x)   { return 20.0 * std::log10 (x + 1e-12); }
static std::vector<float> pink (double secs, float a, double sr = 48000.0, int seed = 3) { Random r (seed); std::vector<float> x ((size_t) (secs * sr)); double b0 = 0, b1 = 0, b2 = 0; for (auto& v : x) { const double w = r.nextFloat() * 2 - 1; b0 = .99765 * b0 + w * .0990460; b1 = .963 * b1 + w * .2965164; b2 = .57 * b2 + w * 1.0526913; v = a * 0.3f * (float) (b0 + b1 + b2 + w * .1848); } return x; }
// a resonance: a peak of so many dB
static std::vector<float> ring (std::vector<float> x, double f, double Q, double gain, double sr = 48000.0) { const double A = std::pow (10, gain / 40), w = 2 * M_PI * f / sr, al = std::sin (w) / (2 * Q), c = std::cos (w), a0 = 1 + al / A, b0 = (1 + al * A) / a0, b1 = -2 * c / a0, b2 = (1 - al * A) / a0, a2 = (1 - al / A) / a0; double x1 = 0, x2 = 0, y1 = 0, y2 = 0; for (auto& v : x) { const double y = b0 * v + b1 * x1 + b2 * x2 - b1 * y1 - a2 * y2; x2 = x1; x1 = v; y2 = y1; y1 = y; v = (float) y; } return x; }
static std::vector<float> scaled (std::vector<float> x, float g) { for (auto& v : x) v *= g; return x; }
static std::vector<float> sum (std::vector<float> a, const std::vector<float>& b) { for (size_t i = 0; i < a.size(); ++i) a[i] += b[i]; return a; }

struct Test : Rig<Sonya>
{
    using Rig::Rig;
    double cutAt (double f, double width = 1.06, int ch = 0) { double m2 = 0; for (int k = 0; k < Suppressor::points; ++k) { const double hz = Suppressor::gridHz ((float) k); if (hz > f / width && hz < f * width) m2 = std::max (m2, (double) p.engine.uiCut[(size_t) ch][(size_t) k].load()); } return m2; }
    double meanCut (double lo, double hi, int ch = 0) { double s = 0; int n = 0; for (int k = 0; k < Suppressor::points; ++k) { const double hz = Suppressor::gridHz ((float) k); if (hz > lo && hz < hi) { s += p.engine.uiCut[(size_t) ch][(size_t) k].load(); ++n; } } return s / n; }
    void studio()    { set (id::live, 0); p.onTimer(); }
    void two (const std::vector<float>& l, const std::vector<float>& r) { for (size_t i = 0; i + (size_t) bs <= l.size(); i += (size_t) bs) { for (int k = 0; k < bs; ++k) { b.setSample (0, k, l[i + (size_t) k]); b.setSample (1, k, r[i + (size_t) k]); } p.processBlock (b, m); for (int k = 0; k < bs; ++k) { L.push_back (b.getSample (0, k)); R.push_back (b.getSample (1, k)); } } }
};
static float worst (const std::vector<float>& out, const std::vector<float>& in, int late, size_t from = 0) { float d = 0; for (size_t i = from; i + (size_t) late < std::min (out.size(), in.size() + (size_t) late); ++i) d = std::max (d, std::abs (out[i + (size_t) late] - in[i])); return d; }

int main()
{
    ScopedJuceInitialiser_GUI gui;
    std::cout << "The filter: does nothing when there's nothing to do, and says truly how late it is\n";
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int kind = 0; kind < 3; ++kind)            // live, studio, linear phase
        {
            Test t (rate, 128); t.set (id::depth, 0); t.set (id::live, kind == 0); t.set (id::linear, kind == 2); t.set (id::quality, kind == 0 ? 0 : 2); t.p.onTimer(); const auto x = pink (0.7, 0.4f, rate); t.play (x);
            const int late = t.p.getLatencySamples(); CHECK (worst (t.L, x, late) < 1e-4f && (kind != 0 || late == 0), String (rate / 1000.0, 1) + " kHz " + (kind == 0 ? "LIVE" : kind == 1 ? "studio" : "linear") + ": " + String (late) + " samples, the sound itself untouched");
        }
    for (int block : { 1, 17, 64, 1000 })
    {
        const auto x = ring (pink (0.5, 0.3f), 2500, 8, 18); Test a (48000, 256), c (48000, block); a.play (x); c.play (x); float d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, std::abs (a.L[i] - c.L[i])); CHECK (d < 1e-5f, "the same in blocks of " + String (block));
    }

    std::cout << "Soft\n";
    for (bool live : { true, false })
    {
        const auto plain = pink (3, 0.3f), bad = ring (plain, 2500, 10, 15); const String how = live ? "LIVE: " : "studio: ";
        Test t; if (! live) t.studio(); t.set (id::depth, 6); t.play (plain); CHECK (t.meanCut (60, 15000) < 0.4, how + "noise without a resonance stays (" + String (t.meanCut (60, 15000), 2) + " dB)");
        t.play (bad); const double cut = t.cutAt (2500), away = t.meanCut (4000, 12000); CHECK (cut > 6 && away < 0.4, how + "a 15 dB resonance is found and cut by " + String (cut, 1) + " dB, " + String (away, 2) + " dB elsewhere");
        Test q; if (! live) q.studio(); q.set (id::depth, 6); q.play (scaled (bad, 0.03f)); CHECK (std::abs (q.cutAt (2500) - cut) < 1.0, how + "30 dB quieter: the same cut (" + String (q.cutAt (2500), 1) + " dB)");
        // what comes out has that cut in it
        double in = 0, out = 0; for (double f = 2380; f < 2630; f += 6) { Rig<Sonya> dry; dry.L.assign (bad.begin(), bad.end()); in += std::pow (dry.amp (f, 1.5), 2); out += std::pow (t.amp (f, 1.5), 2); } CHECK (toDb (std::sqrt (out / in)) < -4.5, how + "and heard: " + String (toDb (std::sqrt (out / in)), 1) + " dB");
    }
    for (double rate : { 44100.0, 96000.0, 192000.0 }) { Test t (rate, 256); t.set (id::depth, 6); t.play (ring (pink (2, 0.3f, rate), 2500, 10, 15, rate)); CHECK (t.cutAt (2500) > 6 && t.meanCut (5000, 12000) < 0.4, "the same at " + String (rate / 1000.0, 1) + " kHz: " + String (t.cutAt (2500), 1) + " dB"); }
    {   // overtones of a note as loud as their neighbours aren't a fault; one that sticks out is
        std::vector<float> note (96000), whistle; for (int h = 1; h < 40; ++h) note = sum (note, sine (196.0 * h, 2, 0.25f / (float) h)); whistle = sum (note, sine (196.0 * 14, 2, 0.12f));
        Test a, c; a.set (id::detail, 8); c.set (id::detail, 8); a.play (note); c.play (whistle); double most = 0; for (int h = 1; h < 20; ++h) most = std::max (most, a.cutAt (196.0 * h, 1.02));
        CHECK (most < 3.0, "a full note keeps its overtones (at most " + String (most, 1) + " dB)"); CHECK (c.cutAt (196.0 * 14) > 5 && c.cutAt (196.0 * 9, 1.02) < 1.5, "one whistling overtone goes down " + String (c.cutAt (196.0 * 14), 1) + " dB, the ninth " + String (c.cutAt (196.0 * 9, 1.02), 1));
    }

    std::cout << "Hard\n";
    {
        const auto bad = ring (pink (2, 0.3f), 2500, 10, 15); Test loud, quiet; for (auto* t : { &loud, &quiet }) t->set (id::mode, 1); loud.play (bad); quiet.play (scaled (bad, 0.01f)); CHECK (loud.cutAt (2500) > 5 && quiet.cutAt (2500) < 0.5, "loud " + String (loud.cutAt (2500), 1) + " dB, 40 dB quieter " + String (quiet.cutAt (2500), 1));
    }

    std::cout << "Controls\n";
    const auto bad = ring (pink (2.5, 0.3f), 2500, 10, 15);
    auto with = [&bad] (std::vector<std::pair<const char*, float>> v, auto&& measure) { Test t; for (auto& [pid, x] : v) t.set (pid, x); t.play (bad); return measure (t); };
    auto at = [] (Test& t) { return t.cutAt (2500); };
    {
        const double a = with ({ { id::depth, 1 } }, at), c = with ({ { id::depth, 4 } }, at), d = with ({ { id::depth, 10 } }, at); CHECK (a < 0.4 * c && c < 0.6 * d && d > 12, "DEPTH 1, 4, 10: " + String (a, 1) + ", " + String (c, 1) + ", " + String (d, 1) + " dB");
        CHECK (with ({ { id::depth, 0 } }, at) == 0.0, "DEPTH 0: nothing");
        const auto sharp = ring (pink (2.5, 0.3f), 2500, 10, 24); Test m; m.set (id::depth, 10); m.play (sum (sharp, sine (2500, 2.5, 0.5f))); CHECK (m.cutAt (2500) > 30, "at the top: " + String (m.cutAt (2500), 0) + " dB");
        auto width = [] (Test& t) { const double top = t.cutAt (2500); int n = 0; for (int k = 0; k < Suppressor::points; ++k) n += t.p.engine.uiCut[0][(size_t) k] > top * 0.5; return n / 48.0; };
        const double wideCut = with ({ { id::detail, 1 }, { id::depth, 7 } }, width), narrow = with ({ { id::detail, 9 }, { id::depth, 7 } }, width); CHECK (wideCut > 1.5 * narrow, "DETAIL 1 and 9: " + String (wideCut, 2) + " and " + String (narrow, 2) + " octaves wide");
        CHECK (with ({ { id::depth, 10 }, { id::maxCut, 4 } }, at) <= 4.001, "MAX CUT holds");
        CHECK (with ({ { id::detailHigh, -10 }, { id::depth, 7 }, { id::detail, 9 } }, width) > 1.3 * narrow, "TILT: DETAIL for the highs only");
    }
    {   // attack and release, on a tone that starts and stops in noise
        auto times = [] (float a, float r, const char* tilt, float amount, double f) { Test t (48000, 32); t.set (id::depth, 8); t.set (id::attack, a); t.set (id::release, r); if (tilt != nullptr) t.set (tilt, amount); const auto n = pink (0.02, 0.02f); for (int i = 0; i < 40; ++i) t.play (n); double up = -1, down = -1, top = 0; auto tone = [&] (bool on) { static double ph = 0; std::vector<float> x (96); for (auto& v : x) { ph += f / 48000; v = on ? 0.3f * (float) std::sin (2 * M_PI * ph) : 0; } return x; };
            std::vector<double> c; for (int i = 0; i < 750; ++i) { t.play (tone (true)); c.push_back (t.cutAt (f)); } top = c.back(); for (size_t i = 0; i < c.size(); ++i) if (c[i] > 0.6 * top) { up = 2.0 * (double) i; break; } for (int i = 0; i < 1500; ++i) { t.play (sum (tone (false), pink (0.002, 0.02f, 48000, i))); if (t.cutAt (f) < 0.4 * top) { down = 2.0 * i; break; } } return std::pair { up, down }; };
        const auto fast = times (0, 0, nullptr, 0, 3000), slow = times (9, 0, nullptr, 0, 3000), hang = times (0, 8, nullptr, 0, 3000), low = times (0, 0, id::attackHigh, 9, 3000);
        CHECK (fast.first < 20 && slow.first > fast.first + 40, "ATTACK 0 and 9: " + String (fast.first, 0) + " and " + String (slow.first, 0) + " ms"); CHECK (hang.second > fast.second + 150, "RELEASE 0 and 8: " + String (fast.second, 0) + " and " + String (hang.second, 0) + " ms"); CHECK (low.first > fast.first + 25, "TILT: ATTACK for the highs, " + String (low.first, 0) + " ms");
    }
    {   // MIX, DELTA, OUT, WET TRIM
        for (bool live : { true, false })
        {
            Test d, w; for (auto* t : { &d, &w }) { if (! live) t->studio(); t->set (id::depth, 7); } d.set (id::delta, 1); d.play (bad); w.play (bad); const int late = w.p.getLatencySamples(); float e = 0; for (size_t i = 48000; i < bad.size(); ++i) e = std::max (e, std::abs (d.L[i] + w.L[i] - bad[i - (size_t) late])); CHECK (e < 1e-4f && d.rms (1) > 1e-3, String (live ? "LIVE" : "studio") + ": DELTA + what's left = the original");
        }
        Test dry; dry.set (id::mix, 0); dry.play (bad); CHECK (worst (dry.L, bad, 0) < 1e-6f, "MIX 0: the original"); Test o; o.set (id::mix, 0); o.set (id::out, -6); o.play (bad); CHECK (std::abs (toDb (o.rms (1) / dry.rms (1)) + 6) < 0.05, "OUT"); Test r; r.set (id::trim, 6); r.set (id::depth, 0); r.play (bad); CHECK (std::abs (toDb (r.rms (1) / dry.rms (1)) - 6) < 0.05, "WET TRIM");
        Test lin; lin.studio(); lin.set (id::linear, 1); lin.p.onTimer(); lin.set (id::depth, 7); lin.play (bad); CHECK (lin.cutAt (2500) > 6 && lin.p.getLatencySamples() == 3328, "LINEAR works, " + String (lin.p.getLatencySamples()) + " samples late");
    }

    std::cout << "Bands\n";
    {
        auto one = [&] (int type, float hz, float depth, float q = 1.0f) { Test t; t.set (id::depth, 4); t.p.addBand (type, hz, depth); t.set (id::band (0, id::bandQ), q); t.play (bad); return t.cutAt (2500); };
        const double none = with ({ { id::depth, 4 } }, at);
        CHECK (one (bandBell, 2500, 6) > 1.5 * none && one (bandBell, 2500, -12) < 0.4 * none && std::abs (one (bandBell, 200, 12) - none) < 0.3 * none, "bell: more, less, elsewhere");
        CHECK (one (bandLowCut, 9000, 0) < 0.1 * none && one (bandLowCut, 300, 0) > 0.9 * none, "low cut"); CHECK (one (bandHighCut, 600, 0) < 0.1 * none && one (bandHighCut, 15000, 0) > 0.9 * none, "high cut");
        CHECK (one (bandLowShelf, 8000, -20) < 0.3 * none && one (bandLowShelf, 300, -20) > 0.9 * none, "low shelf"); CHECK (one (bandHighShelf, 600, -20) < 0.3 * none && one (bandHighShelf, 9000, -20) > 0.9 * none, "high shelf");
        CHECK (one (bandPass, 2500, 0) > 0.9 * none && one (bandPass, 300, 0, 2) < 0.1 * none, "bandpass"); CHECK (one (bandReject, 2500, 0) < 0.1 * none && one (bandReject, 300, 0) > 0.9 * none, "band reject"); CHECK (one (bandTilt, 700, 12) > 1.4 * none && one (bandTilt, 8000, 12) < 0.7 * none, "tilt");
        Test o; o.set (id::depth, 4); o.p.addBand (bandBell, 2500, -20); o.set (id::band (0, id::bandOn), 0); o.play (bad); CHECK (std::abs (o.cutAt (2500) - none) < 0.1, "a band that's off");
        Test full; for (int i = 0; i < 8; ++i) CHECK (full.p.addBand (bandBell, 1000, 0) == i, "band " + String (i + 1)); CHECK (full.p.addBand (bandBell, 1000, 0) == -1, "no ninth"); full.p.removeBand (3); CHECK (full.p.addBand (bandTilt, 1000, 0) == 3, "a free place is used again");
        Test h; h.set (id::depth, 7); h.p.addBand (bandBell, 2500, 0); h.p.listenDelta = false; h.p.listenBand = 0; h.play (bad); CHECK (h.amp (2500, 1) > 5 * h.amp (120, 1), "HEAR AREA"); const double area = h.rms (1); h.p.listenDelta = true; h.play (bad); CHECK (h.rms (1) < area && h.rms (1) > 0.01 * area, "HEAR CUT"); h.p.listenBand = -1;
        auto* f = h.p.params.getParameter (id::band (0, id::bandFreq)); bool reads = true; for (auto* text : { "6300", "6.3k", "6k3", "6.3 kHz", "6,3k" }) reads &= std::abs (f->convertFrom0to1 (f->getValueForText (text)) - 6300) < 2; CHECK (reads, "6300, 6.3k, 6k3 and 6.3 kHz are the same");
    }

    std::cout << "Stereo and sidechain\n";
    {
        const auto plain = pink (2.5, 0.3f, 48000, 9);
        Test l; l.set (id::depth, 6); l.set (id::link, 0); l.two (bad, plain); CHECK (l.cutAt (2500, 1.06, 0) > 5 && l.cutAt (2500, 1.06, 1) < 1.0, "LINK 0: each side for itself"); Test k; k.set (id::depth, 6); k.two (bad, plain); CHECK (k.cutAt (2500, 1.06, 0) == k.cutAt (2500, 1.06, 1) && k.cutAt (2500) > 3, "LINK 100: the same on both");
        Test f; f.set (id::depth, 6); f.set (id::focus, -1); f.two (bad, bad); CHECK (f.cutAt (2500, 1.06, 0) > 5 && f.cutAt (2500, 1.06, 1) < 0.01, "FOCUS: left only");
        // the resonance is in the sides; mid / side leaves the middle alone
        std::vector<float> a = plain, c = plain; const auto s = scaled (ring (pink (2.5, 0.3f, 48000, 5), 2500, 10, 15), 0.5f); for (size_t i = 0; i < a.size(); ++i) { a[i] += s[i]; c[i] -= s[i]; }
        Test ms; ms.set (id::depth, 6); ms.set (id::stereo, 1); ms.set (id::link, 0); ms.two (a, c); CHECK (ms.cutAt (2500, 1.06, 1) > 5 && ms.cutAt (2500, 1.06, 0) < 1.0, "mid / side: only the sides"); Test mz; mz.set (id::depth, 0); mz.set (id::stereo, 1); mz.two (a, c); CHECK (worst (mz.L, a, 0) < 1e-4f && worst (mz.R, c, 0) < 1e-4f, "mid / side and back: nothing lost");
        Test bf; bf.set (id::depth, 4); bf.p.addBand (bandBell, 2500, -20); bf.set (id::band (0, id::bandFocus), 1); bf.two (bad, bad); CHECK (bf.cutAt (2500, 1.06, 0) > 3 && bf.cutAt (2500, 1.06, 1) < 1.0, "a band for one side");

        // the voice makes room in the guitar
        Sonya p; AudioProcessor::BusesLayout lay; lay.inputBuses.add (AudioChannelSet::stereo()); lay.inputBuses.add (AudioChannelSet::mono()); lay.outputBuses.add (AudioChannelSet::stereo()); CHECK (p.setBusesLayout (lay), "takes a sidechain"); p.setRateAndBufferSizeDetails (48000, 256); p.prepareToPlay (48000, 256); p.stopTimer(); p.presets.load ("08 Make room for a voice");
        AudioBuffer<float> io (3, 256); MidiBuffer mm; const auto voice = ring (pink (2, 0.4f), 1200, 2, 12); double cut[2] {}; for (int pass = 0; pass < 2; ++pass) { for (size_t i = 0; i + 256 <= voice.size(); i += 256) { for (int j = 0; j < 256; ++j) { io.setSample (0, j, plain[i + (size_t) j]); io.setSample (1, j, plain[i + (size_t) j]); io.setSample (2, j, pass == 0 ? voice[i + (size_t) j] : 0.0f); } p.processBlock (io, mm); } for (int j = 0; j < Suppressor::points; ++j) cut[pass] = std::max (cut[pass], (double) p.engine.uiCut[0][(size_t) j].load()); }
        CHECK (cut[0] > 3 && cut[0] <= 6.001 && cut[1] < 0.3 && ! p.keyMissing, "\"Make room for a voice\": " + String (cut[0], 1) + " dB while it sings, " + String (cut[1], 1) + " after"); Test alone; alone.set (id::key, 1); alone.play (bad); CHECK (alone.p.keyMissing && alone.cutAt (2500) > 1, "no sidechain connected: says so and listens to the input");
    }

    std::cout << "A / B, undo, changes while playing\n";
    {
        Test t; auto& p = t.p; auto wait = [&p] { for (int i = 0; i < 30; ++i) p.timerCallback(); }; wait(); CHECK (! p.canUndo(), "nothing to undo yet");
        t.set (id::depth, 8); wait(); t.set (id::detail, 2); wait(); p.undo(); CHECK (p.value (id::detail) == 5.0f && p.value (id::depth) == 8.0f, "undo one step"); p.undo(); CHECK (p.value (id::depth) == 3.0f && ! p.canUndo(), "...and another"); p.redo(); p.redo(); CHECK (p.value (id::depth) == 8.0f && p.value (id::detail) == 2.0f && ! p.canRedo(), "redo both"); t.set (id::attack, 9); p.undo(); CHECK (p.value (id::attack) == 3.0f && p.value (id::detail) == 2.0f, "undo at once, without waiting"); p.presets.load ("05 Boomy room"); wait(); p.undo(); CHECK (p.value (id::depth) == 8.0f && p.band (0).type == bandNone, "a preset is one step, bands included");
        p.swapAB(); CHECK (p.isB() && p.value (id::depth) == 3.0f && ! p.canUndo(), "B starts as it all began"); t.set (id::depth, 1); wait(); p.swapAB(); CHECK (p.value (id::depth) == 8.0f && p.canUndo(), "A as it was, with its own steps"); p.swapAB(); MemoryBlock mb; p.getStateInformation (mb); Sonya q; q.stopTimer(); q.setStateInformation (mb.getData(), (int) mb.getSize()); CHECK (q.isB() && q.value (id::depth) == 1.0f, "saved with the project"); q.swapAB(); CHECK (std::abs (q.value (id::depth) - 8.0f) < 0.01f, "...the other side too"); q.copyToOther(); q.swapAB(); CHECK (std::abs (q.value (id::depth) - 8.0f) < 0.01f, "COPY");
        p.learn (Sonya::swAB); t.cc (40, 127); const bool before = p.isB(); t.cc (40, 0); t.cc (40, 127); t.rest (0.01); wait(); CHECK (p.isB() != before, "a footswitch swaps A and B");

        // no clicks: a pure tone while everything is switched about
        Test c; c.play (sine (220, 0.32, 0.4f)); auto step = [] (const Test& r, size_t from) { float s = 0; for (size_t i = from + 2; i < r.L.size(); ++i) s = std::max (s, std::abs (r.L[i] - 2 * r.L[i - 1] + r.L[i - 2])); return s; }; const float smooth = step (c, 9600); auto whole = sine (220, 9, 0.4f); size_t pos = 0; auto on = [&] { c.play (std::vector<float> (whole.begin() + (long) pos, whole.begin() + (long) pos + 12800)); pos += 12800; };
        c.play (std::vector<float> (1280)); on(); const size_t settledAt = c.L.size(); for (auto& [pid, v] : std::vector<std::pair<const char*, float>> { { id::live, 0 }, { id::linear, 1 }, { id::quality, 2 }, { id::on, 0 }, { id::on, 1 }, { id::stereo, 1 }, { id::delta, 1 }, { id::delta, 0 }, { id::live, 1 }, { id::depth, 10 }, { id::mode, 1 }, { id::mix, 0.2f } }) { c.set (pid, v); c.p.onTimer(); on(); } std::cout << "  info bend of the wave: " << smooth << " at rest, " << step (c, settledAt) << " while switching\n"; CHECK (step (c, settledAt) < 8 * smooth, "switching everything while playing: no clicks"); CHECK (c.peak() < 0.65f, "...and nothing jumps out");
    }
    {   // silence, a hot input, and nonsense
        Test t; t.rest (0.5); CHECK (t.peak() == 0.0f, "silence stays silence"); t.play (scaled (pink (0.5, 1.0f), 8.0f)); CHECK (std::isfinite (t.rms (0.2)), "far too loud: still fine"); t.rest (0.5); CHECK (t.rms (0.2) < 1e-6, "and quiet again"); auto broken = sine (220, 0.3, 0.4f); broken[5000] = std::numeric_limits<float>::quiet_NaN(); broken[5001] = std::numeric_limits<float>::infinity(); t.play (broken); t.rest (0.5); t.play (sine (220, 0.5, 0.4f)); CHECK (t.amp (220, 0.3) > 0.2, "a broken sample from another plugin: it recovers");
        for (int kind = 0; kind < 3; ++kind) { Test q (48000, 64); q.set (id::live, kind == 0); q.set (id::quality, kind == 2 ? 2 : 0); q.p.onTimer(); double most = 0; const auto t0 = Time::getMillisecondCounterHiRes(); for (size_t i = 0; i + 64 <= bad.size(); i += 64) { for (int k = 0; k < 64; ++k) { q.b.setSample (0, k, bad[i + (size_t) k]); q.b.setSample (1, k, bad[(i + 77 + (size_t) k) % bad.size()]); } const auto t1 = Time::getMillisecondCounterHiRes(); q.p.processBlock (q.b, q.m); most = std::max (most, Time::getMillisecondCounterHiRes() - t1); } std::cout << "  info " << (kind == 0 ? "LIVE" : kind == 1 ? "studio" : "studio, Ultra") << ", stereo: " << (Time::getMillisecondCounterHiRes() - t0) / 25.0 << "% of one core, longest 64-sample block " << most << " ms of 1.33\n"; }
    }

    commonChecks<Sonya> (Sonya::swOn, Sonya::swDelta, id::on, id::delta, id::depth);

    {
        Test t; t.p.presets.load ("04 Cello with less piezo"); t.set (id::depth, 7); t.p.addBand (bandBell, 700, -8); t.p.uiBand = 0; std::unique_ptr<AudioProcessorEditor> ed (t.p.createEditor());
        const auto x = ring (ring (sum (scaled (pluck (45, 1.5), 1.0f), scaled (pink (1.5, 0.1f), 0.5f)), 2300, 9, 18), 900, 12, 14); t.play (x); for (int i = 0; i < 30; ++i) { t.play (std::vector<float> (x.begin() + 24000, x.begin() + 24000 + 1600)); static_cast<mysh::EditorBase&> (*ed).timerCallback(); } saveImage (*ed, "sonya_ui.png");
        t.set (id::link, 0); t.set (id::stereo, 1); t.set (id::live, 0); t.set (id::maxCut, 12); t.set (id::key, 1); t.set (id::band (1, id::bandFocus), 0.8f); t.p.showMore = false; t.p.uiBand = -1; ed.reset(); ed.reset (t.p.createEditor()); ed->setSize (1080, 700); t.two (x, scaled (pink (1.5, 0.1f), 1.0f)); for (int i = 0; i < 20; ++i) static_cast<mysh::EditorBase&> (*ed).timerCallback(); saveImage (*ed, "sonya_ui_small.png"); CHECK (ed->getWidth() == 1080, "the window opens");
    }
    return finish();
}
