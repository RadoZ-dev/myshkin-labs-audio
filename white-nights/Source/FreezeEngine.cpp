#include "FreezeEngine.h"

namespace frz
{

static constexpr float twoPi = MathConstants<float>::twoPi;

// 4-term Blackman-Harris: the synthesis window. Its spectrum is (almost) all inside +-4 bins,
// and copies of it spaced a quarter window apart add up to a constant.
static constexpr float bhA[4] = { 0.35875f, 0.48829f, 0.14128f, 0.01168f };

static float sinc (float x)
{
    if (std::abs (x) < 1.0e-6f)
        return 1.0f;

    const float px = MathConstants<float>::pi * x;
    return std::sin (px) / px;
}

static float wrapPhase (float p)
{
    p = std::fmod (p, twoPi);
    return p < 0.0f ? p + twoPi : p;
}

//==============================================================================
void Engine::prepare (double sampleRate, int)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    order = sr > 60000.0 ? 13 : 12;                 // ~85 ms analysis window at any sample rate
    N = 1 << order;
    H = N / 4;
    half = N / 2;
    fft = std::make_unique<dsp::FFT> (order);

    hann.resize ((size_t) N);
    bh.resize ((size_t) N);

    for (int j = 0; j < N; ++j)
    {
        const float x = twoPi * (float) j / (float) N;
        hann[(size_t) j] = 0.5f - 0.5f * std::cos (x);
        bh[(size_t) j] = bhA[0] - bhA[1] * std::cos (x) + bhA[2] * std::cos (2 * x) - bhA[3] * std::cos (3 * x);
    }

    // spectrum of the zero-phase Blackman-Harris window, in bins
    kernelTable.resize ((size_t) (2 * kernelHalf * kernelRes + 2));

    for (size_t i = 0; i < kernelTable.size(); ++i)
    {
        const float x = (float) i / (float) kernelRes - (float) kernelHalf;
        float w = bhA[0] * sinc (x);

        for (int m = 1; m < 4; ++m)
            w += 0.5f * bhA[m] * (sinc (x - (float) m) + sinc (x + (float) m));

        kernelTable[i] = w * (float) N;
    }

    for (auto* v : { &work, &specL, &specR, &noiseL, &noiseR })
        v->assign ((size_t) (2 * N), 0.0f);

    for (auto* v : { &power, &smoothPow, &resAccum, &newR })
        v->assign ((size_t) (half + 1), 0.0f);

    prefix.assign ((size_t) (half + 2), 0.0);

    for (auto& v : voices)
    {
        v.r0.assign ((size_t) (half + 1), 0.0f);
        v.r1.assign ((size_t) (half + 1), 0.0f);
    }

    // how JUCE scales its inverse FFT: we want the true (1/N) inverse DFT
    std::fill (work.begin(), work.end(), 0.0f);
    work[0] = (float) N;
    fft->performRealOnlyInverseTransform (work.data());
    ifftScale = 1.0f / work[0];

    olaNorm = 1.0f / (4.0f * bhA[0]);

    // noise: analysis power |X|^2 = var * sum(hann^2); resynthesis then windows by bh and overlap-adds
    double hann2 = 0.0, bh2 = 0.0;
    for (int j = 0; j < N; ++j) { hann2 += hann[(size_t) j] * hann[(size_t) j]; bh2 += bh[(size_t) j] * bh[(size_t) j]; }
    const double varAfter = (hann2 / N) * (4.0 * bh2 / N) * olaNorm * olaNorm;
    residualGain = (float) (1.0 / std::sqrt (varAfter));

    int histLen = 1;
    while (histLen < (int) (2.5 * sr) + 2 * N) histLen <<= 1;
    hist.assign ((size_t) histLen, 0.0f);
    histMask = histLen - 1;

    olaL.assign ((size_t) (2 * N), 0.0f);
    olaR.assign ((size_t) (2 * N), 0.0f);
    olaMask = 2 * N - 1;

    auto coef = [this] (double seconds) { return (float) (1.0 - std::exp (-1.0 / (seconds * sr))); };
    fastAtt = coef (0.001); fastRel = coef (0.040);
    slowAtt = coef (0.150); slowRel = coef (0.300);

    reset();
}

void Engine::reset()
{
    for (auto& v : voices)
    {
        v.active = v.releasing = false;
        v.numPartials = 0;
    }

    for (auto& c : pending)
        c.used = false;

    std::fill (hist.begin(), hist.end(), 0.0f);
    std::fill (olaL.begin(), olaL.end(), 0.0f);
    std::fill (olaR.begin(), olaR.end(), 0.0f);
    now = 0;
    envFast = envSlow = 0.0f;
    lastOnset = -1000000;
    held = false;
}

void Engine::post (Command c)
{
    const SpinLock::ScopedLockType sl (postLock);
    const auto w = fifo.write (1);

    if (w.blockSize1 > 0)
        cmds[(size_t) w.startIndex1] = c;
}

void Engine::postFromAudioThread (Command c)
{
    if (numAudioCmds < (int) audioCmds.size())
        audioCmds[(size_t) numAudioCmds++] = c;
}

bool Engine::readSnapshot (Snapshot& out) const
{
    const SpinLock::ScopedTryLockType sl (snapLock);

    if (! sl.isLocked())
        return false;

    out.numPartials = snap.numPartials;
    std::copy (snap.partials.begin(), snap.partials.begin() + snap.numPartials, out.partials.begin());
    out.residual = snap.residual;
    out.sampleRate = snap.sampleRate;
    return true;
}

//==============================================================================
void Engine::handle (Command c, const Settings& s)
{
    switch (c)
    {
        case cmdFreeze:
            if (s.mode == modeAuto)
            {
                const bool on = ! autoEngaged.load();
                autoEngaged = on;

                if (! on)
                    releaseAll();
            }
            else if (s.mode == modeLatch)
            {
                bool anyHeld = false;

                for (auto& v : voices)
                    anyHeld |= v.active && ! v.releasing;

                if (s.latchTap == tapRelease && anyHeld)
                    releaseAll();
                else
                    scheduleCapture (now, s);
            }
            else
            {
                held = true;
                scheduleCapture (now, s);
            }
            break;

        case cmdHoldOn:
            if (s.mode == modeMomentary)
            {
                held = true;
                scheduleCapture (now, s);
            }
            else
            {
                handle (cmdFreeze, s);
            }
            break;

        case cmdHoldOff:
            if (s.mode == modeMomentary)
            {
                held = false;
                releaseAll();
            }
            break;

        case cmdRelease:
            if (s.mode == modeAuto)
                autoEngaged = false;

            held = false;
            releaseAll();
            break;

        default:
            break;
    }
}

void Engine::scheduleCapture (int64 startAt, const Settings& s)
{
    const int64 end = startAt + (int64) (jlimit (10.0f, 500.0f, s.captureMs) * 0.001 * sr);

    Capture* slot = nullptr;

    for (auto& c : pending)
        if (! c.used) { slot = &c; break; }

    if (slot == nullptr)                          // full: replace the oldest request
    {
        slot = &pending[0];
        for (auto& c : pending)
            if (c.end < slot->end) slot = &c;
    }

    slot->end = end;
    slot->used = true;
}

void Engine::releaseAll()
{
    for (auto& c : pending)
        c.used = false;

    for (auto& v : voices)
        if (v.active)
            v.releasing = true;
}

void Engine::runDueCaptures (const Settings& s)
{
    for (auto& c : pending)
    {
        if (! c.used || c.end > now)
            continue;

        c.used = false;

        if (analyse (c.end))
            applyCapture (s);
    }
}

void Engine::boxSmooth (const std::vector<float>& src, std::vector<float>& dst, int radius)
{
    prefix[0] = 0.0;
    for (int k = 0; k <= half; ++k)
        prefix[(size_t) k + 1] = prefix[(size_t) k] + src[(size_t) k];

    for (int k = 0; k <= half; ++k)
    {
        const int lo = jmax (0, k - radius), hi = jmin (half, k + radius);
        dst[(size_t) k] = (float) ((prefix[(size_t) hi + 1] - prefix[(size_t) lo]) / (hi - lo + 1));
    }
}

//==============================================================================
// Find the partials and the noise floor of the audio just before `end`.
bool Engine::analyse (int64 end)
{
    std::fill (power.begin(), power.end(), 0.0f);
    constexpr int frames = 3;

    for (int f = 0; f < frames; ++f)
    {
        const int64 start = end - (int64) (f * H / 2) - N;
        std::fill (work.begin(), work.end(), 0.0f);

        for (int j = 0; j < N; ++j)
            work[(size_t) j] = hist[(size_t) ((start + j) & histMask)] * hann[(size_t) j];

        fft->performRealOnlyForwardTransform (work.data(), true);

        for (int k = 0; k <= half; ++k)
        {
            const float re = work[(size_t) (2 * k)], im = work[(size_t) (2 * k + 1)];
            power[(size_t) k] += (re * re + im * im) / (float) frames;
        }
    }

    float maxPow = 0.0f;
    for (int k = 2; k < half; ++k)
        maxPow = jmax (maxPow, power[(size_t) k]);

    const float maxAmp = 4.0f * std::sqrt (maxPow) / (float) N;

    if (maxAmp < 2.0e-4f)                         // silence (below about -74 dBFS): nothing to freeze
        return false;

    // local mean power (for "is this a real peak?")
    boxSmooth (power, smoothPow, 8);

    // ---- partials: prominent local maxima, strongest first ----
    const float floorPow = maxPow * 1.0e-6f;      // 60 dB below the strongest
    const float binHz = (float) sr / (float) N;
    const int kMin = jmax (3, (int) (30.0f / binHz)), kMax = jmin (half - 6, (int) (18000.0f / binHz));

    struct Peak { int k; float p; };
    std::array<Peak, 512> peaks;
    int numPeaks = 0;

    for (int k = kMin; k <= kMax && numPeaks < (int) peaks.size(); ++k)
    {
        const float p = power[(size_t) k];

        if (p > floorPow && p > power[(size_t) (k - 1)] && p >= power[(size_t) (k + 1)]
             && p >= power[(size_t) (k - 2)] && p >= power[(size_t) (k + 2)]
             && p > 2.0f * smoothPow[(size_t) k]
             && p > 8.0f * jmax (jmin (power[(size_t) (k - 2)], power[(size_t) (k - 3)], power[(size_t) (k - 4)]),
                                 jmin (power[(size_t) (k + 2)], power[(size_t) (k + 3)], power[(size_t) (k + 4)])))
            peaks[(size_t) numPeaks++] = { k, p };
    }

    std::sort (peaks.begin(), peaks.begin() + numPeaks, [] (const Peak& a, const Peak& b) { return a.p > b.p; });
    newCount = jmin (numPeaks, maxPartials);

    for (int i = 0; i < newCount; ++i)
    {
        const int k = peaks[(size_t) i].k;
        const float a = 0.5f * std::log (power[(size_t) (k - 1)] + 1.0e-20f);   // log magnitude
        const float b = 0.5f * std::log (power[(size_t) k] + 1.0e-20f);
        const float c = 0.5f * std::log (power[(size_t) (k + 1)] + 1.0e-20f);
        const float den = a - 2.0f * b + c;
        const float d = std::abs (den) > 1.0e-9f ? jlimit (-0.5f, 0.5f, 0.5f * (a - c) / den) : 0.0f;
        const float peakLog = b - 0.25f * (a - c) * d;

        newF[(size_t) i] = ((float) k + d) * binHz;
        newA[(size_t) i] = 4.0f * std::exp (peakLog) / (float) N;
    }

    // ---- residual: the spectrum with the partials cut out, smoothed ----
    for (int k = 0; k <= half; ++k)
        resAccum[(size_t) k] = power[(size_t) k];

    for (int i = 0; i < newCount; ++i)
    {
        const int k = peaks[(size_t) i].k;
        const float fill = jmin (power[(size_t) jmax (0, k - 5)], power[(size_t) jmin (half, k + 5)]);

        for (int j = jmax (0, k - 4); j <= jmin (half, k + 4); ++j)
            resAccum[(size_t) j] = fill;
    }

    boxSmooth (resAccum, newR, 6);

    for (auto& x : newR)
        x = std::sqrt (jmax (0.0f, x));

    newR[0] = newR[1] = 0.0f;
    return true;
}

void Engine::applyCapture (const Settings& s)
{
    Voice* current = nullptr;
    int activeCount = 0;

    for (auto& v : voices)
        if (v.active && ! v.releasing)
        {
            ++activeCount;
            if (current == nullptr || v.born > current->born)
                current = &v;
        }

    if (s.layers <= 1 && current != nullptr && s.gliss > 0.005f)
    {
        glideVoice (*current, s);

        for (auto& v : voices)                    // only one layer: nothing else stays
            if (&v != current && v.active)
                v.releasing = true;
    }
    else
    {
        newVoice (s);
    }
}

void Engine::newVoice (const Settings& s)
{
    Voice* slot = nullptr;

    for (auto& v : voices)
        if (! v.active) { slot = &v; break; }

    if (slot == nullptr)                          // steal the quietest fading voice, else the oldest
        for (auto& v : voices)
            if (v.releasing && (slot == nullptr || v.gain < slot->gain))
                slot = &v;

    if (slot == nullptr)
        for (auto& v : voices)
            if (slot == nullptr || v.born < slot->born)
                slot = &v;

    auto& v = *slot;
    v.active = true;
    v.releasing = false;
    v.gain = 0.0f;
    v.level = 1.0f;
    v.glide = 1.0f;
    v.glideStep = 0.0f;
    v.colour = colourCounter++ % 4;
    v.born = now;
    v.numPartials = newCount;

    for (int i = 0; i < newCount; ++i)
    {
        auto& p = v.p[(size_t) i];
        p.f0 = p.f1 = newF[(size_t) i];
        p.a0 = p.a1 = newA[(size_t) i];
        p.pan = rng.nextFloat() * 2.0f - 1.0f;
        p.phase = rng.nextFloat() * twoPi;
        p.phaseDown = rng.nextFloat() * twoPi;
        p.phaseUp = rng.nextFloat() * twoPi;
        p.driftPhase = rng.nextFloat() * twoPi;
        p.driftRate = 0.08f + 0.45f * rng.nextFloat();
    }

    std::copy (newR.begin(), newR.end(), v.r0.begin());
    std::copy (newR.begin(), newR.end(), v.r1.begin());

    // too many layers: the oldest one fades out
    for (;;)
    {
        int count = 0;
        Voice* oldest = nullptr;

        for (auto& o : voices)
            if (o.active && ! o.releasing)
            {
                ++count;
                if (&o != &v && (oldest == nullptr || o.born < oldest->born))
                    oldest = &o;
            }

        if (count <= jlimit (1, maxLayers, s.layers) || oldest == nullptr)
            break;

        oldest->releasing = true;
    }
}

// True gliss: every partial of the current freeze slides to a partial of the new one.
void Engine::glideVoice (Voice& v, const Settings& s)
{
    const float g = smooth (v.glide);

    // where everything is right now
    int nOld = 0;
    for (int i = 0; i < v.numPartials; ++i)
    {
        auto p = v.p[(size_t) i];
        const float a = p.a0 + (p.a1 - p.a0) * g;

        if (a < 1.0e-6f)
            continue;

        p.f0 = p.f0 * std::pow (p.f1 / p.f0, g);
        p.a0 = a;
        tmp[(size_t) nOld++] = p;
    }

    for (int k = 0; k <= half; ++k)
        v.r0[(size_t) k] = v.r0[(size_t) k] + (v.r1[(size_t) k] - v.r0[(size_t) k]) * g;

    std::copy (newR.begin(), newR.end(), v.r1.begin());

    // keep the strongest old partials
    std::sort (tmp.begin(), tmp.begin() + nOld, [] (const Partial& a, const Partial& b) { return a.a0 > b.a0; });
    nOld = jmin (nOld, maxPartials);

    // pair the K strongest of each, in pitch order (harmonic n slides to harmonic n)
    const int K = jmin (nOld, newCount);
    std::sort (tmp.begin(), tmp.begin() + K, [] (const Partial& a, const Partial& b) { return a.f0 < b.f0; });

    std::array<int, maxPartials> order {};
    for (int i = 0; i < K; ++i) order[(size_t) i] = i;
    std::sort (order.begin(), order.begin() + K, [this] (int a, int b) { return newF[(size_t) a] < newF[(size_t) b]; });

    int n = 0;

    for (int i = 0; i < K; ++i)
    {
        auto p = tmp[(size_t) i];
        p.f1 = newF[(size_t) order[(size_t) i]];
        p.a1 = newA[(size_t) order[(size_t) i]];
        v.p[(size_t) n++] = p;
    }

    for (int i = K; i < nOld; ++i)                // old partials with no partner fade out
    {
        auto p = tmp[(size_t) i];
        p.f1 = p.f0;
        p.a1 = 0.0f;
        v.p[(size_t) n++] = p;
    }

    for (int i = K; i < newCount; ++i)            // new partials with no partner fade in
    {
        Partial p;
        p.f0 = p.f1 = newF[(size_t) i];
        p.a0 = 0.0f;
        p.a1 = newA[(size_t) i];
        p.pan = rng.nextFloat() * 2.0f - 1.0f;
        p.phase = rng.nextFloat() * twoPi;
        p.phaseDown = rng.nextFloat() * twoPi;
        p.phaseUp = rng.nextFloat() * twoPi;
        p.driftPhase = rng.nextFloat() * twoPi;
        p.driftRate = 0.08f + 0.45f * rng.nextFloat();
        v.p[(size_t) n++] = p;
    }

    v.numPartials = n;
    v.glide = 0.0f;
    v.glideStep = (float) H / (float) (jmax (0.005f, s.gliss) * sr);
    v.level = 1.0f;
}

void Engine::compact (Voice& v)
{
    int n = 0;

    for (int i = 0; i < v.numPartials; ++i)
    {
        auto p = v.p[(size_t) i];

        if (p.a1 < 1.0e-7f)
            continue;

        p.f0 = p.f1;
        p.a0 = p.a1;
        v.p[(size_t) n++] = p;
    }

    v.numPartials = n;
    std::copy (v.r1.begin(), v.r1.end(), v.r0.begin());
}

//==============================================================================
float Engine::kernel (float x) const
{
    const float pos = (x + (float) kernelHalf) * (float) kernelRes;
    const int i = (int) pos;

    if (i < 0 || i + 1 >= (int) kernelTable.size())
        return 0.0f;

    const float t = pos - (float) i;
    return kernelTable[(size_t) i] + t * (kernelTable[(size_t) i + 1] - kernelTable[(size_t) i]);
}

float Engine::toneGain (float f, float tone) const
{
    if (std::abs (tone) < 0.001f)
        return 1.0f;

    return jlimit (0.03f, 6.0f, std::pow (jmax (20.0f, f) / 800.0f, tone));     // +-6 dB per octave around 800 Hz
}

// Add a windowed sinusoid to the frame spectra: its spectrum is the window kernel centred on its frequency.
void Engine::addPartial (float freq, float amp, float phase, float gl, float gr)
{
    const float b = freq * (float) N / (float) sr;

    if (b < 4.5f || b > (float) half - 5.0f || amp < 1.0e-8f)
        return;

    const float c = 0.5f * amp * std::cos (phase), s = 0.5f * amp * std::sin (phase);
    const int k0 = (int) std::ceil (b - 4.0f), k1 = (int) std::floor (b + 4.0f);

    for (int k = k0; k <= k1; ++k)
    {
        const float w = kernel ((float) k - b);
        specL[(size_t) (2 * k)]     += gl * w * c;
        specL[(size_t) (2 * k + 1)] += gl * w * s;
        specR[(size_t) (2 * k)]     += gr * w * c;
        specR[(size_t) (2 * k + 1)] += gr * w * s;
    }
}

void Engine::synthesiseFrame (const Settings& s)
{
    const float dt = (float) H / (float) sr;
    pitchSmoothed += (s.pitch - pitchSmoothed) * jmin (1.0f, dt / 0.04f);
    const float ratio = std::exp2 (pitchSmoothed / 12.0f);
    const float decayMul = s.decay >= 59.9f ? 1.0f : std::pow (0.001f, dt / jmax (0.1f, s.decay));
    const float fadeStep = dt / jmax (0.005f, s.speed);
    const float phaseK = twoPi * (float) H / (float) sr;
    const float driftDepth = s.drift * 15.0f / 1200.0f;   // up to +-15 cents
    const float binHz = (float) sr / (float) N;

    std::fill (specL.begin(), specL.end(), 0.0f);
    std::fill (specR.begin(), specR.end(), 0.0f);
    std::fill (resAccum.begin(), resAccum.end(), 0.0f);

    bool anyVoice = false, anyResidual = false;
    int active = 0;

    const SpinLock::ScopedTryLockType snapWrite (snapLock);
    const bool writeSnap = snapWrite.isLocked();
    int numView = 0;

    for (auto& v : voices)
    {
        if (! v.active)
            continue;

        v.gain = v.releasing ? v.gain - fadeStep : jmin (1.0f, v.gain + fadeStep);

        if (v.releasing && v.gain <= 0.0f)
        {
            v.active = false;
            continue;
        }

        v.level *= decayMul;

        if (v.level < 1.0e-3f)                    // decayed to -60 dB
        {
            v.active = false;
            continue;
        }

        if (! v.releasing)
            ++active;

        if (v.glide < 1.0f)
        {
            v.glide = jmin (1.0f, v.glide + v.glideStep);

            if (v.glide >= 1.0f)
                compact (v);
        }

        anyVoice = true;
        const float g = smooth (v.glide);
        const float vg = smooth (jlimit (0.0f, 1.0f, v.gain)) * v.level;

        for (int i = 0; i < v.numPartials; ++i)
        {
            auto& p = v.p[(size_t) i];
            const float f = (p.f0 == p.f1 ? p.f0 : p.f0 * std::pow (p.f1 / p.f0, g));
            const float a = (p.a0 + (p.a1 - p.a0) * g) * vg;

            p.driftPhase = wrapPhase (p.driftPhase + twoPi * p.driftRate * dt);
            const float fb = f * ratio * std::exp2 (driftDepth * std::sin (p.driftPhase));

            const float theta = (p.pan * s.width + 1.0f) * MathConstants<float>::pi * 0.25f;
            const float gl = std::cos (theta) * MathConstants<float>::sqrt2, gr = std::sin (theta) * MathConstants<float>::sqrt2;

            if (a > 1.0e-8f)
            {
                const float amp = a * toneGain (fb, s.tone);
                addPartial (fb, amp, p.phase, gl, gr);

                if (s.octDown > 0.001f)
                    addPartial (fb * 0.5f, a * s.octDown * toneGain (fb * 0.5f, s.tone), p.phaseDown, gl, gr);

                if (s.octUp > 0.001f)
                    addPartial (fb * 2.0f, a * s.octUp * toneGain (fb * 2.0f, s.tone), p.phaseUp, gr, gl);

                if (writeSnap && numView + 3 <= (int) snap.partials.size())
                {
                    snap.partials[(size_t) numView++] = { fb, amp, v.colour };
                    if (s.octDown > 0.001f) snap.partials[(size_t) numView++] = { fb * 0.5f, a * s.octDown * toneGain (fb * 0.5f, s.tone), v.colour };
                    if (s.octUp > 0.001f)   snap.partials[(size_t) numView++] = { fb * 2.0f, a * s.octUp * toneGain (fb * 2.0f, s.tone), v.colour };
                }
            }

            // phases run on even while silent, so nothing jumps when they come back
            p.phase     = wrapPhase (p.phase + phaseK * fb);
            p.phaseDown = wrapPhase (p.phaseDown + phaseK * fb * 0.5f);
            p.phaseUp   = wrapPhase (p.phaseUp + phaseK * fb * 2.0f);
        }

        if (s.texture > 0.001f)
        {
            const float rg = vg * s.texture;

            for (int k = 1; k <= half; ++k)
            {
                const float src = (float) k / ratio;
                const int i0 = (int) src;

                if (i0 + 1 > half)
                    break;

                const float t = src - (float) i0;
                const float m0 = v.r0[(size_t) i0] + t * (v.r0[(size_t) i0 + 1] - v.r0[(size_t) i0]);
                const float m1 = v.r1[(size_t) i0] + t * (v.r1[(size_t) i0 + 1] - v.r1[(size_t) i0]);
                const float m = (m0 + (m1 - m0) * g) * rg * toneGain ((float) k * binHz, s.tone);
                resAccum[(size_t) k] += m * m;
            }

            anyResidual = true;
        }
    }

    layersActive = active;

    const int64 T = now;      // this frame covers [T, T + N)

    if (anyVoice)
    {
        const float scale = ifftScale * olaNorm;

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& spec = ch == 0 ? specL : specR;
            auto& ola  = ch == 0 ? olaL : olaR;
            fft->performRealOnlyInverseTransform (spec.data());

            for (int j = 0; j < N; ++j)
                ola[(size_t) ((T + j) & olaMask)] += spec[(size_t) ((j + half) & (N - 1))] * scale;
        }
    }

    if (anyResidual)
    {
        std::fill (noiseL.begin(), noiseL.end(), 0.0f);
        std::fill (noiseR.begin(), noiseR.end(), 0.0f);

        for (int k = 1; k < half; ++k)
        {
            const float m = std::sqrt (resAccum[(size_t) k]);

            if (m <= 0.0f)
                continue;

            const float th = rng.nextFloat() * twoPi;
            const float thR = th + s.width * MathConstants<float>::pi * (rng.nextFloat() * 2.0f - 1.0f);
            noiseL[(size_t) (2 * k)] = m * std::cos (th);
            noiseL[(size_t) (2 * k + 1)] = m * std::sin (th);
            noiseR[(size_t) (2 * k)] = m * std::cos (thR);
            noiseR[(size_t) (2 * k + 1)] = m * std::sin (thR);
        }

        const float scale = ifftScale * olaNorm * residualGain;

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& spec = ch == 0 ? noiseL : noiseR;
            auto& ola  = ch == 0 ? olaL : olaR;
            fft->performRealOnlyInverseTransform (spec.data());

            for (int j = 0; j < N; ++j)
                ola[(size_t) ((T + j) & olaMask)] += spec[(size_t) ((j + half) & (N - 1))] * bh[(size_t) j] * scale;
        }
    }

    if (writeSnap)
    {
        snap.numPartials = numView;
        snap.sampleRate = sr;

        // residual as an amplitude per bin, on the same scale as the partials
        const float toAmp = 4.0f / (float) N * residualGain * 0.25f;

        for (int i = 0; i < (int) snap.residual.size(); ++i)
        {
            const int k = jlimit (1, half, (int) (residualFreq (i) / binHz));
            snap.residual[(size_t) i] = std::sqrt (resAccum[(size_t) k]) * toAmp;
        }
    }
}

//==============================================================================
void Engine::process (AudioBuffer<float>& io, int numIn, const Settings& s)
{
    if (s.mode != lastMode)
    {
        if (lastMode >= 0)
            releaseAll();

        autoEngaged = s.mode == modeAuto;
        held = false;
        lastMode = s.mode;
    }

    {
        const auto r = fifo.read (fifo.getNumReady());
        for (int i = 0; i < r.blockSize1; ++i) handle (cmds[(size_t) (r.startIndex1 + i)], s);
        for (int i = 0; i < r.blockSize2; ++i) handle (cmds[(size_t) (r.startIndex2 + i)], s);
    }

    for (int i = 0; i < numAudioCmds; ++i)
        handle (audioCmds[(size_t) i], s);

    numAudioCmds = 0;

    const int n = io.getNumSamples();
    const int numOut = io.getNumChannels();
    const float* inL = numIn > 0 ? io.getReadPointer (0) : nullptr;
    const float* inR = numIn > 1 ? io.getReadPointer (1) : inL;
    float* outL = numOut > 0 ? io.getWritePointer (0) : nullptr;
    float* outR = numOut > 1 ? io.getWritePointer (1) : nullptr;

    const bool autoOn = s.mode == modeAuto && autoEngaged.load();
    const float thr = Decibels::decibelsToGain (s.autoDb);
    const int64 refractory = (int64) (0.18 * sr), skipAttack = (int64) (0.035 * sr);
    float peakIn = 0.0f, peakWet = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float l = inL != nullptr ? inL[i] : 0.0f;
        const float r = inR != nullptr ? inR[i] : 0.0f;
        const float mono = 0.5f * (l + r);
        hist[(size_t) (now & histMask)] = mono;

        const float a = std::abs (mono);
        envFast += (a > envFast ? fastAtt : fastRel) * (a - envFast);
        envSlow += (a > envSlow ? slowAtt : slowRel) * (a - envSlow);

        if (autoOn && envFast > thr && envFast > 2.2f * envSlow && now - lastOnset > refractory)
        {
            lastOnset = now;
            scheduleCapture (now + skipAttack, s);      // a moment after the pick attack
        }

        const int o = (int) (now & olaMask);
        const float wl = olaL[(size_t) o], wr = olaR[(size_t) o];
        olaL[(size_t) o] = olaR[(size_t) o] = 0.0f;

        if (outR != nullptr)
        {
            outL[i] = s.dry * l + s.wet * wl;
            outR[i] = s.dry * r + s.wet * wr;
        }
        else if (outL != nullptr)
        {
            outL[i] = s.dry * l + s.wet * 0.5f * (wl + wr);
        }

        peakIn = jmax (peakIn, a);
        peakWet = jmax (peakWet, std::abs (wl), std::abs (wr));

        ++now;

        if ((now & (H - 1)) == 0)
        {
            runDueCaptures (s);
            synthesiseFrame (s);
        }
    }

    bool anyPending = false, anyFrozen = false;
    for (auto& c : pending) anyPending |= c.used;
    for (auto& v : voices)  anyFrozen |= v.active && ! v.releasing;

    capturing = anyPending;
    frozen = anyFrozen;
    inputLevel = jmax (inputLevel.load(), peakIn);
    wetLevel = jmax (wetLevel.load(), peakWet * s.wet);
}

} // namespace frz
