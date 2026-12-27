# Raskol 0.1 — Myshkin Labs

An experimental looper. It records a loop and says nothing. When you stop, the loop is cut where your notes begin, into at most 16 pieces, one for each pad. A piece sounds only while you hold its pad, and it may come out faster, slower, an octave away or backwards. *Raskol* means "split", as in Raskolnikov.

## How to use it

1. **REC**, play, **REC** again. By default recording starts with your first note, and stops by itself after 30 s.
2. Hold a pad. Let go and it's silent.
3. Hold **PLAY** for the whole loop, **BACKWARDS** for the whole loop backwards. Both sound only while they're held.

A new recording replaces the old loop when you stop it, so you can keep playing pads while you record.

## Glitches

**GLITCH** sets how often something happens to a piece. **FASTER, SLOWER, OCTAVE, REVERSE** set how likely each kind is; sometimes two happen at once. **UP TO** is the most a piece can be sped up or slowed down, from 2 to 16 times. The dice are thrown with every press, or on every repeat too. *GLITCH IT TOO* does the same to every piece while the whole loop plays, in time.

## Cutting

*At transients* or in *Equal parts*. **PIECES** (2–16) and **SENSITIVITY** can be changed after recording: the loop is cut again.

## Launchpad Mini

The pieces are the bottom left 4 x 4 pads, piece 1 in the corner. The row above: PLAY, BACKWARDS, REC.

| Your Launchpad | Its mode | Pads setting | Notes |
|---|---|---|---|
| Mini MK3 | **Drums** button | Drums mode | 36–51, then 52, 53, 54 |
| Mini MK3 | Programmer mode | Programmer mode | 11–14, 21–24, 31–34, 41–44, then 51, 52, 53 |
| Mini MK1 / MK2 | X-Y (default) | X-Y | 112–115, 96–99, 80–83, 64–67, then 48, 49, 50 |

Any MIDI channel works, and so does any other pad controller that can send notes 36–51. The Launchpad's lights aren't controlled by Raskol yet. Its Session mode belongs to Ableton Live and won't play the pieces.

Footswitches for REC, PLAY and BACKWARDS: right-click › *Learn*. PLAY and BACKWARDS need a switch that sends something on release (momentary CC, or a note). A latching switch turns them on and off instead.

The loop isn't saved with the project. See [MIDI in any DAW](../README.md#midi-in-any-daw).
