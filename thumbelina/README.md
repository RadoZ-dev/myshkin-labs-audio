# Thumbelina Tape Player 0.1 — Myshkin Labs

A tape player for the stage. Put it on GuitaRack's mic line and any recording speaks through [The Grand Inquisitor](../inquisitor/) while you play the chords. Or put it after the guitar and play along. Named after Andersen's *Thumbelina*, who slept in a walnut shell.

## Tapes

- **Add** recordings, or drop files or folders on the window: WAV, AIFF, FLAC, OGG, MP3. Up to 64.
- **Green and amber markers** (START and END): the part that's played. Each tape keeps its own. Double-click the picture for the whole tape, click it to jump there.
- The project or rig saves the list, not the recordings: if you move a file, add it again.
- A tape can be 20 minutes long; of a longer one you get the first 20. The one that's in, the next and the one before are kept in memory, about 23 MB for each minute.

## Playing

- **PLAY** starts and stops, and goes on from where it stopped. **FROM THE TOP** always starts at the beginning. **WHILE HELD** plays from the top until you let go.
- **< TAPE** and **TAPE >** change the tape, also while it plays. *Tape number* is a parameter too, for a DAW or a pedal.
- **At the end:** loop, stop, or put the next tape in.
- **BACKWARDS** turns the tape round where it is.
- **SPEED:** two octaves down to two octaves up. The pitch goes with it.
- **SPIN:** how long the reels take to start, stop and turn round.
- **WOW:** uneven speed. **HISS:** tape noise, only while the tape runs.
- **INPUT:** what comes in (on GuitaRack's mic line, your microphone). **TAPE:** the recording.

Without WOW, and with SPEED in the middle, a loop stays in time to the sample. It doesn't follow the tempo of the song.

A saved project or rig never starts playing by itself when you open it.

## In GuitaRack

- **Through the vocoder:** in **Mic & tape** (GuitaRack 0.12 or newer). See [Mic & tape](../guitarack/README.md#mic--tape-012). In a guitar chain it would be mixed with the guitar, and the vocoder wouldn't take it for a voice.
- **Under your guitar:** in **Output**.

Clear speech without music or echo works best with the vocoder. All switches can be footswitches, all knobs take an expression pedal. Eight starter presets; they leave the tape alone. See [MIDI in any DAW](../README.md#midi-in-any-daw).

For shows and videos, use recordings you have the rights to.
