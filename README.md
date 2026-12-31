# Plugins from the Underground

Guitar plugins and live tools by **Myshkin Labs** ([myshkinlabs.dev](https://www.myshkinlabs.dev)) — built with [JUCE](https://juce.com), all in the same hand-drawn neon look.

| | What it is | Formats |
|---|---|---|
| [**GuitaRack**](guitarack/) | Live guitar rig host: always-on input chain, switchable presets (single / parallel / A-B chains), always-on output chain. MP-100 / MIDI footswitch control, step sequencers for any plugin parameter, FX loops for one plugin's sound, tempo sync (DAW, StarLooper's first loop, tap). | VST3 + standalone |
| [**StarLooper**](starlooper/) | Three-track RC-600-style looper: parallel / serial / chain playback, reverse, one-shot, quantize, presets, hold-to-clear, MIDI learn. | VST3 + standalone |
| [**White Nights**](white-nights/) | Superego-style spectral freeze: latch / momentary / auto, true partial gliss, layers, pitch, octaves, MIDI + expression-pedal learn. | VST3 + standalone |
| [**The Double**](the-double/) | Single-note guitar to MIDI: play any synth from your guitar, with bends and hammer-ons. Works inside GuitaRack. | VST3 + standalone |
| [**Demons**](demons/) | Ring modulator and frequency shifter whose tone can follow your notes or be tuned to one. | VST3 + standalone |
| [**Aglaya**](aglaya/) | Micro-loop and grain engine: nine ways of replaying what you just played, in time. | VST3 + standalone |
| [**The Gambler**](the-gambler/) | MuRF-style bank of eight resonant filters opened by patterns, in time. | VST3 + standalone |
| [**Brothers**](brothers/) | Two-machine tape loop (Frippertronics): regeneration, wear, hold, half speed. | VST3 + standalone |
| [**Netochka**](netochka/) | Sympathetic strings, tubes and bars that answer your guitar. | VST3 + standalone |
| [**Raskol**](raskol/) | Experimental looper: cuts a loop at the transients, plays the pieces from Launchpad pads with random glitches. | VST3 + standalone |
| [**Prince**](prince/) | Attack and decay for every note you pick: swells, backwards tape, bowed and staccato sounds, with a fuzz. | VST3 + standalone |
| [**The Grand Inquisitor**](inquisitor/) | Vocoder, 8 to 256 bands: your voice shapes the guitar, a synth or a chord. | VST3 + standalone |
| [**Sonya**](sonya/) | Dynamic resonance suppressor: finds harsh and ringing frequencies and turns them down only while they stick out. No delay in LIVE mode. | VST3 + standalone |
| [**Thumbelina Tape Player**](thumbelina/) | Plays recordings from footswitches: through the vocoder on GuitaRack's mic line, or under your guitar. Speed, spin, backwards, wow, hiss. | VST3 + standalone |

Each folder has its own README with the details.

## Download builds

GitHub Actions builds Windows (and Linux) binaries on request: **Actions** tab → **Build** → **Run workflow**, or push a version tag such as `v1.0.0`. They're under **Artifacts** in the finished run, so the latest run can be older than the code.
Copy a `.vst3` folder to `C:\Program Files\Common Files\VST3\` and rescan plugins in your DAW.

## MIDI in any DAW

Every plugin here can be controlled in four ways. The first one works everywhere:

1. **CC or notes + Learn.** Right-click a switch or knob › *Learn*, then press the footswitch once and let go, or move the pedal. A momentary switch (one CC when pressed, another when let go) is recognised while you do that, and *Footswitch mode* follows. If a press later does nothing or counts twice, change that mode. (In GuitaRack: the *MIDI map* button, CC only.)
2. **Your DAW's own mapping or automation.** Every switch and knob is a plugin parameter, also *Next preset* and *Previous preset*.
3. **Program Changes:** PC 0 loads the first preset, PC 1 the second, and so on (alphabetical order). In VST3 the DAW has to translate them into the plugin's **Program** parameter, and not every DAW does: Ableton Live reportedly doesn't, and in Reaper you link that parameter to MIDI program change yourself. If in doubt, use CC.
4. **Inside GuitaRack:** CCs and notes GuitaRack doesn't use itself go on to the plugins.

MIDI also has to reach the plugin. See [Presets from a DAW](guitarack/README.md#presets-from-a-daw-032) for the routing in Reaper, Cubase and Ableton.

## Build it yourself

Requirements: CMake 3.22+, Git, and Visual Studio 2022 (Windows) or GCC/Clang (Linux). JUCE is downloaded automatically.

Windows (x64 Native Tools Command Prompt for VS 2022), from a short path such as `C:\dev\myshkin-labs-audio`:

```
cmake -B build
cmake --build build --config Release
```

Results land in `build\<product>\<Product>_artefacts\Release\` (`VST3\` and `Standalone\`).

- One product only: `cmake --build build --config Release --target StarLooper_VST3` (or `GuitaRack_All`, `WhiteNights_Standalone`, …), or configure a single folder: `cmake -S starlooper -B build-starlooper`.
- A local copy of JUCE: `-DJUCE_LOCAL_DIR=…`.
- Tests: `cmake -B build -DMYSHKIN_BUILD_TESTS=ON`, build, then `ctest --test-dir build -C Release` (on headless Linux run under `xvfb-run`).

Linux needs the usual JUCE packages (ALSA, FreeType, fontconfig, X11 headers; see `.github/workflows/build.yml`).

## Layout

```
cmake/            shared setup: JUCE, branding
shared/branding/  Myshkin Labs look: font, artwork, colours, LookAndFeel
shared/plugin/    parameters, presets, MIDI learn and editor shared by the newer effects
shared/tempolink/ how GuitaRack follows StarLooper's tempo, and FX loops
shared/tracking/  single-note pitch tracking (The Double, Demons)
guitarack/        GuitaRack source, icon, README
starlooper/       StarLooper source, icon, README
white-nights/     White Nights source, icon, README
the-double/       The Double source, icon, README
demons/           Demons source, icon, README
aglaya/           Aglaya source, icon, README
the-gambler/      The Gambler source, icon, README
brothers/         Brothers source, icon, README
netochka/         Netochka source, icon, README
raskol/           Raskol source, icon, README
prince/           Prince source, icon, README
inquisitor/       The Grand Inquisitor source, icon, README
sonya/            Sonya source, icon, README
thumbelina/       Thumbelina Tape Player source, icon, README
tests/            test programs for all of them
```

## Licence

[GNU AGPLv3](LICENSE) — the licence under which JUCE 9 is used here. Artwork and the Myshkin2 font are from myshkinlabs.dev.
