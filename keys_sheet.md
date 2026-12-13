# SEQTRAK MELODY keys

Select the SEQTRAK profile, enable USB OUT and stop playback on both devices. Press **Alt+T** from either synth. You can also use Alt+Tab to reach MIDI, press Enter on the controller row and select SEQTRAK MELODY at the end of the menu.

SYNTH A starts on S1 and B on S2. Each remembers its last part until restart. Cardputer keeps the Roll/List cursor per synth and part for the current connection, project number and pattern slot. A confirmed grid alignment can also return if the same anchor note is present. Esc returns to your previous tab. CHECK DEVICE takes priority over the remembered part.

| Key | Effect |
|---|---|
| ↑ / ↓ | Select an event in List |
| C | Cycle through chord notes from low to high |
| 1 / 2 / 3 | Read SYNTH 1, SYNTH 2 or DX on the connected SEQTRAK |
| R | Read the pattern again. CHANGED, STALE and TIMEOUT never trigger a page reload by themselves. |
| 4 or Alt+T on Cardputer | From the orange editor, inspect SEQTRAK drums. Esc returns to the same melody. Finish or cancel any draft first. |
| Esc | Cancel a draft or leave the editor |
| Space | Panic and stop in the editor |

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
- F selects Gate, Pitch, Velocity or Time (T). Alt + Left / Right creates a draft.
- Gate, Pitch, Velocity and Time show an inline draft. Enter writes once. Esc cancels. Keep the selected project and pattern unchanged until VERIFIED.
- CHECK / VERIFY means the complete pattern is being read again. VERIFIED means the expected event and its neighbours matched. CHECK DEVICE means the outcome is unknown and requires inspection on SEQTRAK.
- Esc cancels before transmission. After transmission starts, an interruption can leave the outcome unknown.

RAW means the position origin has not been calibrated. The first write should be a length change on a single note in a copy of a project. Real hardware behaviour is not yet verified.

## Cardputer 0.9.48

AUTO? estimates grid phase when two or more distinct onsets agree modulo 120 ticks. A shared timing offset can be intentional. K confirms a known grid note for local import. RAW uses tick zero. The Roll shows the current bar, total bars and absolute step.

| Key | Effect |
|---|---|
| Enter on an empty step | Insert MIDI note 60, velocity 100, release 64, gate 120. The editor checks the pattern and sends one change. |
| Alt+Enter | Add MIDI note 60 to an occupied step when it does not overlap another note of the same pitch. |
| D | Copy the selected note by its duration rounded up to whole sixteenths. Preserve timing offset, pitch, velocities and gate. |
| Backspace | Delete the selected event. |
| Up/Down in Roll, Left/Right in List, A/Z | Raise/lower pitch by one semitone |
| S/X | Raise/lower pitch by an octave |
| Ctrl+Left/Right | Move the cursor by one bar |
| Alt+Up/Down | Scroll pitch range in Roll |
| F to T, Alt+Left/Right | Move by one sixteenth per press. Enter writes the displayed draft. |

Enter on a draft applies it once. D and Backspace show the target inline, then Enter applies or Esc cancels. No extra screen opens. New events must fit within the cycle, avoid same-pitch overlaps and keep the total at or below 127. CHECK DEVICE requires manual inspection before another edit.

SYNC and VERIFY keep the last view visible while reading. STALE or TIMEOUT retains the last available view, marked read-only. R requests a fresh copy. CHANGED indicates a notification from the instrument. No timer reopens the pattern. On refresh, the cursor follows the same event or stays on its step in Roll. In List, deletion selects the nearest remaining row.

## SEQTRAK drum patterns on Cardputer

From any DRUMS tab press **Alt+T** with both transports stopped. From the orange melody editor use **4** or **Alt+T**. Only the selected track is read. The grid shows up to 64 steps at once, with a second page for steps 65–128. The bar height represents velocity.

| Key | Effect |
|---|---|
| 1–7 or ↑ / ↓ | Select Kick, Snare, Clap, Hat 1, Hat 2, Perc 1 or Perc 2 |
| ← / → | Inspect one step |
| Ctrl+← / Ctrl+→ | Jump 16 steps |
| R | Request the current track again |
| Esc or Alt+T | Return to the previous DRUMS tab or the melody editor that opened the view |

READ ONLY prevents edits and imports. N, V, G, RET and TIME show MIDI note, velocity, gate in ticks, retrigger and raw micro timing. REST means SEQTRAK returned an empty step. TIMEOUT shows the last requested address. CACHED marks the previous read. R retries the selected lane. A track currently assigned to SYNTH cannot supply drum steps.
