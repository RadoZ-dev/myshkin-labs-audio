# The Grand Inquisitor 0.1 — Myshkin Labs

A vocoder, in the territory of the Electro-Harmonix V256. It presses the shape of your voice onto your guitar, a synth or a chord. Named after the chapter in *The Brothers Karamazov* where one man does all the talking.

The guitar comes out without delay; the voice's shape follows about 10 ms behind.

## Connecting the voice

- **In GuitaRack 0.5:** guitar in input 1, mic in input 2. The voice arrives by itself.
- **In a DAW:** put it on the guitar track and choose the mic track as its **sidechain**. Or record guitar and mic as one stereo track (1/2): input 2 is the voice.
- **Standalone app:** guitar in input 1, mic in input 2. A mic alone also works, with one of the synth sounds.

If the windows stay dark, turn up **Voice gain**.

## Sounds

| Sound | What you hear |
|---|---|
| Guitar | Your guitar speaks. Chords too. **Dirt** gives a clean guitar enough overtones for clear words |
| Synth follows the guitar | A synth playing your single notes |
| Drone, Major, Minor chord | On **Drone note**: speak, and it sings |
| Keys (MIDI) | Hold a chord on a MIDI keyboard; it's remembered after you let go |

Three synths: Saw, Pulse, Choir.

## Controls

- **Bands:** 8 is an old machine, 32 gives clear words, 256 is almost the voice itself.
- **Formant:** the size of the speaker, from giant to child.
- **Clarity:** up for understandable words, down for more of the guitar's own tone.
- **Smooth:** how long a sound lingers. **S and T:** noise for consonants. **Tone.**
- **Gate:** turn it up if the band gets into the mic.
- **Voice, Guitar, Vocoder:** the mix.
- **HOLD:** keeps the vowel you're singing and lets you play on.

It works on more than voices: beatbox or drums into a held chord.

Not included: pitch correction and vocal transposition. It uses about 5–7% of one CPU core, the most of the pack.

Every knob takes an expression pedal. Nine starter presets. See [MIDI in any DAW](../README.md#midi-in-any-daw).
