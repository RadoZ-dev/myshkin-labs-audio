# White Nights 0.1 — Myshkin Labs

A Superego-style spectral freeze, as a **VST3 plugin** for Ableton and a **standalone app**. Named after Dostoevsky's *White Nights*, a companion to Myshkin.

## Build

Ready-made Windows builds come from GitHub Actions (repo **Actions** tab → latest run → **Artifacts**).
To build yourself, see the [main README](../README.md#build-it-yourself); this product only:

```
cmake -B build
cmake --build build --config Release --target WhiteNights_All
```

Results: `build\white-nights\WhiteNights_artefacts\Release\Standalone\WhiteNights.exe` and `...\VST3\WhiteNights.vst3` → copy the whole `.vst3` folder to `C:\Program Files\Common Files\VST3\`, then rescan plugins in Ableton.

## How it works

Each freeze listens to a short slice of your playing (**Capture**, default 50 ms around the moment you press). It finds the notes' partials plus the breathy noise around them, and keeps resynthesising that picture for as long as you want. Because it holds the partials themselves, it can glide note-to-note, stack layers, shift pitch and add octaves without any looping artefacts.

## Modes

| Mode | Footswitch |
|---|---|
| **Latch** | Tap = freeze. Tap again = new freeze (or release — **Tap again** setting). RELEASE fades out. |
| **Momentary** | Frozen while the switch is held; let go and it fades out (**Speed**). With MP-100 CC toggles, press = hold, press again = let go. |
| **Auto** | Every new note you play is frozen by itself (set **Auto sens**). The switch turns Auto on/off. |

## Knobs

- **Speed** – fade in/out time
- **Gliss** – with 1 layer, a new freeze *slides* into the next one, partial by partial (true gliss). Off = crossfade.
- **Layers** – 1–4 freezes at once; the oldest fades out when you add one too many
- **Decay** – how long a freeze dies away (∞ at the top)
- **Capture** – how much of your playing each freeze listens to
- **Auto sens** – Auto mode note threshold
- **Pitch** – ±24 semitones, smooth (try it on an expression pedal for Whammy-style bends)
- **Oct down / Oct up** – add octaves
- **Tone** – darker / brighter
- **Drift** – slow, gentle wandering of each partial (life, chorus)
- **Width** – stereo spread of the partials
- **Texture** – the breathy, noisy part of the sound
- **Dry / Wet** – your live signal / the frozen sound

## Presets

Presets save the settings. They are stored in `%APPDATA%\Myshkin Labs\White Nights\Presets\*.wnpreset`. Seven starter presets are created on first run: Classic sustain, Glide pad (Auto), Momentary swell, Stacked layers, Octave choir, Dark drone, Whammy freeze. Switching presets doesn't cut the sound that's currently frozen.

## Footswitches and pedals (MP-100)

- **Right-click** the FREEZE pad, RELEASE, or `<` / `>` › *Learn*, then press the switch.
- **Right-click any knob** › *Learn*, then move an expression pedal (MIDI CC). Pitch, Wet, Gliss…
- A green dot means it's mapped. Works standalone and in Ableton (route a MIDI track to White Nights). In Ableton you can also MIDI Map the knobs and the "(footswitch)" parameters.
- **Footswitch mode:** *Every change* for latching CC switches, *Press only* for momentary ones. Learning a momentary switch sets this by itself. Presets leave it alone.

## Limits in 0.1

- Mono analysis (stereo output via Width).
- No built-in effects bank like the Superego+ has (use GuitaRack / Ableton around it).
- Tested on Linux (engine tests + pluginval strictness 8). Not yet tried on Windows or in Ableton.
- Built with JUCE, licensed AGPLv3 (see the repo LICENSE).
