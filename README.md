# Myshkin Labs Audio

Guitar plugins and live tools by **Myshkin Labs** ([myshkinlabs.dev](https://www.myshkinlabs.dev)) — built with [JUCE](https://juce.com), all in the same hand-drawn neon look.

| | What it is | Formats |
|---|---|---|
| [**GuitaRack**](guitarack/) | Live guitar rig host: always-on input chain, switchable presets (single / parallel / A-B chains), always-on output chain. MP-100 / MIDI footswitch control, tempo sync (DAW, Ableton Link, tap). | VST3 + standalone |
| [**StarLooper**](starlooper/) | Three-track RC-600-style looper: parallel / serial / chain playback, reverse, one-shot, quantize, presets, hold-to-clear, MIDI learn. | VST3 + standalone |
| [**White Nights**](white-nights/) | Superego-style spectral freeze: latch / momentary / auto, true partial gliss, layers, pitch, octaves, MIDI + expression-pedal learn. | VST3 + standalone |
| [**The Double**](the-double/) | Single-note guitar to MIDI: play any synth from your guitar, with bends and hammer-ons. Works inside GuitaRack. | VST3 + standalone |
| [**Demons**](demons/) | Ring modulator and frequency shifter whose tone can follow your notes or be tuned to one. | VST3 + standalone |
| [**Underground**](underground/) | Micro-loop and grain engine: nine ways of replaying what you just played, in time. | VST3 + standalone |

Each folder has its own README with the details.

## Download builds

Every push builds Windows (and Linux) binaries on GitHub Actions: open the **Actions** tab → latest run → **Artifacts**.
Copy a `.vst3` folder to `C:\Program Files\Common Files\VST3\` and rescan plugins in Ableton.

## Build it yourself

Requirements: CMake 3.22+, Git, and Visual Studio 2022 (Windows) or GCC/Clang (Linux). JUCE and Ableton Link are downloaded automatically.

Windows (x64 Native Tools Command Prompt for VS 2022), from a short path such as `C:\dev\myshkin-labs-audio`:

```
cmake -B build
cmake --build build --config Release
```

Results land in `build\<product>\<Product>_artefacts\Release\` (`VST3\` and `Standalone\`).

- One product only: `cmake --build build --config Release --target StarLooper_VST3` (or `GuitaRack_All`, `WhiteNights_Standalone`, …), or configure a single folder: `cmake -S starlooper -B build-starlooper`.
- Local copies of the dependencies: `-DJUCE_LOCAL_DIR=…` and `-DLINK_LOCAL_DIR=…`.
- Tests: `cmake -B build -DMYSHKIN_BUILD_TESTS=ON`, build, then `ctest --test-dir build -C Release` (on headless Linux run under `xvfb-run`).

Linux needs the usual JUCE packages (ALSA, FreeType, fontconfig, X11 headers; see `.github/workflows/build.yml`).

## Layout

```
cmake/            shared setup: JUCE, Ableton Link, branding
shared/branding/  Myshkin Labs look: font, artwork, colours, LookAndFeel
shared/plugin/    parameters, presets, MIDI learn and editor shared by the newer effects
shared/tracking/  single-note pitch tracking (The Double, Demons)
guitarack/        GuitaRack source, icon, README
starlooper/       StarLooper source, icon, README
white-nights/     White Nights source, icon, README
the-double/       The Double source, icon, README
demons/           Demons source, icon, README
underground/      Underground source, icon, README
tests/            test programs for all of them
```

## Licence

[GNU AGPLv3](LICENSE) — the licence under which JUCE 9 is used here. Ableton Link is used under its GPLv2+ licence (compatible). Artwork and the Myshkin2 font are from myshkinlabs.dev.
