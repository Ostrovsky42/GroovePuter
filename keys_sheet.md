# SEQTRAK MELODY keys · experimental builds

Stop playback and select the SEQTRAK profile. From either synth press Alt+Tab to reach MIDI. Press Enter on the controller row and select SEQTRAK MELODY at the end of the menu. Ordinary builds omit the entry.

| Key | Effect |
|---|---|
| ↑ / ↓ | Select an event in List |
| C | Cycle through chord notes from low to high |
| Enter | Refresh the current pattern when no draft is open |
| Esc or Backspace | Leave, cancel the read, or review discarding a draft |
| Space | Panic and stop in the editor |

## SDL simulator

| Key | Effect |
|---|---|
| 1 / 2 / 3 | Read the simulated SYNTH 1, SYNTH 2 or DX |
| V | Toggle Roll and List |
| ← / → | Move a sixteenth in Roll |
| F | Cycle Gate, Pitch and Velocity |
| Alt+← / Alt+→ | Adjust Gate by 120 Yamaha ticks, pitch by one semitone or velocity by one |
| Enter twice | Review and apply a single draft to the simulated device |
| I, then Enter | Preview and save a local Melody in the indicated free slot of the current synth |

In a chord, choose a specific note with C or select its List row before editing. Esc backs out of the confirmation. Import writes to the local project, even in the simulator.
