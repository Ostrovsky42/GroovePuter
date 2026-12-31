# GroovePuter Key Map — Cardputer ADV · v0.9.78-rc.1

This key map covers the DX hardware candidate. Press `Alt+H` for help on the current page. Use `Tab` to jump between sections, `Up/Down` to scroll and `Esc` to close.

### DX track

Open DX with `Fn+3` or `Alt+3`. You can edit, save and export without a MIDI route. For live playback, enable INT + MIDI with SEQTRAK (CH10) or REAPER (CH3). DX has 16 slots shared across all pattern pages. Press `Alt+O` on DX to toggle the local TB-303. After a reboot the local voice is off. It plays the highest chord note while MIDI carries the whole chord.

| In DX | Action |
| --- | --- |
| `Q..I`, `B` | Select a slot outside NOTE ENTRY. Toggle bank A (01–08) or B (09–16) |
| `Ctrl+1` / `Ctrl+2` | Select bank A / B |
| Arrows, `Enter`, Backspace | Move through the 16 steps, toggle a note, clear a step |
| `A/Z`, `S/X` | Raise/lower a semitone or an octave |
| `N` | Toggle NOTE ENTRY. `A..L` and `Q..P` enter pitches, `-/=` change octave and `Enter` advances |
| `Alt+E` on STEPS | Edit VEL (1–127) or GATE (1–24 ticks). Backspace resets a field, Ctrl+Backspace resets both |
| `Ctrl+arrows`, `Ctrl+A` | Select an area or all steps |
| `Ctrl+C/V`, `Ctrl+Z/Y` | Copy/paste, Undo/Redo |
| `Opt` / `Alt+R`, `Alt+N` | Switch STEPS ↔ MELODY or start a fresh Melody |
| `Enter`, `Alt+E`, `Alt+Left/Right` in MELODY | Insert a note, edit its settings or change its length |
| `Tab` / `Alt+Tab` | From NOTES, open LOCAL / MIDI. On MIDI, `Enter` opens SWEEP, `O` checks ports and `M` shows memory use |
| `A/Z`, `S/X`, `D/C`, `F/V` on LOCAL | Adjust local DX cutoff, resonance, envelope amount and decay. Left/right select, up/down adjust, Ctrl makes fine changes, Ctrl+R resets the selected knob. Save the project to keep the tone. Knobs do not switch local playback on or send MIDI CC |
| Arrows on an empty MELODY | Left/right choose the step, up/down choose pitch. The outlined note is a preview until Enter |
| `D`, `P`, `C` on the MIDI tab | Timing, audio breakdown or core usage. On C, press `Enter` while stopped to change SERIAL / DUAL / DETAIL |
| `J`, `K`, `T` on the MIDI tab | DUAL timings, individual drum timings in DETAIL or outgoing Clock |
| `3` | Mute or unmute DX |
| `Alt+M` | Switch PATTERN/SONG playback |

In HUB (`Fn+5`), select DX and press `Q W E R T Y U I` for slots 1–8. `B` changes bank. In pattern playback the new slot starts on the next bar.

Press `Fn+6` for [SONG](#song). In ALL view (A, B, DX, DR), select the DX column and use `B` and `Q..I` to link a slot. Backspace unlinks it. `Enter` opens the assigned slot or, on a blank cell, the current DX slot.

On MIDI, press `O` to see the destination or `NO ROUTE`. Check the [port status](../../../docs/user/MIDI_SETUP.md#dx-output-status) there. `USB OFFLINE` means USB output is unavailable. `DIN OPEN` confirms only that the local port is open. `NEXT` marks a pending MIDI OUT change.

## First Five Minutes

Start with [your own part](../../../docs/user/QUICKSTART.md). `Space` plays or stops the active transport. `Fn+7` opens PERFORM for recording. `Fn+M` opens the workspace launcher. `Alt+H` shows page help. `D` on SONG repeats a linked row. MATERIAL BANK keeps `D` as derive.

**MELODY on A, B and DX.** Put the cursor at one corner and press `Ctrl+B`. Extend the solid frame with the arrows. `Ctrl+Left/Right` steps across bars. The selection includes notes whose attacks and pitches are inside it. A long note that began to the left stays put. `A/Z` walks the key, `Ctrl+Up/Down` moves by semitones, `S/X` moves by octaves and Backspace deletes the selected attacks. `Ctrl+A` selects the entire bar. `Alt+J` zooms the local Roll through 1, 2 and 4 bars. Plain `J` joins notes.

Use `Ctrl+C` to copy or `Ctrl+X` to move. Aim the broken outline with the arrows. `Ctrl+V` commits the preview and `Esc` cancels without cutting the source. A conflict, an incompatible clipboard or a note outside the phrase stops the operation. `Ctrl+Fn+C` is for a whole Melody.

**STEPS on A, B and DX.** Leave NOTE ENTRY. Press `L` for PAIR. Use `Ctrl+A` → `Ctrl+C` → Down → `Ctrl+V` to copy all 16 steps to the next slot. No intermediate Esc is needed. Check the destination before replacing its steps. Use `Ctrl+arrows` for a smaller region. At the last slot, move back to a slot with a neighbour.

**History.** Use `Ctrl+Z` for Undo and `Fn+Ctrl+Z` or `Ctrl+Y` for Redo. Hold the modifiers, then tap and release Z once per edit. Four reversible local edits fit in memory. A block counts as one. A new edit discards the redo branch. A single retained edit also supports the earlier toggle. Loading another project clears history. Leaving a working Melody can drop history that requires that slot. Use `V` for the last looper pass and Save As to keep an independent project. Device writes have no local Undo.
## Workflows

```text
PERFORM:  MIDI KEYBOARD -> MIDI PLAYER
GENERATE: GENRE -> FEEL
HUB:      OVERVIEW -> SYNTH A -> SYNTH B -> DX -> DRUMS
SONG:     SONG -> MATERIAL -> MATERIAL BANK
SETTINGS: PROJECT / SETUP
```

INPUT 2/3 is a panel inside GENRE. `Tab` moves from GENRE to INPUT, then FEEL.

There are **13 active pages**. Persisted `GENERATION` and `TEXTURE` IDs resolve to
FEEL. Persisted standalone Synth SOUND IDs resolve to their owning Synth A/B page;
press `Tab` on NOTES for sound editing and `Enter` on LOCAL for MORE.

## Global navigation

| Key | Action |
|---|---|
| `Alt+H` | Toggle page-aware help |
| `Ctrl+Z` | Undo last retained Pattern / Song / Phrase edit, up to four levels |
| `Fn+Ctrl+Z` or `Ctrl+Y` | Redo a retained edit |
| `Fn+M` | Workspace launcher |
| `Fn+Tab` | Next workflow |
| `[` / `]` | Previous / next page inside workflow |
| `Fn+[` / `Fn+]` | Previous / next workflow |
| `Alt+[` / `Alt+]` | Previous / next pattern page |
| `Alt/Fn+1..0` | Direct page jump, see below |
| `Space` | Active transport unless the page consumes it; while following MIDI IN, mute/unmute GroovePuter |
| `Alt+P` | MIDI Player |
| `Alt+Y` | TEMPO: project BPM and MIDI clock source; also Fn+M -> TEMPO |
| `Ctrl+=` / `Ctrl+-` | BPM +1 / -1 (`Alt+=` / `Alt+-` by 5), toast `BPM 128`; a page that owns the key keeps it (for example, PERFORM octave) |
| `Alt+K` | SAMPLER |
| `Alt+V` | GENRE |
| `Alt+W` | Toggle the local audio trace |
| `Alt+X` | LiveMix ON/OFF |
| `Alt+U` | Open/close LIVE CONTROL for project tracks (not MIDI Player) |
| `Alt+M` | Song mode ON/OFF |
| `Alt+\` | Theme: `CLEAN` <-> `CYBER` (the key shows the name) |

Hard-global Alt shortcuts are handled before page-local input. Outside those reserved chords, the active page gets first refusal before late global fallbacks.

`Alt/Fn+digit` normally jumps to one page per digit. In SEQTRAK Studio, `Fn+digit` controls local mutes. Use `Fn+M` for the launcher.

| Digit | Page | Digit | Page |
|---|---|---|---|
| `1` | SYNTH A | `6` | SONG |
| `2` | SYNTH B | `7` | PERFORM (MIDI KEYBOARD) |
| `3` | DX | `8` | MIDI PLAYER |
| `4` | DRUMS | `9` | GENRE |
| `5` | HUB OVERVIEW | `0` | PROJECT |

**Project mutes.** Open HUB OVERVIEW with `Fn+5`. Tap `1` for A, `2` for B or `3` for DX. Keys `4 5 6 7 8 9 0` follow the drum lanes. An underline marks a muted track. Press its key again to restore it. Hold `Fn` or `Alt` before a digit to change pages. `-` lowers the selected track’s volume in HUB.

LIVE CONTROL, audition and Studio `Fn+digit` follow this order on all kits. In PERFORM and NOTE ENTRY, `-` changes octave. In a value editor it can decrement the selected field.

PROJECT also opens from `Fn+M`. To open MATERIAL, press `Fn+M`, select SONG with up/down and MATERIAL with left/right, then press `Enter`. MATERIAL BANK is in the same group. Use the GENERATE group for FEEL.

On MIDI PLAYER, plain `1..9` mute audible MIDI tracks and `0` does nothing. Browsing files never mutes tracks. `Fn+digit` and `Alt+digit` jump between pages. For example, `Fn+1` opens SYNTH A, `Fn+0` opens PROJECT, `Fn+7` opens PERFORM and `Fn+8` stays on the player.

When renaming a MIDI file in PLAYER or PROJECT → IMPORT MIDI, plain digits, `C`, `G`, `H` and Space type characters. `Fn+digit` and `Alt+digit` leave the name and page unchanged.

## LIVE CONTROL

`Alt+U` opens a modal performance panel on a project page. It uses the ten existing
project tracks and the four temporary sequenced-material macros. MIDI Player tracks
still use their own mixer. Close other modal menus before opening Live Control.

| Key | Action |
|---|---|
| `1..0` held | Solo one or more tracks; release restores the preceding live mix |
| `Ctrl+1..0` | Toggle a track in the live mix; does not change saved project mutes |
| `A/S/D/F` | Recall mix group 1–4; empty slots leave the current mix unchanged |
| `Ctrl+A/S/D/F` | Store the underlying live mix in group 1–4 |
| `Q/W/E/R` held | Punch in TENSION / ENERGY / SPACE / MUTATION; release restores the underlying macro values |
| `Up/Down`, `Left/Right` | Select macro, adjust by 5 (−100..100) |
| `Enter` | Reset focused macro to zero |
| `Z/X/C/V` | Recall macro preset 1–4 |
| `Ctrl+Z/X/C/V` | Save underlying macro values to preset 1–4 (inside this panel only) |
| `T` held | TILT clutch on supported Cardputer builds; release returns CC offsets to baseline |
| `Space` | Project play/stop; under external sync, existing follow-mute action |
| `Esc` / `Alt+U` | Close and release temporary overrides |

The group and macro slots are unassigned on startup and live in RAM. Mix overrides end
on close or transport stop; the project's own mutes stay as they were. Macro edits and
preset recall remain the session's macro baseline, while punch-in values never survive
release/close. The key order is the same for every drum kit, including SP12.
A different page or emulator focus loss closes the panel. When latched TILT
is already enabled, clutch leaves it unchanged. No new project fields, DSP effects or
SMF mixer changes are introduced. See [acceptance procedure](../../../docs/testing/LIVE_CONTROL_ACCEPTANCE.md).

## MIDI KEYBOARD / PERFORM

| Key | Action |
|---|---|
| `QWERTYUIOP` | Upper scale-aware manual |
| `ASDFGHJKL` | Lower manual |
| `N` | NOTE mode ON/OFF |
| `\` | Cycle output target |
| `,` / `.` | Previous / next scale on SDL/external keyboard; Cardputer uses PERFORMANCE TOOLS -> KEY -> SCALE with Left/Right |
| `-` / `=` | Octave down / up |
| `Tab` | Open PERFORMANCE TOOLS (or cycle context when open) |
| `Z` / `C` / `V` / `B` / `Del` | LOOPER: REC-DUB / PLAY-STOP / UNDO / HOLD / CLEAR (see LOOPER below) |
| `M` | LOOPER: active layer 1 / 2 (REC-DUB, HOLD, CLEAR, MUTE act on it) |
| `X` | Panic: live notes off, HELPER silenced, the LOOPER stops (its notes are kept) |
| `'` | TILT on / off: device motion as CC to the synths (works from any page that does not use the key; off after a restart; settings in INPUT) |
| `Ctrl+Z` | LOOPER undo while it has something to undo (it takes the key first); otherwise the usual `UNDO: EMPTY / NOT HERE` |

### LOOPER

Choose SYN A, SYN B, DX or DRUMS on the KEY page. Use `Alt+O` for internal sound.
On DX this enables its 303 voice. In LOOP, keep `LOOP CH` at `TARGET`
to hear the chosen part. An explicit channel from CH1 to CH16 sends the loop to MIDI.
The target is fixed when you arm the take. Choose `LOOP BARS` 1/2/4/8 and use one bar for drums.
The `N/192` counter shows used events. Choose `LAYER` and use `MUTE LAYER`
to leave it out of playback and transfer.

Press `Z` and wait for the one-bar `COUNT IN`. Play the first pass and listen as
it repeats. Turn on `CLICK` for a continuing metronome. Neither click enters the take.
Use `Z` for a dub, `V` to undo the last pass and `C` to play or stop.
`M` changes layers, `B` holds a layer, `Del` clears it and `X` stops sounding notes.
A held layer displays `LOOP: HOLD, B TO RELEASE`. Recordings stay in memory until transferred.

Select `REC` before arming. KEYS captures key presses. SOUND captures the notes
played by chords and the arpeggiator. Both record starts and ends on a grid of 1/6 of a sixteenth
(96 ticks per bar). It preserves 1/16T, 1/32 and 1/8T. Two strikes of the same key
within one tick cannot be separated. `QUANTIZE` starts at 0% and moves attacks
towards the nearest sixteenth in 10% steps. Return to 0% to hear the original timing.
The raw take stays intact. The two layers and Undo share 192 events.
A playback plan holds 32 simultaneous notes. A Melody holds at most 128 events.

Use the last row of LOOP. For synths, `TO MELODY` takes the audible layers.
With A or B selected, left/right changes the destination. An unsaved working
Melody blocks replacement. For DX or `TO DRUMS`, stop the transport first.
A drum transfer replaces the selected pattern, including groove and automation.
It needs one bar with at most one hit per lane and sixteenth.
Press Enter, check the target, then press Enter again within four seconds.
Use Ctrl+Z on the destination page to undo. For A or B press Alt+Enter in the
synth editor to keep the working Melody. Save the project before switching off.

With `QUANTIZE` at 0%, transfer keeps the recorded timing at four Melody ticks
per loop tick. A note ends at the loop boundary or the next strike of the same key,
whichever comes first. Muted layers, held keys and undone notes are skipped.

The older `LOOP: HELPER OFF FIRST` warning belongs to sessions with a reply in progress. Automatic replies are disabled in this build.

Two layers share the 192 notes and one length. `M` picks the active layer (not
during the first REC pass; it ends a DUB first). `Z` records and dubs into the
active layer only: a note never replaces or hides a note of the other layer.
`B` (or the `HOLD LAYER` row) holds the active layer, `Del` clears it (the other layer plays on),
`MUTE LAYER` silences it at once. `V` undoes the last unit, whatever layer it was in,
unless that layer is held.

`LOOP BARS` keeps the notes: longer repeats the loop to fill the new length
(1 -> 2 -> 4 -> 8), shorter cuts the notes past the new end; the pass goes on
from where it is and `V` takes the change back (bars too). Not during the first
REC pass, not while a layer is held, and not when the repeat would pass 192
notes (`LOOP: NO ROOM TO REPEAT`).

| State | `Z` | `C` | `V` | `B` | `Del` |
|---|---|---|---|---|---|
| IDLE | ARM | - | undo CLEAR | - | - |
| ARMED (waits for the next bar under PLAY, or for the first note) | cancel | cancel | - | - | - |
| RECORD | then DUB / then PLAY | stop, keep notes | cancel recording | HOLD after the pass | cancel recording |
| PLAY | DUB now | STOP (notes off now) | undo last pass | HOLD | CLEAR |
| OVERDUB | back to PLAY now | STOP | undo last pass | PLAY + HOLD | CLEAR |
| STOPPED | PLAY + DUB now | PLAY | undo last pass | HOLD | CLEAR |

- One undo level: the last RECORD pass, the last OVERDUB pass that had notes, or
  CLEAR (`V` after `Del` brings the loop back).
- `HOLD` keeps the active layer as it is (no REC, UNDO or CLEAR): `Z`, `Del`, `V`/`Ctrl+Z` of that layer's
  last unit and `BARS` show `LOOP: HOLD, B TO RELEASE`; `C`, `X` and `M` still work,
  and the other layer records and clears freely. `B` again releases it. The chip `HOLD` is shown on the live surface, the toast is `LOOP: L1 HOLD ON/OFF`, the footer `[B]HOLD OFF`. Not the same as ARP HOLD or CHORD HOLD.
- `Space` stop silences the loop at once; the next `Space` start resumes it on
  the project bar grid (the same place in the loop). Without PLAY the loop runs
  on the PERFORM tempo from the first recorded note.
- Leaving PERFORM ends a recording. Under PLAY the loop keeps playing on any
  page; without PLAY it stops.
- `X` stops the loop and keeps it; only `Del` clears it.

### PERFORMANCE TOOLS

Contextual layer: a fixed tab bar `KEY CHORD ARP RHYTHM INPUT LOOP MACRO` (seven
tabs), one parameter per row, and a hint line at the bottom that says what
`Left/Right` and `Enter` do for the selected row. Each context remembers its
own selected row where continuity storage allows it. Output target and
MONO/POLY receiver mode are rows in KEY.

The MACRO tab controls temporary TENSION, ENERGY, SPACE, and MUTATION values
for sequenced Pattern, Phrase, and Song material. `Left/Right` changes a value
by 5%; `Enter` resets that value to zero. The final `RESET ALL` row restores
all four controls to neutral. These values are session-only and do not change
the saved Scene or Phrase.

| Key | Action |
|---|---|
| `Tab` / `Backspace` | Next / previous context (KEY -> CHORD -> ARP -> RHYTHM -> INPUT -> LOOP -> MACRO) |
| `Up` / `Down` | Select parameter row |
| `Left` / `Right` | Decrease / increase selected value |
| `Enter` | Toggle or secondary action for the row; `CHORD MODE` opens a list |
| `Esc` / `` ` `` | Return to live PERFORM |

The `; , . /` characters are swallowed while the layer is open: on the
Cardputer those keys are the arrow keycaps and arrive together with the arrow
scancode.

Performance velocity is bounded to `10..120`. Receiver MONO/POLY is external-MIDI
ownership; internal Synth A/B remain sequencer/pattern instruments.

**PERFORM → INPUT → MIDI IN** — Left/Right enables input. Enter opens [MIDI Learn](../../../docs/user/LIVE_MIDI_075.md). Use Up/Down for K1–K4, Left/Right for a destination, B for the bank, Tab for SYN A/B and P for CUSTOM/GROOVEFM. Press Enter and turn a knob. Confirm Master or conflicts with Enter. X clears one row. Esc cancels or closes. Cross the displayed value for pickup.

**Live shortcuts** — B on PROJECT → MIDI → MIDI Input toggles BLE. Enter on LISTEN CH opens MULTI. In Learn, R/D arms all rows or one row, L sets length, V toggles play, U undoes and F opens FX. On A/B, Tab → Enter → S opens sounds from NOTES. TB303 LOCAL uses L and J/K for glide. SONG → Z opens LIVE. Alt+Space triggers Panic.

The scrollable INPUT list on PERFORM has three groups, top to bottom: `--- MIDI IN ---`,
`--- HELPER ---`, `--- TILT ---`. The heading lines are skipped by
`Up/Down` (the cursor never rests on them). A scroll bar on the right edge shows when the list is longer than the screen.

- MIDI IN: `MIDI IN` (external MIDI input ON/OFF), `LISTEN CH` (OMNI or
  CH1..16), `SEND TO` (PERFORM = the KEY tab target and tools, or SYN A/SYN B/
  DRUMS), `PLAY AS` (live-note role, new notes only), `LEAD STYLE` (with
  `PLAY AS` LEAD). `PLAY AS` and `LEAD STYLE` act only when `SEND TO` is
  PERFORM; with SYN A/SYN B/DRUMS both show `N/A` and the hint says to set
  `SEND TO` to PERFORM. Without a published harmony BASS and LEAD pull notes to the KEY scale (ROOT and SCALE from KEY); the hint reads `NO HARMONY: USING KEY SCALE`. A published harmony always wins. Target and output live in KEY; the USB role is set on
  PROJECT > MIDI.
- The legacy HELPER modes OFF/ANSWER/DUET/RIFF are unavailable for new replies. Exact REPEAT remains available.
- `TILT TARGET` cycles A → B → DX → ALL. Each synth returns to its own MIDI CC base when you leave it.
  DX uses its pattern route. With no DX route, ALL still reaches A and B.
- `TILT SENS` (degrees for full scale), `TILT X`/`TILT Y`/`TILT Z` (the
  controller of each axis, or none; X = CUTOFF by default), `TILT ZERO` (the current pose becomes zero).

## Words on the screen

- `FEEL`: timing and strength of the hit (the FEEL page 3/3, including drum swing).
- `SOUND`: the timbre (the DRUMS tab "DRUM SOUND", SOUND on the synths).
- `HELPER` automatic replies are disabled.
- `DX ROUTE`: the loop plays on the channel and target of PERFORM DX.

## GENRE 1/3

`Alt+V` opens GENRE. On KEY use Left/Right for the root and `M` for the scale. Choose PROFILE ONLY before applying a profile. Check +SOUND and the output route before confirming a sound preset. The old automatic fill, JAM, TAKE, HELPER replies and DEVELOP requests are disabled. Existing accepted parts remain playable and editable.

## INPUT 2/3

`Tab` opens the manual MIDI GRAB defaults. Use Up/Down to select TARGET or GRAB LENGTH and Left/Right to choose A/B or 1/2/4/8 bars. Press `Tab` again for FEEL or `Esc` for GENRE. The page is inside GENRE. `Fn+M` → GENERATE [OFF] opens the same device setting as PROJECT → DEVICE → Generation. ATLAS 4 has no verified data in this build. A project cannot turn it on.

## FEEL 3/3

| Key | Action |
|---|---|
| `Tab` / `Up/Down` | Select FEEL field |
| `Left/Right` | Adjust selected value |
| hold `Left/Right` | Accelerated adjustment |
| `Enter` / `Space` on PRESET | Apply selected FEEL preset |

FEEL owns timing and velocity only: profile, swing, bounded feel amount, velocity
variation, repeat cycle `1/2/4/8`, and presets.

## SYNTH A / SYNTH B

Follow [MIDI setup](../../../docs/user/MIDI_SETUP.md) to enable SEQTRAK over USB and stop both devices. Press `Alt+T` to open [SEQTRAK MELODY](../../../keys_sheet.md). Follow the active pattern channel and position (normally A → S1, B → S2). OVERVIEW selects the matching channel in HUB. Select S1/S2/DX with `1/2/3`, switch Roll/List with `V` and exit with `Esc`. The previous local tab stays selected. Enter on an empty step adds one note. R refreshes after CHANGED, STALE or TIMEOUT. While the SEQTRAK plays the notice is `STOP SEQTRAK` (the header tag reads `STOP SEQ`): the status is polled about once a second (only on this screen, not during a write, paste or window) and the pattern is read again when the SEQTRAK stops. Inside SEQTRAK MELODY, 4 visits drums and Alt+T returns to the local page without copying notes. `Fn+1..0` mutes the internal tracks on every SEQTRAK screen (HUB, MELODY, DRUMS, the rhythm browser): 1/2/3 SYN-A/SYN-B/DX, 4..0 drums for every kit, with a toast such as `KICK MUTED` / `KICK ON`; key repeat is ignored and no draft, modal or device write is touched. While a rhythm is heard it is the audition mute.

On local SYNTH A/B, `Opt` or `Alt+R` switches between the 16 steps and Melody. The local Piano Roll keeps 12 pitch rows (one octave), transport, tabs, shortcuts and numbered mutes on screen. In `C2 L0.7 V112 ACC CUT`, C2 has a set length of 0.7 sixteenth notes and a velocity of 112. ACC marks an accent. SLD means slide and A+S means both accent and slide. CUT means the next note stops it early. In Song mode a temporary switch to STEPS lasts until the next Song selection. Use `Opt` on the SONG cell to store that choice for the row.

When you use `Alt+T` from a local melody, the linked SEQTRAK Roll opens a 17-row grid. Direct entry to Studio and entry from STEPS use a compact grid with the transport visible. In the linked Roll, `Alt+E` makes room for the note fields. `Esc` cancels the draft and restores the full grid.

In the local Melody Roll, use `Alt+J` to zoom between one, two and four bars, up to the phrase length. Plain `J` joins notes locally and changes zoom in SEQTRAK. The labels `GP MUTE`, `HEAR` and `SQ MUTE` distinguish a local track, temporary listening and a device request. In HUB, `--` means unknown. `REQUESTED` identifies a value sent to the device without readback.

From NOTES, `Tab` opens LOCAL and `Alt+Tab` opens MIDI.

### NOTES

| Key | Action |
|---|---|
| `Q..I` | Pattern slot 1..8 outside NOTE ENTRY |
| `B` | Toggle bank A/B |
| `Alt+[` / `Alt+]` | Previous / next pattern page |
| `Arrows` | Move step cursor |
| `N` | NOTE ENTRY ON/OFF |
| `-` / `=` in NOTE ENTRY | NOTE rows octave: 1-2 .. 5-6 (default 3-4). Steps hold C1..C7; MIDI gets the note as written, the internal synth folds notes above B4 down by octaves |
| `L` on STEPS | PAIR VIEW + PAIR PLAY (outside NOTE ENTRY, where `L` is a pitch): rows 1-2 are slot N as now, rows 3-4 are slot N+1 of the same synth, header `A 1+2`, footer `L:1 SLOT` (`L:PAIR` when off). The cursor and every edit (note, accent, slide, clear, paste) follow the row and act on that slot with their own Undo. Slot 8 has no N+1: rows 3-4 are empty and not editable. `G`, `Alt+G`, `Ctrl+Backspace` act on slot N only (refused on rows 3-4). Plain `L` also starts PAIR PLAY (below); `L` again stops it and turns the view off. The pair is per synth and sticky: leaving the page or switching to the other synth does not stop it, and re-entering shows its view |
| PAIR PLAY on STEPS | Started by `L` with the view: this voice plays slot N, then N+1 at the next bar line, and back, as a loop. While the transport plays, the view starts at once but the sound starts at the next bar line (footer `PAIR PLAY: WAIT NEXT BAR`, then `PAIR PLAY 1+2`); stopped, it starts at once. Pattern mode only; refused with Song on (`SONG OFF FIRST`), a Melody slot (`STEPS ONLY`), unsaved edits (`SAVE FIRST`) or a queued GO; the view stays on after a refusal. Stops on `L`, Stop, changing slot, Song on (not on leaving the page). The other synth's page shows `A:PAIR` / `B:PAIR` in the footer. The selected slot does not move. `Ctrl+L` is not used on STEPS |
| `D` on MELODY | Vary the focused bar in place. Cycle through `ANSWER`, `SEQUENCE`, `SYNCOPATE`, `CONTOUR`, `OCTAVE`, `NUDGE -1/+1` (one sixteenth), `NUDGE -2/+2` (two sixteenths), `REVERSE` (pitch order), `STACCATO` (shorter notes), `LEGATO` (joined notes) and `ORIGINAL`. Unavailable moves are skipped. `Ctrl+Z` undoes the last change |
| `Alt+R` / `Opt` | Source STEPS <-> MELODY. With no Melody yet, `Alt+R` (or `Opt`) copies the steps into a new Melody (toast `MELODY <- STEPS`); `Ctrl+Z` removes it and returns to STEPS. On SONG, `Opt` on a cell with no Melody refuses (`NO MELODY (ALT+N ON STEPS)`). `Opt` (Cardputer) works from any synth tab |
| `Alt+N` | New empty Melody in the current slot; its steps are replaced only on `Alt+Enter`; `Ctrl+Z` steps back; unsaved Melody edits block it |
| `Q..I` on MELODY | In Pattern mode, load the selected slot. From 0.9.76-dev a steps-only slot opens STEPS. Use `Alt+N` for an empty Melody or `Alt+R` to copy those steps. In 0.9.75-polish.1 the empty draft opens immediately. Unsaved Melody edits block the move. |
| `B` on MELODY | Same slot position in the other bank, with the same rules |
| `Ctrl+Left/Right` on MELODY | Cursor to previous / next bar |
| `Ctrl+A` on MELODY | Select all notes in the focused bar (`BAR n/m ALL`); `Up/Down`/`A/Z` (key), `Ctrl+Up/Down` (semitone), `S/X` (octave), `Alt+Left/Right` (length), `Alt+A` (accent), `Alt+S` (slide), `Alt+E` (`NOTE SETTINGS`), and `Backspace` (clear bar) act on the whole bar as one `Ctrl+Z` step. `Esc` / `` ` `` or moving the cursor drops the selection |
| `Alt+S` on MELODY | Toggle slide (`SL`) on the focused note (or uniformly across the selected bar) |
| `Aa` on MELODY | Length of the next new note (`NEW 1/8` etc.); changes nothing already on the Melody |
| `Alt+E` on an empty step (MELODY) | `NEW NOTE` window for the next note: `PITCH`, `GATE`, `VEL`; `Up/Down` picks, `Left/Right` changes (`Ctrl` for VEL by 1). `Enter` inserts it on that step, `Esc` or `Alt+E` closes without a write |
| `Alt+E` on MELODY | `NOTE SETTINGS` window for the focused note (or all notes in the selected bar when `Ctrl+A` is active, showing `MIXED` when values differ): `VEL` (1..127, step 5), `PROB` (0..100%, step 5), `SLIDE` (`OFF`/`ON`), `CHANCE` (`100%`/`80%`), `TIME` and `LENGTH`. `TIME` shows the 1-based step and the signed offset from that step (e.g. `5 +3`); `Left/Right` moves the note 2 ticks, `Ctrl+Left/Right` 1 tick, `Alt+Left/Right` one 1/16 cell (24 ticks); the note keeps the same focus after it moves or crosses a cell or bar, and a note of another pitch may share its tick (a chord). `LENGTH` changes the duration by the same steps (2, 1 or 24 ticks). A move that would pass tick 0, the melody end, or overlap a note of the same pitch is refused with a toast and no change; with a chord, the toast says `CHORD NOTE ONLY`. `Ctrl+A` (bar selected) refuses `TIME` and `LENGTH` with `SELECT ONE NOTE`. `Backspace` on `TIME` snaps the note to the nearest 1/16 line; on `LENGTH` it sets one cell. `Ctrl+Backspace` resets only VEL, PROB, SLIDE and CHANCE, never TIME or LENGTH. `[` and `]` do nothing while the window is open. On the SEQTRAK melody the window is see-through and sits clear of the focused note where the space allows (in the List it is opaque, clear of the focused row); its keys are on the status line. On the local melody the settings are a strip under the note plane (VEL PROB SLIDE / CHANCE TIME LENGTH, title `B1 C#4` or `BAR 1 xN`): it does not follow the note, and its keys (`UP/DN` field, `L/R` value, `ENT`/`ESC` close) are on the shell info line. `Backspace` resets the field, `Ctrl+Backspace` resets all fields; each key press is one edit, and `Ctrl+Z` takes back the last press only (a second `Ctrl+Z` redoes it). |
| `Ctrl+C` / `Ctrl+V` / `Ctrl+D` on MELODY | Copy the current bar, replace the target bar or duplicate into the next empty bar. One Undo restores the previous state. A note or chord crossing the bar edge is refused. On SEQTRAK MELODY, `Ctrl+V` previews the bar and `Enter` writes it to an empty target. On SEQTRAK DRUMS, `Ctrl+C` copies all seven lanes and `Ctrl+V` previews the bar. If the paste would replace or delete a hit, choose an empty bar. New hits are centered. Timing writes are disabled. `Enter` confirms additions and `Esc` stops after the current step. Locked targets are skipped. Earlier additions remain on the device. |
| `Ctrl+Fn+C` on MELODY | Copy the whole melody (1, 2, 4 or 8 bars). `Ctrl+V` pastes it from the cursor step and replaces only the bars it covers (the cursor's bar onward, as many whole bars as the copy needs, wrapping at the loop end); other bars stay. A kept note running into the span, including round the loop end, is cut at the span start. `S` counts notes shortened (cut at the loop end or the span edges, or to a later same-pitch note, once per note); `D` counts repeated onsets dropped after the wrap (SEQTRAK only; local toast `D0`). A kept note past the loop end that the span does not reach refuses with `NOTE PAST LOOP END`; over-long local results show `MELODY FULL`. Locally: one Undo step. On SEQTRAK, `OLD n NEW m` counts removals and additions. Shortening a held destination note is a separate edit, so even `OLD 0` can be `READ ONLY`. If the plan would remove or shorten existing notes, press `Esc` and choose empty bars. For additions only, `Enter` writes and verifies each note. `Esc` stops after the current write. Earlier additions remain. After `CHECK DEVICE` inspect the instrument and press `R` to read again. Copies over 127 notes are refused. |
| `C` in NOTE ENTRY | Repeat the last entered pitch on the current step |
| `F` | Toggle audible step Retrig (starts at R2) |
| `Alt+Up/Down` | Retrig count 1..8 when Retrig is active |
| `Alt+E` on STEPS | STEP SETTINGS window for the cursor step (all selected steps when an area is selected), works with NOTE ENTRY on. `Up/Down` picks PROB (0..100, step 5), TIMING (-23..23 ticks, step 1), VEL (1..127, step 5) or CHANCE (100% / 80%: at 80% the note sounds with 80% probability, multiplied by PROB; with PROB below 100 a line like `80% =64%` shows the result, PROB 80 and CHANCE 80% give `80% =64%`; not a quiet note, formerly GHOST); `Left/Right` or `-`/`=` changes it; `Backspace` resets the selected field, `Ctrl+Backspace` all fields of the step (or of the selection); the window hint is `UP/DN FIELD  L/R VALUE  ENT/ESC CLOSE`, the footer `UP/DN:FIELD L/R:VALUE` and `ENT/ESC:CLOSE`; each key press is one Undo step (`Ctrl+Z` takes back only the last press). `Enter` or `Esc` closes; `Opt` and other keys are ignored while it is open. Not offered on a Melody. A field that differs from a plain step (PROB 100, TIMING 0, VEL 100, CHANCE 100%) shows a small square left of its name and an accent-coloured value; the default shows neither. A note cell with a 2x2 dot is a step whose PROB, VEL or CHANCE differs from the default. Values move to the next multiple of 5, so 100 is always reachable |
| `Ctrl+J/K` or `Alt+Left/Right` on STEPS | Rotate selected 16-step synth pattern one step earlier/later; one Undo. Refused while Song, NEXT, Working Pattern or pending generation owns the slot |
| `Ctrl+Backspace` on STEPS | Clear the whole pattern of the selected synth, one Undo (toast `PATTERN CLEARED  CTRL+Z UNDO`); ignores the selection (an area is erased by `Backspace`, toast `SELECTION CLEARED`) |
| `Alt+O` | Cycle the synth output mode (toast `SYNTH A OUT:`) |
| `Alt+I` on local MELODY | While stopped, arm/disarm playback of the saved Melody with Working edits intact. `Space` plays; stopping returns to Working. [Compare and keep both](../../../docs/local-melody-compare.md). |
| `Alt+Enter` / `Ctrl+Enter` | Accept working material |
| `Alt+Backspace` | Discard working edits to accepted material |
| `Ctrl+C/V` | Copy / Paste |

`Alt+X` is reserved globally for LiveMix and therefore is not a Synth DISCARD chord. Likewise, the current hard-global `Alt+V` route is not a reachable Synth CONNECT shortcut.

On the Melody editor (`SOURCE: MELODY`), `Left/Right` move along time and `Up/Down`
move the note to the next note of the project key shown as `KEY C DOR` in the
header (a note outside the key goes to the nearest key note); `Ctrl+Up/Down`
move it by exactly one semitone. `K` raises the key's tonic a semitone and `M`
picks the next scale. Existing notes stay in place. `V` switches to list view. `Enter` adds a note,
`Backspace` deletes the note at the cursor, `Alt+Left/Right` shortens/lengthens it,
`J` joins it to the next note. `Left/Right` wrap at the ends of the loop (last step to step 1 and back). `Aa` (`Ctrl+G` on SDL) sets the length of the next new note (1/32, 1/16, 1/8, 1/4, 1/2, 1 BAR; the Roll shows it on an empty step). `Ctrl+Left/Right` jump
to the previous/next bar, wrapping from the last bar to the first and back. `[` / `]` switch the workflow page as on every page;
`Q..I` and `B` pick a saved Melody;
`Alt+Up/Down` scroll the
roll's pitch window freely (held, it repeats; elsewhere modified keys never
repeat). The window fits the notes that sound in the visible bar window when
the bar window or the zoom changes; inside the same window it stays still while
the cursor moves. When the focused note (or the draft pitch) changes and that note
is off screen, the view moves by the least needed, keeping 2 rows of margin; a
note already on screen never moves it. Alt+Up/Down is free: the view stays where
you put it through redraws until the window changes or the next note is off
screen. Empty cells never move it. The left column names
the top and bottom rows and every C; `^3` / `v2` count the notes of the bar
above / below the window.
`L` / `Alt+L` change Melody length when the added/removed bar does not truncate a
note. `Ctrl+Z` undoes a retained note edit. In the `NOTE SETTINGS` window (`Alt+E` on a note) `GATE` and `TIME` move in ticks: Left/Right 10, Ctrl+Left/Right 1, Alt+Left/Right 120 (one cell); `TIME` shows the cell and the offset, e.g. `5 +3`.

The STEPS letters work on the Melody too: `A`/`Z` move the note one key note
up/down, `S`/`X` an octave, `Alt+A` toggles its accent, `Alt+S` toggles slide,
`Alt+E` opens `NOTE SETTINGS` (`VEL`, `PROB`, `SLIDE`, `CHANCE`), and `Ctrl+A`
selects all notes in the focused bar for batch editing.

Chords: `H` on a single note builds the project key's triad on it in one press;
`H` on a chord adds one more tone on top (a triad becomes a seventh chord). `C`
cycles the notes of the chord in the cursor cell, low to high, and the pitch
keys, `Backspace`, `Alt+A` and `Alt+Left/Right` then act on that note. `Alt+C`
turns the chord into an arpeggio: its notes one per grid step, low to high,
every note at least once and around again while a longer chord lasts; it needs
that many free steps before the next note. `Ctrl+Z` brings the chord back. Keys pressed together on an
external keyboard (within 40 ms) are recorded as one chord on the cursor cell.
Chords play on SEQTRAK over MIDI; the internal synth stays mono and plays the
chord's top note (an arpeggio plays everywhere). Thin lines separate the pitch
rows; the dotted one is the key's tonic.

`Ctrl+G` changes the local grid step.

In NOTE ENTRY, repeating or holding the same pitch can extend the note into the
next step as a continuation (shown as `TI`), rather than entering a new attack.

In NOTE ENTRY, `G` and `P` remain pitches.

### LOCAL, MORE and MIDI
| Key | Action |
|---|---|
| `Tab` | NOTES ↔ LOCAL. From MORE go to NOTES, from MIDI go to LOCAL |
| `Alt+Tab` | Open MIDI from any local view, return to LOCAL from MIDI |
| `Left/Right` | Select a parameter. Keep moving for the next group |
| `Up/Down` | Change the value. Hold Ctrl for fine changes |
| `Enter` | On A/B LOCAL open MORE. On MIDI open SWEEP, then start or stop it |
| `Esc` | Cancel a pending choice or go back |
| MORE → TYPE or PRESET | Up/down to preview a name, Enter to apply. S opens the sound bank outside a pending choice |
| MIDI → `R` on A/B, `O` on DX | REMOTE when supported, or DX output status |
| `Ctrl+1..2` | Pattern bank A/B |
| `Q..I` | Pattern selection when NOTE mode is off |
| `A/Z S/X D/C F/V` | Quick parameter controls |
| `T/G` | Oscillator +/- |
| `Y/H` | Filter type +/- |
| `N/M` | Distortion / Delay |
| `Ctrl+A/X/C/V` | Reset Cutoff / Resonance / Env Amount / Env Decay |
| `Ctrl+R` | Reset the focused continuous engine parameter to its declared default. Discrete selectors, presets and effects are excluded |

`Ctrl+A` selects every step of the pattern in PATTERN and DRUMS; `Alt+A` accents
the selected step. In SOUND, `Ctrl+A` resets the selected TB303 synth's cutoff. SOUND confirms the reset
with an `A FILTER 800Hz` or `B FILTER 800Hz` toast. Other synth engines show
`FILTER RESET: TB303 ONLY` and keep their parameters.

## DRUMS

In the SEQTRAK drum browser (`Alt+R`), `Tab` auditions the rhythm. `Enter` previews the import. Check the SQ project and the pattern digits for tracks 1–7 (`-` skips a lane). Any removal makes the plan read-only. With `REMOVE 0` and playback stopped, `Enter` again starts verified writes. After `PLAN UPDATED`, review the new preview before confirming. `Esc` goes back.

With the same SEQTRAK settings and both transports stopped, `Alt+T` on GRID opens the same drum row and step. SOUND opens HUB and SAMPLES selects SAMPLER there. Use `1–7` to select a drum track, `Left/Right` for steps, `Ctrl+Left/Right` for groups of 16 and `R` to refresh. On Cardputer, `Enter` adds or deletes a hit, and each change is read back from the instrument. `Alt+E` reports `HIT TIMING READ ONLY`. `Ctrl+C` copies all seven lanes and `Ctrl+V` previews a bar. If any hit needs replacement or deletion the whole plan is read-only. Choose an empty bar. New hits are centered. `T` cannot enable timing writes. Locked targets are skipped. `Enter` confirms additions and `Esc` stops after the current step. Earlier additions remain on the device. Local Undo cannot reverse them.

After a stopped drum bar paste, `R` reads the bar again. At `MISSING`, press `Esc` to inspect the first missing step and `Ctrl+V` for a new preview. After leaving the page, copy the source again. At `CHANGED`, inspect the old hits. At `READ INCOMPLETE` or `CHECK PATTERN`, `R` reads again and Backspace drops only the comparison. [Readback examples](../../../MANUAL.md#check-an-interrupted-drum-paste).

Lane labels show the project mute keys. The order is `4` Kick, `5` Snare, `6` Clap, `7` Hat 1, `8` Hat 2, `9` Perc 1 and `0` Perc 2. Accent is shown on each hit.

On the DRUMS grid, select a Perc step and press `V` to change its sound. Perc 1 switches between Mid Tom and Rim, Perc 2 between High Tom and Cymbal. You can choose the sound before placing a hit with `Enter`. A split Perc 1 hit retains both layers. `V` selects one, `M` mutes that voice and `9` mutes both. [Kit differences and selections](../../../MANUAL.md#percussion-step-sounds)

| Key | Action |
|---|---|
| `Tab` | Cycle GRID / SOUND. SOUND holds the drum engine, effects, SWING and HUMAN. Up/Down selects a field, Left/Right adjusts it and Enter restores AUTO. SAMPLES is emulator-only. |
| SOUND | `SWING AUTO` follows FEEL and its lane selection. A manual 0–66% applies to all drum lanes. Try a repeating hi-hat on steps 1–4. At 25% the second and fourth hits move six ticks later (96 ticks per quarter). At 0% they play straight. Per-hit timing still applies. `HUMAN` adds repeatable timing variation up to six ticks either way at 100%. AUTO and 0% add none. Song MIDI export includes these offsets. |
| `Q..I` | Pattern 1..8 |
| `B` | Toggle bank A/B |
| `Alt+[` / `Alt+]` | Previous / next pattern page |
| `Arrows` | Move grid cursor |
| `Enter` | Toggle selected hit |
| `Backspace` | Erase the cell, or the selection |
| `Ctrl+Backspace` | Clear the WHOLE pattern of the slot as one Undo step and drop the selection (also when something is selected). Toasts `DRUMS CLEARED  CTRL+Z UNDO`, `DRUMS ALREADY CLEAR`, `DRUMS CLEAR FAILED` |
| `Alt+Backspace` | Does not touch the pattern; shows the hint `CTRL+BKSP CLEARS PATTERN` |
| `A` | Toggle accent on the selected existing hit only |
| `Ctrl+J/K` on GRID | Rotate only the focused drum lane one step earlier/later, carrying all step attributes; one Undo. Refused in Song or during pending generation |
| `Alt+E` on the grid | DRUMS STEP SETTINGS window for the cursor cell (all selected cells when an area is selected; the first cell of the area gives the value, `MIXED` when the values in the area differ). `V` changes TONE on percussion steps. `Up/Down` picks TONE (Perc rows), PROB (0..100, step 5), TIMING (-23..23 ticks, step 1), VEL (1..127, step 5) or FLAM/ROLL (OFF -> FLAM -> ROLL; FLAM is a second, softer hit 2 ticks later, ROLL is 4 rising hits in the step); `Left/Right` or `-`/`=` changes it; `Backspace` resets the selected field, `Ctrl+Backspace` all fields of the step (or of the selection); each key press is one Undo step (`Ctrl+Z` takes back only the last press). `Enter` or `Esc` closes; `Opt` and other keys are ignored while it is open. A RETRIG/REVERSE/PITCH step FX shows by name and is replaced by FLAM or ROLL. A field that differs from a plain step (PROB 100, TIMING 0, VEL 100, FLAM/ROLL OFF) shows a small square left of its name and an accent-coloured value; the default shows neither. Values move to the next multiple of 5, so 100 is always reachable. On the grid a cell with TIMING other than 0 shows a small square in its top corner (left = earlier, right = later), only on a step that sounds. A note cell with a 2x2 dot is a step whose PROB, VEL or FLAM/ROLL differs from the default |
| `Opt` alone, `Aa` alone, or `Alt+R`, on the grid | RHYTHM BROWSER: `Up/Down` picks a rhythm, `G` next group, `Alt+G` previous group (both wrap), `Left/Right` variant, `Tab` hear with the song (a change waits for the next bar), `M` solo, `1..0` mute while hearing (also on the SEQTRAK browser, where `Fn+1..0` does the same and a toast names the voice; without hearing: `TAB HEAR, THEN 1-0 MUTE`) (`1`/`2` SYN-A/SYN-B, `3` DX and `4..0` drums. Track screens show mute state during audition), `Enter` APPLY, `Esc`, `Opt` or `Aa` closes. The bottom hint is `UP/DN RHYTHM L/R VAR G/Alt+G GRP`; the info line shows `VAR n/m  N BPM`, then `TAB HEAR  G GROUP` before the audition and `1-0 MUTE  M SOLO` during it; the footer is `ENTER APPLY` / `ESC CLOSE`; an empty group shows `EMPTY`; there is no ATLAS/PRESET/VOCAB label. The position (rhythm, group, variant) is remembered between openings. A miniature at the right shows the selected rhythm as 16 steps x 7 drum lanes (solid = hit, dim = soft hit); it is rebuilt only when the selection, variant or scene revision changes. Mutes are for listening only: they end with the audition (`Tab` again, `Enter`, `Esc`, leaving DRUMS, transport stop) and return to the mutes set before; APPLY replaces all seven lanes, including both Perc 1 layers, muted or not. It writes the selected rhythm into the seven lanes of the current drum pattern (the slot shown as `ENTER: ALL 7 LANES -> DRUMS A1`; toast `ALL 7 LANES -> A1 CTRL+Z`); automation lanes and groove stay. One Undo step (`Ctrl+Z` on the grid restores the previous pattern). APPLY ends the audition, keeps the transport running and returns to the grid. Opens from the grid tab only |
| `Alt+O` | Cycle DRUMS output mode (toast `DRUMS OUT:`) |
| `Ctrl+C/V` | Copy / Paste |

## SONG

| Key | Action |
|---|---|
| `Left/Right` | In ALL view, move across `Synth A -> Synth B -> Drums -> DX`, where crossing the outer edge changes edit Song slot A/B |
| `Up/Down` | Move Song row |
| `Enter` | Open the cell's pattern in its synth editor. On another page one Enter switches the page (`PAGE n  Bk`) and then opens the pattern automatically once the page has loaded. Refused while the working melody or steps are unsaved (`SAVE MELODY FIRST` / `SAVE STEPS FIRST`) |
| `Q..I` | Assign existing slot from visible `PAT:A/B` context |
| `C` | Preview the playing loop in PATTERN. Up/Down chooses a destination, Enter confirms an empty row, Esc cancels |
| `Backspace` | Clear current cell / selected Song cells |
| `Ctrl+Backspace` | Clear the whole Song (`Alt+Backspace` only shows the hint `CTRL+BKSP CLEARS SONG`) |
| `B` | Toggle visible `PAT:A/B` assignment bank |
| `Alt+B` | Flip stored-reference/selection bank |
| `Opt` | (Cardputer) Synth A/B column: that voice's source STEPS <-> MELODY, as `Opt` on the synth page |
| `Ctrl+B` | Play Song slot A/B from the next row. Pressed again on the same row before the boundary it cancels the switch (`PLAY SWITCH CANCELLED`); a reverse on the same row can share the boundary |
| `Alt+[` / `Alt+]` | Previous / next pattern page when the resident 16-slot page is full |
| `D` | Insert a linked repeat after this row. Changes to the patterns affect every linked cell |
| `Ctrl+D` | At STOP insert a separate copy in free A/B/DX/Drums slots |
| `Ctrl+U` | Separate one linked cell in place. Other tracks stay linked |
| `Ctrl+Z`, `Fn+Ctrl+Z` or `Ctrl+Y` | Undo or redo a linked or independent copy |
| `Ctrl+N` / `Ctrl+M` | Insert / remove row |
| `V` | Cycle lanes ALL -> AB -> DR |
| `X` | Split compare |
| `K` | At STOP preview the join into this row in playback order. K, Esc or Space restores the original position and loop |
| `L` | Loop selected rows, or the four-row block at the cursor, clipped at the end. Repeat on the same range to disable |
| `Ctrl+L` | Loop selection, or disable the loop when nothing is selected |
| `Ctrl+R` | Reverse playback |
| `Alt+X` | LiveMix ON/OFF |
| `Ctrl+C/V` | Copy / paste linked cells with their STEPS overrides |
| `P` | Cursor to playhead |
| `Alt+Q/E/R/T` | Store row markers 1–4. In SONG, `Alt+T` stores marker 4. Use `Fn+M → SEQTRAK` to open Studio. |
| `Ctrl+Alt+Q/E/R/T` | Go to the corresponding marker |
| `F` | Open FORM. `Left/Right` selects a section. `Up/Down` changes its energy. `Enter` switches between 4 and 8 rows. `N` adds a section and `Backspace` removes one. `1–8` selects a preset. `G` inserts rows after the selection or the TAKE at the cursor. `Ctrl+Z` undoes the insertion. `F` or `Esc` returns to GRID. |

FORM loads the current genre's curve when the genre changes. The tracks under
the curve show which parts each new row will contain. The header counts added
bars using FEEL CYCLE. The footer shows the number of rows and where they
will be inserted. For example, 32 rows at 2 bars per row add 64 bars.

For Synth A/B, a Song row refers to a slot. The slot's saved descriptor selects
Pattern or Melody playback; the row does not store a separate type. Accepted Melody
must be saved in its slot for this assignment to play as Melody after reload.

`B` changes assignment context only. `Alt+B` changes stored references. Song-slot
crossing and the visible PAT assignment bank are independent controls.

With Song mode off and PAIR closed, keep any working synth parts with `Alt+Enter`. In SONG press `C` to preview the playing loop. Check each source, the destination and the rests. Whole muted and empty tracks become rests. Muting individual drum lanes still affects the kit globally. The default destination follows the current song. Use Up/Down to choose a different empty row. `Enter` writes the links. `Esc` cancels. An occupied destination or a changed source requires a fresh choice.

## MATERIAL

Automatic creation and development are disabled. Use the slot review to inspect available space.

Older builds could display `CAN'T GROW: SONG F FORM`. The manual route still works. In SONG, select the source rows and press `F`. Review the references before inserting the form.
### Make room (MATERIAL, `R`)

Check the FREE count. `Alt+]` opens the next page without clearing this one.

Inspect used slots with `R`. Do not release slots used by a project you want to keep. DX slots are shared across pages.

## MATERIAL BANK

Capture a section with an independent TO destination.

| Key | Action |
|---|---|
| `1..4` | Select Phrase A/B/C/D |
| `Up/Down` | Capture length `1/2/4/8` |
| `Left/Right` | Preview saved Phrase bar |
| `Ctrl+Left/Right` | Move visible `TO:` +/-1 row |
| `Ctrl+Up/Down` | Move visible `TO:` +/-8 rows |
| `R` | Cycle capture role |
| `P` | Cycle derive parent |
| `Enter` | Capture current Song region |
| `D` | Derive parent into selected slot |
| `W` | INSERT saved Phrase before `TO:` and move following rows down |
| `Alt+W` | REPLACE Phrase lanes at `TO:` without moving other rows |

A successful `W` advances TO by the phrase length.

## OVERVIEW / SEQUENCER HUB

### Normal overview

| Key | Action |
|---|---|
| `Up/Down` | Select track |
| `Left/Right` | Select step |
| `Fn+Left/Right` | Selected-track volume -/+ |
| `X` | Toggle hit/note |
| `A` | Toggle accent |
| `Enter` | Open track detail |
| `Space` | Transport |
| `Q..I` | Select local pattern |
| `B` | Toggle pattern bank |
| `Ctrl+C/V` | Copy / Paste |

### SONG FORM energy levels

Seven levels, in Up/Down order: `SILENCE` (0), `DR` (1, drums), `DR+A` (2, drums +
bass), `DR+B` (6, drums + lead, no bass), `A+B` (5, bass + lead, no drums),
`+B SPACE` (3, drums + bass + lead resting on the third bar of every four), `FULL`
(4, everything incl. the Voice lane). The bass comes off on the last bar before a
drop, only in a section with drums. A source longer than a section walks on through
the source (an 8-row selection over two 4-bar sections plays rows 1-4, then 5-8). The
curve builds ordinary rows from existing material only; editing them later in GRID
is never undone by the curve.

Genre forms (32 bars each, at most 8 sections): House `DR 4, DR+A 4, +B SPACE 4,
FULL 8, A+B 4, FULL 8`; UK garage `DR+B 4, +B SPACE 4, FULL 8, A+B 4, DR+A 4, FULL 8`;
Techno `DR 4, DR+B 4, DR+A 4, FULL 8, DR+B 4, FULL 8`; Acid `DR 4, DR+A 8, FULL 8,
A+B 4, FULL 8`; Dub `DR+A 8, DR+B 4, FULL 8, DR 4, FULL 8`; Trip-Hop `A+B 4, DR+A 4,
+B SPACE 8, FULL 8, A+B 4, +B SPACE 4`. Other genres keep the WAVE curve.

### MIDI PLAYER

| Key | Action |
|---|---|
| `Enter` | In MIDI FILES: load and play the selected file, or open a folder. On the player: play a stopped or paused file (never pauses it) |
| `Space` | Play / pause. While a file loads: play it when ready. In MIDI FILES with nothing loaded: play the selected file |
| `Up/Down`, `Left/Right` | In MIDI FILES: select a row, move a page |
| `B` / `Backspace` | MIDI FILES |
| `U` | MIDI TRACKS: mutes and the output of each track (`OFF` = its notes are not sent) |
| `H` | HUB MIDI: choose the output of a track |
| `M` | SEQTRAK / RAW routing. RAW sends every channel unchanged |

With PROJECT tempo, the internal clock and a stopped project, `Enter` only loads: `G`, then `Space`.
A crossed-out track number has no output. `NO MIDI OUT` means no selected port is open: the player has no internal sound.

### MIDI PLAYER LOOP

| Key | Action |
|---|---|
| `L` | Loop `OFF -> SONG -> A-B -> OFF` (A-B without marks: 4 bars from the playhead) |
| `A` | Mark A (loop start) at the current bar |
| `E` | Mark B (loop end, inclusive) at the current bar and loop A-B |

The position row shows `LOOP SONG` or `A-B 5-8` for an active loop.
`OFF  A 5  E END` means the start is marked and looping is off. Press `E`
at the last bar to start looping the section. Each wrap uses the ordinary
start path and has a short gap. In PROJECT tempo it re-arms on the next
master bar like a seek. A new file clears the A/B marks.

The trace responds to MIDI notes. The thin line below it shows file position
and moves through rests. `D` shows the active profile and clock, USB mount flag (`M`), TX/RX, rejected sends, busy/stall counts and the file queue (`Q`). `DIN OPEN` means the local output is open. The cable and receiver cannot be detected.
In `B` (MIDI FILES), the highlight follows the selection and `LOADED`
identifies the file already in the player.

### HUB MIDI

Open from MIDI Player with `H` after a file is loaded.

| Key | Action |
|---|---|
| `H` / `Esc` | Return to MIDI Player |
| `Up/Down` | Select projected physical layer |
| `Left/Right` | Change route immediately `AUTO <-> CH1..CH10` |
| `Fn+Left/Right` | Selected physical-track level +/-5% |
| `Enter` | Mute/unmute selected layer |
| `1..9` | Mute/unmute physical tracks directly |
| `S` | Solo selected layer |
| `L` / `A` / `E` | The player loop, as on MIDI PLAYER: loop mode, mark A, mark B |
| `0` | All MIDI tracks on |
| `Space` | MIDI transport |
| `O` | SEQTRAK outputs: which tracks occupy KICK..CYM, SYN1, SYN2, DX, and which reach nothing (OFF) |
| `Y` | Preview the selected layer while paused or stopped. Use the active A-B loop or up to GRAB LENGTH bars starting here |
| GRAB `Tab` | Switch SYNTH A/B for this capture, starting from INPUT TARGET |
| GRAB `Esc` | Cancel the read or discard the preview |
| GRAB `Y` | Save in a free slot on the current page and open its piano roll. A synth with unsaved edits is protected |

Each row shows note starts across a 16-bar window. The highlighted brackets
show the range to capture. GRAB displays the actual notes in a 1, 2, 4 or
8-bar melody. A `+` marks padding and a `*` next to the count marks notes
crossing a boundary.

The top left shows the selected layer's output and level, including
`SYN1`/`SYN2`/`DX`/`KICK`..`CYM`,
`DRUM` (GM drums split over the drum outputs), `MULTI`, or `OFF`. AUTO is
resolved from the source channel (CH1/2/3 -> SYN1/SYN2/DX, CH10 -> drums,
others -> OFF). A `*` marks a manual route. An exclamation mark flags OFF
or two unmuted tracks sharing SYN1/SYN2/DX. The bottom right shows the
local synth that would receive a capture.

Route changes work during PLAY and persist immediately per matching file identity.
There is no pause-first or Enter-to-commit route mode. RAW routing keeps source
channels and therefore does not accept explicit SEQTRAK destination overrides.

## PROJECT / SETUP

| Key | Action |
|---|---|
| `Tab` | Next section; MIDI browser can open import matrix |
| `Up/Down` | Select row/file |
| `Left/Right` | Adjust value/dialog focus |
| `Enter` | Open/activate |
| `G` | Jump to GENRE |
| `Esc` / `Backspace` | Close dialog/go up directory |
| `Enter` on Save | Save under the current name (unnamed project: asks for a name) |
| `Esc` at a discard prompt | Keep edits. Review the synth marked WORKING, accept with Alt+Enter and save again. |
| `A` on Save | Save As requires a different name. Esc cancels a replacement prompt. |
| `Enter` on New | NEW PROJECT: type the name (prefilled, random), `Enter` creates a blank project, `Esc` cancels and creates nothing; an existing name is refused and the dialog stays open |
| `Enter` on Export MIDI | Stop playback first. Open the first map at `SET MAP` or export the selected Song directly at `L/R MAP` |
| `Left/Right` on Export MIDI | Review or change the map |
| `Up/Down`, `Left/Right` in MIDI EXPORT MAP | Select a part, change the channel or note |
| `Tab` on a drum row | Switch between channel and note |
| `Enter`, `Esc` in MIDI EXPORT MAP | Export to `/grooveputer/midi/` or cancel |

In PROJECT > MIDI, `Device Profile` selects `SEQTRAK`, `GM`, `GENERIC`, `REAPER`, `FM-1`, `S-1`, `P-6` or `CIRCUIT`. `External MIDI` selects `INTERNAL` or `INT + MIDI`. The internal sound stays active. A star marks a pending selection. Press `Enter` to save, then restart. Changing the profile leaves the output switch alone.

`USB Role` chooses `COMPUTER`, `KEYBOARD` or `OFF`. Use COMPUTER for a direct SEQTRAK connection and KEYBOARD for a USB keyboard. Some builds lock the role. [Setup and first read](../../../docs/user/MIDI_SETUP.md)

`MIDI OUT` in PROJECT > MIDI selects the wires for outgoing notes,
clock and transport: `USB`, `DIN` (Grove port) or `USB+DIN`. `Right` or
`Enter` step forward USB -> DIN -> USB+DIN -> USB; `Left` steps back. The
default is `USB+DIN` for new projects, after Clear Project and for older files.
It is saved with the project. Switching off a port requests Stop and All
Notes Off on all channels. A disconnected device may miss both. A wire switched on during playback gets no clock
until the next Start. MIDI input is not affected.

In **PROJECT → SCENES → Export MIDI**, give DX a channel unused by either synth
or any drum. After export, use **Save** or **Save As** to keep the [map](../../../docs/user/MIDI_SETUP.md#export-the-committed-song)
for both Song slots. Live routing stays unchanged. Export includes muted parts
and one DX track if the selected Song links to DX notes. Conditional steps play
on every pass and carry markers. The file omits temporary performance macros,
Voice audio, drum effects and internal drum automation.

MIDI import (PROJECT > Import MIDI, pick a file): the IMPORT track list shows one row
per channel (#, NAME, CH, N notes, RANGE, per-bar strip, TARGET).
`Up/Down` track, `T` target (A, B, DRUMS, SKIP), `Left/Right` bar cursor,
`S`/`E` range start/end at the bar cursor, `Enter` import, `Esc` back,
`Tab` advanced settings (profile, start pattern, APPEND). Two tracks on A (or B)
refuse the import.

On Method, `F` or `Enter` searches all selected tracks for the same free block.
Length AUTO ends at the last compatible note. Check the target, then use
`Enter` on Execute. A replacement warning requires `R` on Execute to replace
occupied data. `Esc` cancels. See [MIDI import](../../../MANUAL.md#import-a-midi-file).

Load list: `Up` on the first item goes to the last and `Down` on the last goes
to the first. `Enter` loads. `R` renames the selected project (name editor,
`Enter` confirms, `Esc` cancels; an empty or already used name is refused).
`X` asks `DELETE <name>? ENTER=YES ESC=NO`; only `Enter` deletes, any other key cancels.
In the name editor `Left/Right` move the caret (an underline); typing and
`Backspace` act at the caret. There are no Home/End keys on this keyboard.

## TEMPO panel

Open with `Alt+Y` or `Fn+M -> TEMPO`. BPM is focused on open:
`Left/Right` changes it by 1, `Alt+Left/Right` by 5 (10–250 BPM).
Outside the panel `Ctrl+=` / `Ctrl+-` do the same by 1 (`Alt+=` / `Alt+-` by 5).

Holding Left/Right speeds up (1 -> 4 BPM per repeat).

With the panel open, `Alt/Fn+digit` closes it and jumps to that page. Press `Alt+Y` to close it and stay on the current page.

`Y` cycles INTERNAL → USB → DIN from either row. On the CLOCK row
(`Down`), use `Left/Right` to select a source or `Enter` to cycle.
Choosing USB or DIN in TEMPO enables FOLLOW. The selected input controls
tempo and playback. BPM becomes read-only while following. The panel shows WAITING,
SYNCING, IN SYNC, CLOCK HOLD or CLOCK LOST. Without a valid incoming clock
BPM reads `--.-`. HOLD shows the last valid tempo until the clock is lost.

While following MIDI IN, `Space` on any page mutes or unmutes GroovePuter
(its audio, Pattern MIDI and MIDI Player notes) without stopping it: it keeps
following, so unmuting comes back on the beat. A new Play from the other
device clears the mute; Continue keeps it. On the MIDI Player, `Space` still
arms a file that is not playing; an armed file joins a running master on the
next bar.

Settings DEVICE contains Theme and Main Volume. Manual Groove Mode/Flavor
controls have been removed from settings; saved project fields are preserved.
