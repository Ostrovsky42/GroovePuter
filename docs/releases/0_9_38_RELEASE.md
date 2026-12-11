# GroovePuter 0.9.38 — a better generator

Changes since the last published package, v0.9.24.

## Before you update: move your files on the SD card

GroovePuter now keeps all its data in one folder, `/grooveputer`. It does not look in the old
folders and does not move anything by itself, so after an update from v0.9.24 or earlier your
projects are still on the card but do not appear in the list.

1. Turn the Cardputer off and put the SD card in a computer. Make a copy of the card.
2. Create the folder `grooveputer` in the root of the card.
3. Move the folders `scenes`, `patterns`, `projects` and `midi` into it.

## What is new

**Generator**

- Every genre has a `Corpus` Variant with new drums: kick, backbeat, hi-hats and percussion written
  for that genre. Choose it with `Left/Right` on the `RECIPE` row of GENRE. Bass and Synth B stay
  those of `BASE`. The House kick comes from measurements of real tracks; the other drums are
  written from genre knowledge.
- `HARMONY` on GENRE (`H` on the `KEY` row) is now `LEGACY / AUTO / GRAPH`. `GRAPH` builds the
  chords of the next Take from a harmony graph and works in every genre; the scale and home chord
  can still rule it out. New projects start on `AUTO`, which uses `GRAPH` when it can. Projects
  saved before this version keep their notes and stay on `LEGACY` until you change it.

**MIDI OUT**

- PROJECT > MIDI > `MIDI OUT` sends the outgoing MIDI to `USB`, `DIN` (Grove port) or `USB+DIN`.
  The default is `USB+DIN`, and the choice is saved in the project. Synth A is on channel 8 and
  Synth B on channel 9 on both wires.

**TILT: play the filter by moving the device**

- `'` (apostrophe) switches TILT on and off; the pose at that moment is zero. It is always off
  after a restart. By default the X axis moves CUTOFF (CC74). PERFORM > INPUT > `TILT` chooses the
  synth, the sensitivity and the controller for each of the three axes.

**Performance and control**

- PERFORM > MACRO: `TENSION`, `ENERGY`, `SPACE` and `MUTATION`, and `CC LINK`, which also sends them
  to the synths as CC (off by default).
- The synth MIDI pages edit more controllers, EXPRESSION (CC11) included; `EQ HI` and `EQ LO` with
  the SEQTRAK profile.
- PROJECT > SCENES > `Export MIDI` writes the committed Song to a Standard MIDI File.

## Install

- `GroovePuter-0.9.38.bin`: the application. Install it with M5Launcher from the SD card or WebUI.
- `GroovePuter-0.9.38.merged.bin`: the full image for esptool or a web flasher, written at `0x0`.
  It replaces everything in the first 4 MB, M5Launcher and the saved USB role included.
- One build for both USB roles. Choose `COMPUTER` or `KEYBOARD` in PROJECT > MIDI > `USB Role` and
  restart. With `KEYBOARD` the USB port belongs to the keyboard, so outgoing MIDI needs DIN, and the
  serial port for flashing disappears until you go back to `COMPUTER`.

## Known limits

- Pitch bend does not reach the external MIDI output (#532).
- A wire switched on during playback gets notes at once, but clock only from the next Start.
- If a USB host is connected but does not read MIDI, a note can stay on that host after a switch,
  and DIN can pause while the stall is detected.
- `MIDI OUT` has no scroll marker on the MIDI setup page: go down to find it.
- The new drums of UK Garage and Chip are here; their new bass and Synth B are not, and are planned
  for a later release.

## Hardware acceptance

The owner installed the release candidate `0.9.38-rc.1+6610734` (commit `66107342`, TILT on, USB role
selectable) on a Cardputer ADV and reported on 2026-12-11 that everything works. No step-by-step log
was recorded. The release build adds the version number and one line of on-device help to that
candidate.
