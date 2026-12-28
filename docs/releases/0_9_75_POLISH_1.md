# GroovePuter 0.9.75-polish.1 · Instrument Polish

**Pre-release for M5Stack Cardputer ADV.** This build brings together Song editing, Live MIDI, Melody comparison and temporary performance controls. Try it with a spare microSD card and a copy of your Yamaha project. Physical testing of this combined build with Cardputer ADV, SEQTRAK and REAPER is still pending. [v0.9.38](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.38) remains the stable release.

## Before you update

Power off the Cardputer and back up the **entire** microSD card. Keep that backup untouched, including if you plan to return to an older firmware.

- **From v0.9.24 or earlier**, create `/grooveputer/` on a copy of the card. Move the top-level `scenes`, `patterns`, `projects` and `midi` folders into it. GroovePuter does not move them automatically. If a destination already contains files, stop and compare the two copies before replacing anything.
- **From v0.9.38**, keep the existing `/grooveputer/` layout. No intermediate firmware is required.

If your projects appear to be missing, check the folder layout before saving under an old name or clearing a project.

## Choose one image

| Download | Use |
| --- | --- |
| `GroovePuter-0.9.75-polish.1.bin` | Application for M5Launcher. Install from the SD card or its WebUI. |
| `GroovePuter-0.9.75-polish.1.merged.bin` | Full image for esptool or a web flasher at `0x0`. **This overwrites the first 4 MB of flash, including M5Launcher and the saved USB role.** |

Both images contain the same application. Check your download against `SHA256SUMS`. The full source commit and build settings are in `provenance.txt`. Use the [manual for this version](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.75-polish.1/MANUAL.md) alongside the firmware.

## Illustrated guides

Download the 44-page A5 guide in [English](https://github.com/Ostrovsky42/GroovePuter/releases/download/v0.9.75-polish.1/GroovePuter_0.9.75-polish.1_Manual_EN.pdf) or [Russian](https://github.com/Ostrovsky42/GroovePuter/releases/download/v0.9.75-polish.1/GroovePuter_0.9.75-polish.1_Manual_RU.pdf). Start on page 4 for a first Song, page 37 for SEQTRAK or page 41 for REAPER. Upgrading from v0.9.24? Read page 43 first.

## What to try

- **Make a Song.** In a blank project, open MATERIAL and press `G` for a four-bar take. Playback starts on bar one. Check `FREE n/16` before generating again. A take needs consecutive slots. Press `R` to review MAKE ROOM or switch to a fresh pattern page. Reusing a slot can replace its contents. For `NO ROOM IN SONG`, move the `TO` position.
- **Hear the variation.** Change SWING on DRUMS → SOUND and compare playback with a MIDI export. In local Pattern mode, stop on an edited Melody, press `Alt+I` and play its saved version. Stop to return to Working. `Alt+Backspace` discards the edit. This comparison applies to one Melody.
- **Perform and recover.** Open LIVE CONTROL with `Alt+U`. Release a solo or macro punch to restore the previous setting. `Space` controls playback and `Alt+Space` triggers Panic. After editing, stop and leave the device idle for five seconds for a recovery snapshot. The snapshot saves the active page and recovery data together. Accept wanted Working edits with `Alt+Enter` on each local synth, then use **PROJECT → SCENES → Save**. Press `A` on Save for a separate copy. If saving fails, keep it open, check the card and retry.
- **Record in REAPER.** The USB and DIN outputs now forward Pitch Bend. PERFORM shows the active channels, including DX on CH3 in the REAPER profile. Press `Alt+P`, then `D` for MIDI status, even with no file loaded. `DIN OPEN` only confirms the local port is open. Check the recording in REAPER. MIDI captures performance data. Record audio separately for GroovePuter’s own sounds. [Routing and recording steps](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.75-polish.1/docs/user/MIDI_SETUP.md#record-live-midi-in-reaper)

## SEQTRAK write limits

**Use a disposable project copy.** Read the target pattern before editing. On the Cardputer, a batch that would remove, replace or shorten existing notes stops at `READ ONLY` or `PROTECTED`. Drum hit timing writes are disabled. Choose empty bars for additions. Some individual edits still write immediately, and a disconnected transfer can leave partial additions. Reconnect, read the pattern again and inspect it before retrying. Local Undo cannot restore the Yamaha project.

[First SEQTRAK read](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.75-polish.1/docs/user/MIDI_SETUP.md#first-seqtrak-read) · [One-hour hardware check](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.75-polish.1/docs/releases/INSTRUMENT_POLISH.md#one-hour-physical-acceptance)
