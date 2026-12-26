# The Double 0.1 — Myshkin Labs

Single-note guitar to MIDI: play any synth from your guitar, with bends, vibrato and hammer-ons. Named after Dostoevsky's *The Double*: the synth is your guitar's doppelgänger.

One note at a time. For chords, use a polyphonic converter such as Jam Origin MIDI Guitar.

## In GuitaRack (0.3 or newer)

1. Put **The Double first in the Input section**, before any drive: it needs the clean guitar.
2. Add a synth further along: **+ Add plugin › Synths**. It is mixed with your guitar, and has its own volume slider in the slot.
   - In a **preset**: that sound only exists in that preset.
   - In **Output**: available everywhere. Put it *after* the amp sim, or the amp will distort the synth too.
3. Set the synth's **pitch bend range** to the same number as **Bend range** here (2 is the usual default).
4. Synth only, no guitar: turn **Guitar** down.

Change presets in the middle of a note and the new preset's synth picks the note up. Nothing is left hanging.

## In Ableton, or on its own

- **Ableton:** The Double on the guitar's audio track; a MIDI track with the synth, *MIDI From* = guitar track › The Double, Monitor = In.
- **Standalone:** choose a MIDI output in Options › Audio/MIDI Settings. **Test synth** lets you hear the tracking without any other plugin.

## Controls

| Control | What it does |
|---|---|
| Tracking | On/off. The guitar always passes through. |
| Hold note | Keeps the current synth note sounding while you play guitar over it. |
| Fast / Normal / Safe | **Fast** for an electric guitar plugged straight in (default). **Normal** for acoustic, nylon or a noisy signal. **Safe** waits longest and makes the fewest mistakes. |
| Gate | Quieter than this is silence (marked on the input meter). |
| Pick | How easily a new pick stroke starts a new note. Lower it if notes stutter. |
| Velocity | How much picking strength matters. Fully down = always 100. |
| Transpose, Tuning | ±24 semitones; A = 425–455 Hz. |
| Pitch | **Bends** sends pitch bend; **Notes only** turns every semitone into a new note (pianos, bells). |
| Legato | Hammer-ons and slides overlap, so a mono synth glides instead of attacking again. |
| Send level as | The string's loudness as expression, mod wheel, brightness or aftertouch, for swells. |
| Lowest note | Lower notes are ignored (default D2, for drop D). |

**Footswitches:** right-click *Tracking*, *Hold note*, `<` or `>` › *Learn*. Right-click a knob to learn an expression pedal. Footswitch mode: toggle switches, momentary (press flips), or only while held.

Presets don't change input, channel, tuning, or the switches.

## How fast is it?

A note can't be recognised before its string has moved through about two cycles, so low notes take longer. Measured on 16 recorded electric guitar notes, from the start of the pick to the MIDI note (typical values, without your audio interface's own latency):

| | Fast | Normal | Safe |
|---|---|---|---|
| Low E and A strings | 40 ms | 55 ms | 75 ms |
| Middle strings | 20 ms | 25 ms | 40 ms |
| High strings | 10–15 ms | 15–25 ms | 20–40 ms |

For fast bass lines, play an octave up and set Transpose to −12.

Accuracy of the first note on 52 recorded notes (electric, acoustic, nylon): Fast 46, Normal 49, Safe 52. On the 16 electric ones: 15, 15, 16. A wrong first note corrects itself, usually within about 40 ms.

## Limits in 0.1

- Not yet played by a real guitarist: tuned on recordings and simulated strings. Not yet tried in Ableton.
- Built with JUCE, licensed AGPLv3 (see the repo LICENSE).
