#include "Player.h"

namespace thm
{
// Windowed sinc, one set for every half octave the tape can run faster than the output, so highs that
// don't fit disappear instead of folding back. The first one passes a tape at its own speed unchanged.
Player::Player()
{
    kernels.resize ((size_t) (bands * (phases + 1) * taps));

    for (int b = 0; b < bands; ++b)
    {
        const double cutoff = std::pow (2.0, -0.5 * b);

        for (int p = 0; p <= phases; ++p)
        {
            auto* k = &kernels[(size_t) ((b * (phases + 1) + p) * taps)];
            double sum = 0.0;

            for (int i = 0; i < taps; ++i)
            {
                const double x = i - (taps / 2 - 1) - (double) p / phases;
                const double u = x / (taps / 2), w = std::abs (u) < 1.0 ? 0.42 + 0.5 * std::cos (MathConstants<double>::pi * u) + 0.08 * std::cos (MathConstants<double>::twoPi * u) : 0.0;
                const double a = MathConstants<double>::pi * x * cutoff;
                const double v = w * (std::abs (a) < 1.0e-9 ? 1.0 : std::sin (a) / a);
                k[i] = (float) v;
                sum += v;
            }

            for (int i = 0; i < taps; ++i)
                k[i] = (float) (k[i] / sum);
        }
    }
}

void Player::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    stepCoeff = (float) std::exp (-1.0 / (0.0015 * sr));
    first = true;
    last[0] = last[1] = step[0] = step[1] = 0.0f;
}

void Player::insert (std::shared_ptr<const Tape> t)
{
    std::shared_ptr<const Tape> skipped, dead;      // freed after the lock is
    const SpinLock::ScopedLockType sl (handover);
    std::swap (skipped, incoming);
    std::swap (dead, retired);                      // must be empty for the audio thread to take over
    incoming = std::move (t);
    fresh = true;
}

void Player::clean()
{
    std::shared_ptr<const Tape> dead;
    const SpinLock::ScopedLockType sl (handover);
    std::swap (dead, retired);
}

void Player::read (double pos, double rate, float& l, float& r) const
{
    const int whole = (int) std::floor (pos);
    const double frac = (pos - whole) * phases;
    const int p = jlimit (0, phases - 1, (int) frac);
    const float mix = (float) (frac - p);
    const int band = rate <= 1.03 ? 0 : jlimit (1, bands - 1, (int) std::ceil (2.0 * std::log2 (rate) - 0.1));
    const float* k = &kernels[(size_t) ((band * (phases + 1) + p) * taps)];
    const float* k2 = k + taps;
    const int from = whole - (taps / 2 - 1), n = tape->length();
    const float* a = tape->audio.getReadPointer (0);
    const float* b = tape->audio.getReadPointer (1);
    l = r = 0.0f;

    for (int i = jmax (0, -from), stop = jmin ((int) taps, n - from); i < stop; ++i)
    {
        const float w = k[i] + mix * (k2[i] - k[i]);
        l += w * a[from + i];
        r += w * b[from + i];
    }
}

void Player::process (AudioBuffer<float>& io, int numIn, const Settings& s)
{
    const int n = io.getNumSamples(), outs = io.getNumChannels();

    // ---- a new tape? ------------------------------------------------------------
    bool inserted = false;

    if (const SpinLock::ScopedTryLockType tl (handover); tl.isLocked() && fresh && retired == nullptr)
    {
        retired = std::move (tape);
        tape = std::move (incoming);
        fresh = false;
        inserted = true;
        regionHeld = false;
    }

    if (! regionHeld.load())                        // the next tape's start and end are for the next tape
    {
        startAt = jlimit (0.0f, 1.0f, jmin (s.start, s.end));
        endAt = jlimit (0.0f, 1.0f, jmax (s.start, s.end));
    }

    const int length = tape != nullptr ? tape->length() : 0;
    double a = std::round (startAt * (double) length), b = std::round (endAt * (double) length);      // whole samples: a loop is a copy
    const double shortest = jmin ((double) length, 0.01 * (tape != nullptr ? tape->rate : sr));

    if (b - a < shortest)                           // never less than 10 ms
    {
        a = jmin (a, (double) length - shortest);
        b = a + shortest;
    }

    const bool run = s.play || s.held;
    const auto top = [&] { return s.reverse ? b - 1.0 : a; };

    // ---- buttons ----------------------------------------------------------------
    const bool again = restartWanted.exchange (false) || (s.held && ! wasHeld);

    if (inserted || again || (finished && run && ! wasPlaying))
    {
        jumpTo (top());
        finished = false;
        stopped = wantsNext = false;                // started again before anybody noticed the end
    }

    if (const float to = seekTo.exchange (-1.0f); to >= 0.0f && length > 0)
    {
        jumpTo (jlimit (a, b - 1.0, (double) to * length));
        finished = false;
    }

    wasPlaying = run;
    wasHeld = s.held;

    const float target = run && ! finished && length > 0 ? (s.reverse ? -1.0f : 1.0f) : 0.0f;
    const float ramp = s.spin > 0.005f ? (float) (1.0 / (s.spin * sr)) : 2.0f;
    const float smooth = (float) (1.0 - std::exp (-1.0 / (0.02 * sr)));
    const float speedTo = std::pow (2.0f, s.semitones / 12.0f);
    const float wetTo = s.on ? s.wet : 0.0f, dryTo = s.wetOnly ? 0.0f : s.on ? s.dry : 1.0f;
    const double fileRate = tape != nullptr ? tape->rate / sr : 1.0;

    if (first)
    {
        speed = speedTo;
        wetGain = wetTo;
        dryGain = dryTo;
        first = false;
    }

    float loudest = 0.0f;
    bool ended = false;

    for (int i = 0; i < n; ++i)
    {
        speed += smooth * (speedTo - speed);
        if (std::abs (speedTo - speed) < 1.0e-5f) speed = speedTo;          // exactly 1 is exactly 1
        wetGain += smooth * (wetTo - wetGain);
        dryGain += smooth * (dryTo - dryGain);

        const float goal = ended ? 0.0f : target, before = motor;
        motor = ended ? 0.0f : goal > motor ? jmin (goal, motor + ramp) : jmax (goal, motor - ramp);

        if (motor != before && (ramp > 1.0f || ended))      // an instant start, stop or turn is a jump too
            jumped = true;

        double wobble = 1.0;

        if (s.wow > 0.0f)
        {
            if (--driftCount <= 0)
            {
                driftCount = (int) (0.35 * sr);
                driftTo = rng.nextFloat() * 2.0f - 1.0f;
            }

            drift += (driftTo - drift) * (float) (4.0 / sr);
            wowPhase += 0.6 / sr;       wowPhase -= std::floor (wowPhase);
            flutterPhase += 7.3 / sr;   flutterPhase -= std::floor (flutterPhase);
            wobble += s.wow * (0.014 * std::sin (MathConstants<double>::twoPi * wowPhase) + 0.012 * drift + 0.004 * std::sin (MathConstants<double>::twoPi * flutterPhase));
        }

        float out[2] {};

        if (motor != 0.0f && length > 0)
        {
            const double rate = (double) motor * speed * wobble * fileRate;

            // ---- the end of the tape, or of the part you've chosen ----
            if ((rate > 0.0 && position >= b) || (rate < 0.0 && position < a) || position >= b + 1.0 || position < a - 1.0)
            {
                const bool atEnd = rate > 0.0 ? position >= b : position < a;

                if (atEnd && s.atEnd != AtEnd::loop)
                {
                    ended = finished = true;
                    motor = 0.0f;
                    jumped = true;
                    (s.atEnd == AtEnd::stop ? stopped : wantsNext) = true;
                }
                else
                {
                    // keep what we're past the end by, so a loop stays in time for hours
                    const double len = b - a;
                    double p = std::fmod (position - a, len);
                    if (p < 0.0) p += len;
                    jumpTo (a + p);
                }
            }

            if (! ended)
            {
                read (position, std::abs (rate), out[0], out[1]);
                position += rate;

                // a slow tape is a quiet one; standing still it would only be a constant voltage
                const float level = jmin (1.0f, std::abs (motor) * 5.0f);
                out[0] *= level;
                out[1] *= level;
            }
        }

        // ---- a jump: start from where the sound was and let the difference die away ----
        if (jumped)
        {
            for (int ch = 0; ch < 2; ++ch)
                step[ch] = last[ch] - out[ch];

            jumped = false;
        }

        for (int ch = 0; ch < 2; ++ch)
        {
            out[ch] += step[ch];
            step[ch] *= stepCoeff;
            last[ch] = out[ch];
        }

        runGain += smooth * (std::abs (motor) - runGain);

        for (int ch = 0; ch < 2; ++ch)
        {
            if (s.hiss > 0.0f && runGain > 1.0e-4f)
            {
                const float white = rng.nextFloat() * 2.0f - 1.0f;
                hissLp[ch] += 0.25f * (white - hissLp[ch]);
                out[ch] += (white - 0.75f * hissLp[ch]) * s.hiss * s.hiss * 0.045f * runGain;
            }

            out[ch] *= wetGain;
            loudest = jmax (loudest, std::abs (out[ch]));
        }

        const float inL = numIn > 0 ? io.getSample (0, i) : 0.0f, inR = numIn > 1 ? io.getSample (1, i) : inL;

        if (outs >= 2)
        {
            io.setSample (0, i, dryGain * inL + out[0]);
            io.setSample (1, i, dryGain * inR + out[1]);
        }
        else if (outs == 1)
        {
            io.setSample (0, i, dryGain * 0.5f * (inL + inR) + 0.5f * (out[0] + out[1]));
        }
    }

    for (auto& x : step)
        if (std::abs (x) < 1.0e-9f) x = 0.0f;

    uiPosition = length > 0 ? (float) jlimit (0.0, 1.0, position / length) : 0.0f;
    uiSpeed = motor * speed;
    uiLevel = jmax (uiLevel.load(), loudest);
}
} // namespace thm
