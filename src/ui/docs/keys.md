# GroovePuter Key Map — Cardputer ADV · v0.9.78-dx.15p.2

This key map covers the DX hardware candidate. Press `Alt+H` for help on the current page.

### DX track

Open DX with `Fn+3` or `Alt+3`. You can edit, save and export without a MIDI route. For live playback, enable INT + MIDI with SEQTRAK (CH10) or REAPER (CH3). DX has 16 slots shared across all pattern pages. Press `Alt+O` on DX to toggle the local TB-303. After a reboot the local voice is off. It plays the highest chord note while MIDI carries the whole chord.

| In DX | Action |
| --- | --- |
| `Q..I`, `B` | Select a slot outside NOTE ENTRY. Toggle bank A (01–08) or B (09–16) |
| `Ctrl+1` / `Ctrl+2` | Select bank A / B |
| Arrows, `Enter`, Backspace | Move through the 16 steps, toggle a note, clear a step |
| `A/Z`, `S/X` | Raise/lower a semitone or an octave |
| `N` | Toggle NOTE ENTRY. `A..L` and `Q..P` enter pitches, `-/=` shift octave and `Enter` advances |
| `Alt+E` on STEPS | Edit VEL (1–127) or GATE (1–24 ticks). Backspace resets a field, Ctrl+Backspace resets both |
| `Ctrl+arrows`, `Ctrl+A` | Select an area or all steps |
| `Ctrl+C/V`, `Ctrl+Z` | Copy/paste or undo/redo the last edit |
| `P` in STEPS | Cycle generation styles outside NOTE ENTRY |
| `G` | Fill an empty STEPS slot with one bar in the project’s genre and key, or generate a Melody in MELODY |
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

You do not need the whole table below before making music. Start with these rules:

| Key | Beginner meaning |
|---|---|
| `Space` | Play / Stop |
| `Fn+M` | Workspace launcher; choose GENRE or MATERIAL |
| `G` | Generate the thing you are looking at |
| `D` on MATERIAL | DEVELOP the fresh TAKE |
| `Ctrl+Z` | Undo the last retained Pattern / Song / Phrase edit |
| `Alt+H` | Help for the current page |

These are beginner rules, not global overrides. In particular, `D` means DEVELOP in this first-session vocabulary only on MATERIAL; MATERIAL BANK keeps `D` as derive and Synth pages keep their own development/edit semantics.

`Alt+V` opens GENRE directly.

Use `P` to compare P2 and P3 at NORMAL. See [what to listen for in each genre](../../../MANUAL.md#choosing-a-second-take).

For the complete first-session walkthrough see [`../../../docs/user/QUICKSTART.md`](../../../docs/user/QUICKSTART.md).

## Workflows

```text
PERFORM:  MIDI KEYBOARD -> MIDI PLAYER
GENERATE: GENRE -> FEEL
HUB:      OVERVIEW -> SYNTH A -> SYNTH B -> DX -> DRUMS
SONG:     SONG -> MATERIAL -> MATERIAL BANK
SETTINGS: PROJECT / SETUP
```

GEN is a local panel inside GENRE, not a third WorkflowPages destination. `Tab` opens it; `Tab` again moves to FEEL.

There are **13 active pages**. Persisted `GENERATION` and `TEXTURE` IDs resolve to
FEEL. Persisted standalone Synth SOUND IDs resolve to their owning Synth A/B page;
press `Tab` on NOTES for sound editing and `Enter` on LOCAL for MORE.

## Global navigation

| Key | Action |
|---|---|
| `Alt+H` | Toggle page-aware help |
| `Ctrl+Z` | Undo last retained Pattern / Song / Phrase edit. Single level: it takes back only the last key press (one STEP SETTINGS change), not the whole series |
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
| `Alt+W` | Toggle the local audio trace. In TAKE and JAM it sits between the genre and KEEP. Turn it off to see the selection there. In MATERIAL BANK this key still runs REPLACE. |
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

A MIDI looper on the live PERFORM surface records KEYS (pressed notes before
Smart Play) or SOUND (the generated live notes) on a grid of 1/6 of a sixteenth into one loop of up to 192 notes
and played back on `LOOP CH`: `DX ROUTE` (the channel and target of PERFORM DX, the default) or `CH1..CH16`. The loop sounds over MIDI only, there is no internal sound; the first `Z` on the internal output shows a one-time toast `LOOP: DX ROUTE, NO INTERNAL SOUND` (hint `DX ROUTE: SAME CH AS PERFORM DX`). When the keyboard target is DRUMS, `Z` refuses with `LOOP: N/A FOR DRUMS`. Line 2 of the live surface shows the state, the active layer (`L1` /
`L2`, filled = muted), the pass with its notes (layer 1 ticks on top, layer 2
below, the active layer brighter), the playhead and `N/192` (brighter when `V` has something to undo, `FULL` at 192; `Z REC` on an empty loop in IDLE); at 8 bars only the bar marks are drawn, bar 5 taller.
Overlapping notes and chords play together over MIDI.
Settings in PERFORMANCE TOOLS -> LOOP (nine rows, six visible, scrolling): `LOOPER` (Enter = `Z`),
`REC` KEYS/SOUND, `LOOP BARS` 1/2/4/8, `LOOP CH`, `NOTE LENGTH` 100/75/50/25 %, `HOLD LAYER` (= `B`),
`LAYER` (Enter = `M`), `MUTE LAYER`, `TO MELODY`. Session only, never saved (neither the LOOPER nor the HELPER settings).

`REC` chooses KEYS (the notes pressed, before Smart Play) or SOUND (the notes generated by live playing, including chords and arp). Change it before arming or recording; the choice is locked during ARM/REC/DUB.

Both modes store note starts and ends on a grid of 1/6 of a sixteenth (a 1/96 note, about 20 ms at 120 BPM); a recorded note lasts at least one such tick. SOUND therefore keeps arp rates 1/16T, 1/32 and 1/8T and the arp gate as played, and KEYS keeps the timing of the hands instead of pulling it to 1/16. Swing or strum offsets finer than one tick are not preserved, and two attacks of one pitch inside one tick are one note. `TO MELODY` still rounds every note to the 1/16 grid of the Melody (length at least one step), so a triplet or 1/32 line loses its rhythm there. The 192-event pool is shared by both layers and undo, so an eight-bar 1/16 arp leaves room for 64 further events; additional notes are dropped with a FULL notice. An eight-bar 1/16T arp is exactly 192 notes and fills the pool; a 1/32 arp fills it in six bars.
Playback can schedule up to 32 simultaneous notes per plan; denser same-step chords may lose notes. TO MELODY accepts up to 128 events and refuses larger exports.

`TO MELODY` (last row of the LOOPER group): `Left/Right` picks the target synth A or B (shown
as `SYN A`/`SYN B`; session only; until picked it follows GEN TARGET, which
the pick never changes). The first `Enter` asks `REPLACE MELODY A WITH LOOP? ENTER`;
a second `Enter` within 4 s replaces the Working Melody of that synth with the unmuted layers as played (pitch and length as
recorded, cut at the pass end, no Smart Play; held and hidden (undone) notes
are skipped). Changing the synth, the number of bars or the MUTE mask resets the confirmation.
If that synth holds an unsaved Working Melody the toast is `SAVE OR DISCARD A FIRST` and nothing is exported.
A third `Enter` does not open the synth page. On success the toast is `MELODY A <- LOOP  CTRL+Z ON SYNTH A`: one Undo step, taken back with `Ctrl+Z` on the synth page (NOTES tab; back to STEPS or the
previous Melody). Nothing is saved automatically: `Alt+Enter` on the synth page saves.

The LOOPER and the HELPER (the partner) share one MIDI reply player, so
they never play together: while `HELPER` is not OFF the LOOPER does not work, the `LOOPER` row shows `HELPER ON`, and `Z` and `C` show
`LOOP: HELPER OFF FIRST`. Turn it off at INPUT > HELPER > OFF. Turning HELPER on stops a sounding loop (`LOOP: STOPPED, HELPER ON`; its notes are
kept, `C` plays it again once HELPER is OFF).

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
- HELPER (`HELPER`, `REPLY BARS`, `REPLY CH`, `FREEZE RIFF`, `VARIATION`, `NEW RIFF IF`): `HELPER` OFF/ANSWER/DUET/RIFF replies over MIDI to what you play
  (RIFF repeats a short riff built from your playing). `REPLY BARS` 1/2/4,
  `REPLY CH` (`DX ROUTE` = the PERFORM DX route, or CH1..16). With RIFF only:
  `FREEZE RIFF` (ON keeps the riff, OFF lets a new one in at the next bar),
  `VARIATION` EXACT/ENDING/DEVELOP/FREE, `NEW RIFF IF` 1 NOTE/3 NOTES/HALF
  (how much you play to start a new riff). Session only; replies go to
  external MIDI, so confirm the destination before turning HELPER on. While HELPER is not OFF the LOOPER is blocked (`LOOP: HELPER OFF FIRST`).
- `TILT TARGET` cycles A → B → DX → ALL. Each synth returns to its own MIDI CC base when you leave it.
  DX uses its pattern route. With no DX route, ALL still reaches A and B.
- `TILT SENS` (degrees for full scale), `TILT X`/`TILT Y`/`TILT Z` (the
  controller of each axis, or none; X = CUTOFF by default), `TILT ZERO` (the current pose becomes zero).

## Words on the screen

- `FEEL`: timing and strength of the hit (the FEEL page 3/3, and part G on DRUMS).
- `SOUND`: the timbre (the DRUMS tab "DRUM SOUND", SOUND on the synths).
- `HOLD`: holding a looper layer (`B`); not the same as ARP HOLD or CHORD HOLD.
- `HELPER`: the partner (reply, duet, RIFF; the old LOOP mode is now called RIFF).
- `DX ROUTE`: the loop plays on the channel and target of PERFORM DX.
- `P1`/`P2`/`P3`: the levels of the generation style.

## GENRE 1/3

The line beside `G` previews the next target. Check `APPLY` separately before pressing `Enter`.

| Key | Action |
|---|---|
| `Up/Down`, `Left/Right` | Select a field, then adjust it |
| `Tab` | Open GEN to change the target. `Esc` returns to GENRE. A second `Tab` opens FEEL. |
| `G` | Generate the displayed target. STEPS always writes one bar, even in `Profile only`. MELODY writes to A or B. TAKE opens a four-bar [draft](#genre-take-grid) while stopped. |
| `Enter` on RECIPE or KEY | Open the recipe or scale list. Choose with `Up/Down`, confirm with `Enter` or cancel with `Esc`. |
| `Enter` elsewhere on GENRE or on GEN | Run APPLY and send a [sound preset](#sound-presets) when available. This can replace steps even when G shows MELODY or TAKE. |
| `P` | Cycle STYLE through P1 (original), P2 (variation) and P3 (transform). At P3, listen for changes in House stab length or Electro bass timing. |
| `Left/Right`, `M` on KEY | Change the project root or cycle the scale immediately |
| `H` on KEY | Open the `LEGACY/AUTO/GRAPH` harmony strategy list (new projects start on `AUTO`) |
| `N` | Choose the next named preset and run APPLY |
| `M` on other fields | Cycle APPLY. `Profile only` keeps the steps. `New steps` replaces one bar of drums and A+B (`ALL`) or just A+B (`KEEP DR`). The BPM option also sets the displayed tempo. |

`*` marks an edit to genre, recipe, rhythm or harmony. `SCENE` names the active genre and recipe while you browse. Leaving GENRE keeps your genre, recipe and rhythm choices pending here and drops unapplied harmony changes. Other pages use the active profile.

`SUGGESTED` shows the recommended BPM. `!` marks a project tempo outside the genre’s range. Browsing keeps the tempo. The BPM option affects new steps from APPLY or `G` on STEPS. `G` on MELODY or TAKE leaves BPM unchanged. New steps take effect immediately when stopped. During PLAY, `QUEUED` means they start at the next bar.

### Sound presets

An available preset is marked `+SOUND` on APPLY. When `Enter` runs APPLY, the six genres below also send synth settings on the `SEQTRAK`, `GM`, `REAPER`, `FM-1` and `S-1` profiles, even in `Profile only`. `G` skips this send. On SEQTRAK, Synth A uses MIDI channel 8 and Synth B uses channel 9. Each synth receives `CUTOFF` (74), `ATTACK` (73), `RELEASE` (75), `REVERB` (91) and `DELAY` (94) in that order. Volume and pan stay unchanged. The previous controller selection is restored.

| Genre | Synth A | Synth B | Hint |
|---|---|---|---|
| House | CUTOFF 70, ATTACK 0, RELEASE 40, REVERB 0, DELAY 0 | 90 / 0 / 50 / 30 / 10 | A: SHORT BASS  B: PIANO/ORGAN |
| UK garage | 60 / 0 / 45 / 0 / 0 | 85 / 0 / 40 / 25 / 20 | A: SUB BASS  B: ORGAN STAB |
| Techno | 55 / 0 / 40 / 0 / 0 | 60 / 0 / 70 / 60 / 70 | A: SUB  B: CHORD STAB |
| Acid | 75 / 0 / 30 / 0 / 15 | 80 / 0 / 35 / 20 / 30 | A: SAW MONO  B: STAB |
| Dub (Reggae) | 45 / 0 / 60 / 0 / 0 | 70 / 0 / 30 / 50 / 80 | A: ROUND SUB  B: SKANK ORGAN |
| Trip-Hop | 50 / 0 / 60 / 0 / 0 | 60 / 30 / 80 / 60 / 40 | A: DEEP BASS  B: EP/PAD |

The values are the controller values in the order CUTOFF / ATTACK / RELEASE / REVERB / DELAY.
Listen on the device before judging them.

## GEN 2/3

`Tab` from GENRE opens GEN, `Tab` again goes on to FEEL, `Esc` returns to GENRE.

| Field | Values | What it does |
|---|---|---|
| `TARGET` | `STEPS` / `MELODY A` / `MELODY B` / `TAKE` | Plain `G` with TAKE opens a four-bar draft. `MELODY A/B`: `G` on GENRE writes a phrase into that synth's Melody; `G` on a synth's STEPS writes that synth's Melody. The synth switches to its Melody first; drums and steps stay. |
| `DRUMS` | `NEW` / `KEEP` | On STEPS, `NEW` replaces drums and both synths. `KEEP DRUMS` replaces only A+B. APPLY uses this setting whenever it writes steps. MELODY always keeps drums. TAKE uses its own grid. |
| `LENGTH` | `1/2/4/8` bars | Shared with MATERIAL. STEPS always writes one bar. TAKE stays at four bars. On MELODY this field shows the `REQUEST`. A Melody with notes or more than one bar keeps its own length. `SLOT` beside G means the saved Melody must load before its length is known. |
| `LIVELY` | `CALM` / `NORMAL` / `LIVELY` | Adjust density separately from STYLE. The result depends on the genre and recipe. |
| `NOTES` | `SHORT` / `MIXED` / `LONG` | How long generated Melody notes ring: the genre's gate, some held on to the next note (more before rests), or all legato. Steps have no note length. |

Settings live for the session.

### GENRE TAKE grid

Stop playback. On GENRE press `Tab` for GEN, set TARGET to TAKE and press `G`. The four-bar draft uses four consecutive free slots on the current page. SONG stays untouched. `Space` starts or stops the draft loop. The highlighted bar number follows playback. A thin line shows the step across DRUM, BASS and LEAD. The outline marks the cell being edited. Digits mute tracks.

From SONG, press `J` while stopped to start JAM at the selected row. `J` in the grid reviews all enabled bars for placement. An exclamation mark next to a destination row warns that it is in use. In JAM, KEEP protects parts from rerolling. All enabled parts go to SONG.

`Alt+W` switches between the local audio trace and the selection label. The trace follows the internal mix after volume control. MIDI sent to external devices supplies no return audio. Cardputer saves the setting after playback stops.

Move with the arrows. `Enter` toggles KEEP (padlock) and OPEN (no padlock). Choose a lane in the ALL column, a bar in the header or the top-left cell for the whole grid. `O` switches a bar OFF or back on. Leave at least one bar on. `G` rerolls OPEN cells in ON bars. It draws new rhythms and melodic shapes from the recipe while preserving the harmony. A manual rhythm stays pinned. `DRUMS FIXED BY RECIPE` means the kit stayed the same. OPEN bass and lead still reroll. During playback `G` stops and restarts at the first ON bar.

`Ctrl+C` copies a cell or a BAR header. Move horizontally along the marked row. `Ctrl+V` copies the notes exactly and marks the destination KEEP, even across different chords. `Esc` cancels the copy.

`Tab` on a bar header or cell opens GENRE for that bar. Check the `TAKE BAR n` heading. Use Up/Down to choose RECIPE, RHYTHM, STYLE (P1/P2/P3) or LIVELY and Left/Right to change it. Enter on RECIPE opens the list. `=` follows the common setting. A recipe must belong to the same genre and preserve the TAKE harmony. An incompatible choice shows a warning and resets RECIPE to `=`. Press `G` to reroll only this bar's OPEN cells. The overrides last for this draft only.

`Tab` on the ALL column opens `TAKE ALL`. Change the genre, project key and harmony here. On KEY use Left/Right for root, Enter to pick a scale, `M` for the next scale and `H` for harmony. Root and scale changes immediately transpose KEEP and OPEN bass and lead in every ON bar by scale degree. Drums stay unchanged. OFF bars catch up when switched on. Chromatic notes keep their offset from the nearest scale degree. Ties use the lower degree. A shorter scale uses its last degree for higher degrees. `CANNOT TRANSPOSE` leaves the previous key and notes intact if a root shift goes outside MIDI range. Use `G` only to reroll OPEN cells.

In either scope, `Tab` or `Esc` returns to the same grid cell. The new key stays in effect for the next roll. `Ctrl+Z` in the draft discards the entire draft and restores the previous key.

`Esc` in the grid or keeping the last cell opens the summary. In a regular TAKE, `OPEN = EMPTY` means OPEN cells become rests. JAM shows `ALL ON PARTS` and includes every part of each enabled bar. Both modes omit OFF bars. `X` discards, `Esc` goes back and `Enter` opens SONG placement. Choose a row with Up/Down or jump eight with Left/Right. `Enter` places the draft. If any row is occupied, `OVERWRITE ROWS n-m?` asks for confirmation. `Enter` replaces the row references, including Voice and STEPS overrides. The old patterns remain in their slots. `Esc` cancels and returns to the row cursor. Later rows stay put. The song extends as needed up to row 128. `Esc` at the cursor returns to the draft. Leaving the workflow discards the draft. `Ctrl+Z` in SONG undoes placement in one step.

## FEEL 3/3

| Key | Action |
|---|---|
| `Tab` / `Up/Down` | Select FEEL field |
| `Left/Right` | Adjust selected value |
| hold `Left/Right` | Accelerated adjustment |
| `Enter` / `Space` on PRESET | Apply selected FEEL preset |
| `P` | Cycle shared P1/P2/P3 request level |

FEEL owns timing and velocity only: profile, swing, bounded feel amount, velocity
variation, repeat cycle `1/2/4/8`, and presets.

## SYNTH A / SYNTH B

Follow [MIDI setup](../../../docs/user/MIDI_SETUP.md) to enable SEQTRAK over USB and stop both devices. Press `Alt+T` to open [SEQTRAK MELODY](../../../keys_sheet.md). Follow the active pattern channel and position (normally A → S1, B → S2). OVERVIEW selects the matching channel in HUB. Select S1/S2/DX with `1/2/3`, switch Roll/List with `V` and exit with `Esc`. The previous local tab stays selected. Enter on an empty step adds one note. R refreshes after CHANGED, STALE or TIMEOUT. While the SEQTRAK plays the notice is `STOP SEQTRAK` (the header tag reads `STOP SEQ`): the status is polled about once a second (only on this screen, not during a write, paste or window) and the pattern is read again when the SEQTRAK stops. Inside SEQTRAK MELODY, 4 visits drums and Alt+T returns to the local page without copying notes. `Fn+1..0` mutes the internal tracks on every SEQTRAK screen (HUB, MELODY, DRUMS, the rhythm browser): 1/2/3 SYN-A/SYN-B/DX, 4..0 drums for every kit, with a toast such as `KICK MUTED` / `KICK ON`; key repeat is ignored and no draft, modal or device write is touched. While a rhythm is heard it is the audition mute.

On local SYNTH A/B, `Opt` or `Alt+R` switches between the 16 steps and Melody. The local Piano Roll keeps 12 pitch rows (one octave), transport, tabs, shortcuts and numbered mutes on screen. In `C2 L0.7 V112 ACC CUT`, C2 has a set length of 0.7 sixteenth notes and a velocity of 112. ACC marks an accent. SLD means slide and A+S means both accent and slide. CUT means the next note stops it early. In Song mode a temporary switch to STEPS lasts until the next Song selection. Use `Opt` on the SONG cell to store that choice for the row.

When you use `Alt+T` from a local melody, the linked SEQTRAK Roll opens a 17-row grid. Direct entry to Studio and entry from STEPS use a compact grid with the transport visible. In the linked Roll, `Alt+E` makes room for the note fields. `Esc` cancels the draft and restores the full grid.

In the local Melody Roll, use `Shift+J` to zoom between one, two and four bars, up to the phrase length. Plain `J` joins notes locally and changes zoom in SEQTRAK. The labels `GP MUTE`, `HEAR` and `SQ MUTE` distinguish a local track, temporary listening and a device request. In HUB, `--` means unknown. `REQUESTED` identifies a value sent to the device without readback.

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
| `D` on STEPS | With NOTE ENTRY off, cycle NEXT from the current pattern. Try `ANSWER`, then `SHIFT -1`, `+1`, `-2` and `+2`. `Enter` applies NEXT and `Esc` cancels it. In pair view select the target slot first. With NOTE ENTRY on, `D` plays the pitch D. On LOCAL `D` raises Env Amount (MORE ignores it) |
| `D` on MELODY | Vary the focused bar in place. Cycle through `ANSWER`, `SEQUENCE`, `SYNCOPATE`, `CONTOUR`, `OCTAVE`, `SHIFT -1/+1` (one sixteenth), `SHIFT -2/+2` (two sixteenths), `REVERSE` (pitch order), `STACCATO` (shorter notes), `LEGATO` (joined notes) and `ORIGINAL`. Unavailable moves are skipped. `Ctrl+Z` undoes the last change |
| `Alt+D` | Prepare CONNECT in NEXT |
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
| `G` on STEPS | Genre/recipe/rhythm/STYLE/harmony generation of the selected synth, NOTE ENTRY OFF |
| `P` on STEPS | Cycle shared request level P1 -> P2 -> P3 (P1 faithful, P2 variation, P3 rework); affects the next G, NOTE ENTRY OFF |
| `Alt+G` on STEPS | Legacy genre-based generator of the selected synth; does not use shared STYLE |
| `Ctrl+J/K` or `Alt+Left/Right` on STEPS | Rotate selected 16-step synth pattern one step earlier/later; one Undo. Refused while Song, NEXT, Working Pattern or pending generation owns the slot |
| `Ctrl+Backspace` on STEPS | Clear the whole pattern of the selected synth, one Undo (toast `PATTERN CLEARED  CTRL+Z UNDO`); ignores the selection (an area is erased by `Backspace`, toast `SELECTION CLEARED`) |
| `Alt+O` | Cycle the synth output mode (toast `SYNTH A OUT:`) |
| `Alt+I` on local MELODY | While stopped, arm/disarm playback of the saved Melody with Working edits intact. `Space` plays; stopping returns to Working. [Compare and keep both](../../../docs/local-melody-compare.md). |
| `Alt+Enter` / `Ctrl+Enter` | Accept working material |
| `Alt+Backspace` | Discard working edits to accepted material |
| `Enter` with NEXT ready | Request GO; while playing, activate at the next bar |
| `Esc` with NEXT ready | Cancel NEXT, or disarm queued GO while keeping NEXT |
| `Ctrl+C/V` | Copy / Paste |

`Alt+X` is reserved globally for LiveMix and therefore is not a Synth DISCARD chord. Likewise, the current hard-global `Alt+V` route is not a reachable Synth CONNECT shortcut.

On the Melody editor (`SOURCE: MELODY`), `Left/Right` move along time and `Up/Down`
move the note to the next note of the project key shown as `KEY C DOR` in the
header (a note outside the key goes to the nearest key note); `Ctrl+Up/Down`
move it by exactly one semitone. `K` raises the key's tonic a semitone and `M`
picks the next scale; notes stay where they are, and G generates in the same
key. `V` switches to list view. `Enter` adds a note,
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

`G` (or `Alt+G`) on the Melody generates a whole phrase from the genre, key and STYLE:
as many bars as MATERIAL LENGTH asks for (1, 2, 4 or 8), for this synth only,
replacing the Melody as one edit. Each press gives another phrase; `Ctrl+Z`
brings the previous Melody back. Steps, slots and Song rows are not touched.
GEN `LIVELY` and `NOTES` shape it. The grid step that `G` used to cycle is the
Cardputer `Aa` key tapped alone (`Ctrl+G` on the emulator).

In NOTE ENTRY, repeating or holding the same pitch can extend the note into the
next step as a continuation (shown as `TI`), rather than entering a new attack.

In STEPS outside NOTE ENTRY, plain `G` uses the active Genre/Variant/Rhythm/P-level/harmony identity. During PLAY
the selected lane publishes at `BAR_START`; the other synth and drums stay unchanged.
Inside NOTE ENTRY, `G` and `P` remain note input (including scancode-only events).
`P` only changes the shared request selector (P1/P2/P3 internally); it does not regenerate,
change the current pattern, or replace Undo. DRUMS and MATERIAL see the same selector.
`Alt+G` retains the legacy algorithm and the same selected-synth scope; it is not
whole-scene CHAOS. In STOP its runtime events update immediately; in PLAY the old
runtime remains audible until `BAR_START`, just as for G.
Undo before that boundary cancels the pending activation; Redo during PLAY and
Undo after activation require STOP (`UNDO/REDO: STOP OR WAIT`).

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
| `G` | Generation on DRUMS: strong regeneration of RHYTHM + FEEL as one Undo step, at the current P-level |
| `Ctrl+G` | Randomize focused drum voice |
| `Alt+G` | Full-pattern CHAOS (in the RHYTHM BROWSER: previous group) |
| `P` | Cycle shared P1/P2/P3 request level (P1 faithful, P2 variation, P3 rework) |
| `Alt+O` | Cycle DRUMS output mode (toast `DRUMS OUT:`) |
| `Ctrl+C/V` | Copy / Paste |

## SONG

| Key | Action |
|---|---|
| `Left/Right` | In ALL view, move across `Synth A -> Synth B -> Drums -> DX`, where crossing the outer edge changes edit Song slot A/B |
| `Up/Down` | Move Song row |
| `Enter` | Open the cell's pattern in its synth editor. On another page one Enter switches the page (`PAGE n  Bk`) and then opens the pattern automatically once the page has loaded. Refused while the working melody or steps are unsaved (`SAVE MELODY FIRST` / `SAVE STEPS FIRST`) |
| `Q..I` | Assign existing slot from visible `PAT:A/B` context |
| `G` | Generate safe material and assign selected cell; unique Song-generated material rerolls in place |
| double `G` | Materialize Synth A + Synth B + Drums for current row |
| `Alt+G` | Generate selected area |
| `Ctrl+G` | Cycle Song generator mode |
| `Backspace` | Clear current cell / selected Song cells |
| `Ctrl+Backspace` | Clear the whole Song (`Alt+Backspace` only shows the hint `CTRL+BKSP CLEARS SONG`) |
| `B` | Toggle visible `PAT:A/B` assignment bank |
| `Alt+B` | Flip stored-reference/selection bank |
| `Opt` | (Cardputer) Synth A/B column: that voice's source STEPS <-> MELODY, as `Opt` on the synth page |
| `Ctrl+B` | Play Song slot A/B from the next row. Pressed again on the same row before the boundary it cancels the switch (`PLAY SWITCH CANCELLED`); a reverse on the same row can share the boundary |
| `Alt+[` / `Alt+]` | Previous / next pattern page when the resident 16-slot page is full |
| `D` | Insert a linked repeat after this row. Changes to the patterns affect every linked cell |
| `Ctrl+D` | At STOP insert an independent copy in free A/B/Drums slots. Unavailable on rows with a DX assignment |
| `Ctrl+U` | At STOP separate a linked A/B/Drums cell in place. Other tracks stay linked |
| `Ctrl+Z` | Undo or redo the last copy in SONG, including the loop range. Undo frees copied slots and preserves Melody files on SD |
| `Ctrl+N` / `Ctrl+M` | Insert / remove row |
| `V` | Cycle lanes ALL -> AB -> DR |
| `X` | Split compare |
| `J` | JAM from this row at STOP. Four free slots, starts TAKE immediately. Enter protects from G, O disables a bar. J opens the summary for all enabled bars. Enter continues to placement |
| `K` | At STOP preview the join into this row in playback order. K, Esc or Space restores the original position and loop |
| `L` | Loop selected rows, or the four-row block at the cursor, clipped at the end. Repeat on the same range to disable |
| `Ctrl+L` | Loop selection, or disable the loop when nothing is selected |
| `Ctrl+R` | Reverse playback |
| `Alt+X` | LiveMix ON/OFF |
| `Ctrl+C/V` | Copy / paste linked cells with their STEPS overrides |
| `P` | Cursor to playhead |
| `Alt+Q/E/R/T` | Store row markers 1–4. In SONG, `Alt+T` stores marker 4. Use `Fn+M → SEQTRAK` to open Studio. |
| `Ctrl+Alt+Q/E/R/T` | Go to the corresponding marker |
| `Alt+J` | While stopped, open GENRE with TARGET TAKE. Press `G` to draft. Summary `Enter` goes to this row and asks before overwriting. During playback shows `STOP FIRST` |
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

Song editing distinguishes Song-generated material from manual/imported material.
Clearing a Song cell removes its arrangement reference; an unreferenced Song-generated
orphan may be reused by later Song generation, while non-empty manual/imported patterns
are never reclaimed automatically. A resident page still contains 16 slots per track;
if all of them are legitimately referenced/manual, use `Alt+]` to move to another
pattern page instead of clearing the project. Song stores page-aware global pattern IDs,
so playback can return to the required page through the existing deferred page-switch
path.

## MATERIAL

Generated-Phrase product workflow. The request (`LENGTH`/`STYLE`/`TO`) and
`LAST ACCEPTED` (`BAR`/activity) are separate objects, never one shared
timeline.

| Key | Action |
|---|---|
| `Up/Down` | Move focus `LENGTH -> STYLE -> TO [-> BAR]` (`BAR` only when a live accepted Phrase exists) |
| `Left/Right` | Adjust the focused field (length 1/2/4/8, style, TO placement, or accepted bar) |
| `Enter` (focus `TO`) | `EXPLICIT` row -> `APPEND` (no effect while already `APPEND`) |
| `Enter` (focus `BAR`) | Focus the accepted bar's Song/pattern context (STOP-only) |
| `G` | Generate into the resolved `TO` row |
| `P` | Cycle `STYLE` (same value as the focused STYLE field) |
| `D` | Grow an eligible fresh TAKE (see below) |
| `R` | Make room: reuse unused takes (plain `R` only; Alt/Ctrl/Meta+R are other shortcuts) |

`TO` always shows the row `G` would actually target right now: `APPEND` resolves
against the Song's current logical end every frame. Moving `TO` manually selects `EXPLICIT`. Admissibility
(`FREE`/`OCCUPIED`/`NO ROOM`) mirrors the exact generation-availability check.
`LAST ACCEPTED` is retrospective only and disappears (`LAST --`) if its
generated material is no longer structurally present in the Song.

In GENRE choose House → Original or Club Groove, or Electro → Electro Funk. Set RHYTHM to AUTO. To keep your current steps, select `Profile only` on APPLY and press `Enter` there. On MATERIAL set `LENGTH 4B`, `STYLE P3` and `TO APPEND`. Press `G` for a fresh TAKE, then `D` before editing it or changing its settings. Depending on the rhythm you can get `DEVELOP + BREAK 8B`, `BREAK ONLY 4B` or `DEVELOP ONLY 4B`. Playback changes at the next bar boundary. `Ctrl+Z` removes the added cycle in one step.

If you see `HOUSE 8B: SET 4B P3, G THEN D`, start with four bars as above. For `P: SET P3, THEN G` or `SET 4B, PRESS G`, choose those settings before making a new take. For `ACID CAN'T GROW: SONG F FORM` or the same message in another genre, open SONG with `Alt+6` and press `F` to use the genre’s form. On MATERIAL BANK, `D` still means derive.

### Make room (MATERIAL, `R`)

Check `FREE n/16` on MATERIAL before pressing `G`. A four-bar TAKE needs four consecutive slots on the current pattern page. `NO ROOM IN SONG` is a different limit. Move `TO` to a suitable Song position.

If you see `SONG USES 16: ALT+] NEXT PAGE`, press `Alt+]` and try `G` on a free page. `Alt+[` goes back. This keeps the Song intact. `D` needs the original TAKE on its page. Changing pages lets you start a new TAKE.

Press plain `R` for MAKE ROOM. `REUSE n UNUSED SLOTS?` offers unedited takes generated this session, outside the Song and clear of current, Working, NEXT and Undo protection. `Enter` allows later reuse. `Esc` cancels. `R` then `S` opens the slot chooser. If the slots are split, use the next page.

Permission alone erases nothing. Generation tries empty space first. **After replacement, Undo restores the Song rows but cannot recover the old slot contents.** Removing a Song row alone leaves its patterns in place.

Permissions expire on page changes, scene load or a new scene. Editing a slot cancels its permission.

#### Choosing slots yourself (`R`, then `S`)

| Key | Action |
|---|---|
| `Left/Right` | Move one slot |
| `Up/Down` | Move one bank (8 slots) |
| `Enter` on `~` | Allow replacement (asks to confirm the first time) |
| `Enter` on `*` | Cancel the permission |
| `Enter` on a held slot | Names what holds it; nothing changes |
| `R` / `Esc` | Back to MATERIAL |

Grid characters: `.` free, `~` unused (may be allowed), `*` allowed, letters = held and therefore protected:
`S` Song row, `P` Phrase Bank, `C` CURRENT, `W` working edit, `N` queued NEXT, `M` Melody, `U` live Undo.
`SLOT SPACE: NOW / AFTER ALLOWED` shows, for TAKE at the selected LENGTH and for GROW 4B/8B, whether a
consecutive run exists now and after the allowed replacement; it says nothing about whether GROW will run
(style, edits and an already published cycle are reported by `D`).

## MATERIAL BANK

Capture/derive/write workspace. Its own `TO:` destination and generation length are
independent of the MATERIAL product request above.

| Key | Action |
|---|---|
| `1..4` | Select Phrase A/B/C/D |
| `Up/Down` | Capture/generation length `1/2/4/8` |
| `Left/Right` | Preview saved Phrase bar |
| `Ctrl+Left/Right` | Move visible `TO:` +/-1 row |
| `Ctrl+Up/Down` | Move visible `TO:` +/-8 rows |
| `R` | Cycle capture role |
| `P` | Cycle derive parent |
| `Enter` | Capture current Song region |
| `D` | Derive parent into selected slot |
| `G` | Generate fresh connected Phrase at `TO:` |
| `W` | INSERT saved Phrase before `TO:` and shift following rows |
| `Alt+W` | REPLACE Phrase lanes at `TO:` without row shift |

Fresh multi-row Phrase generation is STOP-only. During PLAY it reports
`STOP PLAYBACK FOR PHRASE`; successful `G` or `W` advances `TO:` by Phrase length.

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
the source (an 8-row TAKE over two 4-bar sections plays rows 1-4, then 5-8). The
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
| `Y` | Preview the selected layer while paused or stopped. Use the active A-B loop or up to GEN LENGTH bars starting here |
| GRAB `Tab` | Switch SYNTH A/B for this capture, starting from GEN TARGET |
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
