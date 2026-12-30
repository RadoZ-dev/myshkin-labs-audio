#include "Vocoder.h"

namespace inq
{
void Fft::prepare (int size)
{
    n = size;
    int bits = 0;
    while (1 << bits < n) ++bits;
    twiddle.resize ((size_t) n / 2);
    reversed.resize ((size_t) n);

    for (int i = 0; i < n / 2; ++i)
        twiddle[(size_t) i] = std::polar (1.0f, -MathConstants<float>::twoPi * (float) i / (float) n);

    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b) r |= ((i >> b) & 1) << (bits - 1 - b);
        reversed[(size_t) i] = r;
    }
}

void Fft::run (std::complex<float>* x) const
{
    for (int i = 0; i < n; ++i)
        if (const int r = reversed[(size_t) i]; r > i)
            std::swap (x[i], x[r]);

    for (int half = 1; half < n; half *= 2)
        for (int base = 0; base < n; base += 2 * half)
            for (int k = 0; k < half; ++k)
            {
                const auto w = twiddle[(size_t) (k * (n / 2 / half))];
                const auto b = x[base + k + half];
                const std::complex<float> t (b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real());
                const auto a = x[base + k];
                x[base + k] = a + t;
                x[base + k + half] = a - t;
            }
}

//==============================================================================
void Engine::prepare (double sampleRate, int maxBlock)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    frame = 1024;
    while (frame < 8192 && sr > 70000.0 * frame / 1024) frame *= 2;
    hop = frame / 4;
    fft.prepare (frame);
    hopCount = recPos = histPos = 0;
    window.resize ((size_t) frame);

    for (int i = 0; i < frame; ++i)         // leans on the newest samples, to follow speech closely
    {
        const double t = (i + 0.5) / frame, pi = MathConstants<double>::pi;
        window[(size_t) i] = (float) (t < 0.7 ? 0.5 - 0.5 * std::cos (pi * t / 0.7) : 0.5 + 0.5 * std::cos (pi * (t - 0.7) / 0.3));
    }

    voiceRec.assign ((size_t) frame, 0.0f);
    carrierRec.assign ((size_t) frame, 0.0f);
    voicePower.assign ((size_t) frame / 2 + 1, 0.0f);
    carrierPower = voicePower;
    logGain = voicePower;
    voiceNow.assign (maxBands, 0.0f);
    voiceBand.assign (maxBands, 0.0f);
    carrierBand.assign (maxBands, 0.0f);
    work.assign ((size_t) frame, {});
    for (auto& f : filter) f.fill (0.0f);
    for (auto& h : hist) h.assign (2 * taps, 0.0f);         // written twice, so the filter reads one straight piece
    gate = hiss = hissNow = open = 0.0f;
    wasHeld = false;
    lastBands = 0;
    dirt = {};

    for (auto& o : oscs) { o.level = o.to = 0.0f; o.note = o.wanted = -1.0; }

    tracker.prepare (sr, jmax (64, maxBlock));
    trackSettings.lowestNote = 28;
    trackSettings.gateDb = -50.0f;
    trackSettings.dry = 0.0f;
    trackSettings.input = dbl::inBoth;
    trackBuf.setSize (2, jmax (64, maxBlock));
    trackMidi.ensureSize (2048);
}

void Engine::noteOn (int note)
{
    if (keysDown == 0) keyCount = 0;        // a new chord
    ++keysDown;
    for (int i = 0; i < keyCount; ++i) if (keys[(size_t) i] == note) return;
    if (keyCount < (int) keys.size()) keys[(size_t) keyCount++] = note;
}

void Engine::noteOff (int)  { keysDown = jmax (0, keysDown - 1); }      // the chord stays: the voice decides when it sounds

//==============================================================================
void Engine::spectrum (const std::vector<float>& rec, std::vector<float>& power)
{
    for (int i = 0; i < frame; ++i)
        work[(size_t) i] = rec[(size_t) ((recPos + i) & (frame - 1))] * window[(size_t) i];

    fft.run (work.data());
    const float scale = 1.0f / (float) frame;

    for (int k = 0; k <= frame / 2; ++k)
        power[(size_t) k] = std::norm (work[(size_t) k]) * scale * scale;
}

// bands are narrow at the bottom and wide at the top, like hearing. 70 Hz to 11 kHz
static float warp (float hz)        { return 26.81f * hz / (1960.0f + hz); }
static float unwarp (float z)       { return 1960.0f * z / (26.81f - z); }
static const float lowZ = warp (70.0f), highZ = warp (11000.0f);

float Engine::centre (int b, int count) const     { return unwarp (lowZ + (highZ - lowZ) * ((float) b + 0.5f) / (float) count); }

void Engine::bandLevels (const std::vector<float>& power, int count, std::vector<float>& level) const
{
    const float perBin = (float) sr / (float) frame;

    for (int b = 0; b < count; ++b)
    {
        const float a = unwarp (lowZ + (highZ - lowZ) * (float) b / (float) count) / perBin;
        const float z = jmin ((float) (frame / 2 - 1), unwarp (lowZ + (highZ - lowZ) * (float) (b + 1) / (float) count) / perBin);
        float sum = 0.0f, width = 0.0f;

        if (z - a < 1.5f)                           // narrower than the analysis: read between its points
        {
            const float mid = jlimit (0.0f, (float) (frame / 2 - 1), 0.5f * (a + z));
            const int k = (int) mid;
            sum = power[(size_t) k] + (mid - (float) k) * (power[(size_t) k + 1] - power[(size_t) k]);
            width = 1.0f;
        }
        else
        {
            for (int k = (int) a; k <= (int) z; ++k)
            {
                const float w = jmin ((float) k + 0.5f, z) - jmax ((float) k - 0.5f, a);
                if (w > 0.0f) { sum += w * power[(size_t) k]; width += w; }
            }
        }

        level[(size_t) b] = std::sqrt (sum / jmax (0.01f, width));
    }
}

float Engine::at (const std::vector<float>& level, int count, float hz) const
{
    const float x = (warp (jmax (1.0f, hz)) - lowZ) / (highZ - lowZ) * (float) count - 0.5f;
    if (x <= 0.0f) return level[0];
    if (x >= (float) (count - 1)) return level[(size_t) count - 1];
    const int i = (int) x;
    return level[(size_t) i] + (x - (float) i) * (level[(size_t) i + 1] - level[(size_t) i]);
}

// every 5 ms: the voice's shape becomes the next filter
void Engine::renew (const Settings& s)
{
    now = 1 - now;                                  // what we were moving towards is where we are
    auto& next = filter[(size_t) (1 - now)];
    const int count = jlimit (8, maxBands, s.bands);
    static constexpr int coarse = 20;
    const float perBin = (float) sr / (float) frame, seconds = (float) (hop / sr);

    spectrum (voiceRec, voicePower);
    bandLevels (voicePower, count, voiceNow);

    float loud = 0.0f, low = 1.0e-9f, high = 0.0f;

    for (int k = (int) (90.0f / perBin); k < (int) (11000.0f / perBin); ++k)
    {
        const float p = voicePower[(size_t) k], hz = (float) k * perBin;
        loud += p;
        if (hz < 1500.0f) low += p;
        if (hz > 3000.0f) high += p;
    }

    loud = std::sqrt (loud * 4.0f);                 // roughly the level of the voice
    uiVoice = loud;
    const float threshold = Decibels::decibelsToGain (s.gateDb);
    const float gateTo = loud > threshold ? 1.0f : loud < threshold * 0.6f ? 0.0f : gate > 0.5f ? 1.0f : 0.0f;
    gate += (gateTo > gate ? 0.8f : 1.0f - std::exp (-seconds / 0.05f)) * (gateTo - gate);

    if (! s.hold || count != lastBands)
    {
        const float close = std::exp (-seconds / jmax (0.004f, s.smooth));

        if (count != lastBands)
            std::fill (voiceBand.begin(), voiceBand.end(), 0.0f);

        for (size_t b = 0; b < (size_t) count; ++b)
            voiceBand[b] = jmax (voiceNow[b] * gate, voiceBand[b] * close);

        hiss = s.consonants * jlimit (0.0f, 1.0f, (high / (low + high) - 0.35f) * 3.0f) * gate;
        lastBands = count;
    }
    else
    {
        hiss = 0.0f;                                // a held vowel has no s in it
    }

    spectrum (carrierRec, carrierPower);
    bandLevels (carrierPower, coarse, carrierBand);
    float top = 1.0e-5f, mean = 0.0f;
    for (int b = 0; b < coarse; ++b) { top = jmax (top, carrierBand[(size_t) b]); mean += carrierBand[(size_t) b] * carrierBand[(size_t) b]; }
    mean = std::sqrt (mean / (float) coarse) + 1.0e-5f;
    for (int b = 0; b < coarse; ++b) carrierBand[(size_t) b] = jmax (carrierBand[(size_t) b], 0.012f * top, 2.0e-5f);

    const float shift = std::pow (2.0f, -s.formant / 12.0f);
    const float reference = std::pow (mean, 1.0f - s.clarity);
    float biggest = 0.0f;

    for (int k = 0; k <= frame / 2; ++k)
    {
        const float hz = jmax (1.0f, (float) k * perBin);
        float g = at (voiceBand, count, hz * shift) / (reference * std::pow (at (carrierBand, coarse, hz), s.clarity));
        g *= std::pow (hz / 1000.0f, 0.7f * s.tone);
        if (hz < 60.0f)    g *= hz / 60.0f;
        if (hz > 11500.0f) g *= jmax (0.0f, 1.0f - (hz - 11500.0f) / 4000.0f);
        logGain[(size_t) k] = jmin (g, 60.0f);
        biggest = jmax (biggest, logGain[(size_t) k]);
    }

    for (int b = 0; b < count; ++b) uiBand[(size_t) b] = voiceBand[(size_t) b] * 14.0f;
    uiBands = count;

    if (biggest < 1.0e-5f)
    {
        next.fill (0.0f);
        return;
    }

    // Gains to a minimum-phase filter: it answers at once instead of after half its length.
    const float bottom = biggest * 1.0e-3f;

    for (int k = 0; k <= frame / 2; ++k)
    {
        const float v = std::log (jmax (bottom, logGain[(size_t) k]));
        work[(size_t) k] = v;
        if (k > 0 && k < frame / 2) work[(size_t) (frame - k)] = v;
    }

    fft.run (work.data());                          // real and even, so forwards and back are the same
    const float inv = 1.0f / (float) frame;

    for (int i = 0; i < frame; ++i)
    {
        const float c = work[(size_t) i].real() * inv;
        work[(size_t) i] = i == 0 || i == frame / 2 ? c : i < frame / 2 ? 2.0f * c : 0.0f;
    }

    fft.run (work.data());

    for (auto& w : work)                            // conjugated, because the way back is a forward transform again
        w = std::conj (std::polar (std::exp (w.real()), w.imag()));

    fft.run (work.data());

    for (int i = 0; i < taps; ++i)
    {
        const float fade = i < taps * 3 / 4 ? 1.0f : 0.5f + 0.5f * std::cos (MathConstants<float>::pi * (float) (i - taps * 3 / 4) / (float) (taps / 4));
        next[(size_t) i] = work[(size_t) i].real() * inv * fade;
    }
}

//==============================================================================
static double polyBlep (double t, double dt)
{
    if (t < dt)        { t /= dt; return t + t - t * t - 1.0; }
    if (t > 1.0 - dt)  { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
    return 0.0;
}

void Engine::chord (const Settings& s)
{
    double notes[8];
    int n = 0;
    const auto add = [&] (double v) { if (n < 8) notes[n++] = jlimit (16.0, 108.0, v); };

    switch (s.source)
    {
        case srcFollow: add (followed + 12.0f * (float) s.octave); break;
        case srcDrone:  add (s.root); add (s.root + 12.0f); break;
        case srcMajor:  for (int i : { 0, 7, 12, 16, 19 }) add (s.root + (float) i); break;
        case srcMinor:  for (int i : { 0, 7, 12, 15, 19 }) add (s.root + (float) i); break;
        case srcKeys:   for (int i = 0; i < keyCount; ++i) add (keys[(size_t) i] + 12 * s.octave); break;
        default: break;
    }

    for (int i = 0; i < 8; ++i)
    {
        auto& o = oscs[(size_t) i];
        o.to = i < n ? 1.0f / std::sqrt ((float) n) : 0.0f;
        if (i < n) { o.wanted = notes[i]; if (o.note < 0.0 || o.level < 0.001f) o.note = o.wanted; }
        // every 32 samples: glide to a new note within a few ms
        o.note += (1.0 - std::exp (-32.0 / (0.012 * sr))) * (o.wanted - o.note);
    }
}

void Engine::synth (float& l, float& r, const Settings& s)
{
    l = r = 0.0f;
    const float glide = (float) (1.0 / (0.01 * sr));

    for (auto& o : oscs)
    {
        if (o.level < o.to) o.level = jmin (o.to, o.level + glide); else o.level = jmax (o.to, o.level - glide);
        if (o.level <= 0.0f || o.note < 0.0) continue;

        const double f = 440.0 * std::exp2 ((o.note - 69.0) / 12.0) / sr;
        const int count = s.wave == waveChoir ? 4 : 2;
        static const double spreadChoir[4] = { 0.9945, 0.9982, 1.0019, 1.0056 }, spreadTwo[2] = { 0.9994, 1.0006 };

        for (int k = 0; k < count; ++k)
        {
            const double dt = f * (s.wave == waveChoir ? spreadChoir[k] : spreadTwo[k]);
            auto& p = o.phase[k];
            p += dt;
            if (p >= 1.0) p -= 1.0;
            double v = 2.0 * p - 1.0 - polyBlep (p, dt);

            if (s.wave == wavePulse)                // a saw minus a shifted one
            {
                double q = p + 0.22;
                if (q >= 1.0) q -= 1.0;
                v -= 2.0 * q - 1.0 - polyBlep (q, dt);
            }

            const float x = (float) v * o.level * (s.wave == waveChoir ? 0.14f : 0.2f);
            const float side = count == 4 ? (float) k / 3.0f : (float) k * 0.5f + 0.25f;
            l += x * (1.2f - side);
            r += x * (0.2f + side);
        }
    }
}

float Engine::dirty (int ch, float x, double gain)
{
    auto& z = dirt[(size_t) ch];
    const auto integral = [] (double v) { const double a = std::abs (v); return a + std::log1p (std::exp (-2.0 * a)); };
    const double in = x * gain + 0.2, area = integral (in), d = in - z.last;
    const double y = std::abs (d) > 1.0e-5 ? (area - z.lastInt) / d : std::tanh (0.5 * (in + z.last));
    z.last = in;
    z.lastInt = area;
    z.dcY = 0.998f * (z.dcY + (float) y - z.dcX);
    z.dcX = (float) y;
    return z.dcY * 0.4f;
}

// eight running sums, so the compiler can use the processor's wide registers
static float dot (const float* a, const float* b)
{
    float sum[8] {};
    for (int i = 0; i < Engine::taps; i += 8)
        for (int k = 0; k < 8; ++k)
            sum[k] += a[i + k] * b[i + k];
    return sum[0] + sum[1] + sum[2] + sum[3] + sum[4] + sum[5] + sum[6] + sum[7];
}

void Engine::process (AudioBuffer<float>& io, const float* gL, const float* gR, const float* voice, const Settings& s)
{
    const int n = io.getNumSamples();
    auto* L = io.getWritePointer (0);
    auto* R = io.getNumChannels() > 1 ? io.getWritePointer (1) : nullptr;
    const float fast = (float) (1.0 - std::exp (-1.0 / (0.008 * sr)));
    const double dirtGain = 1.5 * std::pow (40.0, (double) s.dirt);
    const float gainTo = Decibels::decibelsToGain (s.voiceDb);

    if (s.source == srcFollow)
    {
        for (int from = 0; from < n; from += trackBuf.getNumSamples())
        {
            const int m = jmin (n - from, trackBuf.getNumSamples());
            AudioBuffer<float> view (trackBuf.getArrayOfWritePointers(), 2, m);
            view.copyFrom (0, 0, gL + from, m);
            view.copyFrom (1, 0, gR + from, m);
            trackMidi.clear();
            tracker.process (view, 2, trackSettings, trackMidi);
        }

        if (tracker.uiNote.load() >= 0 && tracker.uiPitch.load() > 0.0f)
            followed = tracker.uiPitch.load();
    }

    for (int i = 0; i < n; ++i)
    {
        if (tick-- <= 0) { chord (s); tick = 31; }

        const float inL = gL[i], inR = gR[i], v0 = voice[i];
        voiceGain += fast * (gainTo - voiceGain);
        const float v = v0 * voiceGain;

        // ---- what gets shaped ----
        guitarMix += fast * ((s.source == srcGuitar ? 1.0f : 0.0f) - guitarMix);
        float cL = 0.0f, cR = 0.0f;
        if (guitarMix < 0.999f || s.source != srcGuitar) { synth (cL, cR, s); cL *= 1.0f - guitarMix; cR *= 1.0f - guitarMix; }

        if (guitarMix > 0.0005f)
        {
            const float amount = jmin (1.0f, s.dirt * 4.0f);
            const float a = inL + amount * (dirty (0, inL, dirtGain) - inL), b = inR + amount * (dirty (1, inR, dirtGain) - inR);
            cL += guitarMix * a;
            cR += guitarMix * b;
        }

        hissNow += fast * (hiss - hissNow);
        const float noise = (rng.nextFloat() * 2.0f - 1.0f) * hissNow * 0.35f;
        cL = cL * (1.0f - 0.7f * hissNow) + noise;
        cR = cR * (1.0f - 0.7f * hissNow) + noise;

        // ---- listen ----
        voiceRec[(size_t) recPos] = v;
        carrierRec[(size_t) recPos] = 0.5f * (cL + cR);
        recPos = (recPos + 1) & (frame - 1);

        if (++hopCount >= hop)
        {
            hopCount = 0;
            renew (s);
        }

        // ---- shape ----
        histPos = (histPos + taps - 1) % taps;
        hist[0][(size_t) histPos] = hist[0][(size_t) (histPos + taps)] = cL;
        hist[1][(size_t) histPos] = hist[1][(size_t) (histPos + taps)] = cR;
        const float t = (float) hopCount / (float) hop;
        const auto* from = filter[(size_t) now].data();
        const auto* to = filter[(size_t) (1 - now)].data();
        const float aL = dot (from, hist[0].data() + histPos), bL = dot (to, hist[0].data() + histPos);
        const float aR = dot (from, hist[1].data() + histPos), bR = dot (to, hist[1].data() + histPos);
        auto top = [] (float x) { const float a = std::abs (x); return a < 0.8f ? x : std::copysign (0.8f + 0.25f * std::tanh ((a - 0.8f) * 4.0f), x); };
        const float wL = top (aL + t * (bL - aL)), wR = top (aR + t * (bR - aR));

        wetG   += fast * (s.wet - wetG);
        voiceG += fast * (s.voiceOut - voiceG);
        dryG   += fast * ((s.wetOnly ? 0.0f : s.guitarOut) - dryG);
        passG  += fast * ((s.wetOnly ? 0.0f : 1.0f) - passG);      // switched off: the guitar, or nothing
        onG    += fast * ((s.on ? 1.0f : 0.0f) - onG);

        const float oL = wL * wetG + v * voiceG + inL * dryG, oR = wR * wetG + v * voiceG + inR * dryG;
        const float pL = inL * passG, pR = inR * passG, yL = pL + onG * (oL - pL), yR = pR + onG * (oR - pR);
        if (R != nullptr) { L[i] = yL; R[i] = yR; }
        else              { L[i] = 0.5f * (yL + yR); }
    }

    if (! std::isfinite (L[n > 0 ? n - 1 : 0]) || ! std::isfinite (voiceBand[0] + gate + hiss))
    {
        prepare (sr, trackBuf.getNumSamples());
        io.clear();
    }

    uiHiss = hiss;
    uiNote = s.source == srcFollow ? roundToInt (followed) : -1;
}
} // namespace inq
