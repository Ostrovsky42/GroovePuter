# SEQTRAK MELODY keys

Select the SEQTRAK profile, enable USB OUT and stop playback on both devices. Press **Alt+T** from any GroovePuter page (except `SONG`, where `Alt+T` stores marker 4) to toggle **SEQTRAK STUDIO** (`HUB` / `MELODY` / `DRUMS`), or open `Fn+M → SEQTRAK`. You can also use `Alt+Tab` on a synth to reach `MIDI`, press `Enter` on the controller row and select `SEQTRAK MELODY` at the end of the menu. Under `PROJECT → MIDI → SEQTRAK Boot`, choose `OFF`, `HUB`, `MELODY` or `DRUMS` to launch directly after boot when the SEQTRAK profile is active.

`SYNTH A` starts on `S1` and `B` on `S2`. Each remembers its last part until restart. Cardputer keeps the Roll/List cursor per synth and part for the current connection, project number and pattern slot. A confirmed grid alignment can also return if the same anchor note is present. `[` and `]` cycle `HUB ↔ MELODY ↔ DRUMS`. `Alt+H` opens SEQTRAK help. `Esc` returns to your previous page. `CHECK DEVICE` takes priority over the remembered part.

| Key | Effect |
|---|---|
| ↑ / ↓ | Select an event in List |
| C | Cycle through chord notes from low to high (or sustained notes on an empty cell in Roll) |
| 1 / 2 / 3 | Read SYNTH 1, SYNTH 2 or DX on the connected SEQTRAK |
| R | Read the pattern again. CHANGED, STALE and TIMEOUT never trigger a page reload by themselves; after STOP SEQTRAK the pattern is read again once the SEQTRAK has stopped. |
| 4 or Alt+T on Cardputer | From the orange editor on `SYNTH A/B`, inspect SEQTRAK drums (`Esc` returns to the same melody). From other pages, `Alt+T` toggles SEQTRAK Studio. Finish or cancel any draft first. |
| [ / ] | Cycle `HUB ↔ MELODY ↔ DRUMS` inside SEQTRAK Studio (when no draft/modal is open) |
| Fn+1..0 | Internal mutes on HUB, MELODY, DRUMS and the rhythm browser (1/2 SYN-A/SYN-B, 3..0 drum voices, SP12 swaps 9/0): the normal global mute, with a toast such as `KICK MUTED` / `KICK ON`. While a rhythm is heard it is the audition mute (restored when hearing ends, scene not marked). Key repeat is ignored; no drafts, modals or SysEx are touched. Plain digits keep their meaning |
| Alt+H | Open contextual SEQTRAK Studio help |
| Esc | Cancel a draft/modal or leave SEQTRAK Studio |
| Space | Toggle GroovePuter transport and send MIDI Start/Stop when GroovePuter is master. With external clock follow, toggle output mute. |
| Alt+Space | Panic and stop the local transport |

## SDL simulator

| Key | Effect |
|---|---|
| 1 / 2 / 3 | Read the simulated SYNTH 1, SYNTH 2 or DX |
| V | Toggle Roll and List |
| ← / → | Move a sixteenth in Roll |
| F | Cycle Gate, Pitch and Velocity |
| Alt+← / Alt+→ | Adjust Gate by 120 Yamaha ticks, pitch by one semitone or velocity by one |
| Enter | Apply a single draft to the simulated device |
| I, then Enter | Preview and save a local Melody in the indicated free slot of the current synth |

In a chord, choose a specific note with C or select its List row before editing. Esc cancels a pending note edit. Import writes to the local project, even in the simulator.

## Cardputer

Use a copy of the project for your first write and stop both transports.

- 1 / 2 / 3 select SYNTH 1, SYNTH 2 or DX.
- V switches Roll and List. Up / Down in List selects an event.
- Left / Right moves the cursor in Roll. C cycles notes in the cursor cell.
- K aligns the grid to the selected note after confirmation; only confirm when the note starts on a grid line.
- I previews import into a free local melody slot; Enter confirms. Grid alignment is required. Turn off MIDI clock follow before importing.
- In Roll and List, `Alt+←` / `Alt+→` changes Gate by the step `G` selects (120, 10 or 1 ticks; `G` cycles 120 → 10 → 1). Use `Alt+E` (`NOTE SETTINGS`) to edit `PITCH`, `GATE`, `VEL` or `TIME`. If another field draft is active, press `Enter` to write or `Esc` to cancel first.
- Gate, Pitch, Velocity and Time drafts show inline before applying. Enter writes once. Esc cancels. Keep the selected project and pattern unchanged until VERIFIED.
- CHECK / VERIFY means the complete pattern is being read again. VERIFIED means the expected event and its neighbours matched. CHECK DEVICE means the outcome is unknown and requires inspection on SEQTRAK.
- Esc cancels before transmission. After transmission starts, an interruption can leave the outcome unknown.

RAW means the position origin has not been calibrated. The first write should be a length change on a single note in a copy of a project. Real hardware behaviour is not yet verified.

## Cardputer 0.9.48

AUTO? estimates grid phase when two or more distinct onsets agree modulo 120 ticks. A shared timing offset can be intentional. K confirms a known grid note for local import. RAW uses tick zero. The Roll shows the current bar, total bars and absolute step.

| Key | Effect |
|---|---|
| Enter on an empty step | Insert using the part's remembered note defaults (starts at MIDI note 60, velocity 100, release 64, gate 120; updated as notes are focused/edited). Checks the pattern and sends one change. |
| Alt+Enter | On an empty step: adds a note at once. On an occupied step: opens `NEW NOTE` prefilled from the note under the cursor; `Enter` inserts the changed note, `Esc` cancels, a same pitch shows `SAME NOTE OVERLAP`. |
| N | Stage a local pre-insert draft (`NEW`): adjust pitch (`↑/↓`/`A/Z`/`S/X`), gate (`Alt+←/→`), audition (`Q`), then press `Enter` to send one `0x72` insert or `Esc` to cancel. |
| M | Toggle key-lock & Scale-Fold (`KEY` vs `CHROMATIC`): when `KEY` is active on a non-chromatic project scale, pitch edits follow `ProjectKey::step` and Roll folds unused empty pitches. |
| Ctrl+Fn+C | Copy the whole melody (1/2/4/8 bars). `Ctrl+V` pastes it from the cursor step, replacing only the bars it covers; a kept note running into them is cut at their start; other bars stay. SEQTRAK: preview, `Enter` writes, `Esc` stops after the current write. Summary `PASTE OK i/t Sx Dy` (S shortened, D dropped; the local toast is `S` and `D0`). `NOTE PAST LOOP END` refuses a kept note running past the loop end. Details in the MANUAL. |
| Ctrl+C / Ctrl+V | Copy the current bar (also bridges Local SYNTH MELODY ↔ SEQTRAK MELODY and across S1/S2/DX/SAMPLER parts) and preview it in an empty destination bar. `Ctrl+Z`/`Ctrl+Y` undo/redo the preview; `Enter` writes notes one at a time with verification. `Esc` cancels the preview or stops a running paste. A stopped paste may have written some notes; inspect the reported count and refresh. |
| G | Toggle Gate fine/coarse step size between `120` ticks (1/16) and `1` tick. |
| L / Alt+L | Open a length proposal (`1/2/4/8` bars); the screen shows current and target lengths. After checking the proposal, `Enter` writes once with verification, and `Esc` cancels. Notes must fit; for a non-empty pattern align the grid with `K` first. Hardware acceptance remains separate. |
| J | Cycle Roll horizontal zoom across `1` / `2` / `4` bars. |
| Hold H | Show the two-line Roll shortcut hint bar without closing full-screen Roll. |
| Alt+E | Open `NOTE SETTINGS` modal (`PITCH`, `GATE`, `VEL` ±5 or `Ctrl+←/→` ±1, `TIME`). In the modal `GATE` and `TIME` move in ticks: `←/→` 10, `Ctrl+←/→` 1, `Alt+←/→` 120 (one 1/16 cell); `TIME` keeps the length and shows the cell and offset, e.g. `5 +3`. `Enter` writes the draft, `Esc` cancels, `Alt+E` closes. On an empty step it opens `NEW NOTE` (`PITCH`, `GATE`, `VEL`): `Enter` inserts the note, `Esc` or `Alt+E` closes with no write. |
| Aa / Ctrl+G | Length of the next new note: 1/32, 1/16, 1/8, 1/4, 1/2, 1 BAR, then wraps. It changes only the next insert, never a note already on the Melody. |
| Left / Right | Moves one step; wraps at the ends of the loop. Ctrl+Left/Right moves one bar and wraps the same way. |
| Q | Audition the focused note (or staged `N` draft) over USB MIDI when the reader is idle. |
| D | Copy the selected note by its duration rounded up to whole sixteenths. Preserve timing offset, pitch, velocities and gate. |
| Backspace | Delete the selected event. |
| Up/Down in Roll, Left/Right in List, A/Z | Raise/lower pitch by one semitone (or one scale step when `KEY` lock is enabled) |
| S/X | Raise/lower pitch by an octave |
| Ctrl+Left/Right | Move the cursor by one bar |
| Alt+Up/Down | Scroll pitch range in Roll; held, it repeats (SEQTRAK melody Roll only). `^N`/`vN` indicate off-window notes in the current bar |
| Alt+Left/Right | Adjust Gate of the selected note (`±120` ticks) in Roll or List |

Enter on a draft applies it once. D and Backspace show the target inline, then Enter applies or Esc cancels. Invalid previews report exact reasons (`END OF LOOP`, `SAME NOTE OVERLAP`, `MAX 127 NOTES`, `VALUE LIMIT`, `OUT OF RANGE`). New events must fit within the cycle, avoid same-pitch overlaps and keep the total at or below 127. CHECK DEVICE requires manual inspection before another edit.

SYNC and VERIFY keep the last view visible while reading. STALE or TIMEOUT retains the last available view, marked read-only. R requests a fresh copy. CHANGED indicates a notification from the instrument. When the SEQTRAK reports PLAY the screen shows STOP SEQTRAK; then, and only then, the transport status is polled about once a second (never during a write, paste or window; Esc or leaving the screen stops it) and the pattern is read again when the SEQTRAK has stopped. If the SEQTRAK does not answer the poll, the screen shows STALE again and the polling backs off. Otherwise no timer reopens the pattern. On refresh, the cursor follows the same event or stays on its step in Roll. In List, deletion selects the nearest remaining row.

## SEQTRAK HUB (Channels 1–11)

Open via `Fn+M → SEQTRAK → HUB`, `Alt+T` (when HUB was last open), `[ / ]` from Melody/Drums, or `PROJECT → MIDI → SEQTRAK Boot = HUB`.

| Key | Effect |
|---|---|
| ↑ / ↓ | Select SEQTRAK channel `CH01 KICK`..`CH11 SAMPLER` |
| Enter | Open the selected Drum lane (`CH01–CH07`) or Melody part (`CH08–CH10: S1/S2/DX`). `CH11 SAMPLER` is CC-only. |
| ← / → or - / = | Adjust tracked channel volume (`CC7`, ±5; hold `Ctrl` for ±1), shown as `SENT` |
| M | Toggle tracked channel mute (`CC23` 127/0), shown as `SENT` |
| [ / ] | Cycle `HUB ↔ MELODY ↔ DRUMS` |
| Esc or Alt+T | Return to the previous GroovePuter page |

## SEQTRAK drum patterns on Cardputer

From any DRUMS tab press **Alt+T** with both transports stopped. From the orange melody editor use **4** or **Alt+T**, or open a track from **SEQTRAK HUB** / `[` `]`. The grid displays all 7 tracks (`KICK`, `SNARE`, `CLAP`, `HAT1`, `HAT2`, `PERC1`, `PERC2`) across 16 steps of the active bar (up to 128 steps total), reading each lane sequentially (`...` pending, `N/A` unsupported, `ERR` failed with request address).

| Key | Effect |
|---|---|
| 1–7 or ↑ / ↓ | Select Kick, Snare, Clap, Hat 1 (`4`), Hat 2, Perc 1 or Perc 2 |
| ← / → | Inspect one step |
| Ctrl+← / Ctrl+→ | Jump one bar (16 steps). BAR shows current/total bars for this lane, STEP shows exact position/length |
| Ctrl+C / Ctrl+V | Copy the current 7-lane drum bar (hit, note, velocity, gate, timing) and open the verified paste preview (`PASTE BAR X -> BAR Y`) on the destination bar. `T` toggles timing (starts ON), `Enter` writes one verified step at a time, `Esc` stops after the current step. Locks are not copied; locked target steps are skipped |
| Alt+E | On a hit: `HIT TIMING` (Left/Right 10 ticks, Ctrl 1, Backspace centre). `Enter` writes once if changed, `Esc` closes. Not an Undo step; the timing write is not yet confirmed on real SEQTRAK hardware, try it on a copy of the project first |
| Enter | Add hit (`note=60, vel=100, gate=120`) on empty step or delete on hit (asks confirmation if custom/locked) |
| Backspace / Del | Delete hit on occupied step (asks confirmation if custom/locked) |
| Ctrl+R | Refresh only the selected drum track |
| R | Request all 7 drum tracks again |
| Alt+R, Aa or Opt | Open Rhythm Browser (the same keys close it while browsing; Aa/Opt do nothing in the preview, writing and summary screens) with a 7×16 miniature of the cursor bar. -/= shortens/extends the repeat range through bar 8. Short lanes never wrap. ↑/↓ rhythm, ←/→ variant, G/Alt+G group (the same rules as the local DRUMS browser; the position is remembered). 1..0 (or Fn+1..0) mutes SYN-A/SYN-B and the drum voices while hearing (toast, kept across restage, restored when hearing ends; without hearing: `SPACE HEAR, THEN 1-0 MUTE`). Space or Tab hears the rhythm on the SEQTRAK drum tracks (solo, no SysEx, no MIDI Start/Stop/Clock: the pattern stored in the SEQTRAK does not play), M toggles SOLO / WITH SONG, a change waits for the next bar; Enter, Esc, Aa, Opt, Alt+T, [ ], a lost USB link, a stopped transport or an external clock end it. Enter opens the 8->7 mapping preview (`OPS`, `MRG`, `SKIP`, `LCK`, `LEN!=16`, `OMIT:TIM/FX/PRB/VEL`) and sequential verified USB import |
| Space | Start/Stop transport (or toggle External Follow mute when synced to SEQTRAK clock) |
| [ / ] | Cycle `HUB ↔ MELODY ↔ DRUMS` (when no edit/import is in flight) |
| Esc or Alt+T | Return to the previous DRUMS tab, melody editor, or GroovePuter page |

When stopped under editing firmware, `ENT EDIT` allows step Add/Delete; during playback or in read-only builds `READ ONLY` blocks edits. The status line shows `<TRACK> STEP <step>/<len> P<slot> [TX|READ|CHG]`, or `ERR <HH>:<MM>:<LL>` on a failed request. A track assigned to SYNTH shows `N/A`.

SEQTRAK HUB CH11 SAMPLER — keys 1–7 queue audition notes 60–66 on channel 11. Hold a key to sustain its sample or loop. Releasing the key sends Note Off. Device playback remains to be verified.

# GENRE keys · 0.9.65-dev

Open with `Alt+V`. Check the line beside **G** before generating. **Enter** follows **APPLY** even when the G target is MELODY or TAKE.

| Key | Effect |
|---|---|
| ↑ / ↓, ← / → | Select a field, then change its value. `*` marks a difference from the active `SCENE`. |
| Tab, Esc | Tab opens GEN to set the target. Esc returns to GENRE. Tab again from GEN opens FEEL. |
| G | `STEPS 1B` replaces drums and A+B, or just A+B with `KEEP DRUMS`. `MELODY A/B` keeps steps and drums. `TAKE 4B` opens a draft while stopped. |
| Enter | Open the RECIPE list or KEY scale list. Elsewhere on GENRE and on GEN, run APPLY and send the sound preset when available. |
| M | Cycle `Profile only`, `New steps`, or new steps with the displayed BPM. On KEY, M changes scale instead. |
| P | Cycle STYLE through P1 (original), P2 (variation), P3 (transform). |
| ← / →, H on KEY | Change root immediately, or open harmony choices with H. |

`!` marks a tempo outside the suggested range. Browsing keeps the current BPM. `QUEUED` means new steps start at the next bar.

In a TAKE, `Enter` toggles KEEP (`#`) and OPEN (`.`). `G` rerolls open cells in enabled bars. `O` toggles a bar off or on. `Esc` opens the summary. Only kept cells go to SONG. See the [TAKE grid](src/ui/docs/keys.md#genre-take-grid).
