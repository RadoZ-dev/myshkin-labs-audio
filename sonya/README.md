# Sonya 0.1 — Myshkin Labs

Sits with whatever is harsh, whistling or booming and calms it down, only where it sticks out and only while it does. A dynamic resonance suppressor, inspired by oeksound's Soothe3 but with its own way of working, and not affiliated with oeksound. Named after Sonya in *Crime and Punishment*, who does the same for Raskolnikov.

## Start here

1. Turn up **DEPTH** until the harshness is gone, then a little back.
2. **DETAIL** down for a wide, gentle correction; up for single whistles.
3. Press **DELTA** to hear only what is taken away. If that sounds like music, it's too much.

The orange shape hanging from the middle line is what's being taken away right now. The strongest cut is written at the top left, with its note.

## Controls

- **SOFT:** compares every frequency with its surroundings, so it works the same whether you play quietly or loud. **HARD:** works over a fixed level: loud playing is calmed more, quiet playing not at all. Stronger, and the right one for the sidechain.
- **ATTACK, RELEASE:** 0 to 10, not milliseconds, because highs always react faster than lows. More attack lets the pick through.
- **MIX, OUT.**
- **LIVE** (on by default): no delay at all. It can't see ahead, so it reacts a little later. Off: about 50 ms of delay, and it reacts in time.
- **LINEAR** (only without LIVE): linear phase, about 70 ms. For parallel mixes and mid / side.
- **Quality** (only without LIVE): how often the filter moves.

Presets don't change LIVE, LINEAR or Quality, so changing one on stage never changes the delay.

## Bands

Up to eight. They tell Sonya where to work harder and what to leave alone. They're not an EQ: without a resonance there, nothing happens.

| | |
|---|---|
| Double-click | Add a bell (at the far left a low cut, at the far right a high cut; with Ctrl a bandpass). On a band: on / off |
| Right-click | Choose a shape: low cut, low shelf, bell, high shelf, high cut, bandpass, band reject, tilt |
| Drag | Frequency and depth. Shift: fine. Ctrl: width. Alt: hear it |
| Wheel | Width or slope. With Ctrl: left / right or mid / side |

Below the graph is the chosen band in numbers; type `6300`, `6.3k` or `6k3`. Hold **HEAR CUT** or **HEAR AREA** to listen to that band alone.

## The panel on the right

- **L / R** or **M / S**, **LINK** (100%: both sides get the same) and **FOCUS** (only one of them).
- **TILT:** more or less detail, attack and release for the lows (below about 500 Hz) and the highs (above about 2 kHz).
- **MAX CUT:** nothing is turned down further than this, so you can push DEPTH.
- **WET TRIM:** level of the calmed sound before MIX.

## Sidechain

With **SIDECHAIN** on, Sonya listens to the second input and makes room for it in the first. Preset *08 Make room for a voice* does that. In GuitaRack the mic arrives by itself; in a DAW choose the track as the sidechain. **HEAR IT** plays the sidechain.

## A / B, undo

**A / B** holds two settings, saved with the project and swapped by click or footswitch. **COPY** copies this side to the other. **UNDO** and **REDO** are separate for A and B.

## Good to know

- In GuitaRack: after the amp, before delays and reverbs.
- A single clean note has one loud fundamental and little around it, so high DEPTH takes some of it away. A low cut band protects the bottom.
- About 6–7% of one CPU core in stereo; High doubles and Ultra roughly quadruples that. (Measured on a slow cloud computer.)
- Not included, compared with Soothe3: surround sound, keyboard navigation, preset categories. It won't sound identical either.

Every knob, and every band's frequency and depth, takes an expression pedal. Ten starter presets. See [MIDI in any DAW](../README.md#midi-in-any-daw).
