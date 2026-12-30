#include "SliceLooper.h"

namespace rsk
{
void Engine::prepare (double sampleRate)
{
    const double rate = sampleRate > 0.0 ? sampleRate : 48000.0;

    if (rate == sr && capacity > 0)         // the DAW only restarted: keep the loop
    {
        for (auto& v : voices) v = {};
        return;
    }

    sr = rate;
    capacity = (int) (maxSeconds * sr);

    for (auto& t : takes)
    {
        for (auto& c : t.ch) c.assign ((size_t) capacity + 4, 0.0f);
        t.low.assign ((size_t) (capacity / hop + 2), 0.0f);
        t.high = t.low;
        t.change.assign ((size_t) (capacity / frameStep + 2), 0.0f);
        t.length = t.count = 0;
    }

    for (int i = 0; i < frame; ++i)
        window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (MathConstants<double>::twoPi * i / frame);

    for (int i = 0; i < frame / 2; ++i)
        twiddle[(size_t) i] = std::polar (1.0f, -MathConstants<float>::twoPi * (float) i / (float) frame);

    for (auto& p : pre) p.assign ((size_t) jmax (16, (int) (0.006 * sr)), 0.0f);
    for (auto& v : voices) v = {};
    wasRecording = armed = rolling = false;
    uiState = 0;
    publish (takes[(size_t) live]);
}

//==============================================================================
void Engine::startRecording()
{
    auto& t = takes[(size_t) (1 - live)];
    t.length = t.count = 0;
    eLow = eHigh = 0.0f;
    hopCount = 0;
    for (auto& m : mags) m.fill (0.0f);
    isFull = false;
}

void Engine::record (float l, float r)
{
    auto& t = takes[(size_t) (1 - live)];

    if (t.length >= capacity)
    {
        isFull = true;
        return;
    }

    t.ch[0][(size_t) t.length] = l;
    t.ch[1][(size_t) t.length] = r;

    const float m = 0.5f * (l + r);
    hpY = 0.85f * (hpY + m - hpX);              // roughly the upper half: pick noise, attacks
    hpX = m;
    eLow += m * m;
    eHigh += hpY * hpY;

    if (++hopCount == hop)
    {
        t.low[(size_t) (t.length / hop)] = eLow / hop;
        t.high[(size_t) (t.length / hop)] = eHigh / hop;
        eLow = eHigh = 0.0f;
        hopCount = 0;
    }

    ++t.length;

    if (t.length % frameStep == 0)
        t.change[(size_t) (t.length / frameStep - 1)] = spectrumChange (t, t.length);
}

// A new note brings new frequencies, even when it's no louder than the one still ringing. This adds up
// everything that got louder in the spectrum of the last 512 samples, compared with two steps ago.
float Engine::spectrumChange (const Take& t, int end)
{
    static constexpr int bits = 9;

    for (int i = 0; i < frame; ++i)
    {
        const int from = end - frame + i;
        const float x = from >= 0 ? 0.5f * (t.ch[0][(size_t) from] + t.ch[1][(size_t) from]) : 0.0f;
        int k = 0;
        for (int b = 0; b < bits; ++b) k |= ((i >> b) & 1) << (bits - 1 - b);
        fft[(size_t) k] = x * window[(size_t) i];
    }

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
    const auto& before = mags[(size_t) ((magPos + 1) % 3)];
    float sum = 0.0f;

    for (int k = 1; k < frame / 2; ++k)
    {
        const float m = std::log1p (4.0f * std::abs (fft[(size_t) k]));
        sum += jmax (0.0f, m - before[(size_t) k]);
        now[(size_t) k] = m;
    }

    magPos = (magPos + 1) % 3;
    return sum;
}

void Engine::finishRecording (const Settings& s)
{
    auto& t = takes[(size_t) (1 - live)];

    if (t.length < (int) (0.05 * sr))           // nothing was played: keep the old loop
    {
        uiState = takes[(size_t) live].length > 0 ? 3 : 0;
        return;
    }

    cut (t, s);
    live = 1 - live;

    for (auto& v : voices)                      // whatever still sounds belongs to the old loop
        v = {};

    uiState = 3;
}

// Finds where notes begin: places where the level jumps, in the whole signal or in its upper half.
void Engine::cut (Take& t, const Settings& s)
{
    cutSlices = s.slices; cutEqual = s.equal; cutSens = s.sensitivity;
    const int most = jlimit (2, maxSlices, s.slices);

    if (t.length <= 0) { t.count = 0; publish (t); return; }

    if (s.equal)
    {
        t.count = most;
        for (int i = 0; i <= most; ++i)
            t.cut[(size_t) i] = (int) ((int64) t.length * i / most);
        publish (t);
        return;
    }

    const int hops = t.length / hop;
    float top = 0.0f;
    for (int h = 0; h < hops; ++h) top = jmax (top, t.low[(size_t) h]);
    const float floorLow = top * 1.0e-5f + 1.0e-9f, audible = top * 3.0e-4f;       // -50 / -35 dB below the loudest

    struct Hit { int at = 0; float strength = 0; };
    std::array<Hit, 512> hits;
    int numHits = 0;
    const int steps = t.length / frameStep;
    const int near = jmax (2, (int) (0.05 * sr / frameStep)), around = (int) (0.12 * sr / frameStep);
    float most1 = 0.0f;
    for (int k = 0; k < steps; ++k) most1 = jmax (most1, t.change[(size_t) k]);
    const float threshold = most1 * 0.45f * std::pow (0.12f, s.sensitivity) + 2.0f;

    for (int k = 0; k < steps && numHits < (int) hits.size(); ++k)
    {
        const float c = t.change[(size_t) k];
        bool top = c > threshold;
        for (int j = jmax (0, k - near); top && j <= jmin (steps - 1, k + near); ++j)
            top = t.change[(size_t) j] < c || (t.change[(size_t) j] == c && j >= k);
        if (! top) continue;

        float mean = 0.0f;
        int n = 0;
        for (int j = jmax (0, k - around); j <= jmin (steps - 1, k + around); ++j, ++n) mean += t.change[(size_t) j];
        const float over = c - 1.6f * mean / (float) jmax (1, n);
        if (over < threshold * 0.5f) continue;

        // exactly where? The sharpest rise in level inside that stretch, first of all in the highs
        const int end = (k + 1) * frameStep;
        int best = jmax (0, end - frame / 2) / hop;
        float sharp = -1.0f;

        for (int h = jmax (0, end - frame - hop) / hop; h < jmin (hops, end / hop); ++h)
        {
            const float before = 0.5f * (t.high[(size_t) jmax (0, h - 1)] + t.high[(size_t) jmax (0, h - 2)]);
            const float q = h == 0 && t.high[0] > floorLow ? 100.0f : (t.high[(size_t) h] + floorLow * 0.1f) / (before + floorLow * 0.1f);
            if (q > sharp) { sharp = q; best = h; }
        }

        if (jmax (t.low[(size_t) best], t.low[(size_t) jmin (hops - 1, best + 4)]) >= audible)
            hits[(size_t) numHits++] = { best * hop, over };
    }

    // a quiet start isn't worth a pad: the first piece is the first note
    int first = 0;

    if (numHits > 0)
    {
        float lead = 0.0f;
        for (int h = 0; h < hits[0].at / hop - 1; ++h) lead = jmax (lead, t.low[(size_t) h]);
        if (lead < audible) first = hits[0].at;
    }

    // the strongest ones, back in order of time
    std::array<int, 512> points;
    int numPoints = 0;
    const int gap = (int) (0.06 * sr);

    std::sort (hits.begin(), hits.begin() + numHits, [] (const Hit& a, const Hit& b) { return a.strength > b.strength; });

    for (int i = 0; i < numHits && numPoints < most - 1; ++i)
    {
        const int at = hits[(size_t) i].at;
        bool ok = at - first >= gap && t.length - at >= gap;
        for (int k = 0; k < numPoints; ++k) ok = ok && std::abs (points[(size_t) k] - at) >= gap;
        if (ok) points[(size_t) numPoints++] = at;
    }

    std::sort (points.begin(), points.begin() + numPoints);

    // a cut sits just before the note, on the quietest sample of the last 1.5 ms
    auto settle = [&] (int at)
    {
        int best = at;
        float low = 1.0e9f;
        for (int k = jmax (0, at - (int) (0.0015 * sr)); k <= at; ++k)
            if (const float v = std::abs (t.ch[0][(size_t) k]) + std::abs (t.ch[1][(size_t) k]); v <= low) { low = v; best = k; }
        return best;
    };

    t.count = numPoints + 1;
    t.cut[0] = first > 0 ? settle (first) : 0;
    for (int i = 0; i < numPoints; ++i) t.cut[(size_t) i + 1] = settle (points[(size_t) i]);
    t.cut[(size_t) t.count] = t.length;
    publish (t);
}

void Engine::publish (const Take& t)
{
    const SpinLock::ScopedTryLockType l (viewLock);

    if (! l.isLocked())
    {
        cutSlices = -1;             // try again in the next block
        return;
    }

    ++view.version;
    view.count = t.count;
    view.seconds = t.length / sr;
    const int hops = t.length / hop;

    for (int c = 0; c < columns; ++c)
    {
        float e = 0.0f;
        const int a = (int) ((int64) hops * c / columns), b = jmin (hops, jmax (a + 1, (int) ((int64) hops * (c + 1) / columns)));
        for (int h = a; h < b; ++h) e = jmax (e, t.low[(size_t) h]);
        view.wave[(size_t) c] = std::sqrt (e) * 1.41f;
    }

    for (int i = 0; i < maxSlices; ++i)
        view.start[(size_t) i] = i < t.count && t.length > 0 ? (float) t.cut[(size_t) i] / (float) t.length : 1.0f;
}

bool Engine::readView (View& v) const
{
    const SpinLock::ScopedLockType l (viewLock);
    if (v.version == view.version) return false;
    v = view;
    return true;
}

//==============================================================================
Glitch Engine::roll (const Settings& s)
{
    Glitch g;
    const float weight[4] = { s.fast, s.slow, s.octave, s.reverse };
    const float sum = weight[0] + weight[1] + weight[2] + weight[3];

    if (sum < 0.001f || rng.nextFloat() >= s.glitch)
        return g;

    const int kinds = rng.nextFloat() < 0.35f ? 2 : 1;      // sometimes two at once

    for (int k = 0; k < kinds; ++k)
    {
        float at = rng.nextFloat() * sum;
        int kind = 0;
        while (kind < 3 && at >= weight[kind]) at -= weight[kind++];
        const float times = (float) (2 + rng.nextInt (jmax (1, jlimit (2, 16, s.maxTimes) - 1)));

        if (kind == 0)      g.speed = times;
        else if (kind == 1) g.speed = 1.0f / times;
        else if (kind == 2) g.octave = rng.nextBool() ? 1 : -1;
        else                g.reverse = true;
    }

    return g;
}

void Engine::start (Voice& v, int slice, const Settings& s)
{
    const auto& t = takes[(size_t) live];
    v = {};

    if (slice >= t.count)
        return;

    v.active = v.held = true;
    v.from = t.cut[(size_t) slice];
    v.to = t.cut[(size_t) slice + 1];
    v.g = roll (s);
    const float pan = t.count > 1 ? s.spread * ((slice & 1) ? 0.8f : -0.8f) * (0.4f + 0.6f * (float) slice / (float) (t.count - 1)) : 0.0f;
    v.panL = std::sqrt (1.0f - pan);
    v.panR = std::sqrt (1.0f + pan);
}

// whole loop with glitches: every piece keeps its place in time, whatever happens inside it
void Engine::startSlot (Voice& v, const Settings& s)
{
    const auto& t = takes[(size_t) live];
    const bool lead = t.cut[0] > 0;
    const int slots = t.count + (lead ? 1 : 0);
    v.slot = ((v.slot % slots) + slots) % slots;
    const int piece = v.slot - (lead ? 1 : 0);
    v.from = piece < 0 ? 0 : t.cut[(size_t) piece];
    v.to = piece < 0 ? t.cut[0] : t.cut[(size_t) piece + 1];
    v.g = roll (s);
    if (v.backwards) v.g.reverse = ! v.g.reverse;
    v.slotLeft = v.to - v.from;
    v.phase = 0.0;
}

// Reads with a small average over the samples it skips, so 16 times faster still sounds like the guitar.
float Engine::read (const std::vector<float>& x, double pos, double speed, int from, int to) const
{
    const auto at = [&] (double p)
    {
        const int i = jlimit (from, to - 1, (int) p);
        const float f = (float) (p - (double) (int) p);
        return x[(size_t) i] + f * (x[(size_t) jmin (to - 1, i + 1)] - x[(size_t) i]);
    };

    const int taps = jlimit (1, 16, (int) std::ceil (std::abs (speed)));
    float sum = 0.0f;

    for (int k = 0; k < taps; ++k)
        sum += at (jlimit ((double) from, (double) to - 1.0, pos + k));

    return sum / (float) taps;
}

bool Engine::render (Voice& v, float& l, float& r, const Settings& s, float ratio, bool whole)
{
    const auto& t = takes[(size_t) live];
    const double length = v.to - v.from;

    if (length < 2.0)
        return false;

    const double speed = v.g.speed * ratio;

    auto layer = [&] (double phase, double rate, float gain)
    {
        const double pos = v.g.reverse ? (double) v.to - 1.0 - phase : (double) v.from + phase;
        // short fades at both ends, counted in what you hear
        const float in = jmin (1.0f, (float) ((phase / rate + 1.0) / (0.0006 * sr)));
        const float out = jmin (1.0f, (float) ((length - phase) / rate / (0.003 * sr)));
        const float end = whole && s.glitchLoop ? jmin (1.0f, (float) (v.slotLeft / (0.003 * sr))) : 1.0f;
        const float g = gain * in * out * end;
        l += g * read (t.ch[0], pos, rate, v.from, v.to);
        r += g * read (t.ch[1], pos, rate, v.from, v.to);
    };

    if (v.g.octave == 0)
    {
        layer (v.phase, speed, 1.0f);
    }
    else
    {
        layer (v.phase, speed, 0.75f);
        const double rate = v.g.octave > 0 ? 2.0 : 0.5;         // the octave voice loops inside the piece
        layer (std::fmod (v.phase * rate, length), speed * rate, 0.75f);
    }

    v.phase += speed;

    if (whole && s.glitchLoop)
    {
        if (--v.slotLeft <= 0)
        {
            v.slot += v.backwards ? -1 : 1;
            startSlot (v, s);
        }
        else if (v.phase >= length)
        {
            v.phase = std::fmod (v.phase, length);
        }

        return true;
    }

    if (v.phase >= length)
    {
        if (! whole && ! s.repeat)
            return false;

        v.phase = std::fmod (v.phase, length);
        if (! whole && s.rerollEveryPass) v.g = roll (s);
    }

    return true;
}

void Engine::process (AudioBuffer<float>& io, int numIn, const Settings& s, bool recording, bool forwards, bool backwards)
{
    const int n = io.getNumSamples(), numOut = io.getNumChannels();
    auto* L = io.getWritePointer (0);
    auto* R = numOut > 1 ? io.getWritePointer (1) : nullptr;
    const float fast = (float) (1.0 - std::exp (-1.0 / (0.006 * sr))), release = 1.0f / (float) (0.006 * sr);
    const float ratio = std::pow (2.0f, s.pitch / 12.0f);

    if (recording != wasRecording)
    {
        if (recording)  { startRecording(); armed = s.waitForNote; rolling = ! armed; }
        else            { if (rolling || armed) finishRecording (s); rolling = armed = false; }
        wasRecording = recording;
    }
    else if (! recording && takes[(size_t) live].length > 0 && (cutSlices != s.slices || cutEqual != s.equal || std::abs (cutSens - s.sensitivity) > 0.004f))
    {
        cut (takes[(size_t) live], s);          // other settings: cut again, no need to play again
    }

    const auto& t = takes[(size_t) live];
    auto& loop = voices[(size_t) maxSlices];

    // ---- pads and the two loop buttons. The one pressed last wins ----
    for (int p = 0; p < maxSlices; ++p)
    {
        auto& v = voices[(size_t) p];

        if (padEdge[(size_t) p].exchange (false))
            start (v, p, s);

        v.held = v.held && padHeld[(size_t) p].load();
    }

    const bool newForwards = forwards && ! wasForwards, newBackwards = backwards && ! wasBackwards;
    wasForwards = forwards;
    wasBackwards = backwards;
    const bool goBack = newBackwards || (backwards && ! forwards);

    if ((forwards || backwards) && t.length > 0 && (newForwards || newBackwards || (loop.active && loop.backwards != goBack && ! (forwards && backwards))))
    {
        loop = {};
        loop.active = true;
        loop.backwards = goBack;
        loop.to = t.length;
        loop.g.reverse = goBack;

        if (s.glitchLoop)
        {
            loop.slot = goBack ? -1 : 0;
            startSlot (loop, s);
        }
    }

    loop.held = forwards || backwards;

    for (int i = 0; i < n; ++i)
    {
        const float inL = numIn > 0 ? L[i] : 0.0f, inR = numIn > 1 && R != nullptr ? R[i] : inL;

        if (armed)
        {
            if (jmax (std::abs (inL), std::abs (inR)) > 0.012f)         // about -38 dB: here it comes
            {
                armed = false;
                rolling = true;
                const int m = (int) pre[0].size();
                for (int k = 0; k < m; ++k) record (pre[0][(size_t) ((prePos + k) % m)], pre[1][(size_t) ((prePos + k) % m)]);
            }
        }

        if (rolling)
            record (inL, inR);

        pre[0][(size_t) prePos] = inL;
        pre[1][(size_t) prePos] = inR;
        prePos = (prePos + 1) % (int) pre[0].size();

        float wl = 0.0f, wr = 0.0f;

        for (int k = 0; k <= maxSlices; ++k)
        {
            auto& v = voices[(size_t) k];
            if (! v.active) continue;

            v.gain = v.held && s.on ? jmin (1.0f, v.gain + 8.0f * release) : v.gain - release;
            if (v.gain <= 0.0f) { v.active = false; continue; }

            float vl = 0.0f, vr = 0.0f;
            const bool more = render (v, vl, vr, s, ratio, k == maxSlices);
            wl += vl * v.gain * v.panL;
            wr += vr * v.gain * v.panR;
            if (! more) v.active = false;
        }

        dryGain += fast * ((s.wetOnly ? 0.0f : s.on ? s.dry : 1.0f) - dryGain);
        wetGain += fast * (s.wet - wetGain);
        auto top = [] (float x) { const float a = std::abs (x); return a < 0.9f ? x : std::copysign (0.9f + 0.3f * std::tanh ((a - 0.9f) / 0.3f), x); };
        wl = top (wl * wetGain);
        wr = top (wr * wetGain);

        if (R != nullptr) { L[i] = inL * dryGain + wl; R[i] = inR * dryGain + wr; }
        else              { L[i] = inL * dryGain + 0.5f * (wl + wr); }
    }

    uiState = armed ? 1 : rolling ? 2 : t.length > 0 ? 3 : 0;
    uiRecSeconds = (float) (takes[(size_t) (1 - live)].length / sr);

    for (int k = 0; k <= maxSlices; ++k)
    {
        const auto& v = voices[(size_t) k];
        auto& u = uiPads[(size_t) k];
        u.playing = v.active;
        if (! v.active) continue;
        u.speed = v.g.speed;
        u.octave = v.g.octave;
        u.reverse = v.g.reverse;
        const double p = v.g.reverse ? v.to - 1.0 - v.phase : v.from + v.phase;
        u.pos = t.length > 0 ? (float) (p / t.length) : 0.0f;
    }
}
} // namespace rsk
