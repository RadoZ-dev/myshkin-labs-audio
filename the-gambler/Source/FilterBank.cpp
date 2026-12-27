#include "FilterBank.h"

namespace gmb
{
const char* const patternNames[numPatterns] = { "Climb", "Fall", "Bounce", "Pairs", "Inside out", "Outside in", "Odd / even", "Tremolo",
                                                "Slicer", "3 + 3 + 2", "Low / high", "Zigzag", "Clave", "Stack up", "Eight clocks", "Roulette" };

struct Pattern { int length; std::array<uint8, maxSteps> steps; };

static const Pattern patterns[patPoly] =
{
    { 8,  { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 } },
    { 8,  { 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 } },
    { 14, { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02 } },
    { 4,  { 0x11, 0x22, 0x44, 0x88 } },
    { 4,  { 0x18, 0x24, 0x42, 0x81 } },
    { 4,  { 0x81, 0x42, 0x24, 0x18 } },
    { 2,  { 0x55, 0xaa } },
    { 2,  { 0xff, 0x00 } },
    { 16, { 0xff, 0x00, 0x00, 0xff, 0x00, 0xff, 0xff, 0x00, 0xff, 0x00, 0xff, 0x00, 0x00, 0xff, 0xff, 0x00 } },
    { 8,  { 0x07, 0x00, 0x40, 0x1c, 0x00, 0x80, 0xe0, 0x02 } },
    { 8,  { 0x03, 0x60, 0x90, 0x60, 0x0c, 0x90, 0x60, 0x90 } },
    { 12, { 0x01, 0x04, 0x02, 0x08, 0x04, 0x10, 0x08, 0x20, 0x10, 0x40, 0x20, 0x80 } },
    { 16, { 0x33, 0x00, 0x00, 0x66, 0x00, 0x00, 0xcc, 0x00, 0x00, 0x00, 0x99, 0x00, 0x3c, 0x00, 0x00, 0x00 } },
    { 8,  { 0x01, 0x03, 0x07, 0x0f, 0x1f, 0x3f, 0x7f, 0xff } },
};

int lengthOf (int p)        { return p < patPoly ? patterns[jlimit (0, patPoly - 1, p)].length : 16; }

int maskFor (int p, int seed, int64 step)
{
    if (p == patPoly)                               // every filter counts to its own number
    {
        static const int periods[numBands] = { 8, 3, 5, 4, 7, 6, 9, 11 };
        int m = 0;

        for (int b = 0; b < numBands; ++b)
            if (step % periods[b] == 0)
                m |= 1 << b;

        return m;
    }

    if (p >= patRoulette)                           // sixteen steps drawn from the seed
    {
        Random r ((int64) seed * 7919 + (step % 16) * 104729);
        r.nextInt(); r.nextInt();

        if (r.nextFloat() < 0.18f)
            return 0;

        int m = 1 << r.nextInt (numBands);
        if (r.nextFloat() < 0.6f)  m |= 1 << r.nextInt (numBands);
        if (r.nextFloat() < 0.25f) m |= 1 << r.nextInt (numBands);
        return m;
    }

    const auto& pat = patterns[jlimit (0, patPoly - 1, p)];
    return pat.steps[(size_t) (step % pat.length)];
}

float frequencyOf (int bank, int band)
{
    static const float f[3][numBands] = { { 180, 290, 450, 690, 1030, 1540, 2280, 3400 },
                                          { 80, 125, 195, 300, 460, 710, 1090, 1680 },
                                          { 270, 400, 600, 880, 1250, 1750, 2450, 3300 } };
    return f[jlimit (0, 2, bank)][jlimit (0, numBands - 1, band)];
}

void Engine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    reset();
}

void Engine::reset()
{
    for (auto& f : filt) f = {};
    env.fill (0.0f);
    rise.fill (0);
    lastStep = -1;
    ownBeat = 0.0;
    tick = 0;
    rolling = false;
}

void Engine::update (const Settings& s)
{
    lfoPhase += s.lfoRate * 16.0 / sr;
    lfoPhase -= std::floor (lfoPhase);
    const float semis = s.shift + s.lfoDepth * 12.0f * (float) std::sin (MathConstants<double>::twoPi * lfoPhase);
    const float ratio = std::pow (2.0f, semis / 12.0f);
    const float q = 1.5f * std::pow (14.0f, s.resonance);              // 1.5 .. 21
    makeup = 1.5f * std::pow (q / 1.5f, 0.42f);                         // narrower bands let less through

    for (size_t b = 0; b < numBands; ++b)
    {
        const float f = jlimit (30.0f, (float) (sr * 0.45), frequencyOf (s.bank, (int) b) * ratio);
        g[b] = std::tan (MathConstants<float>::pi * f / (float) sr);
        k[b] = 1.0f / q;
        a1[b] = 1.0f / (1.0f + g[b] * (g[b] + k[b]));

        const float pan = ((b & 1) ? 1.0f : -1.0f) * s.spread * 0.9f;
        gainL[b] = s.level[b] * std::sqrt (0.5f * (1.0f - pan)) * 1.41421f;
        gainR[b] = s.level[b] * std::sqrt (0.5f * (1.0f + pan)) * 1.41421f;
    }
}

void Engine::deal (const Settings& s, int64 step, double stepSamples)
{
    int mask = maskFor (s.pattern, s.seed, step);

    if (s.luck > 0.0f && rng.nextFloat() < s.luck)      // the wheel decides: another hand with as many cards
    {
        int cards = jmax (1, countNumberOfBits ((uint32) mask)), other = 0;

        for (; cards > 0; --cards)
            other |= 1 << rng.nextInt (numBands);

        mask = mask == 0xff || mask == 0 ? (rng.nextBool() ? 0xff : 0) : other;
    }

    const int up = jmax ((int) (sr * 0.002), roundToInt (stepSamples * 0.95 * s.shape));

    for (size_t b = 0; b < numBands; ++b)
        if (mask & (1 << b))
        {
            rise[b] = up;
            riseStep[b] = (1.0f - env[b]) / (float) up;
        }

    uiStep = (int) (step % lengthOf (s.pattern));
}

void Engine::process (AudioBuffer<float>& io, int numIn, const Settings& s, double bpm, double beat)
{
    const int n = io.getNumSamples(), numOut = io.getNumChannels();
    auto* L = io.getWritePointer (0);
    auto* R = numOut > 1 ? io.getWritePointer (1) : nullptr;
    const double perSample = bpm / (60.0 * sr), stepSamples = s.beatsPerStep / perSample;
    double pos = beat >= 0.0 ? beat : ownBeat;

    if (beat >= 0.0 && ! rolling)
        lastStep = -1;                              // the host started: count from its bar line

    rolling = beat >= 0.0;
    fall = (float) std::exp (-1.0 / jmax (1.0, stepSamples * s.decay * 0.6));
    const float smooth = (float) (1.0 - std::exp (-1.0 / (0.008 * sr)));
    const float driveTarget = 1.0f + s.drive * s.drive * 24.0f;

    for (int i = 0; i < n; ++i)
    {
        if (tick-- <= 0)
        {
            update (s);
            tick = 15;
        }

        // which step are we on? Swing holds the odd ones back
        const double at = pos / s.beatsPerStep;
        auto step = (int64) std::floor (at + 1.0e-9);
        if ((step & 1) && at - (double) step < s.swing * 0.3333) --step;

        if (step != lastStep)
        {
            if (s.deal) deal (s, step, stepSamples);
            lastStep = step;
        }

        pos += perSample;

        const float inL = numIn > 0 ? L[i] : 0.0f;
        const float inR = numIn > 1 && R != nullptr ? R[i] : inL;

        openMix  += smooth * ((s.deal ? 0.0f : 1.0f) - openMix);
        wetMix   += smooth * ((s.on ? s.mix : 0.0f) - wetMix);
        outGain  += smooth * ((s.on ? s.output : 1.0f) - outGain);
        driveNow += smooth * (driveTarget - driveNow);

        float dL = inL, dR = inR;

        if (driveNow > 1.001f)
        {
            const float back = 1.0f / std::sqrt (driveNow);
            dL = std::tanh (inL * driveNow) * back;
            dR = std::tanh (inR * driveNow) * back;
        }

        float wL = 0.0f, wR = 0.0f;

        for (size_t b = 0; b < numBands; ++b)
        {
            if (rise[b] > 0)
            {
                --rise[b];
                env[b] = jmin (1.0f, env[b] + riseStep[b]);
            }
            else
            {
                env[b] *= fall;
            }

            const float e = env[b] + openMix * (1.0f - env[b]);

            auto band = [&] (Svf& z, float x)
            {
                const float v1 = a1[b] * (z.a + g[b] * (x - z.b));
                const float v2 = z.b + g[b] * v1;
                z.a = 2.0f * v1 - z.a;
                z.b = 2.0f * v2 - z.b;
                return v1 * k[b];                   // 1 at the peak
            };

            wL += band (filt[b][0], dL) * e * gainL[b];
            wR += band (filt[b][1], dR) * e * gainR[b];
        }

        auto soften = [] (float x) { const float a = std::abs (x); return a < 0.8f ? x : std::copysign (0.8f + 0.4f * std::tanh ((a - 0.8f) * 2.5f), x); };
        const float oL = (inL + wetMix * (soften (wL * makeup) - inL)) * outGain;
        const float oR = (inR + wetMix * (soften (wR * makeup) - inR)) * outGain;

        if (R != nullptr) { L[i] = oL; R[i] = oR; }
        else              { L[i] = 0.5f * (oL + oR); }
    }

    ownBeat = pos;

    if (ownBeat > 1.0e6 && beat < 0.0)
        ownBeat = std::fmod (ownBeat, 960.0);

    for (size_t b = 0; b < numBands; ++b)
    {
        uiEnv[b] = env[b] + openMix * (1.0f - env[b]);

        for (auto& z : filt[b])
            if (! std::isfinite (z.a + z.b)) z = {};
    }
}
} // namespace gmb
