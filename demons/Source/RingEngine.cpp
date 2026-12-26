#include "RingEngine.h"

namespace dmn
{

static constexpr double twoPi = MathConstants<double>::twoPi;

Engine::Hilbert::Hilbert()
{
    const double ca[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
    const double cb[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };

    for (size_t i = 0; i < 4; ++i)
    {
        a[i].c = ca[i] * ca[i];
        b[i].c = cb[i] * cb[i];
    }
}

void Engine::Hilbert::reset()
{
    for (auto* s : { &a, &b })
        for (auto& x : *s)
            x.x1 = x.x2 = x.y1 = x.y2 = 0;

    last = 0;
}

void Engine::Hilbert::tick (float x, float& i, float& q)
{
    double u = x, v = x;
    for (auto& s : a) u = s.tick (u);
    for (auto& s : b) v = s.tick (v);
    i = (float) last;           // chain a, one sample late
    q = (float) v;
    last = u;
}

//==============================================================================
void Engine::prepare (double sampleRate, int maxBlock)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    tracker.prepare (sr, maxBlock);
    trackSettings.lowestNote = 28;
    trackSettings.gateDb = -55.0f;
    trackSettings.dry = 0.0f;
    trackBuf.setSize (2, jmax (64, maxBlock));
    trackMidi.ensureSize (2048);

    const int loopLen = nextPowerOfTwo ((int) (1.1 * sr)), shiftLen = nextPowerOfTwo ((int) (0.2 * sr));
    loopMask = loopLen - 1;
    shiftMask = shiftLen - 1;

    for (auto& c : ch)
    {
        c.loop.assign ((size_t) loopLen, 0.0f);
        c.shift.assign ((size_t) shiftLen, 0.0f);
    }

    reset();
}

void Engine::reset()
{
    for (auto& c : ch)
    {
        c.hilbert.reset();
        std::fill (c.loop.begin(), c.loop.end(), 0.0f);
        std::fill (c.shift.begin(), c.shift.end(), 0.0f);
        c.lp1 = c.lp2 = c.dcX = c.dcY = 0.0f;
    }

    tracker.reset();
    loopPos = shiftPos = 0;
    phase = lfoPhase = 0.0;
    logFreq = heardNote = env = loopDelay = 0.0f;
    shiftPhase = 0.0f;
    shiftWindow = (float) (0.04 * sr);
    harm.fill (0.0f);
    harm[0] = 1.0f;
}

// Two read heads chase the write head at the new speed and take turns, crossfading.
float Engine::shifter (Channel& c, float in)
{
    c.shift[(size_t) shiftPos] = in;
    float out = 0.0f;

    for (int h = 0; h < 2; ++h)
    {
        float p = shiftPhase + 0.5f * (float) h;
        if (p >= 1.0f) p -= 1.0f;
        const float d = 2.0f + p * shiftWindow;
        const int i = (int) d;
        const float f = d - (float) i;
        const float a = c.shift[(size_t) ((shiftPos - i) & shiftMask)], b = c.shift[(size_t) ((shiftPos - i - 1) & shiftMask)];
        const float g = std::sin (MathConstants<float>::pi * p);
        out += g * g * (a + f * (b - a));
    }

    return out;
}

void Engine::process (AudioBuffer<float>& io, int numIn, const Settings& s)
{
    const int n = io.getNumSamples(), numOut = io.getNumChannels();

    if (n == 0 || numOut == 0)
        return;

    // ---- which note is being played? -----------------------------------------------------
    const bool needPitch = s.follow || tuneArmed.load() || s.mode == modeShift;

    if (needPitch)
    {
        const int maxN = trackBuf.getNumSamples();

        for (int off = 0; off < n; off += maxN)
        {
            const int m = jmin (maxN, n - off);
            AudioBuffer<float> view (trackBuf.getArrayOfWritePointers(), 2, m);
            view.copyFrom (0, 0, io, 0, off, m);
            view.copyFrom (1, 0, io, jmin (1, jmax (0, numIn - 1)), off, m);
            trackMidi.clear();
            trackSettings.input = dbl::inBoth;
            trackSettings.tuning = s.tuning;
            tracker.process (view, 2, trackSettings, trackMidi);
        }

        if (tracker.uiNote.load() >= 0 && tracker.uiPitch.load() > 0.0f)
        {
            heardNote = tracker.uiPitch.load();

            if (tuneArmed.exchange (false))
                tunedHz = s.tuning * std::exp2 ((std::round (heardNote) - 69.0f) / 12.0f);
        }
    }

    uiNote = heardNote;

    // ---- targets for this block ------------------------------------------------------------
    const float base = s.follow && heardNote > 0.0f ? s.tuning * std::exp2 ((heardNote - 69.0f + s.interval) / 12.0f) : s.freq;
    const float targetLog = std::log2 (jlimit (0.1f, 12000.0f, base)) + s.fine / 1200.0f;
    if (logFreq == 0.0f) logFreq = targetLog;

    auto coef = [this] (double sec) { return (float) (1.0 - std::exp (-1.0 / (jmax (0.0005, sec) * sr))); };
    const float glide = coef (0.3 * (double) s.glide + 0.001), slow = coef (0.01);
    const float envUp = coef (0.004), envDown = coef (0.18);
    const float lpC = jmin (1.0f, (float) (1.0 - std::exp (-twoPi * (double) jlimit (100.0f, 18000.0f, s.tone) / sr)));
    const float dcR = (float) (1.0 - twoPi * 12.0 / sr);
    const float delayTarget = jlimit (1.0f, 1000.0f, s.spiralMs) * 0.001f * (float) sr;
    if (loopDelay == 0.0f) loopDelay = delayTarget;

    shiftRatio = std::exp2 ((s.interval + s.fine / 100.0f) / 12.0f);
    float peakWet = 0.0f;

    // the tone's harmonics; those too high for a clean result fade away
    harmTarget.fill (0.0f);
    float sumSq = 0.0f;
    const float fcNow = std::exp2 (logFreq);

    for (int k = 1; k <= maxHarmonics; ++k)
    {
        const float fk = (float) k;
        float a = k == 1 ? 1.0f : 0.0f;

        if (s.wave == waveTriangle && (k & 1))  a = ((k / 2) & 1 ? -1.0f : 1.0f) / (fk * fk);
        if (s.wave == waveSaw)                  a = 1.0f / fk;
        if (s.wave == waveSquare && (k & 1))    a = 1.0f / fk;

        if (k > 1)
            a *= jlimit (0.0f, 1.0f, (9000.0f - fk * fcNow) / 2000.0f);

        harmTarget[(size_t) k - 1] = a;
        sumSq += a * a;
    }

    for (auto& a : harmTarget) a /= std::sqrt (sumSq);

    for (int i = 0; i < n; ++i)
    {
        const float inL = numIn > 0 ? io.getSample (0, i) : 0.0f;
        const float inR = numIn > 1 ? io.getSample (1, i) : inL;
        const float mono = 0.5f * (inL + inR);

        const float mag = std::abs (mono);
        env += (mag > env ? envUp : envDown) * (mag - env);
        const float hard = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (env, -80.0f) + 46.0f) / 36.0f);

        // ---- the tone ----
        logFreq += glide * (targetLog - logFreq);
        lfoPhase += (double) s.lfoRate / sr;
        if (lfoPhase >= 1.0) lfoPhase -= 1.0;
        const float mod = (s.lfoDepth * (float) std::sin (twoPi * lfoPhase) + 24.0f * s.touch * hard) / 12.0f;
        const float fc = jmin (0.45f * (float) sr, std::exp2 (logFreq + mod));
        phase += (double) fc / sr;
        phase -= std::floor (phase);

        float cSum = 0.0f, sSum = 0.0f;                     // the tone and the same tone a quarter cycle on
        {
            const float c1 = (float) std::cos (twoPi * phase), s1 = (float) std::sin (twoPi * phase);
            float ck = c1, sk = s1;

            for (int k = 0; k < maxHarmonics; ++k)
            {
                harm[(size_t) k] += slow * (harmTarget[(size_t) k] - harm[(size_t) k]);
                cSum += harm[(size_t) k] * ck;
                sSum += harm[(size_t) k] * sk;
                const float next = ck * c1 - sk * s1;
                sk = sk * c1 + ck * s1;
                ck = next;
            }
        }

        // ---- the pitch shifter's heads (its window is a whole number of the string's cycles) ----
        if (s.mode == modeShift)
        {
            shiftPhase += (1.0f - shiftRatio) / shiftWindow;

            if (shiftPhase >= 1.0f || shiftPhase < 0.0f)
            {
                shiftPhase -= std::floor (shiftPhase);

                if (heardNote > 0.0f)
                {
                    const float cycle = (float) sr / (s.tuning * std::exp2 ((heardNote - 69.0f) / 12.0f));
                    shiftWindow = jlimit (0.02f * (float) sr, 0.09f * (float) sr, 2.0f * cycle * jmax (1.0f, std::round ((float) (0.02 * sr) / cycle)));
                }
            }
        }

        // ---- both channels ----
        loopDelay += slow * 0.3f * (delayTarget - loopDelay);
        ampOn += slow * ((s.on ? 1.0f : 0.0f) - ampOn);
        mixS += slow * (s.mix - mixS);
        levelS += slow * (s.level - levelS);
        float wet[2];

        for (int c = 0; c < 2; ++c)
        {
            auto& k = ch[(size_t) c];
            const int d = (int) loopDelay;
            const float f = loopDelay - (float) d;
            const float a = k.loop[(size_t) ((loopPos - d) & loopMask)], b = k.loop[(size_t) ((loopPos - d - 1) & loopMask)];
            const float back = a + f * (b - a);
            const float dry = s.mode == modeWide ? mono : (c == 0 ? inL : inR);
            const float x = dry * ampOn + s.spiral * std::tanh (back);

            float y, I, Q;
            k.hilbert.tick (x, I, Q);       // always running, so switching modes doesn't click

            switch (s.mode)
            {
                case modeUp:    y = I * cSum + Q * sSum; break;
                case modeDown:  y = I * cSum - Q * sSum; break;
                case modeWide:  y = c == 0 ? I * cSum + Q * sSum : I * cSum - Q * sSum; break;
                case modeShift: y = shifter (k, x); break;
                case modeRing:
                default:        y = 1.41f * x * sSum; break;
            }

            // DC blocker (a tone equal to the note makes DC), then a gentle two-stage low-pass
            const float hp = y - k.dcX + dcR * k.dcY;
            k.dcX = y;
            k.dcY = hp;
            k.lp1 += lpC * (hp - k.lp1);
            k.lp2 += lpC * (k.lp1 - k.lp2);
            const float m = std::abs (k.lp2);
            wet[c] = m < 0.7f ? k.lp2 : std::copysign (0.7f + 0.4f * std::tanh ((m - 0.7f) / 0.4f), k.lp2);     // spirals pile up
            k.loop[(size_t) loopPos] = k.lp2;
        }

        loopPos = (loopPos + 1) & loopMask;
        shiftPos = (shiftPos + 1) & shiftMask;
        peakWet = jmax (peakWet, std::abs (wet[0]), std::abs (wet[1]));

        // equal-power mix; switched off, the guitar comes through untouched while the spiral rings out
        const float m = mixS * MathConstants<float>::halfPi;
        const float dryG = 1.0f + ampOn * (std::cos (m) - 1.0f), wetG = std::sin (m) * levelS;

        if (numOut >= 2)
        {
            io.setSample (0, i, inL * dryG + wet[0] * wetG);
            io.setSample (1, i, inR * dryG + wet[1] * wetG);
        }
        else
        {
            io.setSample (0, i, mono * dryG + 0.5f * (wet[0] + wet[1]) * wetG);
        }
    }

    uiCarrier = s.mode == modeShift ? shiftRatio : std::exp2 (logFreq);
    uiEnv = env;
    uiWet = jmax (uiWet.load(), peakWet);
}

} // namespace dmn
