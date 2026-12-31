#include "Suppressor.h"

namespace sonya
{
using namespace juce;

static float dbToLn (float db)      { return db * 0.11512925f; }

// 0 below -knee, x above +knee, a smooth bend in between
static float softKnee (float x, float knee)
{
    if (x <= -knee) return 0.0f;
    if (x >= knee)  return x;
    return (x + knee) * (x + knee) / (4.0f * knee);
}

//==============================================================================
static constexpr int sparse = 48 * 6 + 16;           // up to about 1.6 kHz
static constexpr float lowest = -80.0f;             // "nothing at all" for the cut shapes
static int cutOrder (int slope)                     { return 1 << jlimit (0, 3, slope); }       // 6, 12, 24, 48 dB per octave

float Band::response (float hz) const
{
    const float r = hz / freq, x = q * (r - 1.0f / r);

    switch (type)
    {
        case bandLowCut:    return jmax (lowest, -10.0f * std::log10 (1.0f + std::pow (1.0f / r, 2.0f * (float) cutOrder (slope))));
        case bandHighCut:   return jmax (lowest, -10.0f * std::log10 (1.0f + std::pow (r, 2.0f * (float) cutOrder (slope))));
        case bandLowShelf:  return depth / (1.0f + std::pow (r, 2.0f + 2.0f * q));
        case bandHighShelf: return depth / (1.0f + std::pow (1.0f / r, 2.0f + 2.0f * q));
        case bandBell:      return depth / (1.0f + x * x);
        case bandPass:      return jmax (lowest, depth - 10.0f * std::log10 (1.0f + x * x * x * x));
        case bandReject:    return jmax (lowest, -10.0f * std::log10 (1.0f + 1.0f / jmax (1.0e-12f, 16.0f * x * x * x * x)));
        case bandTilt:      return depth * std::tanh (std::log2 (r) * 0.5f * q);
        default:            return 0.0f;
    }
}

float Band::region (float hz) const
{
    switch (type)
    {
        case bandLowCut: case bandHighCut: case bandReject:     // what the band leaves alone
            return 1.0f - Decibels::decibelsToGain (response (hz), lowest);

        case bandPass:
            return Decibels::decibelsToGain (response (hz) - depth, lowest);

        case bandTilt:
            return 1.0f;

        default:
        {
            auto full = *this;
            full.depth = 1.0f;
            return jlimit (0.0f, 1.0f, full.response (hz));
        }
    }
}

//==============================================================================
void Suppressor::prepare (double sampleRate)
{
    sr = sampleRate;
    scale = sr < 50000.0 ? 1 : sr < 100000.0 ? 2 : 4;
    taps = 2048 * scale;
    filterFft.prepare (4096 * scale);
    tailFft.prepare (2048 * scale);

    const size_t bins = (size_t) filterFft.size() / 2 + 1;
    for (auto* v : { &magRe, &magIm, &sumRe, &sumIm })  v->assign (bins, 0.0f);
    time.assign ((size_t) filterFft.size(), 0.0f);
    time2.assign ((size_t) filterFft.size(), 0.0f);

    binPoint.resize (bins);
    binFrac.resize (bins);
    for (size_t i = 0; i < bins; ++i)
    {
        const float pos = jlimit (0.0f, (float) points - 1.001f, gridPos (jmax (20.0f, (float) (sr * (double) i / filterFft.size()))));
        binPoint[i] = (int) pos;
        binFrac[i] = pos - (float) (int) pos;
    }

    int e = 0;
    for (auto& eye : eyes)
    {
        const int n = (4096 >> e++) * scale;
        const double df = sr / n;
        eye.fft.prepare (n);

        for (int live = 0; live < 2; ++live)
        {
            auto& s = eye.shapes[(size_t) live];
            s = {};
            s.window.resize ((size_t) n);
            const int rise = live ? n * 7 / 8 : n / 2;
            double sum = 0.0;

            for (int i = 0; i < n; ++i)
            {
                const double t = i < rise ? (i + 0.5) / rise : (n - i - 0.5) / (n - rise);
                const double w = std::sin (t * MathConstants<double>::halfPi);
                s.window[(size_t) i] = (float) (w * w);
                sum += w * w;
            }
            for (auto& w : s.window) w *= (float) (2.0 / sum);      // a full-scale sine reads 1

            // how a sine spreads over the neighbouring bins, in steps of 1/16 bin
            constexpr int fineness = 16, reach = 6;
            std::array<double, fineness * reach + 1> lobe;
            for (int o = 0; o <= fineness * reach; ++o)
            {
                std::complex<double> turn = std::polar (1.0, MathConstants<double>::twoPi * o / fineness / n), ph { 1.0, 0.0 }, acc {};
                for (int i = 0; i < n; ++i) { acc += ph * (double) s.window[(size_t) i]; ph *= turn; }
                lobe[(size_t) o] = std::norm (acc) / 4.0;
            }

            for (int k = 0; k < points; ++k)
            {
                const double hz = gridHz ((float) k), centre = hz / df;
                const double half = jmax (1.0, centre * (std::exp2 (1.0 / 48.0) - 1.0));
                const int a = jmax (1, (int) std::ceil (centre - half)), b = jmin (n / 2 - 1, (int) std::floor (centre + half));
                const int offset = (int) s.weight.size();
                double total = 0.0;

                for (int i = a; i <= b; ++i)
                {
                    const double dist = std::abs (i - centre), w = jmax (1.0e-4, 1.0 - dist / half);
                    s.weight.push_back ((float) w);
                    if (dist <= reach) total += w * lobe[(size_t) (dist * fineness)];
                }

                s.first.push_back (a);
                s.count.push_back (jmax (0, b - a + 1));
                s.offset.push_back (offset);
                for (size_t i = (size_t) offset; i < s.weight.size(); ++i)
                    s.weight[i] /= (float) jmax (0.05, total);
            }
        }
    }

    broad.fill (2.0f * (std::sqrt (1.0f + 48.0f * 48.0f) - 1.0f) / (48.0f * 48.0f));

    for (int k = 0; k < points; ++k)
    {
        const float hz = gridHz ((float) k);
        mid2[(size_t) k]  = jlimit (0.0f, 1.0f, std::log2 (hz / 600.0f));                   // 600 to 1200 Hz
        high3[(size_t) k] = jlimit (0.0f, 1.0f, std::log2 (hz / 2500.0f));                  // 2.5 to 5 kHz
        thresholdTilt[(size_t) k] = -4.5f * std::log2 (jmax (200.0f, hz) / 1000.0f);        // music falls off about this fast
    }

    const int ring = nextPowerOfTwo (16384 * scale);
    mask = ring - 1;
    for (auto* r : { &audio, &keys })
        for (auto& c : *r) c.assign ((size_t) ring, 0.0f);

    for (auto& c : channels)
    {
        c.out.assign ((size_t) tailFft.size() * 4, 0.0f);
        c.power.fill (0.0f);
        c.smooth.fill (0.0f);
        c.cut.fill (0.0f);
        for (auto& f : c.frames)
        {
            f.input.assign ((size_t) taps, 0.0f);
            f.head.assign ((size_t) taps, 0.0f);
            f.tailRe.assign ((size_t) tailFft.size() / 2 + 1, 0.0f);
            f.tailIm.assign ((size_t) tailFft.size() / 2 + 1, 0.0f);
        }
    }

    window.assign ((size_t) taps, 0.0f);
    for (auto& v : uiSpectrum) v = -120.0f;
    for (auto& c : uiCut) for (auto& v : c) v = 0.0f;

    clock = lastDifferent = 0;
    knownListen = -2;
    knownKnobs.fill (-999.0f);
    fresh = true;
    fade.reset (sr, 0.006);
    for (auto* v : { &onAmount, &deltaAmount, &keyAmount }) v->reset (sr, 0.01);
    for (auto* v : { &mix, &trim, &out })                   v->reset (sr, 0.03);
}

Suppressor::Structure Suppressor::structureOf (const Settings& s)
{
    return { s.midSide, s.live, s.linear && ! s.live, s.live ? 0 : jlimit (0, 2, s.quality) };
}

int Suppressor::latency (const Settings& s) const   { return latency (structureOf (s)); }

void Suppressor::restart (const Structure& s)
{
    now = s;
    hop = (256 * scale) >> now.quality;
    hopPos = 0;
    outPos = 0;
    newest = 0;
    starting = true;
    warmUp = 0;

    for (int i = 0; i < 2 * hop; ++i)
    {
        const double w = std::sin (MathConstants<double>::pi * (i + 0.5) / (2.0 * hop));
        window[(size_t) i] = (float) (w * w);
    }

    for (auto& c : channels)
    {
        FloatVectorOperations::clear (c.out.data(), (int) c.out.size());
        for (auto& f : c.frames)
        {
            FloatVectorOperations::clear (f.input.data(), taps);
            FloatVectorOperations::clear (f.head.data(), taps);
            FloatVectorOperations::clear (f.tailRe.data(), (int) f.tailRe.size());
            FloatVectorOperations::clear (f.tailIm.data(), (int) f.tailIm.size());
        }
    }
}

//==============================================================================
// Twice forwards and backwards: close to a bell curve, and its width may differ from point to point
void Suppressor::blur (std::array<float, points>& x, const std::array<float, points>& c)
{
    for (int pass = 0; pass < 2; ++pass)
    {
        float y = x[0];
        for (size_t k = 0; k < points; ++k)   { y += c[k] * (x[k] - y); x[k] = y; }
        y = x[points - 1];
        for (size_t k = points; k-- > 0;)     { y += c[k] * (x[k] - y); x[k] = y; }
    }
}

void Suppressor::updateBands (const Settings& s)
{
    if (s.bands == knownBands && s.listen == knownListen)
        return;

    knownBands = s.bands;
    knownListen = s.listen;

    for (size_t k = 0; k < points; ++k)
        for (int ch = 0; ch < 2; ++ch)
        {
            float sum = 0.0f;
            for (auto& b : s.bands)
                if (b.on && b.type != bandNone)
                    sum += b.response (gridHz ((float) k)) * b.forChannel (ch);
            sensitivity[(size_t) ch][k] = jmax (lowest, sum);
        }

    if (isPositiveAndBelow (s.listen, Settings::maxBands))
        for (size_t k = 0; k < points; ++k)
            region[k] = s.bands[(size_t) s.listen].region (gridHz ((float) k));
}

void Suppressor::updateShapes (const Settings& s)
{
    const std::array<float, 12> knobs { s.detail, s.attack, s.release, s.detailTilt[0], s.detailTilt[1], s.attackTilt[0], s.attackTilt[1],
                                        s.releaseTilt[0], s.releaseTilt[1], (float) hop, s.hard ? 1.0f : 0.0f, 0.0f };
    if (knobs == knownKnobs)
        return;

    knownKnobs = knobs;
    const auto coefficient = [] (float width) { return 2.0f * (std::sqrt (1.0f + width * width) - 1.0f) / (width * width); };
    const auto perHop = [this] (float seconds) { return 1.0f - std::exp (-(float) (hop / sr) / jmax (1.0e-5f, seconds)); };

    for (size_t k = 0; k < points; ++k)
    {
        const float hz = gridHz ((float) k);
        const float low = 1.0f / (1.0f + std::pow (hz / 600.0f, 3.0f)), high = 1.0f / (1.0f + std::pow (1700.0f / hz, 3.0f));
        const auto tilted = [low, high] (float v, const float* t) { return jlimit (0.0f, 10.0f, v + t[0] * low + t[1] * high); };
        const float d = tilted (s.detail, s.detailTilt) * 0.1f, a = tilted (s.attack, s.attackTilt) * 0.1f, r = tilted (s.release, s.releaseTilt) * 0.1f;
        const float slower = jlimit (0.35f, 3.5f, std::pow (hz / 1000.0f, -0.4f));      // low notes need longer

        fine[k] = coefficient (16.0f * std::pow (0.05f, d));                    // a third of an octave to a sixtieth
        wide[k] = coefficient (64.0f * std::pow (0.3f, d));                     // the surroundings
        attackC[k]  = perHop (0.0008f * std::pow (250.0f, a) * slower);         // about 1 to 200 ms
        releaseC[k] = perHop (0.008f * std::pow (150.0f, r) * slower);          // 8 ms to 1.2 s
        steady[k] = perHop (s.hard ? 0.002f : 0.002f + 0.05f * d * d * slower); // Soft: fine detail looks longer
        margin[k] = s.hard ? 12.0f * (1.0f - d) * (1.0f - d) - 2.0f : 2.5f + 1.5f * d;
    }
}

void Suppressor::analyse (const Settings& s)
{
    // a mono guitar on both sides: one analysis does for both
    const bool same = ! now.midSide && clock - lastDifferent > 2 * eyes[0].fft.size();

    for (int ch = 0; ch < (same ? 1 : 2); ++ch)
    {
        auto& power = channels[(size_t) ch].power;
        size_t e = 0;

        for (auto& eye : eyes)
        {
            const int n = eye.fft.size();
            const int64 start = clock - n - (now.live ? 0 : (eyes[0].fft.size() - n) / 2);
            const auto& shape = eye.shapes[now.live ? 1 : 0];
            const auto &l = keys[0], &r = keys[1];

            for (int i = 0; i < n; ++i)
            {
                const size_t at = (size_t) ((start + i) & mask);
                const float x = now.midSide ? 0.5f * (ch == 0 ? l[at] + r[at] : l[at] - r[at]) : (ch == 0 ? l[at] : r[at]);
                time[(size_t) i] = x * shape.window[(size_t) i];
            }

            eye.fft.forward (time.data(), sumRe.data(), sumIm.data());

            for (size_t k = 0; k < points; ++k)
            {
                const float share = e == 0 ? 1.0f - mid2[k] : e == 1 ? mid2[k] * (1.0f - high3[k]) : high3[k];
                if (e == 0) power[k] = 0.0f;
                if (share <= 0.0f) continue;

                const float* w = shape.weight.data() + shape.offset[k];
                float p = 0.0f;
                for (int i = 0, b = shape.first[k]; i < shape.count[k]; ++i, ++b)
                    p += w[i] * (sumRe[(size_t) b] * sumRe[(size_t) b] + sumIm[(size_t) b] * sumIm[(size_t) b]);
                power[k] += share * p;
            }
            ++e;
        }
    }

    if (same)
        channels[1].power = channels[0].power;

    auto &a = channels[0].power, &b = channels[1].power;
    for (size_t k = 0; k < points; ++k)
    {
        uiSpectrum[k].store (10.0f * std::log10 (jmax (a[k], b[k]) + 1.0e-12f), std::memory_order_relaxed);
        const float both = 0.5f * (a[k] + b[k]);
        a[k] += s.link * (both - a[k]);
        b[k] += s.link * (both - b[k]);
    }
}

// from a spectrum to a cut in dB for every point
void Suppressor::decide (Channel& c, int ch, const Settings& s)
{
    float loudest = 0.0f;
    for (size_t k = 0; k < points; ++k)
    {
        if (! (c.power[k] < 1.0e12f)) c.power[k] = 0.0f;        // another plugin's nonsense mustn't stay in here
        c.smooth[k] += steady[k] * (c.power[k] - c.smooth[k]);
        loudest = jmax (loudest, c.smooth[k]);
    }

    // The slope of the whole spectrum goes out first. What's left is compared as power, not dB: the gaps
    // between the overtones of a note count for little, so an overtone as loud as its neighbours stays.
    std::array<float, points> peak, around, want, trend;
    const float floor = loudest * 1.0e-6f + 1.0e-9f;
    for (size_t k = 0; k < points; ++k)
        trend[k] = want[k] = 10.0f * std::log10 (c.smooth[k] + floor);

    blur (trend, broad);
    for (size_t k = 0; k < points; ++k)
        peak[k] = around[k] = std::exp (2.0f * dbToLn (want[k] - trend[k]));

    blur (peak, fine);
    blur (around, wide);
    for (size_t k = 0; k < points; ++k)
    {
        peak[k]   = 10.0f * std::log10 (peak[k]);
        around[k] = 10.0f * std::log10 (around[k]);
    }

    // Down low the overtones of one note lie far apart, with nothing in between to compare them with.
    // There a neighbour about as loud, half an octave to an octave away, counts as the surroundings.
    for (int k = 0; k < sparse; ++k)
    {
        float beside = -200.0f;
        for (int d = 20; d <= 52; ++d)
            beside = jmax (beside, peak[(size_t) (k + d)], k >= d ? peak[(size_t) (k - d)] : -200.0f);
        around[(size_t) k] = jmax (around[(size_t) k], beside - 30.0f * jmax (0.0f, (float) (k - sparse + 48) / 48.0f));
    }

    const float share = jlimit (0.0f, 1.0f, ch == 0 ? 1.0f - s.focus : 1.0f + s.focus);
    const auto& sens = sensitivity[(size_t) ch];

    if (s.hard)     // over a fixed line, and over the surroundings: the more detail, the more they protect
    {
        const float line = -28.0f - 3.0f * s.depth, amount = share * jmin (1.0f, s.depth);
        for (size_t k = 0; k < points; ++k)
        {
            const float level = peak[k] + trend[k], beside = around[k] + trend[k];
            const float limit = jmax (line + thresholdTilt[k] - sens[k], beside - margin[k]);
            want[k] = amount * 0.9f * softKnee (level - limit, 3.0f);
        }
    }
    else            // only relative to the surroundings: the same quiet or loud
    {
        const float amount = share * 0.2f * std::pow (s.depth, 1.4f);
        for (size_t k = 0; k < points; ++k)
        {
            const float over = softKnee (peak[k] - around[k] - margin[k], 2.5f);
            const float tamed = over < 12.0f ? over : 12.0f + (over - 12.0f) * 0.35f;       // a lone clean note isn't a fault
            want[k] = amount * Decibels::decibelsToGain (sens[k], lowest) * tamed;
        }
    }

    for (size_t k = 0; k < points; ++k)
    {
        const float target = jmin (want[k], s.maxCut, 48.0f);
        c.cut[k] += (target > c.cut[k] ? attackC[k] : releaseC[k]) * (target - c.cut[k]);
        if (c.cut[k] < 1.0e-4f) c.cut[k] = 0.0f;
        uiCut[(size_t) ch][k].store (c.cut[k], std::memory_order_relaxed);
    }

    // what the filter does: the cut, or the part of the sound that a band looks at
    if (isPositiveAndBelow (s.listen, Settings::maxBands))
        for (size_t k = 0; k < points; ++k)
        {
            const float removed = s.listenDelta ? 1.0f - Decibels::decibelsToGain (-c.cut[k]) : 1.0f;
            c.curve[k] = Decibels::gainToDecibels (removed * region[k], lowest);
        }
    else
        for (size_t k = 0; k < points; ++k)
            c.curve[k] = -c.cut[k];
}

void Suppressor::makeFilter (const std::array<float, points>& db, Channel::Frame& f)
{
    const int size = filterFft.size(), bins = size / 2 + 1, headLength = 2 * hop;
    float most = 0.0f;
    for (auto v : db) most = jmax (most, std::abs (v));

    if (most < 1.0e-3f)         // nothing to do: a clean copy, to the last bit
    {
        FloatVectorOperations::clear (time2.data(), taps);
        time2[now.linear ? (size_t) taps / 2 : 0] = 1.0f;
    }
    else
    {
        for (int i = 0; i < bins; ++i)
        {
            const size_t k = (size_t) binPoint[(size_t) i];
            magRe[(size_t) i] = dbToLn (db[k] + binFrac[(size_t) i] * (db[k + 1] - db[k]));
        }
        FloatVectorOperations::clear (magIm.data(), bins);
        const int bend = taps / 4;

        if (now.linear)
        {
            for (int i = 0; i < bins; ++i) magRe[(size_t) i] = std::exp (magRe[(size_t) i]);
            filterFft.inverse (magRe.data(), magIm.data(), time.data());
            for (int i = 0; i < taps; ++i)
            {
                const int edge = jmin (i, taps - i);
                const float w = edge >= bend ? 1.0f : 0.5f - 0.5f * std::cos (MathConstants<float>::pi * (float) edge / (float) bend);
                time2[(size_t) i] = w * time[(size_t) ((i - taps / 2) & (size - 1))];
            }
        }
        else
        {
            // minimum phase: fold the cepstrum onto positive time
            filterFft.inverse (magRe.data(), magIm.data(), time.data());
            FloatVectorOperations::multiply (time.data() + 1, 2.0f, size / 2 - 1);
            FloatVectorOperations::clear (time.data() + size / 2 + 1, size / 2 - 1);
            filterFft.forward (time.data(), magRe.data(), magIm.data());
            for (int i = 0; i < bins; ++i)
            {
                const float g = std::exp (magRe[(size_t) i]), p = magIm[(size_t) i];
                magRe[(size_t) i] = g * std::cos (p);
                magIm[(size_t) i] = g * std::sin (p);
            }
            filterFft.inverse (magRe.data(), magIm.data(), time2.data());
            for (int i = taps - bend; i < taps; ++i)
                time2[(size_t) i] *= 0.5f + 0.5f * std::cos (MathConstants<float>::pi * (float) (i - taps + bend) / (float) bend);
        }
    }

    FloatVectorOperations::copy (f.head.data(), time2.data(), headLength);
    FloatVectorOperations::copy (time.data(), time2.data() + headLength, taps - headLength);
    FloatVectorOperations::clear (time.data() + taps - headLength, tailFft.size() - taps + headLength);
    tailFft.forward (time.data(), f.tailRe.data(), f.tailIm.data());
}

// all of a frame's input is in: the rest of its filter, which starts to sound right now
void Suppressor::finishFrame (Channel& c, int frame)
{
    auto& f = c.frames[(size_t) frame];
    const int size = tailFft.size(), length = 2 * hop, bins = size / 2 + 1;
    FloatVectorOperations::copy (time.data(), f.input.data(), length);
    FloatVectorOperations::clear (time.data() + length, size - length);
    tailFft.forward (time.data(), sumRe.data(), sumIm.data());

    for (size_t i = 0; i < (size_t) bins; ++i)
    {
        const float re = sumRe[i] * f.tailRe[i] - sumIm[i] * f.tailIm[i];
        sumIm[i] = sumRe[i] * f.tailIm[i] + sumIm[i] * f.tailRe[i];
        sumRe[i] = re;
    }

    tailFft.inverse (sumRe.data(), sumIm.data(), time.data());
    FloatVectorOperations::add (c.out.data() + outPos, time.data(), size);
}

void Suppressor::startFrame (const Settings& s)
{
    const int size = tailFft.size();

    if (outPos + 2 * size > (int) channels[0].out.size())
    {
        for (auto& c : channels)
        {
            std::memmove (c.out.data(), c.out.data() + outPos, sizeof (float) * (size_t) size);
            FloatVectorOperations::clear (c.out.data() + size, (int) c.out.size() - size);
        }
        outPos = 0;
    }

    newest ^= 1;
    updateBands (s);
    updateShapes (s);
    analyse (s);

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& c = channels[(size_t) ch];
        finishFrame (c, newest);
        decide (c, ch, s);

        if (ch == 1 && c.curve == channels[0].curve)
        {
            auto &from = channels[0].frames[(size_t) newest], &to = c.frames[(size_t) newest];
            FloatVectorOperations::copy (to.head.data(), from.head.data(), 2 * hop);
            FloatVectorOperations::copy (to.tailRe.data(), from.tailRe.data(), size / 2 + 1);
            FloatVectorOperations::copy (to.tailIm.data(), from.tailIm.data(), size / 2 + 1);
        }
        else
        {
            makeFilter (c.curve, c.frames[(size_t) newest]);
        }

        if (starting)       // nothing to cross over from yet
        {
            auto &from = c.frames[(size_t) newest], &to = c.frames[(size_t) (newest ^ 1)];
            to.head = from.head;
            to.tailRe = from.tailRe;
            to.tailIm = from.tailIm;
        }
    }

    starting = false;
}

//==============================================================================
static void addTwo (float* SONYA_RESTRICT y, const float* SONYA_RESTRICT a, const float* SONYA_RESTRICT b, float ga, float gb, int n)
{
    for (int i = 0; i < n; ++i)
        y[i] += ga * a[i] + gb * b[i];
}

void Suppressor::process (float* left, float* right, const float* keyLeft, const float* keyRight, int n, const Settings& s)
{
    const auto wanted = structureOf (s);
    const bool listening = isPositiveAndBelow (s.listen, Settings::maxBands);
    const auto aim = [this] (SmoothedValue<float>& v, float target) { if (fresh) v.setCurrentAndTargetValue (target); else v.setTargetValue (target); };
    aim (onAmount, s.on || listening ? 1.0f : 0.0f);
    aim (deltaAmount, s.delta && ! listening ? 1.0f : 0.0f);
    aim (keyAmount, s.keyListen && s.key ? 1.0f : 0.0f);
    aim (mix, listening ? 1.0f : s.mix);
    aim (trim, listening ? 1.0f : Decibels::decibelsToGain (s.trimDb));
    aim (out, Decibels::decibelsToGain (s.outDb));

    if (fresh)
    {
        restart (wanted);
        fade.setCurrentAndTargetValue (1.0f);
        fresh = false;
    }

    for (int done = 0; done < n;)
    {
        if (wanted != now)
        {
            fade.setTargetValue (0.0f);
            if (! fade.isSmoothing())
            {
                restart (wanted);
                warmUp = now.linear ? taps / 2 : 0;     // until then nothing has come through the filter
            }
        }
        else if (warmUp <= 0)
        {
            fade.setTargetValue (1.0f);
        }

        if (hopPos == 0)
            startFrame (s);

        const int m = jmin (n - done, hop - hopPos), length = 2 * hop;
        const int ahead = lookahead (now), late = latency (now);
        const size_t young = (size_t) newest, old = young ^ 1;

        for (int i = 0; i < m; ++i, ++clock, ++outPos)
        {
            const size_t at = (size_t) (clock & mask);
            const int j = done + i;
            audio[0][at] = left[j];
            audio[1][at] = right[j];
            keys[0][at] = keyLeft != nullptr ? keyLeft[j] : left[j];
            keys[1][at] = keyRight != nullptr ? keyRight[j] : right[j];

            if (! exactlyEqual (keys[0][at], keys[1][at])) lastDifferent = clock;

            const size_t from = (size_t) ((clock - ahead) & mask), dryAt = (size_t) ((clock - late) & mask);
            const float inL = audio[0][from], inR = audio[1][from];
            const float x[2] { now.midSide ? 0.5f * (inL + inR) : inL, now.midSide ? 0.5f * (inL - inR) : inR };
            const size_t p = (size_t) (hopPos + i), q = p + (size_t) hop;
            float y[2];

            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto& c = channels[ch];
                const float a = x[ch] * window[p], b = x[ch] * window[q];
                c.frames[young].input[p] = a;
                c.frames[old].input[q] = b;
                addTwo (c.out.data() + outPos, c.frames[young].head.data(), c.frames[old].head.data(), a, b, length);
                y[ch] = c.out[(size_t) outPos];
            }

            const float wet[2] { now.midSide ? y[0] + y[1] : y[0], now.midSide ? y[0] - y[1] : y[1] };
            const float gOn = onAmount.getNextValue(), gDelta = deltaAmount.getNextValue(), gKey = keyAmount.getNextValue();
            const float gMix = mix.getNextValue(), gTrim = trim.getNextValue(), gOut = out.getNextValue(), gFade = fade.getNextValue();

            for (size_t ch = 0; ch < 2; ++ch)
            {
                const float dry = audio[ch][dryAt];
                const float normal = dry + gMix * (wet[ch] * gTrim - dry), removed = gMix * (dry - wet[ch]);
                float v = normal + gDelta * (removed - normal);
                v += gKey * (keys[ch][dryAt] - v);
                v = dry + gOn * (v * gOut - dry);
                (ch == 0 ? left : right)[j] = v * gFade;
            }
        }

        done += m;
        warmUp -= jmin (warmUp, m);
        hopPos = (hopPos + m) % hop;
    }
}
} // namespace sonya
