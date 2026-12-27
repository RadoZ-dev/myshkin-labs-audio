#include "GrainEngine.h"

namespace aglaya
{

static float semis (float st)      { return std::exp2 (st / 12.0f); }

void Engine::prepare (double sampleRate, int)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    size = nextPowerOfTwo ((int) (15.0 * sr));          // 21.8 s at 48 kHz
    mask = size - 1;

    for (auto& b : buf)
        b.assign ((size_t) size, 0.0f);

    envRel = (float) std::exp (-1.0 / (0.012 * sr));
    reset();
}

void Engine::reset()
{
    for (auto& b : buf)
        std::fill (b.begin(), b.end(), 0.0f);

    for (auto& g : grains) g.active = false;
    for (auto& l : loops)  l.active = false;

    w = clock = 0;
    noteCount = 0;
    stepsSinceNote = 1 << 20;
    pendingNote = -1.0;
    hist.fill (0.0f);
    env = 0.0f;
    lastAttack = -1000000;
    lastStep = -1;
    beatPos = 0.0;
    hazeDebt = 0.0;
    duck = duckTarget = 1.0f;
    duckUntil = 0;
    fbL = fbR = 0.0f;
    for (auto& a : lp) for (auto& x : a) x = 0.0f;
    for (int c = 0; c < 2; ++c) dcX[c] = dcY[c] = 0.0f;
}

bool Engine::readSnapshot (Snapshot& out) const
{
    const SpinLock::ScopedTryLockType sl (snapLock);

    if (! sl.isLocked())
        return false;

    out = snap;
    return true;
}

// cubic interpolation, so slowed-down grains stay clear
float Engine::read (int ch, double pos) const
{
    const auto i = (int64) pos;
    const float f = (float) (pos - (double) i);
    const auto* b = buf[ch].data();
    const float a = b[(i - 1) & mask], c = b[i & mask], d = b[(i + 1) & mask], e = b[(i + 2) & mask];
    const float c1 = 0.5f * (d - a), c2 = a - 2.5f * c + 2.0f * d - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (c - d);
    return ((c3 * f + c2) * f + c1) * f + c;
}

//==============================================================================
void Engine::grain (double start, double len, float speed, float glideSemis, float gain, float pan, int wait,
                    const Settings& s, int id, float shape)
{
    speed *= semis (s.pitch + s.drift * 0.25f * (rng.nextFloat() * 2.0f - 1.0f));
    len = jlimit (0.008 * sr, 0.4 * size, len);

    // average speed over a glide decides how long the grain takes to get through its piece
    const double g = (double) glideSemis / 12.0 * std::log (2.0);
    const double average = std::abs (g) > 1.0e-4 ? (std::exp (g) - 1.0) / g : 1.0;
    const double duration = jmax (0.006 * sr, len / ((double) speed * average));

    const bool backwards = rng.nextFloat() < s.reverse;

    // A grain must not overtake the present. Played forwards at normal speed or slower it never will,
    // so it may start on a note that's still being played; the others need (part of) it finished.
    const double newest = (double) w - 4.0;
    const double needed = s.hold || backwards || glideSemis != 0.0f ? len : jmax (4.0, len - duration + 32.0);
    if (start + needed > newest) start = newest - needed;

    if (start < 2.0 || start < (double) w - size + 0.5 * sr)
        return;                                 // not recorded yet, or already overwritten

    Grain* slot = nullptr;

    for (auto& x : grains)
        if (! x.active) { slot = &x; break; }

    if (slot == nullptr)
        return;                                 // busy enough

    auto& x = *slot;
    x.active = true;
    x.pos = backwards ? start + len : start;
    x.rate = (backwards ? -1.0 : 1.0) * (double) speed;
    x.len = (int) duration;
    x.rateMul = std::exp (g / duration);
    x.wait = jmax (0, wait);
    x.age = 0;

    const float sh = shape >= 0.0f ? shape : s.shape;
    x.fade = jmax ((int) (0.002 * sr), (int) (duration * jmap (sh * (2.0f - sh), 0.5f, 0.012f)));
    x.fade = jmin (x.fade, x.len / 2);

    const float a = (jlimit (-1.0f, 1.0f, pan) + 1.0f) * MathConstants<float>::pi * 0.25f;
    x.gl = gain * std::cos (a) * 1.414f;
    x.gr = gain * std::sin (a) * 1.414f;
    x.id = id > 0 ? id : nextId++;
}

void Engine::addLoop (double start, double len, float speed, float glide, float gain, float pan, const Settings& s, double overlap)
{
    const int wanted = jlimit (1, (int) loops.size(), s.mode == modeTunnel ? 8 : 1 + roundToInt (s.activity * 5.0f));
    int active = 0;
    Loop* slot = nullptr;
    Loop* oldest = nullptr;

    for (auto& l : loops)
    {
        if (l.active) { ++active; if (oldest == nullptr || l.id < oldest->id) oldest = &l; }
        else if (slot == nullptr) slot = &l;
    }

    if (active >= wanted || slot == nullptr)
        slot = oldest;                          // the oldest loop makes room (its last grain rings out)

    auto& l = *slot;
    l = {};
    l.active = true;
    l.start = start;
    l.len = len;
    l.speed = speed;
    l.glide = glide;
    l.gain = gain;
    l.pan = pan;
    l.overlap = overlap;
    l.next = (double) clock;
    l.id = nextId++;

    const float r = s.repeats;
    l.passes = r > 0.97f ? 1 << 30 : 1 + roundToInt (r * r * (overlap < 1.0 ? 60.0f : 24.0f));
    l.keep = r > 0.97f ? 1.0f : std::pow (0.12f, 1.0f / (float) jmax (1, l.passes));
}

void Engine::clearLoops (double fadeSeconds)
{
    for (auto& l : loops)
        if (l.active)
        {
            const double pass = jmax (1.0, l.len / (double) l.speed * l.overlap);
            l.passes = jmin (l.passes, 1 + (int) (fadeSeconds * sr / pass));
            l.keep = jmin (l.keep, std::pow (0.1f, 1.0f / (float) jmax (1, l.passes)));
        }
}

//==============================================================================
// A whole note (or its first `len` samples) has been recorded: loops can be made of it.
void Engine::newNote (const Settings& s, double S)
{
    const double at = pendingNote;
    const int turn = loopTurn++;
    const int v = jlimit (0, 3, s.variation);

    if (s.mode == modeOrbit)
    {
        // overlapping loops of the same note, each at its own speed and length
        static const float speeds[4][4] = { { 1, 1, 2, 1 }, { 1, 2, 0.5f, 1 }, { 0.5f, 0.5f, 0.25f, 1 }, { 2, 1, 4, 2 } };
        static const double lengths[4] = { 1.0, 2.0, 1.0, 1.5 };
        addLoop (at, S * (double) s.size * lengths[turn % 4], speeds[v][turn % 4], 0.0f, 0.75f, randomPan (s), s);
    }
    else if (s.mode == modeSlide)
    {
        static const float jumps[] = { 2, 5, 7, 12, -2, -5, -7, -12 };
        const float g = v == 0 ? 12.0f : v == 1 ? -12.0f : v == 2 ? 7.0f : jumps[rng.nextInt (8)];
        addLoop (at, S * (double) s.size * (turn % 2 == 0 ? 1.0 : 2.0), 1.0f, g, 0.75f, randomPan (s), s);

        if (v == 2)
            for (auto& l : loops)
                if (l.active && l.id == nextId - 1) l.flip = true;
    }
    else if (s.mode == modeTunnel)
    {
        // one short piece, turned into a drone; the previous drone makes way
        static const float second[4] = { 0.5f, 2.0f, 1.5f, 0.25f };
        clearLoops (0.35 + S / sr);
        const double len = jmax (0.05 * sr, 0.5 * S * (double) s.size);
        addLoop (at + 0.02 * sr, len, 1.0f, 0.0f, 0.55f, -0.6f * s.spread, s, 0.5);
        addLoop (at + 0.02 * sr, len * 1.03, 1.0f, 0.0f, 0.5f, 0.6f * s.spread, s, 0.5);
        if (s.activity > 0.25f) addLoop (at + 0.02 * sr, len * 0.97, second[v], 0.0f, 0.5f * s.activity + 0.1f, 0.0f, s, 0.5);
    }
}

//==============================================================================
// The musical clock reached step `index`.
void Engine::step (int64 index, int wait, const Settings& s, double S)
{
    if (stepsSinceNote < 1 << 20)
        ++stepsSinceNote;

    const int k = (int) (((index % 8) + 8) % 8);
    const int v = jlimit (0, 3, s.variation);
    const double now = (double) w;
    const float chance = 0.3f + 0.7f * s.activity;
    const double len = S * (double) s.size;
    const int patience = s.hold || s.repeats > 0.97f ? 1 << 30 : 3 + roundToInt (s.repeats * s.repeats * 60.0f);
    const float fading = patience > 1 << 20 ? 1.0f : jlimit (0.0f, 1.0f, 1.0f - (float) stepsSinceNote / (float) (patience + 1));

    switch (s.mode)
    {
        case modeStrum:
        {
            // the last few notes again, one per step
            const int have = jmin (noteCount, 3 + v % 2 * 2);
            if (have == 0 || fading <= 0.0f || rng.nextFloat() > chance) break;
            const int pick = v == 0 ? have - 1 - k % have : v == 1 ? k % have : rng.nextInt (have);
            const float speed = v == 3 ? (k % 2 == 0 ? 1.0f : 2.0f) : 1.0f;
            grain (note (pick), len * 1.2, speed, 0.0f, 0.8f * std::sqrt (fading), randomPan (s), wait, s);
            break;
        }

        case modeArp:
        {
            // the newest note, climbing through octaves, fifths and fourths
            static const float ratios[4][4] = { { 1, 1.5f, 2, 1.5f }, { 1, 2, 4, 2 }, { 0.5f, 1, 1.5f, 2 }, { 1, 1.33333f, 1.5f, 2 } };
            if (noteCount == 0 || fading <= 0.0f || rng.nextFloat() > chance + 0.2f) break;
            const float r = ratios[v][k % 4];
            grain (note (0), len * (double) r * 0.95, r, 0.0f, 0.75f * std::sqrt (fading), (k % 2 ? 0.7f : -0.7f) * s.spread, wait, s);
            break;
        }

        case modeShuffle:
        {
            // the last 8 steps, cut up and played back in another order
            if (k == 0)
            {
                phraseStart = now - 8.0 * S;
                static const int orders[3][8] = { { 0, 2, 1, 3, 4, 6, 5, 7 }, { 7, 6, 5, 4, 3, 2, 1, 0 }, { 0, 0, 3, 3, 4, 4, 7, 7 } };
                for (int i = 0; i < 8; ++i) order[(size_t) i] = v < 3 ? orders[v][i] : rng.nextInt (8);
            }
            if (rng.nextFloat() > chance) break;
            const double at = phraseStart + order[(size_t) k] * S;
            const bool twice = s.activity > 0.6f && rng.nextFloat() < 0.35f;
            const double l = jmin (len, S * 1.5) * (twice ? 0.5 : 1.0);
            const float pan = randomPan (s);
            grain (at, l, 1.0f, 0.0f, 0.85f, pan, wait, s);
            if (twice) grain (at, l, 1.0f, 0.0f, 0.7f, -pan, wait + (int) (S * 0.5), s);
            break;
        }

        case modeStutter:
        {
            // a sliver of the present, repeated quickly
            if (rng.nextFloat() > 0.15f + 0.8f * s.activity) break;
            static const int times[] = { 2, 3, 4, 4, 6, 8 };
            const int m = times[rng.nextInt (6)];
            const double part = S / m, l = jmax (0.012 * sr, part * jmin (1.0, (double) s.size));
            const float pan = randomPan (s);
            for (int i = 0; i < m; ++i)
            {
                float sp = 1.0f;
                if (v == 1) sp = i % 2 ? 2.0f : 1.0f;
                if (v == 2) sp = std::exp2 (-(float) i / 6.0f);
                if (v == 3) sp = rng.nextBool() ? (rng.nextBool() ? 2.0f : 0.5f) : 1.0f;
                grain (now - l - 0.01 * sr, l, sp, 0.0f, 0.85f * std::pow (0.9f, (float) i), i % 2 ? pan : -pan, wait + (int) (i * part), s);
            }
            break;
        }

        case modeInterrupt:
        {
            // now and then something from before cuts in, and the guitar is silent for that long
            if (clock + wait < duckUntil || rng.nextFloat() > 0.08f + 0.6f * s.activity * s.activity) break;
            const double l = jmin (len, 4.0 * S);
            const double back = (1 + rng.nextInt (8)) * S;
            const float pan = 0.4f * randomPan (s);
            duckWait = wait;
            duckUntil = clock + wait + (int64) l;
            if (v == 0)      grain (now - back - l, l, 1.0f, 0.0f, 1.0f, pan, wait, s);
            else if (v == 1) grain (now - back - l, l * 0.5, 0.5f, 0.0f, 1.0f, pan, wait, s);
            else if (v == 2) { auto b = s; b.reverse = 1.0f; grain (now - back - l, l, 1.0f, 0.0f, 1.0f, pan, wait, b); }
            else for (int i = 0; i < 4; ++i) grain (now - (1 + rng.nextInt (8)) * S, l * 0.25, rng.nextBool() ? 1.0f : 2.0f, 0.0f, 1.0f, randomPan (s), wait + (int) (i * l * 0.25), s);
            break;
        }

        default:
            break;
    }
}

//==============================================================================
void Engine::tick (const Settings& s, double S)
{
    // ---- pick attacks ----
    histPos = (histPos + 1) % histLen;
    hist[(size_t) histPos] = env;

    if (! s.hold)
    {
        const int from = (int) (0.003 * sr / tickSize), to = jmin (histLen - 1, (int) (0.030 * sr / tickSize));
        float before = 0.0f;
        for (int i = from; i <= to; ++i) before = jmax (before, hist[(size_t) ((histPos - i + histLen) % histLen)]);

        const bool attack = env > 0.004f && env > 1.5f * before && clock - lastAttack > (int64) (0.07 * sr);
        const bool swell  = env > 0.008f && clock - lastAttack > (int64) jmax (2.0 * sr, 8.0 * S);        // long notes, no attacks

        if ((attack || swell) && s.on)
        {
            lastAttack = clock;
            const double at = jmax (0.0, (double) w - 0.006 * sr);
            notes[(size_t) (noteCount++ % 8)] = at;
            stepsSinceNote = 0;
            pendingNote = at;
        }
    }

    if (pendingNote >= 0.0)
    {
        const double need = s.mode == modeTunnel ? 0.6 * S * (double) s.size + 0.03 * sr : S * (double) s.size;

        if (s.hold || (double) w - pendingNote >= jmin (need, 3.0 * sr))
        {
            newNote (s, S);
            pendingNote = -1.0;
        }
    }

    // ---- loops: start the next pass a little ahead, exactly on time ----
    for (auto& l : loops)
    {
        if (! l.active)
            continue;

        if (l.start < (double) w - size + 0.6 * sr) { l.active = false; continue; }

        while (l.active && l.next < (double) (clock + 2 * tickSize))
        {
            const double g = (double) l.glide / 12.0 * std::log (2.0), avg = std::abs (g) > 1.0e-4 ? (std::exp (g) - 1.0) / g : 1.0;
            grain (l.start, l.len, l.speed, l.glide, l.gain, l.pan, (int) (l.next - (double) clock), s, l.id, l.overlap < 1.0 ? 0.0f : -1.0f);
            l.next += jmax (0.01 * sr, l.len / ((double) l.speed * avg * (double) semis (s.pitch)) * l.overlap);
            l.gain *= s.hold ? 1.0f : l.keep;
            if (l.flip) l.glide = -l.glide;
            if (! s.hold && --l.passes <= 0) l.active = false;
        }
    }

    // ---- haze: a steady rain of grains from the recent past ----
    if (s.mode == modeHaze && s.on)
    {
        static const float speeds[4][4] = { { 1, 1, 1, 1 }, { 1, 2, 1, 2 }, { 0.5f, 1, 0.5f, 1 }, { 0.5f, 1, 1.5f, 2 } };
        const double perSecond = 5.0 + 60.0 * (double) (s.activity * s.activity);
        const double len = (0.05 + 0.22 * (double) s.size) * sr, window = jlimit (0.4 * sr, 6.0 * sr, 4.0 * S);
        hazeDebt += perSecond * tickSize / sr;

        while (hazeDebt >= 1.0)
        {
            hazeDebt -= 1.0;
            const float sp = speeds[jlimit (0, 3, s.variation)][rng.nextInt (4)];
            const float gain = 0.9f / std::sqrt (jmax (1.0f, (float) (perSecond * len / sr / (double) sp)));
            grain ((double) w - len - rng.nextDouble() * window, len * (0.7 + 0.6 * rng.nextDouble()), sp, 0.0f, gain, randomPan (s),
                   rng.nextInt (tickSize), s, 0, s.shape * 0.6f);
        }
    }

    if (clock >= duckUntil)                                       duckTarget = 1.0f;
    else if (duckWait <= 0)                                       duckTarget = 0.0f;
    duckWait -= tickSize;
}

void Engine::process (AudioBuffer<float>& io, int numIn, const Settings& s, double bpm, double beat)
{
    const int n = io.getNumSamples(), numOut = io.getNumChannels();

    if (n == 0 || numOut == 0)
        return;

    bpm = jlimit (30.0, 300.0, bpm);
    const double beatInc = bpm / 60.0 / sr;
    const double S = jlimit (0.03 * sr, 2.5 * sr, (double) s.beatsPerStep / beatInc);

    if (beat >= 0.0)
    {
        if (std::abs (beat - beatPos) > 0.05)               // jumped: start counting from here
            lastStep = (int64) std::floor (beat / (double) s.beatsPerStep);

        beatPos = beat;
    }

    if (s.mode != lastMode)
    {
        clearLoops (0.4);
        lastMode = s.mode;
        duckUntil = 0;
        phraseStart = (double) w - 8.0 * S;
    }

    const float slow = (float) (1.0 - std::exp (-1.0 / (0.01 * sr))), duckC = (float) (1.0 - std::exp (-1.0 / (0.004 * sr)));
    const float lpC = (float) (1.0 - std::exp (-MathConstants<double>::twoPi * (double) jlimit (150.0f, 18000.0f, s.tone) / sr));
    const float dcR = (float) (1.0 - MathConstants<double>::twoPi * 15.0 / sr);
    const bool feeds = s.mode == modeHaze || s.mode == modeShuffle || s.mode == modeStutter;
    const float fb = feeds ? 0.82f * jmin (1.0f, s.repeats) : 0.0f;       // the others repeat by themselves

    for (int i = 0; i < n; ++i)
    {
        const float inL = numIn > 0 ? io.getSample (0, i) : 0.0f, inR = numIn > 1 ? io.getSample (1, i) : inL;
        const float a = 0.5f * std::abs (inL + inR);
        env = jmax (a, env * envRel);
        inPeak = jmax (inPeak, a);

        // ---- record (HOLD: nothing new gets in) ----
        gIn += slow * ((s.on ? 1.0f : 0.0f) - gIn);

        if (! s.hold)
        {
            buf[0][(size_t) (w & mask)] = inL * gIn + fb * fbL;
            buf[1][(size_t) (w & mask)] = inR * gIn + fb * fbR;
            ++w;
        }

        // ---- clock ----
        if (tickCount-- <= 0)
        {
            tickCount = tickSize - 1;
            tick (s, S);

            const double steps = beatPos / (double) s.beatsPerStep, ahead = steps + tickSize * beatInc / (double) s.beatsPerStep;
            const auto next = (int64) std::floor (ahead);

            if (next > lastStep || next < lastStep - 1)
            {
                lastStep = next;
                if (s.on || s.hold)
                    step (next, jmax (0, (int) (((double) next - steps) * S)), s, S);
            }
        }

        beatPos += beatInc;
        ++clock;

        // ---- grains ----
        float l = 0.0f, r = 0.0f;

        for (auto& g : grains)
        {
            if (! g.active)
                continue;

            if (g.wait > 0) { --g.wait; continue; }

            const int left = g.len - g.age;
            float e = 1.0f;
            if (g.age < g.fade)       e = (float) g.age / (float) g.fade;
            else if (left < g.fade)   e = (float) left / (float) g.fade;
            e = e * e * (3.0f - 2.0f * e);

            if (s.hold)         // the recording stopped under a grain that was following it
                e *= jlimit (0.0f, 1.0f, (float) (((double) w - 3.0 - g.pos) / 128.0));

            l += e * g.gl * read (0, g.pos);
            r += e * g.gr * read (1, g.pos);
            g.pos += g.rate;
            g.rate *= g.rateMul;

            if (++g.age >= g.len)
                g.active = false;
        }

        // ---- tone, DC, soft ceiling ----
        float wet[2] { l, r };

        for (int c = 0; c < 2; ++c)
        {
            lp[c][0] += lpC * (wet[c] - lp[c][0]);
            lp[c][1] += lpC * (lp[c][0] - lp[c][1]);
            const float hp = lp[c][1] - dcX[c] + dcR * dcY[c];
            dcX[c] = lp[c][1];
            dcY[c] = hp;
            const float m = std::abs (hp);
            wet[c] = m < 0.6f ? hp : std::copysign (0.6f + 0.4f * std::tanh ((m - 0.6f) / 0.4f), hp);
        }

        fbL = wet[0];
        fbR = wet[1];
        wetPeak = jmax (wetPeak, std::abs (wet[0]), std::abs (wet[1]));
        duck += duckC * (duckTarget - duck);
        dryS += slow * (s.dry - dryS);
        wetS += slow * (s.wet - wetS);
        const float d = dryS * (s.mode == modeInterrupt ? duck : 1.0f);

        if (numOut >= 2)
        {
            io.setSample (0, i, inL * d + wet[0] * wetS);
            io.setSample (1, i, inR * d + wet[1] * wetS);
        }
        else
        {
            io.setSample (0, i, 0.5f * (inL + inR) * d + 0.5f * (wet[0] + wet[1]) * wetS);
        }
    }

    if (const SpinLock::ScopedTryLockType sl (snapLock); sl.isLocked())
    {
        snap.count = 0;

        for (auto& g : grains)
            if (g.active && g.wait <= 0)
            {
                const int left = g.len - g.age;
                const float e = jlimit (0.0f, 1.0f, (float) jmin (g.age, left) / (float) jmax (1, g.fade));
                snap.grains[(size_t) snap.count++] = { (float) (((double) w - g.pos) / sr), (float) g.rate, e * 0.7f * (g.gl + g.gr), (g.gr - g.gl) / jmax (0.001f, g.gl + g.gr), g.id };
            }

        snap.wet = wetPeak;
        snap.in = inPeak;
        snap.onsets = noteCount;
        snap.beat = (float) std::fmod (beatPos, 4.0);
        wetPeak = inPeak = 0.0f;
    }
}

} // namespace aglaya
