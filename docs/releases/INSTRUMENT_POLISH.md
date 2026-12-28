# Instrument Polish · 0.9.78-dev

This unpublished Cardputer ADV build combines the `899bc48a` baseline (including #536), #538 at `f2987f7e` and #539 at `57a1dbbb`. The eight device profiles stay unchanged. The three acceptance paths are standalone use, Yamaha SEQTRAK and recording in REAPER. Hardware acceptance is pending.

This build adds [drum bar readback](../../MANUAL.md#check-an-interrupted-drum-paste) to the 0.9.77-dev project protections. At PASTE STOPPED, reconnect the same SEQTRAK and select the same project and patterns. Press R to see what arrived. The first missing hit is shown only after a complete comparison. A retry always needs a new preview and confirmation.

Use the [0.9.78 hardware checklist](../testing/0_9_78_HARDWARE.ru.md) on a spare card and a disposable Yamaha project. On Linux, `python3 -B scripts/check_instrument_stand.py` reads the MIDI port inventory without sending messages. It cannot identify the installed firmware or verify the DIN connection.

Review the [plan and outstanding checks](../superpowers/plans/2026-12-28-0985-instrument-polish.md), [screen captures](../screenshots/0.9.78-dev/README.md) and [SEQTRAK write limits](../testing/SEQTRAK_WRITE_SAFETY.md). The host suite now exercises interrupted Save As on both storage adapters, including two cold starts after each interruption. The Cardputer adapter runs with a simulated card. Physical power cuts require a spare card.

## What to try

- In a blank project, generate four bars on MATERIAL. Playback starts with the first generated bar. A Voice part or an arrangement with intentional rests remains in place. Check [free slots and MAKE ROOM](../../MANUAL.md#7-material--the-first-session-composition-page) before generating again. Changing pattern pages preserves the Song. Reusing an old slot can permanently replace its contents.
- On DRUMS → SOUND, change SWING from AUTO to 0%, then 25%. The engine and exported MIDI share the timing calculation. Use a repeated sixteenth-note pattern to hear the change.
- [Compare a working Melody with its saved slot](../local-melody-compare.md). Use `Alt+U` for [temporary live controls](../testing/LIVE_CONTROL_ACCEPTANCE.md). Leave the page with a solo and punch held. Verify that the previous mix and macro values return. `Space` controls transport. `Alt+Space` invokes Panic.
- After an edit, stop and allow five seconds of inactivity for recovery. A recovery snapshot commits the current pattern page and recovery JSON together. If a save fails, keep the project open, check the card and retry Save. Keep independent backups before testing this build.
- Open MIDI Player with `Alt+P`, then press `D`. DIN OPEN describes the local port. The instrument cannot sense a DIN cable or confirm that a receiver is listening. Check the receiving device too.
- For [SEQTRAK](../user/MIDI_SETUP.md#first-seqtrak-read), try pasting over occupied bars. Any batch that deletes, replaces or shortens existing notes must stop at READ ONLY. Hit timing writes are disabled. Additions and deliberate single-step edits remain available. A disconnected additive transfer may leave a partial result. Read the device again and inspect it before retrying.
- [Record in REAPER](../user/MIDI_SETUP.md#record-live-midi-in-reaper), then compare the result to the exported Song. MIDI carries performance data. Record audio separately if you want the internal sounds.

## Reproduce on a clean checkout

Run both suites against the same commit. The first includes a three-process session. It compares the four-bar MIDI files across restart, continues to eight bars, saves again and compares the next two exports. The second checks production write restrictions separately from the simulated peer that exercises interrupted destructive transactions.

```sh
JOBS=2 bash tests/run_instrument_polish.sh
JOBS=2 bash tests/run_seqtrak.sh
```

The ADV build uses the project's FS1B FatFs build, the M5Stack ESP32 board package and NimBLE-Arduino 2.6.0. Set `GROOVEPUTER_NIMBLE_PATH` to that library's root.

```sh
export FQBN='m5stack:esp32:m5stack_cardputer:PSRAM=disabled,PartitionScheme=huge_app,USBMode=default,CDCOnBoot=default,UploadMode=cdc'
export GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS=-DGROOVEPUTER_TILT=1
export GROOVEPUTER_BUILD_VERSION=0.9.78-dev
export BUILD_PATH="$PWD/build/polish-adv"
bash scripts/build_cardputer_dynbuffers.sh --jobs 3
sha256sum "$BUILD_PATH/GroovePuter.ino.bin"
```

Record the embedded version, full commit, clean source state and binary checksum for each physical test. Repeat the full test after any rebuild.

## One-hour physical acceptance

Use a spare card and a copy of the Yamaha project. Keep the starting files and a MIDI recording of the external output for comparison.

| Minutes | Session | Required evidence |
| --- | --- | --- |
| 0–5 | Start cold, make a take, edit, save and export unaided | Time to first usable result, visible level, any unclear prompt |
| 5–20 | Build a Song, fill a page, continue on another page, vary swing and compare a Melody | No missing first bar, original slots preserved, expected timing and no unexpected clipping |
| 20–30 | Queue changes across sustained notes and FX tails, release live controls, stop and Panic | Audible and queued parts match the screen, tails and prior mix behave as intended |
| 30–40 | Save, restart, continue, Save As and reopen both projects | Compare note events, tempo, project identity and route settings. Test interrupted recovery separately on disposable copies |
| 40–50 | Read Yamaha, preview a conflicting paste, add to an empty bar, disconnect and reconnect, re-read | No destructive batch sent. Existing notes match the starting capture. Partial additions are visible |
| 50–60 | Record from the board in REAPER. Send bends, switch USB/DIN, stop external clock and reconnect | Independent recording confirms channels, releases and the next clean start. No held notes, false status or freeze |

A full-project temporary snapshot, device-specific CC maps, retrospective capture and a first-run demo remain open. The current PERFORM looper starts recording explicitly with `Z` and can send its layer to a Melody. Evaluate a rolling input history there before adding another recorder. New synths, full device integrations and counterpoint are outside this release.
