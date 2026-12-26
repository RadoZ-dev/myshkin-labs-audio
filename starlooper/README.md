# StarLooper 0.1 — Myshkin Labs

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
| REC / PLAY / DUB | Empty: record (press again to close the loop). Playing: overdub. Stopped: play. |
| STOP | Stop (immediately / at loop end / fade out — **Stop** setting). Press twice to stop now. |
| UNDO / REDO | Undo the last overdub. Press again to redo. |
| CLEAR | Erase the loop. |
| Reverse | Play backwards. Overdubs follow the direction you hear. |
| One-shot | Play once and stop. REC/PLAY plays it again from the top. |
| Quantize | Start/stop/record on the bar while other loops run. |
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

**Tempo:** *From host* locks loops to Ableton's (or GuitaRack's) tempo and bar lines. *First loop sets it* ignores the host: play freely and the first loop defines the tempo — use this for solo gigs, also when StarLooper runs inside GuitaRack (GuitaRack always reports a running clock).

**Sync:** the first loop sets the tempo (StarLooper guesses 70–140 BPM). In Ableton, the DAW tempo and bar lines are used while the transport runs. **Dry through:** passes your live signal through (turn it off if you already hear the dry signal elsewhere). **Auto rec:** an armed loop starts recording when you start playing (threshold in dB).

## Presets

Presets save **settings only** (modes, inputs, lengths, reverse, levels…), never audio. You can switch presets mid-song and your loops keep playing.
The `<` / `>` buttons step through presets. Presets are stored in `%APPDATA%\Myshkin Labs\StarLooper\Presets\*.slpreset`. Five starter presets are created on first run.

## Footswitches (MP-100)

- **Right-click any footswitch button** (REC/PLAY, STOP, UNDO, CLEAR, ALL START/STOP, `<`, `>`) › *Learn*, then press the switch. A green dot means the button is mapped. This works in the standalone app and in Ableton (in Ableton, the MIDI track must send to StarLooper).
- In Ableton you can also use **MIDI Map** on the "(footswitch)" parameters.
- **Footswitch mode:** *Every change* for latching MP-100 CC switches (each press flips 0/127), *Press only* for momentary switches.
- **Hold to clear:** hold a loop's **STOP** to clear that loop, hold **ALL START/STOP** to clear all loops (default 1.5 s, adjustable; can be turned off). Works with the mouse, and with footswitches that send both press and release: set the MP-100 switch to momentary CC (127 on press, 0 on release) and Footswitch mode to *Press only*. Notes work too. Latching (toggle) switches can't be held — they only send one message per press.
- The MIDI map is saved with the Ableton set / standalone state.
- **Inside GuitaRack** (0.2.1 or newer): GuitaRack passes on every MIDI message it doesn't use itself. Use **CCs** for StarLooper's switches: Program Changes that match a GuitaRack preset switch GuitaRack, and CCs mapped in GuitaRack stay with GuitaRack. Put StarLooper in GuitaRack's **output section**: plugins inside a preset are swapped out when you change preset.

## Limits in 0.1

- Max 60 s per loop (at 48 kHz). Loop audio is not saved with the project yet.
- One undo level per loop.
- Tested on Linux (engine tests + pluginval strictness 8). Not yet tried on Windows or in Ableton.
- Built with JUCE, licensed AGPLv3 (see the repo LICENSE).
