# Demons 0.1 — Myshkin Labs

Ring modulator and frequency shifter in the spirit of the EHX Ring Thing, with a tone that can follow your playing. Named after Dostoevsky's *Demons* (*Бесы*), which opens with Pushkin's whirling storm clouds.

## Modes

| Mode | What you hear |
|---|---|
| **Ring** | Your guitar multiplied by a tone: sums and differences, no original. Clangs and bells. |
| **Up / Down** | Only the sums, or only the differences: every frequency moves by the same number of Hz. |
| **Wide** | Sums on the left, differences on the right. Below 2 Hz it's a slow stereo drift. |
| **Shift** | An ordinary pitch shifter, ±24 semitones. |

## The tone

- **Frequency:** 0.5 Hz (tremolo, phasing) to 5 kHz.
- **Note menu** (under the big number): choose the note instead of looking for it with the knob, C1 to D8. It sets Frequency, puts Fine at 0 and turns FOLLOW off. If the knob is between two notes, it says *Choose a note*.
- **TUNE:** press it, play one note, and the tone is tuned to that note.
- **FOLLOW:** the tone follows every note at the **Interval** you set, so the clang stays in key. Single notes only. Try +12, +19 or 0 (an octave-up ghost).
- **Wave, LFO, Touch:** rougher waves, wobble, and picking strength pushing the tone up or down.

**Spiral** feeds the result back through a short delay, so each echo is shifted again. With Up it climbs, with Down it falls, with Shift it stacks intervals.

## In GuitaRack

Before the amp sim for a filthy, compressed clang; after it for clear bells. FOLLOW works best early in the chain, on a clean signal.

**Footswitches and pedals:** right-click EFFECT, FOLLOW, TUNE, `<` or `>` › *Learn*. Right-click any knob for an expression pedal: Frequency, or Interval in Shift mode for whammy moves.

Ten starter presets.

## Limits in 0.1

- No external carrier input (the tone is always internal).
- Shift is a simple time-domain shifter; big chords will warble a little.
- Built and tested by machine on Linux and Windows; not yet played by a guitarist or tried in Ableton.
