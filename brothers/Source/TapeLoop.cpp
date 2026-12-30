#include "TapeLoop.h"

namespace brt
{
void Engine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    // half speed doubles the way, SPLIT adds a little more
    const int size = nextPowerOfTwo ((int) (maxSeconds * 2.0 * 1.15 * sr) + 4096);
    mask = size - 1;

    for (auto& s : sides)
    {
        s = {};
        s.tape.assign ((size_t) size, 0.0f);
    }

    sides[1].wowPhase = 0.37;
    sides[1].wowPhase2 = 0.71;
    peaks.assign ((size_t) (size / peakStep), 0.0f);
    w = size;
    blankBefore = w;
    erasing = freshGain = 1.0f;
}

// 4-point Hermite; a whole-number delay returns the sample itself, bit for bit
float Engine::read (const Side& s, double delay) const
{
    const double p = (double) w - delay;
    const auto i = (int64) std::floor (p);

    if (i - 1 < blankBefore)
        return 0.0f;

    const float f = (float) (p - (double) i);
    const auto at = [&] (int64 k) { return s.tape[(size_t) (k & mask)]; };
    const float x1 = at (i);

    if (f == 0.0f)
        return x1;

    const float x0 = at (i - 1), x2 = at (i + 1), x3 = at (i + 2);
    const float c1 = 0.5f * (x2 - x0), c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3, c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * f + c2) * f + c1) * f + x1;
}

void Engine::process (AudioBuffer<float>& io, int numIn, const Settings& s)
{
    const int n = io.getNumSamples(), numOut = io.getNumChannels();
    auto* L = io.getWritePointer (0);
    auto* R = numOut > 1 ? io.getWritePointer (1) : nullptr;
    const double base = jlimit (0.25, maxSeconds, (double) s.seconds) * sr * (s.half ? 2.0 : 1.0);
    const float fast = (float) (1.0 - std::exp (-1.0 / (0.008 * sr)));

    // wear: a pass keeps 14 kHz when new, about 1.8 kHz when worn out; the lows go too
    const float cut = 14000.0f * std::pow (0.13f, s.wear);
    const float lpA = 1.0f - std::exp (-MathConstants<float>::twoPi * jmin (cut, (float) sr * 0.42f) / (float) sr);
    const float hpA = std::exp (-MathConstants<float>::twoPi * (18.0f + 90.0f * s.wear * s.wear) / (float) sr);
    const float push = 1.0f + 1.6f * s.wear;
    const float hissLevel = s.hiss * s.hiss * 0.004f;
    const float wowTarget = s.wow * s.wow * (float) sr * 0.0035f;
    double moved = 0.0;

    if (eraseWanted.exchange (false))
        erasing = 0.9999f;

    for (int i = 0; i < n; ++i)
    {
        const float in[2] = { numIn > 0 ? L[i] : 0.0f, numIn > 1 && R != nullptr ? R[i] : (numIn > 0 ? L[i] : 0.0f) };

        recGain += fast * ((s.record && s.on && ! s.hold ? 1.0f : 0.0f) - recGain);
        wetGain += fast * ((s.on ? s.wet : 0.0f) - wetGain);
        dryGain += fast * ((s.wetOnly ? 0.0f : s.on ? s.dry : 1.0f) - dryGain);
        holdMix = jlimit (0.0f, 1.0f, holdMix + (s.hold ? 1.0f : -1.0f) / (float) (0.05 * sr));

        if (erasing < 1.0f)
        {
            erasing -= 1.0f / (float) (0.06 * sr);

            if (erasing <= 0.0f) { erasing = 1.0f; blankBefore = w; freshGain = 0.0f; std::fill (peaks.begin(), peaks.end(), 0.0f); }
        }

        freshGain = jmin (1.0f, freshGain + 1.0f / (float) (0.005 * sr));

        float out[2];

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& t = sides[ch];
            const double target = base * (ch == 1 ? 1.0 + 0.12 * s.split : 1.0);

            if (t.delay <= 0.0)
                t.delay = target;

            // Moving the machines apart, or slowing the tape, bends the pitch until the tape has caught
            // up: down to half speed at most on the way out, double speed on the way back.
            if (! s.hold)
            {
                const double gap = target - t.delay;
                double go = jlimit (-1.0, 0.5, gap / (0.12 * sr));
                if (std::abs (gap) < 1.0e-3) { t.delay = target; go = 0.0; }
                t.delay += go;
                if (ch == 0) moved = go;
            }

            t.wowPhase  += 0.55 / sr;   if (t.wowPhase >= 1.0)  t.wowPhase -= 1.0;
            t.wowPhase2 += 6.3 / sr;    if (t.wowPhase2 >= 1.0) t.wowPhase2 -= 1.0;
            bendDepth += 0.00002f * (wowTarget - bendDepth);
            const double wobble = bendDepth * (std::sin (MathConstants<double>::twoPi * t.wowPhase) + 0.06 * std::sin (MathConstants<double>::twoPi * t.wowPhase2) + 1.1);

            // held: a whole number of samples, so each pass is an exact copy
            const double whole = std::round (t.delay);
            const double d = holdMix >= 1.0f ? whole : t.delay + wobble + (whole - t.delay - wobble) * holdMix;
            out[ch] = read (t, d) * erasing;
        }

        // back to the first machine
        float back[2];

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& t = sides[ch];
            const float x = out[ch] + s.cross * (out[1 - ch] - out[ch]);

            t.lp  += lpA * (x - t.lp);
            t.lp2 += lpA * (t.lp - t.lp2);
            const float lp = t.lp + 0.5f * (t.lp2 - t.lp);
            t.hp = hpA * (t.hp + lp - t.hpIn);
            t.hpIn = lp;

            hissLp[ch] += 0.35f * ((rng.nextFloat() * 2.0f - 1.0f) - hissLp[ch]);
            const float worn = std::tanh (t.hp * push) / push * s.regen + hissLp[ch] * hissLevel * recGain;
            back[ch] = holdMix >= 1.0f ? out[ch] : worn + (out[ch] - worn) * holdMix;
        }

        float peak = 0.0f;

        for (int ch = 0; ch < 2; ++ch)
        {
            float x = back[ch] + in[ch] * recGain * freshGain;

            if (holdMix < 1.0f && std::abs (x) > 0.9f)          // the tape can only take so much
                x = std::copysign (0.9f + 0.35f * std::tanh ((std::abs (x) - 0.9f) / 0.35f), x);

            sides[ch].tape[(size_t) (w & mask)] = std::isfinite (x) ? x : 0.0f;
            peak = jmax (peak, std::abs (x));
        }

        peakHold = jmax (peakHold, peak);
        ++w;

        if (w % peakStep == 0)
        {
            peaks[(size_t) (((w / peakStep) - 1) & (int64) (peaks.size() - 1))] = peakHold;
            peakHold = 0.0f;
        }

        const float o0 = in[0] * dryGain + out[0] * wetGain, o1 = in[1] * dryGain + out[1] * wetGain;
        if (R != nullptr) { L[i] = o0; R[i] = o1; }
        else              { L[i] = in[0] * dryGain + 0.5f * (out[0] + out[1]) * wetGain; }

        uiWet = jmax (uiWet.load (std::memory_order_relaxed), std::abs (out[0]));
    }

    uiSpeed = s.half ? 0.5f : (float) (1.0 - moved);
    uiSeconds = (float) (sides[0].delay / sr);

    for (int c = 0; c < columns; ++c)
    {
        const double back = sides[0].delay * (c + 0.5) / columns;
        const auto idx = (int64) (((double) w - back) / peakStep);
        uiTape[(size_t) c] = idx * peakStep < blankBefore ? 0.0f : peaks[(size_t) (idx & (int64) (peaks.size() - 1))];
    }
}
} // namespace brt
