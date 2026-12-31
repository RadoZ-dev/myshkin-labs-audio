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

Results: `build\guitarack\GuitaRack_artefacts\Release\Standalone\GuitaRack.exe` and `...\VST3\GuitaRack.vst3` → copy the whole `.vst3` folder to `C:\Program Files\Common Files\VST3\`, then rescan plugins in your DAW.

## In Ableton (plugin)

1. **Audio track** with GuitaRack on it. Input: your interface, channels **1/2** for
   guitar (1) + mic (2), or just **1** for guitar only. Monitor: **In**.
2. **MP-100**: make a MIDI track with input = MP-100, set **MIDI To** = the GuitaRack track,
   then pick GuitaRack in the second box. Set the MP-100's switches to send **CC**, not PC:
   Live is reported not to pass Program Changes to VST3 plugins. See *Presets from a DAW* below.
3. **Tempo** follows Ableton automatically. While Ableton plays, delays and sequencing lock to
   its bars; when it's stopped, GuitaRack keeps running at Ableton's tempo.
4. Everything (presets, plugins and their settings, MIDI map) is saved **in the Ableton project**.

The header shows how much latency the hosted plugins add (`Plugins +x ms`, amber above 5 ms) –
handy for spotting a look-ahead limiter or similar in the chain.

## Presets from a DAW (0.3.2)

VST3 has no Program Change message. The DAW has to translate each one into the plugin's
**Program** parameter, and not every DAW does. Control Changes do get through, so
**CC is the dependable way to switch presets inside a DAW**:

1. On the MP-100, set the switch to **CC** instead of PC (its KEY settings), one CC number per switch.
2. In GuitaRack open **MIDI map**, choose *Select preset number...* (or *Next / Previous preset*),
   leave *Use CC value* off, press **Learn**, then press the switch.

The bottom line of the MIDI map shows the last MIDI message received. If it doesn't move when you
press a switch, the MIDI isn't reaching the plugin and the routing below is the thing to check.

**Reaper**
- Set the GuitaRack track's input to the MP-100, arm it and turn monitoring on. If that track's
  input is your guitar, make a second track for the MP-100 (armed, monitoring on) and add a MIDI
  send from it to the GuitaRack track.
- Program Changes: in the FX window touch the **Program** parameter, then **+** > the option that
  links it to MIDI program change, and pick the MP-100's channel.

**Cubase**
- Put GuitaRack on the audio track. Add a **MIDI track** with input = MP-100 and output = GuitaRack
  (it shows up in the output list once it's inserted). Turn on **Monitor** on both tracks.
- Some Cubase versions are reported to send every Program Change as 0. If the MP-100 always lands
  on the first preset, use CC.

**Program**, **Next preset** and **Previous preset** are also ordinary plugin parameters, so they can
be automated or put on a macro / quick control.

## Standalone app

- **Audio / MIDI** button: pick the ASIO driver, inputs, buffer size (64–128 samples).
- MIDI inputs (MP-100) open automatically.
- Tempo: BPM box or **Tap**. With StarLooper in the rack, its first loop sets the tempo – see below. (Ableton Link was removed in 0.4: to follow a DAW, use the plugin inside it.)
- First launch imports the session from the old GuitarRack app.

## FX loops: effects for one plugin's sound only (0.9)

```
guitar ------------------------------------------(+)--> next plugin
   \--> Netochka --> reverb --> tremolo ----------/
```

Slot `...` > *FX loop: add an effect to this plugin's sound only*. The effects appear indented under the plugin. They hear only what that plugin makes; your guitar goes around them untouched and without extra latency.

- **Our plugins that add a sound to the guitar** (Netochka, Aglaya, Brothers, Raskol, White Nights, The Grand Inquisitor, StarLooper) leave the guitar out by themselves while they have a loop: the GUITAR knob does nothing then, and neither a preset nor EFFECT off lets it in. They need the versions that came with GuitaRack 0.9 or newer.
- **Other plugins:** set them to 100% wet (mix up, or dry down), or you'll hear the guitar twice.
- **Synths** can have a loop too, e.g. a rotary speaker on an organ. The Double can't: it makes notes, not sound.
- Switched off, the plugin is silent and the effects after it ring out.
- An effect that's already in the rack: `...` > *Move into the FX loop of ...*, and *Take out of the FX loop*. Moving or removing a plugin takes its loop along.
- MIDI learn and sequencers work as for any other plugin. In the MIDI map an effect in a loop is called *slot 2 FX loop 1*; adding effects to a loop doesn't change the numbers of the other slots.
- In **Output**, the plugin and its effects keep ringing when you change presets.

## Tempo from StarLooper (0.6)

Without a DAW, GuitaRack follows StarLooper (0.2 or newer): when you close the first loop, the delays, step sequencers and everything else that follows the tempo take over its tempo, with bar 1 at the start of the loop. The toolbar says *Tempo from loop*, and the BPM box and Tap are off for as long as there is a loop, also a stopped one. Clear the loops and the tempo stays, but it's yours to change again.

Inside a DAW, both follow the DAW. With the transport stopped they keep the DAW's tempo, and the bars start with your loop.

StarLooper belongs in **Output**. If there are several, the first one with a loop leads. A StarLooper that is switched off doesn't.

## Guitar and microphone (0.5)

- **Input 1 is the guitar.** It goes through the chains, in the centre.
- **Input 2 is the microphone.** It has its own volume and never goes through the guitar effects.
- **Mic & tape** (0.12), under *Input*, is for plugins on that line: see below.

**Mic out** lets you hear the microphone directly, after all the effects. When it's off, only plugins that listen to the mic get it, through their sidechain input:

- **The Grand Inquisitor** takes the voice from it, while the guitar comes through the chain.
- **StarLooper:** set a loop's input to *Sidechain* and that loop records only the mic.
- **Sonya:** with *SIDECHAIN* on, the guitar makes room for the voice.
- Other plugins with a sidechain input (compressors, gates): slot `...` > *Hears the mic*. Off by default, so they don't start reacting to your voice.

In a DAW, set the track's input to the pair **1/2**. With only input 1 selected, many DAWs send the guitar to both sides, and GuitaRack will take it for the mic: leave **Mic out** off then.

MIDI map: *Mic & tape in the output on/off*, *Mic volume (pedal)*.

### Mic & tape (0.12)

Plugins in this section process the microphone, or add something to it, before The Grand Inquisitor, StarLooper and Sonya hear it. It's always on: presets don't change it.

**Any recording through the vocoder:**

1. **Mic & tape** > *Add plugin* > **Thumbelina Tape Player**, and add your recordings to it.
2. The Grand Inquisitor goes in a chain or in **Output**, as with a microphone.
3. Press **PLAY** in Thumbelina and play some chords.

- You hear only the vocoder. For the recording itself too, switch on **Mic out**: it sends the whole line to the output, microphone included.
- Tape without the microphone: turn Thumbelina's **INPUT** down. It works without anything in input 2 as well.
- An EQ or a compressor for your voice also belongs here.
- The meter next to the mic volume shows the line after these plugins. The sidechains get it in mono.
- Sessions saved with 0.12 open in older versions without this section.

## Recording (0.8)

**Record** saves everything you hear, StarLooper's loops and the effects included, to one WAV file until you press it again. The microphone is on it if you hear it: through a loop, a plugin or **Mic out**. The button shows how long it's been going, the line at the bottom where the file is.

- Files go to `Music\Myshkin Labs\Recordings`, named by date and time. **Session** > *Open the recordings folder* takes you there.
- **Footswitch:** **Session** > *MIDI learn: start / stop recording*, then press the switch. Latching and momentary switches both work.
- It records after the **Master** volume. In a DAW that's what GuitaRack sends to the track.
- Stereo, 24 bit, at the sample rate you play at: about 1 GB an hour at 48 kHz. It goes on when you close the plugin's window, and stops by itself when the disk is almost full or the sample rate changes.
- If the computer crashes, everything but the last seconds is in the file.
- For the loops as separate files, use **EXPORT LOOPS** in StarLooper.

## Step sequencers (0.4)

**Sequencers** opens a panel under the chains. Every preset has its own sequencers, as many as you like.

1. **+ Sequencer**, then draw the steps with the mouse (right button: to zero) or pick a **Shape**.
2. Choose 1–32 steps, the length of a step, the direction (forwards, backwards, there and back, random) and **glide**.
3. **+ Assign to a knob:** choose *Move a knob in a plugin window* and turn the knob you want, or pick the parameter from the list. One sequencer can move several knobs, each with its own range; **+/-** turns it upside down.

Every fader shows the value its knob gets on that step, in the plugin's own words: Hz, dB, %, a mode's name (0.10). Frequencies from 27 Hz to 8.4 kHz also show the nearest note, with the distance in cents when it's 10 or more: *233 Hz, A#3*, *226 Hz, A3 +47*. The cents are approximate, because plugins round the numbers they show. If a sequencer moves several knobs, click a knob's name in the list on the right to see its values. With many steps, the text stands upright inside the faders.

Exact values, without drawing (0.11):

- **Type:** click the text under a fader, or double-click the fader. Write a value the way the plugin does (`440`, `1.2 kHz`, `-6 dB`, `Square`) or, on a frequency knob, a note: `A3`, `C#4`, `Bb2`. Enter keeps it, Tab goes on to the next step, Esc cancels.
- **Scroll** over a fader (wheel, or two fingers on a touchpad): one semitone at a time on a frequency knob, one choice at a time on a switch, 1 % on anything else. With Shift: 0.1 %.
- **Keys**, after a click on the faders: left / right choose a step, up / down work like scrolling, or just start typing.
- **Notes:** snap to notes. The steps move to the nearest note and drawing lands only on notes. Saved with the sequencer.

They follow the tempo and the bar line of the DAW. When a sequencer is off, or you change to another preset, its knobs go back to where they were. In the MIDI map: *Sequencer on/off* and *Restart the sequencers*.

For a slicer, assign a volume parameter and use the *Slicer* shape.

## Sessions

**Session > Save session as… / Open session…** writes `.guitarack` files – e.g. one for
"Solo looping" and one for "Duo". Works in both the app and the plugin.

The scanned plugin list is shared by the app and every plugin instance
(`%APPDATA%\GuitarRack\known-plugins.xml`), so you scan once.

## Harley Benton MP-100

- **Program Change N selects preset N+1** (PC 0 = first preset). Always works in the app; in a DAW
  it depends on the DAW, see *Presets from a DAW*.
- Slot `...` > *MIDI learn: on/off footswitch* or *MIDI learn: parameter (expression pedal)*.
- **MIDI map** window: next/previous preset, A/B switch, tap tempo, master, input gain, A/B mix.

## Known limits

- VST3 only, as plugin and as host. GuitaRack won't list itself in the Add menu.
- Delay/reverb tails in the middle section stop on a preset switch; put them in Output.
- No snapshots yet – see the roadmap. (For looping, put StarLooper in Output.)

## Licences

JUCE (AGPLv3 / commercial): fine for personal use; distributing the
app/plugin means following that licence. Myshkin2 font and artwork © Myshkin Labs.

## MIDI to hosted plugins (0.2.1)

GuitaRack passes every MIDI message it doesn't use itself on to the plugins it hosts (with sample-accurate timing), so plugins with their own MIDI learn (StarLooper, White Nights) work inside it. GuitaRack keeps Program Changes and the CCs mapped in its MIDI map. Other CCs and all notes go to the plugins.

## Synths (0.3.0)

**+ Add plugin › Synths** adds an instrument to any section. Its sound is mixed with whatever is already in the chain, and the slot gets a volume slider (slot `...` > *MIDI learn: synth volume* puts it on a pedal).

Synths are played by:
- **The Double** (guitar to MIDI), or any plugin that makes MIDI, placed **before** the synth. Its notes go only to synths, so your playing can't trigger an effect's MIDI learn.
- A **MIDI keyboard** connected to GuitaRack.

Preset switches, slot on/off and removing plugins always end their notes. A synth that's switched on in the middle of a note made in the Input section joins in.

## Plugin windows

Plugin windows open in the middle of the screen you clicked on, and stay where you drag them until GuitaRack is closed. A plugin that is bigger than the screen is made smaller if it allows that; otherwise its top left corner stays visible. You can also choose a size yourself: slot menu > **Plugin window size**. That choice is saved with the rig. Plugins that can't be scaled ignore it: look for a size or zoom setting in the plugin itself.
