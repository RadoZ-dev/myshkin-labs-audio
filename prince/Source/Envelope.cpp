#include "Envelope.h"

namespace prn
{
float bend (float x, float c)
{
    x = jlimit (0.0f, 1.0f, x);
    return c >= 0.0f ? std::pow (x, 1.0f + 4.0f * c * c + c) : 1.0f - std::pow (1.0f - x, 1.0f + 4.0f * c * c - c);
}

void Engine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    for (auto& l : late) l.assign ((size_t) jmax (8, (int) (0.006 * sr)), 0.0f);
    latePos = 0;

    // about 11 ms of guitar, looked at every 1.3 ms, at any sample rate
    frame = 512;
    while (frame < 4096 && sr > 70000.0 * frame / 512) frame *= 2;
    hop = frame / 8;
    hopCount = recPos = magPos = 0;
    rec.assign ((size_t) frame, 0.0f);
    fft.assign ((size_t) frame, {});
    window.resize ((size_t) frame);
    reversed.resize ((size_t) frame);
    twiddle.resize ((size_t) frame / 2);
    int bits = 0;
    while (1 << bits < frame) ++bits;

    for (int i = 0; i < frame; ++i)
    {
        // rises slowly, falls quickly: the newest samples count, so a pick is noticed early
        const double t = (i + 0.5) / frame, pi = MathConstants<double>::pi;
        window[(size_t) i] = (float) (t < 0.8 ? 0.5 - 0.5 * std::cos (pi * t / 0.8) : 0.5 + 0.5 * std::cos (pi * (t - 0.8) / 0.2));
        int r = 0;
        for (int b = 0; b < bits; ++b) r |= ((i >> b) & 1) << (bits - 1 - b);
        reversed[(size_t) i] = r;
    }

    for (int i = 0; i < frame / 2; ++i)
        twiddle[(size_t) i] = std::polar (1.0f, -MathConstants<float>::twoPi * (float) i / (float) frame);

    for (auto& m : mags) m.fill (0.0f);
    envAll = 0.0f;
    usual = 0.05f;
    levels.fill (0.0f);
    armed = true;
    sincePick = 1 << 30;
    fallAll = (float) std::exp (-1.0 / (0.012 * sr));
    stage = closed;
    env = 0.0;
    fz = {};
    evenEnv = 0.0f;
    evenGain = 1.0f;
}

// A new note brings new frequencies, even when an old one is still ringing just as loudly. This adds up
// everything in the spectrum that got louder in the last 4 ms.
float Engine::change()
{
    for (int i = 0; i < frame; ++i)
        fft[(size_t) reversed[(size_t) i]] = rec[(size_t) ((recPos + i) & (frame - 1))] * window[(size_t) i];

    for (int half = 1; half < frame; half *= 2)
        for (int base = 0; base < frame; base += 2 * half)
            for (int k = 0; k < half; ++k)
            {
                const auto b = fft[(size_t) (base + k + half)] * twiddle[(size_t) (k * (frame / 2 / half))];
                const auto a = fft[(size_t) (base + k)];
                fft[(size_t) (base + k)] = a + b;
                fft[(size_t) (base + k + half)] = a - b;
            }

    auto& now = mags[(size_t) magPos];
    const auto& before = mags[(size_t) ((magPos + 1) % (back + 1))];        // the oldest: three steps ago
    const float scale = 2.0f / jlimit (0.03f, 0.5f, usual) * 512.0f / (float) frame;     // soft playing is looked at more closely
    float sum = 0.0f;

    for (size_t k = 1; k < bins; ++k)
    {
        now[k] = std::log1p (scale * std::abs (fft[k]));
        sum += jmax (0.0f, now[k] - before[k]);
    }

    magPos = (magPos + 1) % (back + 1);
    return sum;
}

bool Engine::heardPick (const Settings& s)
{
    const float c = change();
    const float threshold = 260.0f * std::pow (0.125f, s.sensitivity);      // 260 .. 92 .. 32
    const float floor = 0.02f * std::pow (0.05f, s.sensitivity);            // -34 .. -60 dB

    // or simply: much louder than 4 to 30 ms ago. That catches dull notes with few overtones
    levelPos = (levelPos + 1) % (int) levels.size();
    levels[(size_t) levelPos] = envAll;
    float before = 0.0f;
    for (int i = back; i < 24; ++i) before = jmax (before, levels[(size_t) ((levelPos - i + (int) levels.size()) % (int) levels.size())]);
    const float times = 5.0f * std::pow (0.32f, s.sensitivity);             // 5 .. 2.8 .. 1.6
    const bool louder = envAll > times * before && envAll > 2.0f * floor;

    // follows upwards within 50 ms, forgets in a few seconds
    const float step = (float) (hop / sr);
    usual += (envAll > usual ? 1.0f - std::exp (-step / 0.05f) : 1.0f - std::exp (-step / 2.5f)) * (envAll - usual);

    if (c < 0.6f * threshold && ! louder)
        armed = true;

    if (! armed || (c < threshold && ! louder) || envAll < floor || sincePick < (int) (0.06 * sr))
        return false;

    armed = false;
    return true;
}

// one sample further along the envelope
double Engine::step (const Settings& s)
{
    switch (stage)
    {
        case ducking:                               // down first, so the new note starts from nothing
            env -= 1.0 / (0.0035 * sr);
            if (env <= 0.0) { env = 0.0; pos = 0.0; stage = rising; }
            break;

        case rising:
            pos += 1.0 / (jmax (0.001, (double) s.attack) * sr);
            env = bend ((float) pos, s.attackCurve);
            if (pos >= 1.0) { env = 1.0; pos = 0.0; stage = s.stay ? open : falling; }
            break;

        case falling:
            if (s.stay) { stage = rising; pos = 1.0 - pos; break; }
            pos += 1.0 / (jmax (0.003, (double) s.decay) * sr);
            env = 1.0 - bend ((float) pos, s.decayCurve);
            if (pos >= 1.0) { env = 0.0; stage = closed; }
            break;

        case open:
            env = 1.0;
            if (! s.stay) { pos = 0.0; stage = falling; }
            break;

        case closed:
            env = 0.0;
            break;
    }

    return env;
}

// A lopsided soft clipper, averaged over each step between samples (that keeps the harsh digital
// mirror tones down without any delay to speak of).
float Engine::dirty (Fuzz& z, float x, double gain, float tone) const
{
    z.hpY = 0.985f * (z.hpY + x - z.hpX);                           // tighter lows before the fuzz
    z.hpX = x;
    const double in = z.hpY * gain + 0.25;
    const auto integral = [] (double v) { const double a = std::abs (v); return a + std::log1p (std::exp (-2.0 * a)); };
    const double now = integral (in), d = in - z.last;
    const double y = std::abs (d) > 1.0e-5 ? (now - z.lastInt) / d : std::tanh (0.5 * (in + z.last));
    z.last = in;
    z.lastInt = now;

    const float cut = 700.0f * std::pow (12.0f, tone);              // 700 Hz .. 8.4 kHz
    z.lp += (1.0f - std::exp (-MathConstants<float>::twoPi * cut / (float) sr)) * ((float) y - z.lp);
    z.dcY = 0.9985f * (z.dcY + z.lp - z.dcX);
    z.dcX = z.lp;
    return z.dcY * 0.55f;
}

void Engine::process (AudioBuffer<float>& io, int numIn, const Settings& s)
{
    const int n = io.getNumSamples(), numOut = io.getNumChannels(), lateLen = (int) late[0].size();
    auto* L = io.getWritePointer (0);
    auto* R = numOut > 1 ? io.getWritePointer (1) : nullptr;
    const float fast = (float) (1.0 - std::exp (-1.0 / (0.006 * sr)));
    const float evenDown = (float) std::exp (-1.0 / (0.12 * sr)), evenMove = (float) (1.0 - std::exp (-1.0 / (0.03 * sr)));
    const double gain = 2.0 * std::pow (60.0, (double) s.fuzz);
    float peak = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float inL = numIn > 0 ? L[i] : 0.0f, inR = numIn > 1 && R != nullptr ? R[i] : inL;
        const float mono = 0.5f * (inL + inR);

        // ---- listen ----
        envAll = jmax (std::abs (mono), envAll * fallAll);
        rec[(size_t) recPos] = mono;
        recPos = (recPos + 1) & (frame - 1);
        if (sincePick < 1 << 30) ++sincePick;

        if (++hopCount >= hop)
        {
            hopCount = 0;

            if (heardPick (s))
            {
                sincePick = 0;
                if (s.listen) triggerWanted = true;
            }
        }

        if (triggerWanted)
        {
            triggerWanted = false;
            stage = env > 0.0 ? ducking : rising;
            pos = 0.0;
            sinceNote = 0.0;
            ++uiNotes;
        }

        const float e = (float) step (s);
        sinceNote += 1.0 / sr;

        // ---- the sound ----
        lateMix += fast * ((s.hidePick ? 1.0f : 0.0f) - lateMix);
        const float oldL = late[0][(size_t) latePos], oldR = late[1][(size_t) latePos];
        late[0][(size_t) latePos] = inL;
        late[1][(size_t) latePos] = inR;
        latePos = (latePos + 1) % lateLen;
        float xL = inL + lateMix * (oldL - inL), xR = inR + lateMix * (oldR - inR);

        // hold up the level while the string dies away, so a slow swell still arrives somewhere
        evenEnv = jmax (jmax (std::abs (xL), std::abs (xR)), evenEnv * evenDown);
        const float want = s.even > 0.001f && evenEnv > 0.0012f ? std::pow (jlimit (0.25f, 16.0f, 0.35f / evenEnv), s.even) : 1.0f;
        evenGain += evenMove * (want - evenGain);
        xL *= evenGain;
        xR *= evenGain;

        fuzzMix += fast * ((s.fuzzOn ? 1.0f : 0.0f) - fuzzMix);

        if (fuzzMix > 0.0005f)
        {
            xL += fuzzMix * (dirty (fz[0], xL, gain, s.fuzzTone) * s.fuzzLevel - xL);
            xR += fuzzMix * (dirty (fz[1], xR, gain, s.fuzzTone) * s.fuzzLevel - xR);
        }

        const float w = s.on ? std::sin (MathConstants<float>::halfPi * s.blend) : 0.0f, d = s.on ? std::cos (MathConstants<float>::halfPi * s.blend) : 1.0f;
        wetMix += fast * (w - wetMix);
        dryMix += fast * (d - dryMix);
        vol += fast * ((s.on ? s.volume : 1.0f) - vol);

        auto top = [] (float v) { const float a = std::abs (v); return a < 0.9f ? v : std::copysign (0.9f + 0.3f * std::tanh ((a - 0.9f) / 0.3f), v); };
        const float wL = top (xL * e), wR = top (xR * e);
        const float oL = (inL * dryMix + wL * wetMix) * vol, oR = (inR * dryMix + wR * wetMix) * vol;
        if (R != nullptr) { L[i] = oL; R[i] = oR; }
        else              { L[i] = 0.5f * (oL + oR); }
        peak = jmax (peak, std::abs (wL), std::abs (wR));
    }

    if (! std::isfinite (evenGain + evenEnv + envAll + (float) fz[0].last + fz[0].dcY + fz[1].dcY))
        prepare (sr);

    uiEnv = (float) env;
    uiTime = (float) sinceNote;
    uiLevel = jmax (uiLevel.load(), peak);
}
} // namespace prn
