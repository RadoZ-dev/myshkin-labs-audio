#include "LooperEngine.h"

namespace looper
{

String stateName (State s)
{
    switch (s)
    {
        case State::empty:       return "EMPTY";
        case State::armed:       return "ARMED";
        case State::recording:   return "REC";
        case State::finishing:   return "REC";
        case State::playing:     return "PLAY";
        case State::overdubbing: return "DUB";
        case State::stopped:     return "STOP";
        case State::waiting:     return "WAIT";
        default:                 return {};
    }
}

static int64 floorDiv (int64 a, int64 b)
{
    const int64 q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

static bool hasLoop (State s)
{
    return s == State::playing || s == State::overdubbing || s == State::stopped || s == State::waiting;
}

Engine::Engine() {}

//==============================================================================
void Engine::prepare (double sampleRate, int maxBlockSize)
{
    const bool realloc = capacity == 0 || std::abs (sampleRate - sr) > 0.5;
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    seamFade = jmax (16, (int) (0.002 * sr));

    const int block = jmax (64, maxBlockSize);
    scratchIn.setSize (2, block);
    scratchSide.setSize (2, block);
    scratchOut.setSize (2, block);

    if (realloc)
    {
        capacity = (int) (maxLoopSeconds * sr);

        for (auto& t : tracks)
        {
            t.buf.setSize (2, capacity);
            t.undo.setSize (2, capacity);
            t.buf.clear();
            t.undo.clear();
        }

        reset();
    }
}

void Engine::reset()
{
    for (int k = 0; k < numTracks; ++k)
        clearTrack (k);

    masterTrack = -1;
    masterLen = 0;
    gridValid = false;
    loopBpm = 0.0;
    chainIndex = -1;
}

void Engine::post (int track, Command c)
{
    const SpinLock::ScopedLockType sl (postLock);
    const auto w = fifo.write (1);

    if (w.blockSize1 > 0)
        cmds[(size_t) w.startIndex1] = { track, c };
}

void Engine::postFromAudioThread (int track, Command c)
{
    if (numAudioCmds < (int) audioCmds.size())
        audioCmds[(size_t) numAudioCmds++] = { track, c };
}

//==============================================================================
void Engine::requestSnapshot()
{
    const int phase = snapPhase.load();

    if (phase == snapRequested || phase == snapCopying)     // one that was given up on: it goes on when there's audio
        return;

    for (int k = 0; k < numTracks; ++k)
    {
        auto& l = snap.loops[(size_t) k];
        l.length = l.copied = 0;
        l.audio.setSize (2, hasLoop ((State) status[(size_t) k].state.load()) ? capacity : 0);
    }

    snapPhase.store (snapRequested, std::memory_order_release);
}

void Engine::releaseSnapshot()
{
    if (! snapshotReady())
        return;

    for (auto& l : snap.loops)
        l.audio.setSize (2, 0);

    snapPhase = snapIdle;
}

void Engine::cancelSnapshot()
{
    int expected = snapRequested;
    snapPhase.compare_exchange_strong (expected, snapIdle);
}

void Engine::beginSnapshotOf (int k, const Settings& s)
{
    const auto& tr = tracks[(size_t) k];
    auto& l = snap.loops[(size_t) k];

    l.version = tr.version;
    l.copied = 0;
    l.length = hasLoop (tr.state) && tr.length <= l.audio.getNumSamples() ? tr.length : 0;
    l.reverse = s.track[(size_t) k].reverse;
}

void Engine::continueSnapshot (const Settings& s, int blockSize)
{
    if (snapPhase.load (std::memory_order_acquire) < snapCopying)
    {
        int expected = snapRequested;

        if (! snapPhase.compare_exchange_strong (expected, snapCopying))
            return;

        for (int k = 0; k < numTracks; ++k)
            beginSnapshotOf (k, s);
    }

    if (snapPhase.load() != snapCopying)
        return;

    // three full loops take well under a second, at a few percent of the time a block has
    int budget = jlimit (16384, 65536, blockSize * 512);
    bool complete = true;

    for (int k = 0; k < numTracks; ++k)
    {
        const auto& tr = tracks[(size_t) k];
        auto& l = snap.loops[(size_t) k];

        if (l.version != tr.version)
            beginSnapshotOf (k, s);         // the loop was replaced while we were copying it

        const int n = jmin (budget, l.length - l.copied);

        if (n > 0)
        {
            for (int ch = 0; ch < 2; ++ch)
                l.audio.copyFrom (ch, l.copied, tr.buf, ch, l.copied, n);

            l.copied += n;
            budget -= n;
        }

        complete = complete && l.copied >= l.length;
    }

    if (! complete)
        return;

    // Where each file begins, as with ALL START: the longest loop from its top, the others in their place.
    // Loops that have no place among the others (no sync, one-shots, one at a time) begin at their own top.
    int lead = -1;

    if (s.sync && s.playMode == modeParallel)
        for (int k = 0; k < numTracks; ++k)
            if (snap.loops[(size_t) k].length > 0 && ! s.track[(size_t) k].oneShot
                 && (lead < 0 || snap.loops[(size_t) k].length > snap.loops[(size_t) lead].length))
                lead = k;

    const int64 ref = lead >= 0 ? downbeat (lead, s) : 0;

    for (int k = 0; k < numTracks; ++k)
    {
        auto& l = snap.loops[(size_t) k];
        const int64 rel = ref - tracks[(size_t) k].origin;
        l.start = lead >= 0 && l.length > 0 && ! s.track[(size_t) k].oneShot
                    ? (int) (rel - floorDiv (rel, l.length) * l.length) : 0;
    }

    snap.bpm = hostBpm > 0.0 ? hostBpm : loopBpm;
    snap.sampleRate = sr;
    snap.seamFade = seamFade;
    snapPhase.store (snapReady, std::memory_order_release);
}

//==============================================================================
double Engine::barSamples (const Settings&) const
{
    const double b = hostBpm > 0.0 ? hostBpm : loopBpm;
    return b > 0.0 ? 4.0 * 60.0 / b * sr : 0.0;
}

bool Engine::anyRunning() const
{
    for (auto& t : tracks)
        if (t.state == State::playing || t.state == State::overdubbing
             || t.state == State::recording || t.state == State::finishing)
            return true;

    return false;
}

int Engine::nextNonEmpty (int after) const
{
    for (int i = 1; i <= numTracks; ++i)
    {
        const int k = ((after < 0 ? -1 : after) + i + numTracks) % numTracks;

        if (hasLoop (tracks[(size_t) k].state))
            return k;
    }

    return -1;
}

// Samples between two grid lines: a bar, or the first loop if that's shorter. 0 = no grid.
double Engine::gridUnit (const Settings& s) const
{
    const double unit = barSamples (s);

    if (hostBpm <= 0.0 && masterLen > 0)        // a first loop shorter than a bar: it is the grid
        return unit > 0.0 ? jmin (unit, (double) masterLen) : (double) masterLen;

    return unit;
}

// Where loop k begins, musically: the grid line it was recorded on, even if REC was pressed a little late.
int64 Engine::downbeat (int k, const Settings& s) const
{
    const auto& tr = tracks[(size_t) k];
    const double unit = gridUnit (s);

    if (! s.sync || unit <= 0.0 || ! gridValid)
        return tr.origin;

    return onGrid (k, s) ? (int64) std::llround ((double) gridOrigin + std::round ((double) (tr.origin - gridOrigin) / unit) * unit)
                         : tr.origin;
}

bool Engine::onGrid (int k, const Settings& s) const
{
    const double unit = gridUnit (s), bars = (double) (tracks[(size_t) k].origin - gridOrigin) / unit;
    return std::abs (bars - std::round (bars)) * unit <= 0.085 * sr;
}

// Nothing is playing, and loop `lead` is to start from its top at t. All loops move along with it, the
// stopped ones too: that's what keeps them in place with each other whenever they come back.
void Engine::moveLoops (int lead, const Settings& s, int64 t)
{
    const int64 delta = t - downbeat (lead, s);

    for (auto& tr : tracks)
        if (hasLoop (tr.state))
            tr.origin += delta;

    if (hostGrid)
        return;                                 // the bars are the DAW's

    // the bars move along; count them from the one we're in
    const double unit = barSamples (s);
    gridOrigin += delta;

    if (unit > 0.0)
        gridOrigin = jmin (t, (int64) std::llround ((double) gridOrigin + std::floor ((double) (t - gridOrigin) / unit + 0.001) * unit));

    gridValid = true;
}

int64 Engine::quantize (int64 t, const Settings& s, bool trackQuantize) const
{
    if (! s.sync || ! trackQuantize)
        return t;

    if (! (hostGrid || (gridValid && anyRunning())))
        return t;                               // nothing running: start right now

    const double unit = gridUnit (s);

    if (unit <= 0.0)
        return t;

    const double k = (double) (t - gridOrigin) / unit;
    const double prev = (double) gridOrigin + std::floor (k) * unit;

    if ((double) t - prev < 0.08 * sr)          // pressed just after the beat: count it as on time
        return (int64) std::llround (prev);

    return (int64) std::llround ((double) gridOrigin + std::ceil (k) * unit);
}

int Engine::readIndex (const Track& tr, int64 t, bool reverse) const
{
    const int64 rel = t - tr.origin;
    const int pos = (int) (rel - floorDiv (rel, tr.length) * tr.length);
    return reverse ? tr.length - 1 - pos : pos;
}

//==============================================================================
void Engine::handle (int k, Command c, const Settings& s, int64 t)
{
    if (c == cmdAllStartStop)
    {
        allStartStop (s, t);
        return;
    }

    if (! isPositiveAndBelow (k, numTracks))
        return;

    auto& tr = tracks[(size_t) k];

    switch (c)
    {
        case cmdRecPlay:  handleRecPlay (k, s, t); break;
        case cmdStop:     handleStop (k, s, t); break;
        case cmdClear:    clearTrack (k); break;
        case cmdUndo:     undo (k); break;
        case cmdRedo:     redo (k); break;
        case cmdUndoRedo:
            if (tr.undoValid)       undo (k);
            else if (tr.redoValid)  redo (k);
            break;
        case cmdAllStartStop:
        default: break;
    }
}

void Engine::handleRecPlay (int k, const Settings& s, int64 t)
{
    auto& tr = tracks[(size_t) k];
    const auto& ts = s.track[(size_t) k];

    switch (tr.state)
    {
        case State::empty:
            tr.state = State::armed;
            tr.actionAt = s.autoRecord ? -1 : quantize (t, s, ts.quantize);
            break;

        case State::armed:
            tr.state = State::empty;        // second press cancels
            tr.actionAt = -1;
            break;

        case State::recording:
        case State::finishing:
            stopRecording (k, s, t, false);
            break;

        case State::playing:
            if (tr.stopWhenSilent || tr.stopAtLoopEnd)
            {
                tr.stopWhenSilent = tr.stopAtLoopEnd = false;       // on its way out: stay after all
                tr.gainTarget = 1.0f;
                tr.gainStep = 1.0f / (float) (0.02 * sr);

                if (s.playMode != modeParallel)     // one at a time: the loop that was to follow stays out
                {
                    for (auto& other : tracks)
                        if (other.state == State::waiting)
                        {
                            other.state = State::stopped;
                            other.actionAt = -1;
                        }

                    if (s.playMode == modeChain)
                        chainIndex = k;
                }
            }
            else if (ts.oneShot)
            {
                tr.origin = t;              // one-shot: press again = play again from the top
                tr.lastPass = 0;
            }
            else
            {
                beginOverdub (k, t, ts.reverse);
            }
            break;

        case State::overdubbing:
            tr.state = State::playing;
            break;

        case State::stopped:
            scheduleStart (k, s, t);
            break;

        case State::waiting:
            tr.state = State::stopped;
            tr.actionAt = -1;
            break;

        default:
            break;
    }
}

void Engine::handleStop (int k, const Settings& s, int64 t, bool forceImmediate)
{
    auto& tr = tracks[(size_t) k];
    const auto& ts = s.track[(size_t) k];

    switch (tr.state)
    {
        case State::armed:
            tr.state = State::empty;
            tr.actionAt = -1;
            break;

        case State::recording:
        case State::finishing:
            tr.stopAfterRecord = true;

            if (tr.state == State::recording)
                stopRecording (k, s, t, true);
            break;

        case State::overdubbing:
        case State::playing:
        {
            tr.state = State::playing;
            int mode = forceImmediate ? stopImmediate : ts.stopMode;

            if (mode == stopLoopEnd && tr.stopAtLoopEnd)
                mode = stopImmediate;       // pressed twice: stop now

            if (mode == stopLoopEnd)
            {
                tr.stopAtLoopEnd = true;
            }
            else
            {
                tr.gainTarget = 0.0f;
                tr.gainStep = 1.0f / (float) ((mode == stopFadeOut ? jmax (0.01f, s.fadeSeconds) : 0.004f) * sr);
                tr.stopWhenSilent = true;
            }
            break;
        }

        case State::waiting:
            tr.state = State::stopped;
            tr.actionAt = -1;
            break;

        case State::empty:
        case State::stopped:
        default:
            break;
    }

    if (chainIndex == k && tr.state != State::playing)
        chainIndex = -1;
}

void Engine::beginRecording (int k, const Settings& s, int64 t)
{
    auto& tr = tracks[(size_t) k];
    const auto& ts = s.track[(size_t) k];

    tr.state = State::recording;
    tr.recStart = t;
    tr.recTarget = -1;
    tr.length = 0;
    tr.actionAt = -1;
    tr.undoValid = tr.redoValid = tr.copying = false;
    tr.stopAfterRecord = false;
    tr.stopAtLoopEnd = tr.stopWhenSilent = false;

    // fixed length in bars: stop by itself
    if (ts.measure >= meas1)
    {
        const int bars = 1 << (ts.measure - meas1);
        double bar = barSamples (s);

        if (bar <= 0.0)
            bar = 4.0 * 60.0 / jmax (30.0f, s.manualBpm) * sr;

        tr.recTarget = t + jmin ((int64) capacity, (int64) std::llround (bars * bar));
        tr.state = State::finishing;
    }

    if (masterTrack < 0 && ! hostGrid)
    {
        gridOrigin = t;
        gridValid = true;
    }
}

void Engine::stopRecording (int k, const Settings& s, int64 t, bool thenStop)
{
    auto& tr = tracks[(size_t) k];
    const auto& ts = s.track[(size_t) k];
    tr.stopAfterRecord = tr.stopAfterRecord || thenStop;

    if (tr.state == State::finishing)
        return;                                 // already counting down to its length

    const int64 recorded = t - tr.recStart;

    if (recorded < (int64) seamFade * 4)        // a double tap: cancel
    {
        clearTrack (k);
        return;
    }

    int64 target = t;

    if (s.sync && ts.measure != measFree)
    {
        if (masterTrack < 0)
        {
            // first loop: whole bars if we know the tempo, otherwise exactly as played
            const double bar = barSamples (s);

            if (bar > 0.0)
            {
                const int64 bars = jmax ((int64) 1, (int64) std::llround ((double) recorded / bar));
                target = tr.recStart + (int64) std::llround ((double) bars * bar);
            }
        }
        else
        {
            // later loops: a whole number of master loops (a little late counts as on time)
            const double unit = (double) masterLen;
            const double n = jmax (1.0, std::ceil (((double) recorded - 0.08 * sr) / unit));
            target = tr.recStart + (int64) std::llround (n * unit);
        }
    }

    target = jmin (target, tr.recStart + (int64) capacity);

    if (target <= t)
    {
        finalizeRecording (k, s, target);       // we recorded a bit too much: cut it
    }
    else
    {
        tr.recTarget = target;                  // keep recording until the loop is complete
        tr.state = State::finishing;
    }
}

// The loop is 1, 2 or 4 beats, or 1, 2, 4, 8 or 16 bars of 4/4. Doubling that doubles the tempo, so exactly
// one of them lands between 70 and 140 BPM, whatever the length.
double Engine::guessBpm (double loopSeconds)
{
    double b = 60.0 / jmax (0.001, loopSeconds);

    while (b < 70.0)    b *= 2.0;
    while (b >= 140.0)  b *= 0.5;

    return b;
}

bool Engine::getClock (double& bpmOut, double& beatOut) const
{
    const double b = hostBpm > 0.0 ? hostBpm : loopBpm;

    if (masterTrack < 0 || ! gridValid || b <= 0.0)
        return false;

    bpmOut = b;
    beatOut = (double) (now - gridOrigin) / sr * b / 60.0;
    return true;
}

void Engine::finalizeRecording (int k, const Settings& s, int64 tEnd)
{
    auto& tr = tracks[(size_t) k];
    const auto& ts = s.track[(size_t) k];

    ++tr.version;
    tr.length = (int) jlimit ((int64) 1, (int64) capacity, tEnd - tr.recStart);
    tr.origin = tr.recStart;
    tr.recTarget = -1;
    tr.lastPass = 1;                        // we're at the end of pass 0 right now
    tr.passesDone = 0;
    tr.gain = tr.gainTarget = 1.0f;
    tr.stopAtLoopEnd = tr.stopWhenSilent = false;

    if (masterTrack < 0)
    {
        masterTrack = k;
        masterLen = tr.length;

        if (! hostGrid)
        {
            gridOrigin = tr.recStart;
            gridValid = true;
        }

        if (hostBpm <= 0.0)
        {
            const double secs = (double) tr.length / sr;
            loopBpm = ts.measure >= meas1 ? (1 << (ts.measure - meas1)) * 240.0 / secs     // you said how many bars it is
                                          : guessBpm (secs);
        }
    }

    if (tr.stopAfterRecord)
    {
        tr.stopAfterRecord = false;
        tr.state = State::stopped;
        tr.gain = 0.0f;
    }
    else if (ts.recAction == recToDub && ! ts.oneShot)
    {
        tr.state = State::playing;
        beginOverdub (k, tEnd, ts.reverse);
    }
    else
    {
        tr.state = State::playing;
    }

    if (tr.state == State::playing || tr.state == State::overdubbing)
    {
        if (s.playMode == modeSerial || s.playMode == modeChain)
            for (int j = 0; j < numTracks; ++j)
                if (j != k && (tracks[(size_t) j].state == State::playing || tracks[(size_t) j].state == State::overdubbing))
                    handleStop (j, s, tEnd, true);

        if (s.playMode == modeChain)
            chainIndex = k;
    }
}

void Engine::beginOverdub (int k, int64 t, bool reverse)
{
    auto& tr = tracks[(size_t) k];
    tr.state = State::overdubbing;

    // one undo level: a fresh snapshot each time an overdub starts
    tr.undoValid = true;
    tr.redoValid = false;
    tr.copying = true;
    tr.copied = 0;
    tr.copyDir = reverse ? -1 : 1;
    tr.copyStart = readIndex (tr, t, reverse);
}

void Engine::copyUndo (Track& tr, int needed)
{
    const int L = tr.length;
    needed = jmin (needed, L);

    while (tr.copied < needed)
    {
        int count = needed - tr.copied;
        int start;

        if (tr.copyDir > 0)
        {
            start = (tr.copyStart + tr.copied) % L;
            count = jmin (count, L - start);
        }
        else
        {
            const int top = ((tr.copyStart - tr.copied) % L + L) % L;   // moving down from here
            count = jmin (count, top + 1);
            start = top - count + 1;
        }

        for (int ch = 0; ch < 2; ++ch)
            tr.undo.copyFrom (ch, start, tr.buf, ch, start, count);

        tr.copied += count;
    }

    if (tr.copied >= L)
        tr.copying = false;
}

void Engine::ensureCopied (Track& tr, int idx, int dir)
{
    if (! tr.copying)
        return;

    if (dir != tr.copyDir)
    {
        copyUndo (tr, tr.length);       // direction flipped mid-overdub: finish the copy now
        return;
    }

    const int L = tr.length;
    const int dist = dir > 0 ? ((idx - tr.copyStart) % L + L) % L
                             : ((tr.copyStart - idx) % L + L) % L;

    if (dist + 1 > tr.copied)
        copyUndo (tr, dist + 1 + 8192);  // stay well ahead of the write position
}

void Engine::finishUndoCopy (int k)
{
    auto& tr = tracks[(size_t) k];

    if (tr.copying)
        copyUndo (tr, tr.length);
}

void Engine::undo (int k)
{
    auto& tr = tracks[(size_t) k];

    if (tr.state == State::overdubbing)
        tr.state = State::playing;

    if (! tr.undoValid || ! hasLoop (tr.state))
        return;

    finishUndoCopy (k);
    std::swap (tr.buf, tr.undo);
    ++tr.version;
    tr.undoValid = false;
    tr.redoValid = true;
}

void Engine::redo (int k)
{
    auto& tr = tracks[(size_t) k];

    if (! tr.redoValid || tr.state == State::overdubbing || ! hasLoop (tr.state))
        return;

    std::swap (tr.buf, tr.undo);
    ++tr.version;
    tr.redoValid = false;
    tr.undoValid = true;
}

void Engine::clearTrack (int k)
{
    auto& tr = tracks[(size_t) k];
    tr.state = State::empty;
    ++tr.version;
    tr.length = 0;
    tr.actionAt = tr.recTarget = -1;
    tr.undoValid = tr.redoValid = tr.copying = false;
    tr.stopAtLoopEnd = tr.stopWhenSilent = tr.stopAfterRecord = false;
    tr.gain = tr.gainTarget = 0.0f;
    tr.passesDone = 0;

    if (chainIndex == k)
        chainIndex = -1;

    if (masterTrack == k)
    {
        // keep the tempo/grid while other loops still exist
        masterTrack = -1;

        for (int j = 0; j < numTracks; ++j)
            if (j != k && hasLoop (tracks[(size_t) j].state))
                masterTrack = j;

        if (masterTrack < 0)
        {
            masterLen = 0;
            loopBpm = 0.0;
            gridValid = false;
        }
    }
}

void Engine::scheduleStart (int k, const Settings& s, int64 t)
{
    auto& tr = tracks[(size_t) k];
    const auto& ts = s.track[(size_t) k];

    if (s.playMode == modeSerial || s.playMode == modeChain)
    {
        int other = -1;

        for (int j = 0; j < numTracks; ++j)
            if (j != k && (tracks[(size_t) j].state == State::playing || tracks[(size_t) j].state == State::overdubbing))
                other = j;

        if (s.playMode == modeChain)
            chainIndex = k;

        if (other >= 0)
        {
            auto& o = tracks[(size_t) other];

            if (s.switchMode == switchLoopEnd)
            {
                const int64 L = o.length;
                o.stopAtLoopEnd = true;
                tr.state = State::waiting;
                tr.actionAt = o.origin + (floorDiv (t - o.origin, L) + 1) * L;
                tr.alignToGrid = false;
            }
            else
            {
                handleStop (other, s, t, true);
                startPlayback (k, s, t, true);
            }

            if (s.playMode == modeChain)
                chainIndex = k;

            return;
        }
    }

    if (! (anyRunning() || hostGrid))
    {
        // nothing running: start now, from the top, and restart the grid here
        if (ts.oneShot)             // it has no place of its own
        {
            startPlayback (k, s, t, true);
            gridOrigin = t;
            gridValid = true;
        }
        else
        {
            moveLoops (k, s, t);
            startPlayback (k, s, t, false);
        }

        return;
    }

    const int64 at = quantize (t, s, ts.quantize);

    // Only a DAW is running, and its bars aren't where they were when we recorded: begin on its next bar
    if (! anyRunning() && s.sync && ! ts.oneShot && gridUnit (s) > 0.0 && ! onGrid (k, s))
        moveLoops (k, s, quantize (t, s, true));

    // Quantize decides when it comes in, Loop sync where: in its place among the others
    const bool inPlace = s.sync || ts.quantize;

    if (at <= t)
    {
        startPlayback (k, s, t, ! inPlace);
    }
    else
    {
        tr.state = State::waiting;
        tr.actionAt = at;
        tr.alignToGrid = inPlace;
    }
}

void Engine::startPlayback (int k, const Settings& s, int64 t, bool fromTop)
{
    auto& tr = tracks[(size_t) k];
    const auto& ts = s.track[(size_t) k];

    if (fromTop || ts.oneShot)
        tr.origin = t;                          // otherwise keep its place in the grid (loops stay in sync)

    tr.lastPass = floorDiv (t - tr.origin, tr.length);
    tr.passesDone = 0;
    tr.state = State::playing;
    tr.actionAt = -1;
    tr.stopAtLoopEnd = tr.stopWhenSilent = false;
    tr.gain = 0.0f;
    tr.gainTarget = 1.0f;
    tr.gainStep = 1.0f / (float) ((ts.startMode == startFadeIn ? jmax (0.01f, s.fadeSeconds) : 0.004f) * sr);
}

void Engine::allStartStop (const Settings& s, int64 t)
{
    bool any = false;

    for (auto& tr : tracks)
        if (tr.state != State::empty && tr.state != State::stopped && tr.state != State::armed)
            any = true;

    if (any)
    {
        for (int k = 0; k < numTracks; ++k)
            handleStop (k, s, t);

        chainIndex = -1;
        return;
    }

    if (s.playMode == modeParallel)
    {
        // Together, each in its place. The longest loop starts from its top.
        int lead = -1;

        for (int k = 0; k < numTracks; ++k)
            if (tracks[(size_t) k].state == State::stopped && ! s.track[(size_t) k].oneShot
                 && (lead < 0 || tracks[(size_t) k].length > tracks[(size_t) lead].length))
                lead = k;

        const int64 at = quantize (t, s, true);         // in a DAW: on its next bar

        if (lead >= 0)
            moveLoops (lead, s, at);

        for (int k = 0; k < numTracks; ++k)
        {
            auto& tr = tracks[(size_t) k];

            if (tr.state != State::stopped)
                continue;

            if (at > t)
            {
                tr.state = State::waiting;
                tr.actionAt = at;
                tr.alignToGrid = s.sync;
            }
            else
            {
                startPlayback (k, s, t, ! s.sync);
            }
        }

        if (lead >= 0)
            return;
    }
    else
    {
        const int k = (chainIndex >= 0 && hasLoop (tracks[(size_t) chainIndex].state)) ? chainIndex : nextNonEmpty (-1);

        if (k >= 0)
        {
            startPlayback (k, s, t, true);

            if (s.playMode == modeChain)
                chainIndex = k;
        }
    }

    if (! hostGrid)
    {
        gridOrigin = t;
        gridValid = true;
    }
}

void Engine::onLoopWrap (int k, const Settings& s, int64 t)
{
    auto& tr = tracks[(size_t) k];
    const auto& ts = s.track[(size_t) k];

    if (tr.state != State::playing && tr.state != State::overdubbing)
        return;

    ++tr.passesDone;

    if (ts.oneShot || tr.stopAtLoopEnd)
    {
        tr.state = State::stopped;
        tr.stopAtLoopEnd = false;
        tr.gain = 0.0f;
        return;
    }

    if (s.playMode == modeChain && chainIndex == k && tr.passesDone >= jmax (1, ts.repeats))
    {
        const int next = nextNonEmpty (k);

        if (next >= 0 && next != k)
        {
            tr.state = State::stopped;
            tr.gain = 0.0f;
            startPlayback (next, s, t, true);
            chainIndex = next;
        }
        else
        {
            tr.passesDone = 0;
        }
    }
}

//==============================================================================
void Engine::process (AudioBuffer<float>& io, int numMainIn, const AudioBuffer<float>* side,
                      const Settings& s, double hBpm, double hPpq, bool hPlaying)
{
    hostBpm = hBpm > 0.0 ? hBpm : 0.0;
    hostGrid = hostBpm > 0.0 && hPlaying;

    if (hostGrid)
    {
        const double spb = 60.0 / hostBpm * sr;
        double beatsIntoBar = std::fmod (hPpq, 4.0);

        if (beatsIntoBar < 0.0)
            beatsIntoBar += 4.0;

        gridOrigin = now - (int64) std::llround (beatsIntoBar * spb);
        gridValid = true;
    }

    autoRecLin = Decibels::decibelsToGain (s.autoRecordDb);

    // button presses from the UI, then footswitch parameters
    {
        const auto r = fifo.read (fifo.getNumReady());

        for (int i = 0; i < r.blockSize1; ++i)  handle (cmds[(size_t) (r.startIndex1 + i)].track, cmds[(size_t) (r.startIndex1 + i)].cmd, s, now);
        for (int i = 0; i < r.blockSize2; ++i)  handle (cmds[(size_t) (r.startIndex2 + i)].track, cmds[(size_t) (r.startIndex2 + i)].cmd, s, now);
    }

    for (int i = 0; i < numAudioCmds; ++i)
        handle (audioCmds[(size_t) i].track, audioCmds[(size_t) i].cmd, s, now);

    numAudioCmds = 0;

    const int total = io.getNumSamples();
    const int maxChunk = scratchOut.getNumSamples();

    for (int offset = 0; offset < total; offset += maxChunk)
        processChunk (io, offset, jmin (maxChunk, total - offset), numMainIn, side, s);

    continueSnapshot (s, total);

    // ---- status for the UI ------------------------------------------------------------
    for (int k = 0; k < numTracks; ++k)
    {
        const auto& tr = tracks[(size_t) k];
        auto& st = status[(size_t) k];
        st.state = (int) tr.state;
        st.canUndo = tr.undoValid && tr.state != State::overdubbing;
        st.canRedo = tr.redoValid;
        st.stopAtEnd = tr.stopAtLoopEnd;

        if (tr.state == State::recording || tr.state == State::finishing)
        {
            const int64 rec = now - tr.recStart;
            st.seconds = (float) ((double) rec / sr);
            st.progress = tr.recTarget > tr.recStart ? (float) ((double) rec / (double) (tr.recTarget - tr.recStart)) : 0.0f;
        }
        else if (tr.length > 0)
        {
            const int64 rel = now - tr.origin;
            const int pos = (int) (rel - floorDiv (rel, tr.length) * tr.length);
            st.seconds = (float) ((double) tr.length / sr);
            st.progress = hasLoop (tr.state) && tr.state != State::stopped && tr.state != State::waiting
                            ? (float) pos / (float) tr.length : 0.0f;
        }
        else
        {
            st.seconds = 0.0f;
            st.progress = 0.0f;
        }
    }

    if (hostBpm > 0.0)        { bpm = (float) hostBpm; bpmSource = 1; }
    else if (loopBpm > 0.0)   { bpm = (float) loopBpm; bpmSource = 2; }
    else                      { bpm = s.manualBpm;     bpmSource = 3; }

    chainTrack = chainIndex;
}

void Engine::processChunk (AudioBuffer<float>& io, int offset, int n, int numMainIn,
                           const AudioBuffer<float>* side, const Settings& s)
{
    // keep a copy of the inputs: we write the output into the same buffer
    for (int ch = 0; ch < 2; ++ch)
    {
        const int srcCh = jmin (ch, numMainIn - 1);

        if (srcCh >= 0)
            scratchIn.copyFrom (ch, 0, io, srcCh, offset, n);
        else
            scratchIn.clear (ch, 0, n);

        if (side != nullptr && side->getNumChannels() > 0 && offset + n <= side->getNumSamples())
            scratchSide.copyFrom (ch, 0, *side, jmin (ch, side->getNumChannels() - 1), offset, n);
        else
            scratchSide.clear (ch, 0, n);
    }

    const float* inL = scratchIn.getReadPointer (0);
    const float* inR = scratchIn.getReadPointer (1);
    const float* scL = scratchSide.getReadPointer (0);
    const float* scR = scratchSide.getReadPointer (1);
    float* outL = scratchOut.getWritePointer (0);
    float* outR = scratchOut.getWritePointer (1);

    if (s.dryThrough)
    {
        FloatVectorOperations::copy (outL, inL, n);
        FloatVectorOperations::copy (outR, inR, n);
    }
    else
    {
        FloatVectorOperations::clear (outL, n);
        FloatVectorOperations::clear (outR, n);
    }

    inputLevel = jmax (inputLevel.load(), scratchIn.getMagnitude (0, n));

    for (int k = 0; k < numTracks; ++k)
    {
        auto& tr = tracks[(size_t) k];
        const auto& ts = s.track[(size_t) k];

        // level x pan (balance), smoothed over the chunk
        const float lvl = ts.level * s.loopsLevel;
        const float targetL = lvl * jmin (1.0f, 1.0f - ts.pan);
        const float targetR = lvl * jmin (1.0f, 1.0f + ts.pan);
        const float dL = (targetL - tr.lastL) / (float) n, dR = (targetR - tr.lastR) / (float) n;
        float peak = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const int64 t = now + offset + i;
            float a, b;

            switch (ts.input)
            {
                case inSecond:     a = b = inR[i]; break;
                case inBoth:       a = b = 0.5f * (inL[i] + inR[i]); break;
                case inStereo:     a = inL[i]; b = inR[i]; break;
                case inSidechain:  a = scL[i]; b = scR[i]; break;
                case inFirst:
                default:           a = b = inL[i]; break;
            }

            const float gL = tr.lastL + dL * (float) i, gR = tr.lastR + dR * (float) i;

            // ---- scheduled starts ----
            if (tr.state == State::armed)
            {
                const bool go = tr.actionAt >= 0 ? t >= tr.actionAt
                              : (! s.autoRecord || jmax (std::abs (a), std::abs (b)) > autoRecLin);
                if (go)
                    beginRecording (k, s, t);
            }
            else if (tr.state == State::waiting && t >= tr.actionAt)
            {
                startPlayback (k, s, t, ! tr.alignToGrid);
            }

            // ---- recording ----
            if (tr.state == State::finishing && t >= tr.recTarget)
                finalizeRecording (k, s, tr.recTarget);

            if (tr.state == State::recording || tr.state == State::finishing)
            {
                const int64 pos = t - tr.recStart;

                if (pos >= capacity)
                {
                    finalizeRecording (k, s, t);
                }
                else
                {
                    tr.buf.setSample (0, (int) pos, a);
                    tr.buf.setSample (1, (int) pos, b);
                    continue;
                }
            }

            // ---- playback / overdub ----
            if (tr.state != State::playing && tr.state != State::overdubbing)
                continue;

            const int L = tr.length;
            const int64 rel = t - tr.origin;
            const int64 pass = floorDiv (rel, L);

            if (pass != tr.lastPass)
            {
                tr.lastPass = pass;
                onLoopWrap (k, s, t);

                if (tr.state != State::playing && tr.state != State::overdubbing)
                    continue;
            }

            if (tr.gain != tr.gainTarget)
            {
                tr.gain = tr.gain < tr.gainTarget ? jmin (tr.gainTarget, tr.gain + tr.gainStep)
                                                  : jmax (tr.gainTarget, tr.gain - tr.gainStep);

                if (tr.stopWhenSilent && tr.gain <= 0.0f)
                {
                    tr.state = State::stopped;
                    tr.stopWhenSilent = false;
                    continue;
                }
            }

            const int pos = (int) (rel - pass * L);
            const int idx = ts.reverse ? L - 1 - pos : pos;
            const float g = tr.gain * seamGain (pos, L, seamFade);

            const float l = tr.buf.getSample (0, idx), r = tr.buf.getSample (1, idx);
            outL[i] += l * g * gL;
            outR[i] += r * g * gR;
            peak = jmax (peak, std::abs (l * g * gL), std::abs (r * g * gR));

            if (tr.state == State::overdubbing)
            {
                ensureCopied (tr, idx, ts.reverse ? -1 : 1);
                tr.buf.setSample (0, idx, l + a);
                tr.buf.setSample (1, idx, r + b);
            }
        }

        tr.lastL = targetL;
        tr.lastR = targetR;
        status[(size_t) k].level = jmax (status[(size_t) k].level.load(), peak);
    }

    const int numOut = io.getNumChannels();

    if (numOut >= 2)
    {
        io.copyFrom (0, offset, outL, n);
        io.copyFrom (1, offset, outR, n);
    }
    else if (numOut == 1)
    {
        io.copyFrom (0, offset, outL, n, 0.5f);
        io.addFrom  (0, offset, outR, n, 0.5f);
    }

    now += n;
}

} // namespace looper
