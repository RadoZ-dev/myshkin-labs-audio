#include "Resonators.h"

namespace net
{
float Engine::semitone (int tuning, int v)
{
    static const float t[numTunings][numVoices] =
    {
        { 0, 12, 19, 24, 28, 31, 34, 36 },      // overtones
        { 0, 4, 7, 11, 14, 17, 21, 24 },        // stacked thirds
        { 0, 7, 14, 21, 28, 35, 12, 24 },       // stacked fifths
        { 12, 13, 14, 15, 16, 17, 18, 19 },     // chromatic
        { 0, 7, 12, 16, 19, 24, 28, 31 },       // major
        { 0, 7, 12, 15, 19, 24, 27, 31 },       // minor
        { 0, 7, 12, 14, 19, 24, 26, 31 },       // sus 2 / 9
        { 0, 7, 11, 16, 19, 23, 28, 31 },       // major 7
        { 0, 7, 10, 15, 19, 22, 27, 31 },       // minor 7
        { 0, 5, 10, 15, 19, 24, 12, 36 },       // guitar strings (root E = standard tuning)
        { 0, 12, 19, 24, 28, 31, 34, 36 },      // played notes, until something is played
    };

    return t[jlimit (0, numTunings - 1, tuning)][jlimit (0, numVoices - 1, v)];
}

void Engine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int size = nextPowerOfTwo ((int) (sr / 18.0) + 16);
    mask = size - 1;

    for (auto& v : voices)
        v.line.assign ((size_t) size, 0.0f);

    reset();
}

void Engine::reset()
{
    for (auto& v : voices)
    {
        std::fill (v.line.begin(), v.line.end(), 0.0f);
        v.lp = v.dcX = v.dcY = v.peak = 0.0f;
        v.bar = {};
        v.burst = v.burstWait = 0;
        v.tuned = false;
    }

    w = tick = 0;
    limiter = 1.0f;
}

void Engine::noteOn (int note)
{
    if (held == 0)              // a new chord
        chordSize = 0;

    ++held;

    for (int i = 0; i < chordSize; ++i)
        if (chord[(size_t) i] == note)
            return;

    if (chordSize < numVoices)
        chord[(size_t) chordSize++] = note;

    std::sort (chord.begin(), chord.begin() + chordSize);
}

void Engine::noteOff (int)      { held = jmax (0, held - 1); }      // the strings keep the chord

float Engine::played (int i) const
{
    const int octave = i / chordSize;
    return (float) (chord[(size_t) (i % chordSize)] + 12 * octave);
}

float Engine::targetNote (int i, const Settings& s) const
{
    auto one = [&] (int tuning) { return tuning == tunPlayed && chordSize > 0 ? played (i) : s.root + semitone (tuning, i); };
    const float a = one (s.tuningA), b = one (s.tuningB);
    return jlimit (21.0f, 108.0f, a + (b - a) * s.morph);
}

// every 32 samples
void Engine::update (Voice& v, int index, const Settings& s)
{
    const float target = targetNote (index, s);

    if (! v.tuned) { v.note = target; v.tuned = true; }
    v.note += (float) (1.0 - std::exp (-32.0 / (0.05 * sr))) * (target - v.note);

    if (--v.driftLeft <= 0)
    {
        v.driftLeft = (int) (sr / 32.0 * (0.6 + 1.8 * rng.nextFloat()));
        v.driftTo = rng.nextFloat() * 2.0f - 1.0f;
    }

    v.driftNow += (float) (1.0 - std::exp (-32.0 / (0.7 * sr))) * (v.driftTo - v.driftNow);

    const double note = v.note + s.fine * 0.01 + v.driftNow * s.drift * s.drift * 0.4;
    const double f = 440.0 * std::pow (2.0, (note - 69.0) / 12.0), period = sr / f;
    const double decay = s.hold ? 4000.0 : (double) s.decay;
    const float pan = numVoices > 1 ? ((index * 5) % 8) / 3.5f - 1.0f : 0.0f;
    v.gl = std::sqrt (0.5f * (1.0f - pan * s.spread));
    v.gr = std::sqrt (0.5f * (1.0f + pan * s.spread));

    if (s.model == modBar)
    {
        static const double ratio[4] = { 1.0, 2.756, 5.404, 8.933 }, gain[4] = { 1.0, 0.55, 0.3, 0.16 };

        for (size_t m = 0; m < 4; ++m)
        {
            const double fm = f * ratio[m];

            if (fm > sr * 0.45) { v.b[m] = v.c1[m] = v.c2[m] = 0.0; continue; }

            const double t60 = s.hold ? decay : decay / std::pow (ratio[m], 1.6 - 1.3 * s.bright);
            const double r = std::pow (10.0, -3.0 / (t60 * sr)), om = MathConstants<double>::twoPi * fm / sr;
            v.c1[m] = 2.0 * r * std::cos (om);
            v.c2[m] = -r * r;
            const double peak = (1.0 - r) * std::sqrt (1.0 - 2.0 * r * std::cos (2.0 * om) + r * r);      // 1 at the resonance
            const double perCycle = std::pow (10.0, -3.0 / (t60 * fm));
            v.b[m] = peak * gain[m] * (0.3 + 0.7 * s.bright * (m > 0 ? 1.0 : 1.0 / jmax (0.3f, s.bright))) * std::pow (jmax (1.0e-6, 1.0 - perCycle), -0.4);
        }

        return;
    }

    // a one-pole low-pass in the loop takes the highs away first, like a real string. It also delays
    // and weakens the fundamental a little, so both are given back to keep the tuning and the decay.
    const double cutoff = s.hold ? sr : jlimit (300.0, sr * 0.45, f * (1.5 + 40.0 * s.bright * s.bright) + 500.0 * s.bright);
    const double a = s.hold ? 1.0 : 1.0 - std::exp (-MathConstants<double>::twoPi * cutoff / sr);
    const double om = MathConstants<double>::twoPi * f / sr, p = 1.0 - a;
    const double lag = std::atan2 (p * std::sin (om), 1.0 - p * std::cos (om)) / om;
    const double mag = a / std::sqrt (1.0 - 2.0 * p * std::cos (om) + p * p);

    const bool tube = s.model == modTube;               // closed at one end: half the way, upside down
    const double way = tube ? period * 0.5 : period;
    const double g = std::pow (10.0, -3.0 * (way / sr) / decay);

    v.sign = tube ? -1.0f : 1.0f;
    v.a = (float) a;
    v.delay = jlimit (2.0, (double) mask - 4.0, way - lag);
    v.fb = (float) jmin (0.99995, g / mag);
    v.inGain = (float) std::pow (jmax (1.0e-4, 1.0 - g), 0.6);
}

void Engine::process (AudioBuffer<float>& io, int numIn, const Settings& s)
{
    const int n = io.getNumSamples(), numOut = io.getNumChannels();
    auto* L = io.getWritePointer (0);
    auto* R = numOut > 1 ? io.getWritePointer (1) : nullptr;
    const float fast = (float) (1.0 - std::exp (-1.0 / (0.008 * sr)));
    const float hpA = (float) std::exp (-MathConstants<double>::twoPi * 35.0 / sr);
    const float push = 1.0f + 20.0f * s.drive * s.drive;
    const float release = (float) (1.0 - std::exp (-1.0 / (0.25 * sr))), attack = (float) (1.0 - std::exp (-1.0 / (0.002 * sr)));

    if (s.model != lastModel)
    {
        if (lastModel >= 0) reset();
        lastModel = s.model;
        modelFade = 0.0f;
    }

    if (strumWanted)
    {
        strumWanted = false;

        for (int i = 0; i < numVoices; ++i)
        {
            voices[(size_t) i].burstWait = (int) (0.022 * sr * i) + 1;
            voices[(size_t) i].burst = 0;
        }
    }

    for (int i = 0; i < n; ++i)
    {
        if (tick-- <= 0)
        {
            for (int v = 0; v < numVoices; ++v)
                update (voices[(size_t) v], v, s);

            tick = 31;
        }

        const float inL = numIn > 0 ? L[i] : 0.0f, inR = numIn > 1 && R != nullptr ? R[i] : inL;
        inGate  += fast * ((s.on && ! s.hold ? 1.0f : 0.0f) - inGate);       // off: the strings ring out
        wetGain += fast * (s.wet - wetGain);
        dryGain += fast * ((s.wetOnly ? 0.0f : s.on ? s.dry : 1.0f) - dryGain);
        modelFade = jmin (1.0f, modelFade + 1.0f / (float) (0.02 * sr));

        float x = 0.5f * (inL + inR);
        hpY = hpA * (hpY + x - hpX);
        hpX = x;
        x = std::tanh (hpY * push) / std::sqrt (push) * inGate;

        float wl = 0.0f, wr = 0.0f;

        for (auto& v : voices)
        {
            float e = x;

            if (v.burstWait > 0 && --v.burstWait == 0)
                v.burst = (int) (0.006 * sr);

            if (v.burst > 0)
            {
                --v.burst;
                e += (rng.nextFloat() * 2.0f - 1.0f) * 0.8f;
            }

            float y = 0.0f;

            if (s.model == modBar)
            {
                for (size_t m = 0; m < 4; ++m)
                {
                    auto& z = v.bar[m];
                    const double o = v.b[m] * e + v.c1[m] * z[0] + v.c2[m] * z[1];
                    z[1] = z[0];
                    z[0] = o;
                    y += (float) o;
                }
            }
            else
            {
                const double p = (double) w - v.delay + (double) (mask + 1);
                const int k = (int) p;
                const float f = (float) (p - k);
                const float x0 = v.line[(size_t) ((k - 1) & mask)], x1 = v.line[(size_t) (k & mask)],
                            x2 = v.line[(size_t) ((k + 1) & mask)], x3 = v.line[(size_t) ((k + 2) & mask)];
                const float c1 = 0.5f * (x2 - x0), c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3, c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
                const float r = ((c3 * f + c2) * f + c1) * f + x1;

                v.lp += v.a * (r - v.lp);
                float in = e * v.inGain + v.sign * v.fb * v.lp;
                if (std::abs (in) > 2.0f) in = std::copysign (2.0f + std::tanh (std::abs (in) - 2.0f), in);
                v.line[(size_t) (w & mask)] = std::isfinite (in) ? in : 0.0f;
                y = r;
            }

            // a string can't push a constant pressure: keep DC out
            v.dcY = 0.9995f * v.dcY + y - v.dcX;
            v.dcX = y;
            wl += v.dcY * v.gl;
            wr += v.dcY * v.gr;
            v.peak = jmax (v.peak, std::abs (v.dcY));
        }

        w = (w + 1) & mask;

        // when several strings agree with you they get loud: hold them back gently
        wl *= 0.9f * modelFade;
        wr *= 0.9f * modelFade;
        const float loud = jmax (std::abs (wl), std::abs (wr));
        const float want = loud > 0.6f ? 0.6f / loud : 1.0f;
        limiter += (want < limiter ? attack : release) * (want - limiter);
        auto top = [] (float v) { const float a = std::abs (v); return a < 0.8f ? v : std::copysign (0.8f + 0.2f * std::tanh ((a - 0.8f) * 5.0f), v); };
        wl = top (wl * limiter);
        wr = top (wr * limiter);

        const float oL = inL * dryGain + wl * wetGain, oR = inR * dryGain + wr * wetGain;
        if (R != nullptr) { L[i] = oL; R[i] = oR; }
        else              { L[i] = inL * dryGain + 0.5f * (wl + wr) * wetGain; }
    }

    if (! std::isfinite (wetGain + limiter + hpY))
    {
        reset();
        hpY = hpX = 0.0f;
    }

    for (size_t v = 0; v < numVoices; ++v)
    {
        uiLevel[v] = jmax (uiLevel[v].load(), voices[v].peak);
        uiNote[v] = voices[v].note;
        voices[v].peak = 0.0f;

        for (auto& z : voices[v].bar)
            if (! std::isfinite (z[0])) z = {};
    }
}
} // namespace net
