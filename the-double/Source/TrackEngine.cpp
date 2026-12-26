#include "TrackEngine.h"

namespace dbl
{

static float toMidi (float freq, float tuning)     { return 69.0f + 12.0f * std::log2 (freq / tuning); }

void Engine::prepare (double sampleRate, int)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    decim = jmax (1, roundToInt (sr / 12000.0));
    fs = sr / decim;

    for (auto& f : lowpass)
        f.setCoefficients (IIRCoefficients::makeLowPass (sr, 2600.0, 0.7));

    highpass.setCoefficients (IIRCoefficients::makeHighPass (sr, 350.0f, 0.7));
    pickFilter.setCoefficients (IIRCoefficients::makeHighPass (sr, 3000.0, 0.7));

    hopSize   = jmax (1, roundToInt (0.002 * fs));
    minLag    = jmax (4, (int) (fs / 1500.0));
    maxLag    = (int) (fs / 50.0);
    minWindow = (int) (0.005 * fs);

    ringSize = maxLag * 5;
    ring.assign ((size_t) (2 * ringSize), 0.0f);
    nd.assign ((size_t) (maxLag + 2), 2.0f);

    envRel  = (float) std::exp (-1.0 / (0.012 * fs));
    pickRel = (float) std::exp (-1.0 / (0.004 * sr));

    reset();
}

void Engine::reset()
{
    for (auto& f : lowpass) f.reset();
    highpass.reset();
    pickFilter.reset();
    std::fill (ring.begin(), ring.end(), 0.0f);
    envHist.fill (0.0f);
    pickHist.fill (0.0f);
    writePos = decimCount = hopCount = histPos = 0;
    env = pickEnv = peakSinceOnset = 0.0f;
    sinceOnset = 1 << 20;
    pending = false;
    confirm = 0;
    note = -1;
    lastPitch = 0.0f;
    synthAmp = synthGate = synthLp = synthLp2 = 0.0f;
    lostHops = quietHops = hopsSinceNote = 0;
    dynEnv = 0.0f;
    releaseAll = sentNote >= 0;
}

//==============================================================================
// Normalised squared difference between the newest `window` samples and those `lag` earlier.
// 0 = perfectly periodic, about 1 = unrelated, 2 = opposite.
float Engine::differenceAt (int lag, int window) const
{
    const float* a = newest() - window;
    const float* b = a - lag;
    // eight running sums, so the compiler can use SIMD
    float diff[8] {}, energy[8] {};
    int i = 0;

    for (; i + 8 <= window; i += 8)
        for (int k = 0; k < 8; ++k)
        {
            const float x = a[i + k], y = b[i + k], d = x - y;
            diff[k] += d * d;
            energy[k] += x * x + y * y;
        }

    for (; i < window; ++i)
    {
        const float d = a[i] - b[i];
        diff[0] += d * d;
        energy[0] += a[i] * a[i] + b[i] * b[i];
    }

    float sumD = 0.0f, sumE = 1.0e-12f;
    for (int k = 0; k < 8; ++k) { sumD += diff[k]; sumE += energy[k]; }
    return sumD / sumE;
}

// Fractional lag: a parabola through the dip, measured at the largest multiple of the period
// that fits, which divides the interpolation error by that multiple.
float Engine::refine (int lag) const
{
    auto parabola = [this] (int l) -> float
    {
        const float a = nd[(size_t) (l - 1)], b = nd[(size_t) l], c = nd[(size_t) (l + 1)];
        const float den = a - 2.0f * b + c;
        return (float) l + (den > 1.0e-9f ? jlimit (-0.5f, 0.5f, 0.5f * (a - c) / den) : 0.0f);
    };

    float best = parabola (lag);

    for (int m = 2; m <= 6; ++m)
    {
        const int l0 = roundToInt (best * (float) m);

        if (l0 + 2 > maxLag)
            break;

        int l = l0;
        for (int k = l0 - 1; k <= l0 + 1; ++k)
            if (nd[(size_t) k] < nd[(size_t) l])
                l = k;

        if (nd[(size_t) (l - 1)] >= 1.9f || nd[(size_t) (l + 1)] >= 1.9f || nd[(size_t) l] > nd[(size_t) lag] + 0.05f)
            break;                              // not measured, or no longer the same note

        best = parabola (l) / (float) m;
    }

    return best;
}

// `available`: how many of the newest samples belong to the current note.
Engine::Estimate Engine::analyse (int available, float expectedLag, bool settled) const
{
    std::fill (nd.begin(), nd.end(), 2.0f);
    available = jmin (available, ringSize);
    int top = 0;

    for (int lag = minLag - 1; lag <= maxLag; ++lag)
    {
        const int window = jmin (jmax (minWindow, lag + lag / 4), available - lag);

        if (window < jmax (minWindow, lag))
            break;

        nd[(size_t) lag] = differenceAt (lag, window);
        top = lag;
    }

    Estimate e;

    if (top < minLag + 2)
        return e;

    // How deep a dip really is: high notes fall between two lags, so read the bottom of the
    // parabola through the three points around it. (Comparing raw values favours long multiples
    // of the period, which happen to land closer to a whole sample: octave-down errors.)
    auto isDip = [this] (int l) { return nd[(size_t) l] < nd[(size_t) (l - 1)] && nd[(size_t) l] <= nd[(size_t) (l + 1)]; };
    auto depth = [this] (int l)
    {
        const float a = nd[(size_t) (l - 1)], b = nd[(size_t) l], c = nd[(size_t) (l + 1)];
        const float den = a - 2.0f * b + c;
        return a >= 1.9f || c >= 1.9f || den < 1.0e-9f ? b : jmax (0.0f, b - (a - c) * (a - c) / (8.0f * den));
    };

    // the first clear dip is the period
    const float clear = 0.12f;
    int pick = -1, lowestLag = -1;
    float lowest = 2.0f;

    for (int lag = minLag; lag < top; ++lag)
        if (isDip (lag))
        {
            const float d = depth (lag);
            if (d < lowest) { lowest = d; lowestLag = lag; }
            if (pick < 0 && d < clear) pick = lag;
        }

    if (pick < 0)
        pick = lowestLag;

    if (pick < 0)
        return e;

    // A strong overtone can dip early. If a longer lag is far more periodic, that's the real note.
    if (const float d = depth (pick); lowestLag > pick && d > 0.03f && lowest < 0.25f * d)
        for (int lag = pick + 1; lag <= lowestLag; ++lag)
            if (isDip (lag) && depth (lag) < jmax (1.6f * lowest, 0.3f * d))
            {
                pick = lag;
                break;
            }

    // While a note rings, don't flip an octave (or a twelfth) as its overtones fade.
    if (expectedLag > 0.0f)
    {
        const float ratio = expectedLag / (float) pick;
        const float nearest = ratio >= 1.0f ? std::round (ratio) : 1.0f / std::round (1.0f / ratio);

        if (nearest != 1.0f && std::abs (ratio / nearest - 1.0f) < 0.04f)
        {
            const int l0 = roundToInt (expectedLag);

            for (int l = jmax (minLag, l0 - 1); l <= jmin (top - 1, l0 + 1); ++l)
                if (isDip (l))
                {
                    // Keep a longer period only if it really fits better: otherwise the note *is* the higher one.
                    // (Only in a note's first moments. Later on a low string fades into its overtones,
                    // and a real octave jump would come with an attack.)
                    const bool keep = ratio > 1.0f && ! settled ? depth (l) + 0.005f < 0.5f * (depth (pick) + 0.005f)
                                                                : depth (l) < 0.2f;
                    if (keep)
                        pick = l;
                    break;
                }
        }
    }

    e.diff = depth (pick);
    e.freq = (float) fs / refine (pick);
    e.valid = e.diff < 0.35f;
    e.early = available < roundToInt (3.2f * (float) pick);
    return e;
}

//==============================================================================
int Engine::velocityFor (float peak, const Settings& s) const
{
    const float db = Decibels::gainToDecibels (peak, -80.0f);
    const float played = jlimit (0.0f, 1.0f, (db - s.gateDb) / jmax (6.0f, -6.0f - s.gateDb));
    return jlimit (1, 127, roundToInt (100.0f + s.velSens * (20.0f + 107.0f * played - 100.0f)));
}

void Engine::sendBend (float semis, int pos, bool force, const Settings& s, MidiBuffer& out)
{
    bendForSynth = semis;
    const int v = jlimit (0, 16383, 8192 + roundToInt (semis / (float) jmax (1, s.bendRange) * 8192.0f));

    if (v == lastBend || (! force && std::abs (v - lastBend) < 12 && v != 8192))
        return;

    out.addEvent (MidiMessage::pitchWheel (sentChannel, v), pos);
    lastBend = v;
}

void Engine::noteOff (int pos, MidiBuffer& out)
{
    if (sentNote >= 0)
        out.addEvent (MidiMessage::noteOff (sentChannel, sentNote, (uint8) 0), pos);

    sentNote = note = -1;
    synthGate = 0.0f;
}

void Engine::noteOn (int newNote, float pitch, int pos, bool overlap, const Settings& s, MidiBuffer& out)
{
    const int previous = sentNote, previousChannel = sentChannel;
    const int toSend = newNote + s.transpose;

    if (! isPositiveAndBelow (toSend, 128))
    {
        noteOff (pos, out);
        return;
    }

    overlap = overlap && s.legato && previous >= 0 && previous != toSend;

    if (previous >= 0 && ! overlap)
        out.addEvent (MidiMessage::noteOff (previousChannel, previous, (uint8) 0), pos);

    if (s.channel != sentChannel)
        lastBend = -1;                          // a new channel hasn't heard our bend yet

    sentChannel = s.channel;
    const int vel = velocityFor (peakSinceOnset, s);

    // start on the fret's pitch; a note that's already bent starts bent
    bendSmooth = pitch - (float) newNote;
    if (s.pitchMode != pitchBend || std::abs (bendSmooth) < 0.3f)
        bendSmooth = 0.0f;

    sendBend (bendSmooth, pos, true, s, out);
    out.addEvent (MidiMessage::noteOn (sentChannel, toSend, (uint8) vel), pos);

    if (overlap)
        out.addEvent (MidiMessage::noteOff (previousChannel, previous, (uint8) 0), pos);

    note = newNote;
    sentNote = toSend;
    lastPitch = pitch;
    hopsSinceNote = 0;
    lostHops = quietHops = 0;
    pending = false;
    confirm = 0;

    synthTarget = (float) MidiMessage::getMidiNoteInHertz (toSend, s.tuning);
    if (! overlap) synthFreq = synthTarget;
    synthGate = (float) vel / 127.0f;
    uiVelocity = vel;
    ++uiNoteCount;
}

//==============================================================================
void Engine::hop (int pos, const Settings& s, MidiBuffer& out)
{
    histPos = (histPos + 1) % histLen;
    envHist[(size_t) histPos] = env;
    pickHist[(size_t) histPos] = pickEnv;
    ++hopsSinceNote;

    const float gate = Decibels::decibelsToGain (s.gateDb);
    const bool ringing = env > gate * 0.5f;            // 6 dB of hysteresis: notes start at the gate, end below it

    if (! s.active)
    {
        if (sentNote >= 0) noteOff (pos, out);
        pending = false;
        wasHeld = false;
        uiPitch = 0.0f;
        return;
    }

    if (s.hold)                                        // the note stays, the guitar is free
    {
        wasHeld = true;
        pending = false;
        uiPitch = 0.0f;
        return;
    }

    if (wasHeld)
    {
        wasHeld = false;
        noteOff (pos, out);
        sinceOnset = 1 << 20;
        lastPitch = 0.0f;
    }

    // ---- pick attack? the level jumps above everything in the last 30 ms, or the pick's click does ------
    float envBefore = 0.0f, pickBefore = 0.0f;
    for (int h = 3; h < 16; ++h)
    {
        envBefore  = jmax (envBefore, at (envHist, h));
        pickBefore = jmax (pickBefore, at (pickHist, h));
    }

    const float sens = jlimit (0.0f, 1.0f, s.pick);
    const bool louder = env > envBefore * jmap (sens, 2.2f, 1.15f);
    const bool click  = pickEnv > pickBefore * jmap (sens, 8.0f, 2.2f) && pickEnv > gate * 0.25f && env > envBefore * 0.7f;
    const int refractory = (int) (0.045 * fs);

    // Same note picked again at the same loudness: the level barely moves, but the wave no longer
    // lines up with itself one period ago.
    bool broken = false;

    if (sentNote >= 0 && ! pending && lastPitch > 0.0f && ringing && hopsSinceNote > 25)
    {
        const int lag = roundToInt (fs / (s.tuning * std::exp2 ((lastPitch - 69.0f) / 12.0f)));
        float d = 2.0f;

        for (int k = jmax (2, lag - 1); k <= jmin (maxLag, lag + 1); ++k)
            d = jmin (d, differenceAt (k, jmax (minWindow, k)));

        broken = steadyHops >= 8 && d > jmap (sens, 0.7f, 0.12f) && env > envBefore * 0.6f;

        // the pick touches the string for a few ms before letting go, so give the level time to come back
        if (d < 0.08f)                  { ++steadyHops; brokenHops = 0; }
        else if (++brokenHops > 6)      { steadyHops = 0; }
    }
    else
    {
        steadyHops = brokenHops = 0;
    }

    if (env > gate && (louder || click || broken) && (sinceOnset > refractory))
    {
        softAttack = ! (louder || click);              // could also be a hammer-on: decided once the pitch is known
        sinceOnset = (int) (0.004 * fs);               // the envelope needed a moment to notice
        pending = true;
        confirm = 0;
        peakSinceOnset = env;
    }

    peakSinceOnset = jmax (peakSinceOnset, env);

    // ---- silence ---------------------------------------------------------------------------
    if (! ringing)
    {
        if (++quietHops >= 4)
        {
            if (sentNote >= 0) noteOff (pos, out);
            pending = false;
            confirm = 0;
            lastPitch = 0.0f;
        }
        uiPitch = 0.0f;
        return;
    }

    quietHops = 0;

    // ---- pitch -------------------------------------------------------------------------------
    const int skip = (int) (0.003f * fs);               // the scrape of the pick itself
    const int available = pending || sinceOnset < 4 * maxLag ? sinceOnset - skip : 1 << 20;
    const float expected = (! pending && lastPitch > 0.0f)
                             ? (float) fs / (s.tuning * std::exp2 ((lastPitch - 69.0f) / 12.0f)) : 0.0f;
    const auto est = analyse (available, expected, hopsSinceNote > 75);

    const float strict = s.speed == speedFast ? 0.08f : s.speed == speedNormal ? 0.05f : 0.04f;
    const int   needed = s.speed == speedFast ? 1 : s.speed == speedNormal ? 2 : 5;
    const float pitch = est.valid ? toMidi (est.freq, s.tuning) : 0.0f;
    const bool  inRange = est.valid && pitch > (float) s.lowestNote - 0.6f && pitch < 91.0f;

    if (! inRange)
    {
        confirm = 0;

        // damped string, noise, a chord: let go of the old note
        if (++lostHops > (pending ? 45 : 30) && sentNote >= 0)
            noteOff (pos, out);

        if (lostHops > 60)
            pending = false;

        return;
    }

    uiPitch = pitch;

    if (pending || sentNote < 0)
    {
        // ---- a new note: a few analyses in a row must agree -----------------------------
        const bool agrees = confirm > 0 && std::abs (pitch - candidate) < 0.5f;
        candidate = pitch;
        confirm = est.diff < (est.early ? strict * 0.35f : strict) ? (agrees ? confirm + 1 : 1) : 0;

        // after an attack we're in a hurry; without one (volume swell) be sure
        // (a muted string clicks like a pick, but its level collapses right after)
        const bool collapsing = env < at (envHist, 4) * 0.62f;

        if (confirm >= (pending ? needed : needed + 6) && env > gate && ! collapsing)
            noteOn (roundToInt (pitch), pitch, pos, pending && softAttack && roundToInt (pitch) != note, s, out);
        else if (++lostHops > 60 && sentNote >= 0)
            noteOff (pos, out);

        return;
    }

    lostHops = 0;
    const float moved = std::abs (pitch - lastPitch);

    if (moved > 0.6f)
    {
        // ---- a jump: hammer-on, pull-off, slide over a fret, or our first guess was wrong ----
        const bool agrees = confirm > 0 && std::abs (pitch - candidate) < 0.35f;
        candidate = pitch;
        confirm = est.diff < (est.early ? strict * 0.35f : strict) ? (agrees ? confirm + 1 : 1) : 0;

        if (confirm >= needed + 1)
        {
            const bool correction = hopsSinceNote < 25;
            const int next = roundToInt (pitch);

            if (next != note)
                noteOn (next, pitch, pos, ! correction, s, out);
            else
                lastPitch = pitch;

            confirm = 0;
        }

        return;
    }

    confirm = 0;
    lastPitch = pitch;

    if (s.pitchMode == pitchNotes)
    {
        // chromatic: move to the next semitone only once it's clearly closer
        if (std::abs (pitch - (float) note) > 0.65f)
            noteOn (roundToInt (pitch), pitch, pos, true, s, out);

        return;
    }

    // ---- bends and vibrato ------------------------------------------------------------------
    float dev = pitch - (float) note;

    if (std::abs (dev) > (float) s.bendRange + 0.4f)   // further than the synth can bend
    {
        noteOn (roundToInt (pitch), pitch, pos, true, s, out);
        return;
    }

    // up to 10 cents off is tuning, not a bend; from 30 cents on follow exactly
    const float mag = std::abs (dev);
    dev = mag < 0.1f ? 0.0f : mag < 0.3f ? std::copysign ((mag - 0.1f) * 1.5f, dev) : dev;

    if (hopsSinceNote > 10)                            // the first 20 ms of a picked string are always sharp
    {
        bendSmooth += 0.35f * (dev - bendSmooth);
        if (std::abs (bendSmooth) < 0.004f) bendSmooth = 0.0f;
        sendBend (bendSmooth, pos, false, s, out);
    }
}

//==============================================================================
void Engine::flush (MidiBuffer& out)
{
    noteOff (0, out);
    releaseAll = false;
    pending = false;
    uiNote = -1;
    uiPitch = 0.0f;
}

void Engine::process (AudioBuffer<float>& io, int numIn, const Settings& s, MidiBuffer& out)
{
    const int n = io.getNumSamples();

    if (releaseAll)
    {
        const int held = sentNote;
        if (held >= 0) out.addEvent (MidiMessage::noteOff (sentChannel, held, (uint8) 0), 0);
        sentNote = -1;
        releaseAll = false;
        lastBend = -1;
    }

    if (n == 0)
        return;

    const float* l = numIn > 0 ? io.getReadPointer (0) : nullptr;
    const float* r = numIn > 1 ? io.getReadPointer (1) : l;
    const float wL = s.input == inRight ? 0.0f : s.input == inBoth ? 0.5f : 1.0f;
    const float wR = 1.0f - wL;
    const int numOut = io.getNumChannels();
    float peak = 0.0f;

    const float dDry = (s.dry - lastDry) / (float) n, dPrev = (s.preview - lastPreview) / (float) n;
    const float glide = (float) (1.0 - std::exp (-1.0 / (0.012 * sr)));
    const float attack = (float) (1.0 - std::exp (-1.0 / (0.002 * sr))), release = (float) (1.0 - std::exp (-1.0 / (0.05 * sr)));

    for (int i = 0; i < n; ++i)
    {
        const float x = l != nullptr ? wL * l[i] + wR * r[i] : 0.0f;
        peak = jmax (peak, std::abs (x));

        const float click = std::abs (pickFilter.processSingleSampleRaw (x));
        pickEnv = jmax (click, pickEnv * pickRel);

        const float y = lowpass[1].processSingleSampleRaw (lowpass[0].processSingleSampleRaw (highpass.processSingleSampleRaw (x)));

        if (++decimCount >= decim)
        {
            decimCount = 0;
            ring[(size_t) writePos] = ring[(size_t) (writePos + ringSize)] = y;
            writePos = (writePos + 1) % ringSize;
            env = jmax (std::abs (y), env * envRel);
            sinceOnset = jmin (sinceOnset + 1, 1 << 20);

            if (++hopCount >= hopSize)
            {
                hopCount = 0;
                hop (i, s, out);

                if (s.dynamics != dynOff && ! s.hold && sentNote >= 0 && ++dynCount >= 4)      // every 8 ms
                {
                    dynCount = 0;
                    dynEnv += 0.3f * (env - dynEnv);
                    const float db = Decibels::gainToDecibels (dynEnv, -80.0f);
                    const int v = jlimit (0, 127, roundToInt (127.0f * (db - s.gateDb) / jmax (6.0f, -9.0f - s.gateDb)));

                    if (v != lastDyn)
                    {
                        lastDyn = v;
                        if (s.dynamics == dynPressure)
                            out.addEvent (MidiMessage::channelPressureChange (sentChannel, v), i);
                        else
                            out.addEvent (MidiMessage::controllerEvent (sentChannel, s.dynamics == dynExpression ? 11 : s.dynamics == dynModWheel ? 1 : 74, v), i);
                    }
                }
            }
        }

        // ---- output: the guitar, plus a small test synth so you can hear the tracking without a plugin
        const float dry = lastDry + dDry * (float) i, prev = lastPreview + dPrev * (float) i;
        float synth = 0.0f;

        if (prev > 0.0001f || synthAmp > 0.0001f)
        {
            synthAmp += (synthGate > synthAmp ? attack : release) * (synthGate - synthAmp);
            synthFreq += glide * (synthTarget - synthFreq);
            const float inc = jlimit (0.0f, 0.45f, synthFreq * std::exp2 (bendForSynth / 12.0f) / (float) sr);
            synthPhase += inc;
            if (synthPhase >= 1.0f) synthPhase -= 1.0f;

            float saw = 2.0f * synthPhase - 1.0f;               // band-limited sawtooth (PolyBLEP)
            if (inc > 0.0f)
            {
                if (synthPhase < inc)               { const float t = synthPhase / inc; saw -= t + t - t * t - 1.0f; }
                else if (synthPhase > 1.0f - inc)   { const float t = (synthPhase - 1.0f) / inc; saw -= t * t + t + t + 1.0f; }
            }

            const float c = jlimit (0.0f, 0.9f, 6.0f * inc * (0.4f + synthAmp));
            synthLp  += c * (saw - synthLp);
            synthLp2 += c * (synthLp - synthLp2);
            synth = 0.35f * prev * synthAmp * synthLp2;
        }

        for (int ch = 0; ch < numOut; ++ch)
        {
            const float in = (numIn > 1 && ch < numIn) ? io.getSample (ch, i) : x;     // mono in feeds both sides
            io.setSample (ch, i, in * dry + synth);
        }
    }

    lastDry = s.dry;
    lastPreview = s.preview;
    uiLevel = jmax (uiLevel.load(), peak);
    uiNote = sentNote;
}

} // namespace dbl
