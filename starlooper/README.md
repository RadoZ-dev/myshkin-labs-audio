# StarLooper 0.3 — Myshkin Labs

Three-track looper (RC-600 style, no effects) as a **VST3 plugin** for Ableton and a **standalone app** for gigs without a laptop DAW.

## Build

Ready-made Windows builds come from GitHub Actions (repo **Actions** tab → latest run → **Artifacts**).
To build yourself, see the [main README](../README.md#build-it-yourself); this product only:

```
cmake -B build
cmake --build build --config Release --target StarLooper_All
```

Results: `build\starlooper\StarLooper_artefacts\Release\Standalone\StarLooper.exe` and `...\VST3\StarLooper.vst3` → copy the whole `.vst3` folder to `C:\Program Files\Common Files\VST3\`, then rescan plugins in Ableton.

## Where to put it

- **After GuitaRack in Ableton:** put StarLooper on the same track, after GuitaRack. Loops are recorded with your effects on.
- **Standalone (solo gig):** pick the audio interface in Options › Audio/MIDI Settings. Use In 1 for guitar and In 2 for a beatbox/percussion mic.
- **Sidechain input** (optional): in Ableton, a loop set to `Sidechain` records another track (e.g. a drum bus).

## Each loop

| Control | What it does |
|---|---|
| REC / PLAY / DUB | Empty: record (press again to close the loop). Playing: overdub. Stopped: play. Fading out, or waiting to stop at the loop end: keep playing. |
| STOP | Stop (immediately / at loop end / fade out — **Stop** setting). Press twice to stop now. |
| UNDO / REDO | Undo the last overdub. Press again to redo. |
| CLEAR | Erase the loop. |
| Reverse | Play backwards. Overdubs follow the direction you hear. |
| One-shot | Play once and stop. REC/PLAY plays it again from the top. |
| Quantize | Start and record on the bar while other loops run. Off: at once. Either way a loop comes back in its place among the others, as long as **Loop sync** is on. |
| Level, Pan | Level 0–2, pan L/R. Double-click to reset. |
| Input | In 1, In 2, In 1+2, Stereo, Sidechain |
| Length | Auto (whole multiples of loop 1), Free, or 1/2/4/8/16 bars (stops recording by itself) |
| After rec | Rec › Play, or Rec › Dub (keeps overdubbing) |
| Start | Immediate or fade in |
| Chain x | Chain mode: how many times this loop plays before the next one |

## Play modes (saved in presets)

- **Parallel:** all loops play together.
- **Serial:** one loop at a time, for song sections. Starting another loop switches over either immediately or at the end of the current loop (**Switch**).
- **Chain:** loops take turns by themselves, each playing for its *Chain x* repeats (verse ×4 → chorus ×4 → bridge ×2 …). ALL START/STOP starts the chain.

**Tempo:** who sets it depends on where StarLooper runs.

| | *Auto* (default) | *First loop always sets it* |
|---|---|---|
| In a DAW | the DAW's tempo and bar lines | the first loop; the DAW is ignored |
| Inside GuitaRack, no DAW | the first loop, and **GuitaRack follows it** | the same |
| Inside GuitaRack in a DAW | both follow the DAW | the loops ignore the DAW, GuitaRack follows it |
| Standalone | the first loop | the same |

While the DAW's transport is stopped, its tempo still counts, but recording starts the moment you press.

The tempo is worked out from the length of the first loop: 1, 2 or 4 beats, or 1–16 bars (doubling each time) of 4/4, whichever lands between 70 and 140 BPM. A loop of 3 or 6 bars, or one in 3/4, therefore gets the wrong tempo. It isn't found by listening for beats, so close the loop on the beat. With **Length** set to a number of bars, that number is used instead.

**Sync:** the first loop sets the tempo (see above). In Ableton, the DAW tempo and bar lines are used while the transport runs. **Dry through:** passes your live signal through (turn it off if you already hear the dry signal elsewhere). With an FX loop in GuitaRack it's always off: the effects are for the loops only. **Auto rec:** an armed loop starts recording when you start playing (threshold in dB).

**Stopping and starting again:** with **Loop sync** on, loops keep the place they were recorded in. Play one while others run and it joins wherever the music is, so a long loop can come in halfway through. When everything is stopped, the loop you start plays from its top and the others follow it when they come back. ALL START plays them together, with the longest from its top; in a running DAW it waits for the next bar. In Serial and Chain mode a loop always starts from its top.

## Presets

Presets save **settings only** (modes, inputs, lengths, reverse, levels…), never audio. You can switch presets mid-song and your loops keep playing.
The `<` / `>` buttons step through presets. Presets are stored in `%APPDATA%\Myshkin Labs\StarLooper\Presets\*.slpreset`. Five starter presets are created on first run.

## Exporting the loops (0.3)

**EXPORT LOOPS** saves every loop as a WAV file of its own, e.g. `Loop 1 - 100 BPM.wav`. They keep playing meanwhile. Each export gets a new folder with the date and time in `Music\Myshkin Labs\StarLooper loops`; *Export somewhere else...* picks another place, which is then saved with the project.

- **They fit together.** Put all files at the same spot in your DAW, set its tempo to the one in the file name and repeat each as often as you like: they sound as after ALL START, with the longest loop from its top. A loop that was recorded halfway another one therefore begins somewhere in its middle. With **Loop sync** off, in Serial and Chain mode and for one-shots, a file begins at the loop's own top.
- **What's in them:** the loop with all its overdubs, in the direction you hear (Reverse). Level, Pan and Loops volume are left out, so a loop that's turned down is still complete.
- Stereo, 32-bit floating point, at the sample rate you play at.
- The tempo in the name is StarLooper's own (see *Tempo* above): for a first loop of 3 or 6 bars it's wrong, the length of the files isn't.
- StarLooper has to be running: not bypassed, and with the audio device on.

## Footswitches (MP-100)

- **Right-click any footswitch button** (REC/PLAY, STOP, UNDO, CLEAR, ALL START/STOP, `<`, `>`) › *Learn*, then press the switch. A green dot means the button is mapped. This works in the standalone app and in Ableton (in Ableton, the MIDI track must send to StarLooper).
- In Ableton you can also use **MIDI Map** on the "(footswitch)" parameters.
- **Footswitch mode:** *Every change* for latching MP-100 CC switches (each press flips 0/127), *Press only* for momentary switches. Learning a momentary switch sets this by itself. Presets leave it alone.
- **Hold to clear:** hold a loop's **STOP** to clear that loop, hold **ALL START/STOP** to clear all loops (default 1.5 s, adjustable; can be turned off). Works with the mouse, and with footswitches that send both press and release: set the MP-100 switch to momentary CC (127 on press, 0 on release) and Footswitch mode to *Press only*. Notes work too. Latching (toggle) switches can't be held — they only send one message per press.
- The MIDI map is saved with the Ableton set / standalone state.
- **Inside GuitaRack** (0.6 or newer to follow the loop's tempo): GuitaRack passes on every MIDI message it doesn't use itself. Use **CCs** for StarLooper's switches: Program Changes that match a GuitaRack preset switch GuitaRack, and CCs mapped in GuitaRack stay with GuitaRack. Put StarLooper in GuitaRack's **output section**: plugins inside a preset are swapped out when you change preset.

## Limits in 0.3

- Max 60 s per loop (at 48 kHz). Loop audio is not saved with the project yet: export the loops you want to keep.
- One undo level per loop.
- Tested on Linux (engine tests + pluginval strictness 8). Not yet tried on Windows or in Ableton.
- Built with JUCE, licensed AGPLv3 (see the repo LICENSE).
