# GuitaRack — by Myshkin Labs

A guitar effects rack built with JUCE 9. One codebase builds two things:

- **GuitaRack.vst3** – runs on one Ableton track (duo gigs, budget interface)
- **GuitaRack.exe** – standalone app (solo gigs, no DAW)

```
guitar -> [INPUT: always on] -> [PRESETS: chain A / chain B] -> [OUTPUT: always on] -> out
```

Look and feel come from myshkinlabs.dev: the Myshkin2 font, `#171717` background, neon blue
`#04d9ff`, royal blue / purple / green accents, the cat, stars, house and the hand-drawn green line.

## Build

Ready-made Windows builds come from GitHub Actions (repo **Actions** tab → latest run → **Artifacts**).
To build yourself, see the [main README](../README.md#build-it-yourself); this product only:

```
cmake -B build
cmake --build build --config Release --target GuitaRack_All
```

Results: `build\guitarack\GuitaRack_artefacts\Release\Standalone\GuitaRack.exe` and `...\VST3\GuitaRack.vst3` → copy the whole `.vst3` folder to `C:\Program Files\Common Files\VST3\`, then rescan plugins in Ableton.

## In Ableton (plugin)

1. **Audio track** with GuitaRack on it. Input: your interface, channels **1/2** if you want
   guitar (1) + mic (2), or just **1** for guitar only. Monitor: **In**.
2. **MP-100**: make a MIDI track with input = MP-100, set **MIDI To** = the GuitaRack track,
   then pick GuitaRack in the second box. Footswitches, Program Changes and expression
   pedals then work exactly as in the app (MIDI map, MIDI learn).
3. **Tempo** follows Ableton automatically. While Ableton plays, delays and sequencing lock to
   its bars; when it's stopped, GuitaRack keeps running at Ableton's tempo. No Link needed.
4. Everything (presets, plugins and their settings, MIDI map) is saved **in the Ableton project**.

The header shows how much latency the hosted plugins add (`Plugins +x ms`, amber above 5 ms) –
handy for spotting a look-ahead limiter or similar in the chain.

## Standalone app

- **Audio / MIDI** button: pick the ASIO driver, inputs, buffer size (64–128 samples).
- MIDI inputs (MP-100) open automatically.
- Tempo: BPM box, **Tap**, or **Link** to follow Ableton running alongside.
- First launch imports the session from the old GuitarRack app.

## Sessions

**Session > Save session as… / Open session…** writes `.guitarack` files – e.g. one for
"Solo looping" and one for "Duo". Works in both the app and the plugin.

The scanned plugin list is shared by the app and every plugin instance
(`%APPDATA%\GuitarRack\known-plugins.xml`), so you scan once.

## Harley Benton MP-100

- **Program Change N selects preset N+1** (PC 0 = first preset).
- Slot `...` > *MIDI learn: on/off footswitch* or *MIDI learn: parameter (expression pedal)*.
- **MIDI map** window: next/previous preset, A/B switch, tap tempo, master, input gain, A/B mix.

## Known limits

- VST3 only, as plugin and as host. GuitaRack won't list itself in the Add menu.
- Delay/reverb tails in the middle section stop on a preset switch; put them in Output.
- No snapshots or sequencers yet – see the roadmap. (For looping, put StarLooper in Output.)

## Licences

JUCE (AGPLv3 / commercial) and Ableton Link (GPLv2+): fine for personal use; distributing the
app/plugin means following those licences. Myshkin2 font and artwork © Myshkin Labs.

## MIDI to hosted plugins (0.2.1)

GuitaRack passes every MIDI message it doesn't use itself on to the plugins it hosts (with sample-accurate timing), so plugins with their own MIDI learn (StarLooper, White Nights) work inside it. GuitaRack keeps: Program Changes that match one of its presets, and CCs mapped in its MIDI map. Everything else — other CCs, notes, PCs above your preset count — goes to the plugins.

## Synths (0.3.0)

**+ Add plugin › Synths** adds an instrument to any section. Its sound is mixed with whatever is already in the chain, and the slot gets a volume slider (slot `...` > *MIDI learn: synth volume* puts it on a pedal).

Synths are played by:
- **The Double** (guitar to MIDI), or any plugin that makes MIDI, placed **before** the synth. Its notes go only to synths, so your playing can't trigger an effect's MIDI learn.
- A **MIDI keyboard** connected to GuitaRack.

Preset switches, slot on/off and removing plugins always end their notes. A synth that's switched on in the middle of a note made in the Input section joins in.
