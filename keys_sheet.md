# GroovePuter · Cardputer ADV and SEQTRAK Studio

**Local MELODY A/B · ANSWER** — `Alt+F` from Notes (internal clock). Left/Right: change ending for the next response. Continue tries another scale step if skipping the tonic would repeat the original ending. WAIT ignores Enter. HEARD: press Enter again to keep it, Esc to cancel. Ctrl+Z undoes the take; Alt+Enter accepts the slot. Space stops; Alt+Space is Panic.

**Project DX · 0.9.78-rc.1** · `Fn+3` or `Alt+3` opens the [DX track](MANUAL.md#dx-midi-track). `Opt` or `Alt+R` switches between STEPS and MELODY. Use `Alt+O` on DX to toggle local sound. On MIDI, press `O` for ports, `M` for memory, `D` for timing, `P` for DSP or `C` for cores. On C, press `Enter` while stopped to change mode. Use `J` for DUAL timings, `K` for DETAIL voices and `T` for outgoing Clock. In HUB (`Fn+5`), select DX and use `Q..I` to switch slots and `B` to change banks. In SONG (`Fn+6`), use the same keys in the DX column between B and DR to assign a slot. In the project’s HUB OVERVIEW, `3` mutes DX and `-` lowers the selected local volume. [DX test guide](docs/testing/DX_MIDI_11.ru.md).

**A, B and DX** · From NOTES press `Tab` for LOCAL or `Alt+Tab` for MIDI. Left/right select, up/down change, `Ctrl` fine, `Esc` back. `Enter` opens SWEEP on MIDI or MORE on A/B LOCAL. In MORE, choose TYPE or PRESET with left/right, change with up/down and press `Enter` to apply.

**TILT** · Press `'` to set the current pose as zero and start sending MIDI CC. Choose A, B, DX or ALL in PERFORM → INPUT → TILT TARGET. Press `'` again to remove the offset from each synth.

**Project and Studio mutes.** `1` A, `2` B, `3` DX, `4` Kick, `5` Snare, `6` Clap, `7` Hat 1, `8` Hat 2, `9` Perc 1 and `0` Perc 2. Use plain digits in HUB OVERVIEW and `Fn+digit` in SEQTRAK Studio. In DRUMS (`Fn+4`), `V` changes the sound on one Perc step. For a split Perc 1 cell it selects a layer. `M` mutes that layer, `9` mutes both.

**DX output** · `NO ROUTE` means no pattern destination. `USB OFFLINE` and `DIN OPEN` describe the local ports. You can [export the Song](docs/user/MIDI_SETUP.md#export-the-committed-song) in any of these states. On **Export MIDI**, press `Enter` to review the first map and again to write the file.

**Clock input** · `Alt+Y` opens TEMPO. Press `Y` to cycle INTERNAL → USB → DIN, or use Down and Left/Right. In MIDI Player, `C` cycles the source and `G` controls FOLLOW when external. Press `D` to check the selected input and ignored messages. [Clock setup](docs/user/MIDI_SETUP.md#clock-input).

[USB setup and first read](docs/user/MIDI_SETUP.md#first-seqtrak-read) · [GENRE keys](#genre-keys) · [All local keys](src/ui/docs/keys.md) · [Automatic SONG page changes](docs/SONG_PAGE_QUICKSTART.md#play-across-pattern-pages) · [Recovery](docs/user/TROUBLESHOOTING.md)

**Stop both transports and use a copy of your Yamaha project.** `Enter` can immediately insert a note or change a drum hit. Local Undo cannot restore a device write.

**PERFORM → INPUT → MIDI IN** — Left/Right enables input. Enter opens [MIDI Learn](docs/user/LIVE_MIDI_075.md). Use Up/Down for K1–K4, Left/Right for a destination, B for the bank, Tab for SYN A/B and P for CUSTOM/GROOVEFM. Press Enter and turn a knob. Confirm Master or conflicts with Enter. X clears one row. Esc cancels or closes. Cross the displayed value for pickup.

**Live shortcuts** — B on PROJECT → MIDI → MIDI Input toggles BLE. Enter on LISTEN CH opens MULTI. In Learn, R/D arms all rows or one row, L sets length, V toggles play, U undoes and F opens FX. On A/B, Tab → Enter → S opens sounds from NOTES. TB303 LOCAL uses L and J/K for glide. SONG → Z opens LIVE. Alt+Space triggers Panic.

## Open the right part

| From | `Alt+T` opens |
| --- | --- |
| SYNTH A / B | The active pattern's MIDI destination, normally S1 / S2 |
| DRUMS → GRID | The matching drum lane and step |
| DRUMS → SOUND / SAMPLES | HUB / HUB on SAMPLER |
| OVERVIEW | HUB on the selected channel |
| SONG | **Stores marker 4.** Open Studio with `Fn+M → SEQTRAK` instead. |

Press `Alt+T` again to return to the local cursor. No notes are copied. Finish or cancel drafts first. For `NO ROUTE` choose a channel in `Fn+M → SEQTRAK → HUB`. `[` and `]` cycle HUB, MELODY and DRUMS. `Alt+H` opens contextual help. `Esc` backs out one level.

In **PROJECT → MIDI → SEQTRAK Boot** choose OFF, HUB, MELODY or DRUMS to set the launch view for the SEQTRAK profile. Cardputer remembers the Roll/List cursor per synth and part for the current connection, project and pattern slot. It can restore confirmed grid alignment when the anchor note remains. `CHECK DEVICE` takes priority over the remembered part.

## Inspect a melody

On local SYNTH A/B, `Opt` or `Alt+R` switches between the 16 steps and Melody. The local Piano Roll keeps 12 pitch rows (one octave), transport, tabs, shortcuts and numbered mutes on screen. In `C2 L0.7 V112 ACC CUT`, C2 has a set length of 0.7 sixteenth notes and a velocity of 112. ACC marks an accent. SLD means slide and A+S means both accent and slide. CUT means the next note stops it early. In Song mode a temporary switch to STEPS lasts until the next Song selection. Use `Opt` on the SONG cell to store that choice for the row.

When you use `Alt+T` from a local melody, the linked SEQTRAK Roll opens a 17-row grid. Direct entry to Studio and entry from STEPS use a compact grid with the transport visible. In the linked Roll, `Alt+E` makes room for the note fields. `Esc` cancels the draft and restores the full grid.

In the local Melody Roll, use `Alt+J` to zoom between one, two and four bars, up to the phrase length. Plain `J` joins notes locally and changes zoom in SEQTRAK. The labels `GP MUTE`, `HEAR` and `SQ MUTE` distinguish a local track, temporary listening and a device request. In HUB, `--` means unknown. `REQUESTED` identifies a value sent to the device without readback.

- `Alt+U` opens LIVE CONTROL on project pages. `Ctrl+1..0` toggles temporary mutes. Hold `1..0` for solo or `Q/W/E/R` for a macro punch. Release to restore the preceding mix or macro values. Closing the panel or leaving the page clears temporary overrides. Use `Space` for normal transport and `Alt+Space` for emergency Panic.
- Capture the loop in SONG with `C` while Song mode is off.
- DRUMS → SOUND has SWING and HUMAN. Manual swing delays steps 2, 4, … across all lanes. Enter restores AUTO.
- MIDI Player: `Enter` plays the selected file, `Space` pauses. Sound needs a USB or DIN instrument. A crossed-out track has no output: `H` chooses one, `M` sends all channels (RAW).
- MIDI Player `D` shows the active profile and clock, USB mount flag (`M`), TX/RX, rejected sends, busy/stall counts and the file queue (`Q`). `DIN OPEN` means the local output is open. The cable and receiver cannot be detected.

| Key | Effect |
|---|---|
| ↑ / ↓ | Select an event in List |
| C | Cycle through chord notes from low to high (or sustained notes on an empty cell in Roll) |
| 1 / 2 / 3 | Read SYNTH 1, SYNTH 2 or DX on the connected SEQTRAK |
| R | Read the pattern again. CHANGED, STALE and TIMEOUT never trigger a page reload by themselves; after STOP SEQTRAK the pattern is read again once the SEQTRAK has stopped. |
| 4 on Cardputer | Inspect SEQTRAK drums from Melody. Esc returns to the same melody. Alt+T leaves Studio. |
| [ / ] | Cycle `HUB ↔ MELODY ↔ DRUMS` inside SEQTRAK Studio (when no draft/modal is open) |
| Fn+1..0 | Internal mutes on HUB, MELODY, DRUMS and the rhythm browser (1/2/3 A/B/DX, 4..0 drums on every kit). A toast identifies the voice, for example `KICK MUTED` or `KICK ON`. While a rhythm is heard it is the audition mute (restored when hearing ends, scene not marked). Key repeat is ignored; no drafts, modals or SysEx are touched. Plain digits keep their meaning |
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

## Editing a device melody

AUTO? estimates grid phase when two or more distinct onsets agree modulo 120 ticks. A shared timing offset can be intentional. K confirms a known grid note for local import. RAW uses tick zero. The Roll shows the current bar, total bars and absolute step.

| Key | Effect |
|---|---|
| Enter on an empty step | Insert using the part's remembered note defaults (starts at MIDI note 60, velocity 100, release 64, gate 120; updated as notes are focused/edited). Checks the pattern and sends one change. |
| Alt+Enter | On an empty step: adds a note at once. On an occupied step: opens `NEW NOTE` prefilled from the note under the cursor; `Enter` inserts the changed note, `Esc` cancels, a same pitch shows `SAME NOTE OVERLAP`. |
| N | Stage a local pre-insert draft (`NEW`): adjust pitch (`↑/↓`/`A/Z`/`S/X`), gate (`Alt+←/→`), audition (`Q`), then press `Enter` to send one `0x72` insert or `Esc` to cancel. |
| M | Toggle key-lock & Scale-Fold (`KEY` vs `CHROMATIC`): when `KEY` is active on a non-chromatic project scale, pitch edits follow `ProjectKey::step` and Roll folds unused empty pitches. |
| Ctrl+Fn+C | Copy the whole melody (1/2/4/8 bars). `Ctrl+V` previews at the cursor. On SEQTRAK, `OLD n NEW m` counts removals and additions. Shortening a held destination note is a separate edit, so even `OLD 0` can be `READ ONLY`. If the plan would remove or shorten existing notes, press `Esc` and choose empty bars. For additions only, `Enter` writes and verifies each note. `Esc` stops after the current write. Earlier additions remain. After `CHECK DEVICE` inspect the instrument and press `R` to read again. Copies over 127 notes are refused. |
| Ctrl+C / Ctrl+V | Copy the current bar (also bridges Local SYNTH MELODY ↔ SEQTRAK MELODY and across S1/S2/DX/SAMPLER parts) and preview it in an empty destination bar. `Ctrl+Z` undoes the preview. `Fn+Ctrl+Z` or `Ctrl+Y` restores it. `Enter` writes notes one at a time with verification. `Esc` cancels the preview or stops a running paste. A stopped paste may have written some notes; inspect the reported count and refresh. |
| G | Cycle the Gate step through 120, 10 and 1 Yamaha ticks. One sixteenth equals 120 ticks. |
| L / Alt+L | Open a length proposal (`1/2/4/8` bars); the screen shows current and target lengths. After checking the proposal, `Enter` writes once with verification, and `Esc` cancels. Notes must fit; for a non-empty pattern align the grid with `K` first. Hardware acceptance remains separate. |
| J | Cycle Roll horizontal zoom across `1` / `2` / `4` bars. |
| Hold H | Show the Roll shortcuts while keeping the selected note in view. |
| Alt+E | Open `NOTE SETTINGS` modal (`PITCH`, `GATE`, `VEL` ±5 or `Ctrl+←/→` ±1, `TIME`). In the modal `GATE` and `TIME` move in ticks: `←/→` 10, `Ctrl+←/→` 1, `Alt+←/→` 120 (one 1/16 cell); `TIME` keeps the length and shows the cell and offset, e.g. `5 +3`. `Enter` writes the draft, `Esc` cancels, `Alt+E` closes. On an empty step it opens `NEW NOTE` (`PITCH`, `GATE`, `VEL`): `Enter` inserts the note, `Esc` or `Alt+E` closes with no write. |
| Aa / Ctrl+G | Length of the next new note: 1/32, 1/16, 1/8, 1/4, 1/2, 1 BAR, then wraps. It changes only the next insert, never a note already on the Melody. |
| Left / Right | Moves one step; wraps at the ends of the loop. Ctrl+Left/Right moves one bar and wraps the same way. |
| Q | Audition the focused note (or staged `N` draft) over USB MIDI when the reader is idle. |
| D | Preview a duplicate after the selected note's duration, rounded up to whole sixteenths. `Enter` confirms. `Esc` cancels. |
| Backspace | Preview deletion of the selected event. `Enter` confirms. `Esc` cancels. |
| Up/Down in Roll, Left/Right in List, A/Z | Raise/lower pitch by one semitone (or one scale step when `KEY` lock is enabled) |
| S/X | Raise/lower pitch by an octave |
| Ctrl+Left/Right | Move the cursor by one bar |
| Alt+Up/Down | Scroll the Roll pitch range. Hold to repeat. Arrows indicate notes outside the view. The linked Roll also shows counts. |
| Alt+Left/Right | Adjust the selected note's Gate in Roll or List by the step chosen with `G`. |

Enter on a draft applies it once. D and Backspace show the target inline, then Enter applies or Esc cancels. Invalid previews report exact reasons (`END OF LOOP`, `SAME NOTE OVERLAP`, `MAX 127 NOTES`, `VALUE LIMIT`, `OUT OF RANGE`). New events must fit within the cycle, avoid same-pitch overlaps and keep the total at or below 127. CHECK DEVICE requires manual inspection before another edit.

SYNC and VERIFY keep the last view visible while reading. STALE or TIMEOUT retains the last available view, marked read-only. R requests a fresh copy. CHANGED indicates a notification from the instrument. When the SEQTRAK reports PLAY the screen shows STOP SEQTRAK; then, and only then, the transport status is polled about once a second (never during a write, paste or window; Esc or leaving the screen stops it) and the pattern is read again when the SEQTRAK has stopped. If the SEQTRAK does not answer the poll, the screen shows STALE again and the polling backs off. Otherwise no timer reopens the pattern. On refresh, the cursor follows the same event or stays on its step in Roll. In List, deletion selects the nearest remaining row.

## SEQTRAK HUB (Channels 1–11)

Open via `Fn+M → SEQTRAK → HUB`, `Alt+T` from OVERVIEW, `[ / ]` from Melody/Drums, or `PROJECT → MIDI → SEQTRAK Boot = HUB`.

| Key | Effect |
|---|---|
| ↑ / ↓ | Select SEQTRAK channel `CH01 KICK`..`CH11 SAMPLER` |
| Enter | Open DRUMS on CH01–07 or MELODY on CH08–11 (S1, S2, DX, SAMPLER). |
| 1–7 on CH11 | Audition the seven samples. Release the key to send Note Off. |
| ← / → or - / = | Request volume (CC7), ±5 or ±1 with `Ctrl`. For unknown volume, check the proposed value and press again to confirm. |
| M | Request mute (CC23). When the state is unknown, `SET MUTE ON? AGAIN` asks for confirmation. |
| [ / ] | Cycle `HUB ↔ MELODY ↔ DRUMS` |
| Esc or Alt+T | Return to the previous GroovePuter page |

`--` and `NO CC DATA` mean the current value is unknown. `VOL REQUESTED`, `MUTE REQUESTED` and `REQUESTED` show the last requests without readback. `MIDI BUSY - RETRY` means the new request was rejected. Wait for the transfer to finish before retrying.

## SEQTRAK drum patterns on Cardputer

**Use a spare project.** Bar paste and rhythm import can add centered hits. Any required removal or replacement blocks the entire plan. Manual single-hit edits still write directly. After an interruption inspect the instrument and press `R` before retrying.

From GRID press **Alt+T** with both transports stopped. SOUND opens HUB. SAMPLES selects SAMPLER. From the melody editor use **4**, or open a track from **SEQTRAK HUB** / `[` `]`. The grid displays all 7 tracks (`KICK`, `SNARE`, `CLAP`, `HAT1`, `HAT2`, `PERC1`, `PERC2`) across 16 steps of the active bar (up to 128 steps total), reading each lane sequentially (`...` pending, `N/A` unsupported, `ERR` failed with request address).

| Key | Effect |
|---|---|
| 1–7 or ↑ / ↓ | Select Kick, Snare, Clap, Hat 1 (`4`), Hat 2, Perc 1 or Perc 2 |
| ← / → | Inspect one step |
| Ctrl+← / Ctrl+→ | Jump one bar (16 steps). BAR shows current/total bars for this lane, STEP shows exact position/length |
| Ctrl+C / Ctrl+V | Copy all seven lanes and preview the destination bar. Locked targets are skipped. Timing stays off. `Enter` confirms additions. `Esc` stops after the current step. Earlier writes remain. |
| Alt+E | `HIT TIMING READ ONLY`. Microtiming writes are disabled. |
| Enter | Add hit (`note=60, vel=100, gate=120`) on empty step or delete on hit (asks confirmation if custom/locked) |
| Backspace / Del | Delete hit on occupied step (asks confirmation if custom/locked) |
| Ctrl+R | Refresh only the selected drum track |
| R | Request all 7 drum tracks again |
| Alt+R, Aa or Opt | Open Rhythm Browser (the same keys close it while browsing; Aa/Opt do nothing in the preview, writing and summary screens) with a 7×16 miniature of the cursor bar. -/= shortens/extends the repeat range through bar 8. Short lanes never wrap. ↑/↓ rhythm, ←/→ variant, G/Alt+G group (the same rules as the local DRUMS browser; the position is remembered). 1..0 (or Fn+1..0) mutes SYN-A/SYN-B and the drum voices while hearing (toast, kept across restage, restored when hearing ends; without hearing: `TAB HEAR, THEN 1-0 MUTE`). Space or Tab hears the rhythm on the SEQTRAK drum tracks (solo, no SysEx, no MIDI Start/Stop/Clock: the pattern stored in the SEQTRAK does not play), M toggles SOLO / WITH SONG, a change waits for the next bar; Enter, Esc, Aa, Opt, Alt+T, [ ], a lost USB link, a stopped transport or an external clock end it. Enter opens the 8->7 mapping preview (`OPS`, `MRG`, `SKIP`, `LCK`, `LEN!=16`, `OMIT:TIM/FX/PRB/VEL`) with SQ project and pattern numbers in track order (– skips a lane). Check the destination. Enter again starts verified USB import when stopped with `REMOVE 0`. `PLAN UPDATED` requires a fresh confirmation. |
| Space | Start/Stop transport (or toggle External Follow mute when synced to SEQTRAK clock) |
| [ / ] | Cycle `HUB ↔ MELODY ↔ DRUMS` (when no edit/import is in flight) |
| Esc | Close one level. After 4, return to Melody. |
| Alt+T | Leave Studio for the original GroovePuter page when no edit is pending. |

When stopped under editing firmware, `ENT EDIT` allows step Add/Delete; during playback or in read-only builds `READ ONLY` blocks edits. The status line shows `<TRACK> STEP <step>/<len> P<slot> [TX|READ|CHG]`, or `ERR <HH>:<MM>:<LL>` on a failed request. A track assigned to SYNTH shows `N/A`.

SEQTRAK HUB CH11 SAMPLER — keys 1–7 queue audition notes 60–66 on channel 11. Hold a key to sustain its sample or loop. Releasing the key sends Note Off. Device playback remains to be verified.

## GENRE keys

`Alt+V` opens GENRE. On KEY use Left/Right for the root and `M` for the scale. Choose PROFILE ONLY before applying a profile. Check +SOUND and the output route before confirming a sound preset. The old automatic fill, JAM, TAKE, HELPER replies and DEVELOP requests are disabled. Existing accepted parts remain playable and editable.

### INPUT 2/3

`Tab` opens the manual MIDI GRAB defaults. Use Up/Down to select TARGET or GRAB LENGTH and Left/Right to choose A/B or 1/2/4/8 bars. Press `Tab` again for FEEL or `Esc` for GENRE. The page is inside GENRE. `Fn+M` → GENERATE [OFF] opens the same device setting as PROJECT → DEVICE → Generation. ATLAS 4 has no verified data in this build. A project cannot turn it on.
## Local SYNTH MELODY

**MELODY on A, B and DX.** Put the cursor at one corner and press `Ctrl+B`. Extend the solid frame with the arrows. `Ctrl+Left/Right` steps across bars. The selection includes notes whose attacks and pitches are inside it. A long note that began to the left stays put. `A/Z` walks the key, `Ctrl+Up/Down` moves by semitones, `S/X` moves by octaves and Backspace deletes the selected attacks. `Ctrl+A` selects the entire bar. `Alt+J` zooms the local Roll through 1, 2 and 4 bars. Plain `J` joins notes.

Use `Ctrl+C` to copy or `Ctrl+X` to move. Aim the broken outline with the arrows. `Ctrl+V` commits the preview and `Esc` cancels without cutting the source. A conflict, an incompatible clipboard or a note outside the phrase stops the operation. `Ctrl+Fn+C` is for a whole Melody.

**STEPS on A, B and DX.** Leave NOTE ENTRY. Press `L` for PAIR. Use `Ctrl+A` → `Ctrl+C` → Down → `Ctrl+V` to copy all 16 steps to the next slot. No intermediate Esc is needed. Check the destination before replacing its steps. Use `Ctrl+arrows` for a smaller region. At the last slot, move back to a slot with a neighbour.

**History.** Use `Ctrl+Z` for Undo and `Fn+Ctrl+Z` or `Ctrl+Y` for Redo. Hold the modifiers, then tap and release Z once per edit. Four reversible local edits fit in memory. A block counts as one. A new edit discards the redo branch. A single retained edit also supports the earlier toggle. Loading another project clears history. Leaving a working Melody can drop history that requires that slot. Use `V` for the last looper pass and Save As to keep an independent project. Device writes have no local Undo.
**Alt+I** (stopped): arm or disarm playback of the saved Melody without changing
the Working variant. **Space** plays; stopping returns to Working.
See [local Melody comparison](docs/local-melody-compare.md).
