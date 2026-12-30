# Troubleshooting

**GroovePuter 0.9.78-dev** · [Quick start](QUICKSTART.md) · [MIDI setup](MIDI_SETUP.md) · [Studio keys](../../keys_sheet.md)

## Project and SD card

**SD ERROR / RESTART.** Saving is blocked to protect unreadable work. Power down. Back up the card, check the copy on a computer and restart with a readable card. A new scene at startup does not prove that the original project was empty.

**SAVE AS requires a different name.** Use Enter on Save to update the current project. For a separate copy, press A on that row and choose a fresh name. A name can remain reserved by a backup, pattern page or Melody.

**Missing projects after an update.** Stop before using Clear Project or saving under an old name. Power down, back up the card and look for `/grooveputer/projects/`. If upgrading from v0.9.24 or earlier, follow the [folder migration steps](../releases/0_9_38_RELEASE.md). Keep the original card until you have checked the copy.

**`PROJECT SAVED; WORKING UNSAVED`.** The saved project still contains the accepted version of a synth part. Return to the synth before loading another project. To keep the working edit, press `Alt+Enter` to accept it, then save the project again. Save As is available with `A` on the Save row.

**A take succeeded but the screen says `NO SLOTS`.** Read `LAST` for the range already placed. `TO` refers to the next insertion. Use `R` in MATERIAL to review reuse options or `Esc` to leave them unchanged. When `D` reports `CAN'T GROW: SONG F FORM`, open SONG with `Alt+6` and use `F` for FORM. See the [four-bar example](QUICKSTART.md#4-develop-the-take).

## MIDI export

| Message | What to do |
|---|---|
| `STOP TO EXPORT` | Stop playback, then run **PROJECT → SCENES → Export MIDI** again. |
| `SET MAP` | Press `Enter` to review the [file channels](MIDI_SETUP.md#export-the-committed-song) and again to export. Save the project to keep the map. |
| `DX CH03 BUSY  TRY CH05` | The proposed DX channel was occupied. The map already selects a free channel. Numbers vary by project. |
| `DX CHANNEL CONFLICT` | Choose a DX channel unused by Synth A, Synth B or any drum. Press `Enter` again. |
| `SONG CHANGED. RETRY` | Check that the intended Song is still selected, then reopen **Export MIDI**. |
| `EXPORT: MATERIAL READ FAILED` | Check that the Song's referenced Pattern pages and Melody material are present. Reload the project if needed; do not assume an incomplete export is usable. |
| `EXPORT: SONG CHANGED; RETRY` | Let the current edit/save operation finish, then start a new export. |
| `EXPORT: MIDI VALIDATION FAILED` | Keep the GroovePuter project. The temporary output did not pass validation; retry once after returning to a stable stopped state. |
| `EXPORT: SD WRITE FAILED` | Check that the SD card is mounted, writable and has free space, then retry. |
| `MIDI NOTES FLATTENED; SEE TRACK MARKERS` | Export succeeded with documented limitations. Conditional/probability notes are always present in SMF; Voice audio and Drum-only processing are omitted. |

Export writes a temporary file, validates it and then promotes it to a new final
name. A failure message does not mean the export succeeded. Keep the editable
project as your recovery copy.

## MIDI profile and routing

Stop both transports. For a direct SEQTRAK connection check **PROJECT → MIDI**. Choose USB Role `COMPUTER`, profile `SEQTRAK`, External MIDI `INT + MIDI` and MIDI OUT `USB` or `USB+DIN`. Save the settings with `Enter` where prompted, save the project and reboot. A USB keyboard uses the `KEYBOARD` role instead. See [MIDI setup](MIDI_SETUP.md).

| What you see | What to do |
| --- | --- |
| `NO ROUTE` in DX | DX patterns have no live destination. Editing and export still work. For playback, use INT + MIDI with SEQTRAK or REAPER. |
| `USB OFFLINE` in DX | Check the running USB role, host and data cable. Press `Fn+3`, then `Alt+Tab` and `O` from NOTES to check [DX output status](MIDI_SETUP.md#dx-output-status). |
| `DIN OPEN` | The local port is open. Check the adapter, cable and receiver channel if the instrument is silent. |
| `NO MIDI OUT` or a silent MIDI Player | The player drives external instruments only. The line above `1-9 MUTE` names the reason. See [MIDI Player](../../MANUAL.md#10-midi-player-and-hub-midi). |
| `NO ROUTE` in SEQTRAK Studio | The current pattern has no matching destination. Choose the channel in `Fn+M → SEQTRAK → HUB`. |
| `STOP SEQTRAK` | Stop the Yamaha transport and wait for the new read. |
| `STALE`, `CHANGED` or `TIMEOUT` | Treat the view as out of date. Confirm the device project and pattern, then press `R` for a new read. |
| `USB LOCKED: REPLUG` | Stop, reconnect USB and read the part again. If a write had begun, inspect the actual pattern first. |
| `R CHECK BAR` | Stop playback, restore the original Yamaha project and patterns, then press `R`. [Compare the drum bar](../../MANUAL.md#check-an-interrupted-drum-paste) before requesting a fresh preview. |
| `CHECK PATTERN` / `READ INCOMPLETE` | Check the project, slots and lengths on the original device. Read again with `R`. For a custom retrigger compare manually. Backspace dismisses this comparison only. |
| `CHECK DEVICE` | A change may already be on the instrument. **Do not repeat the write.** Compare the affected notes or hits on the device, then refresh with `R`. |
| `PLAN UPDATED` | The target changed. Recheck the project, pattern numbers, skipped lanes and count of writes. `Esc` cancels before writing. |
| `READ ONLY` or `PROTECTED` in a paste or import preview | Press `Esc` and choose empty bars. The entire plan is blocked if it would delete or replace hits, remove notes or shorten existing notes. A long note from an earlier bar can block a melody paste even with `OLD 0`. |
| `HIT TIMING READ ONLY` or `TIMING OFF / CENTERED` | This firmware disables SEQTRAK hit timing writes. Drum paste adds hits at the center of each step. |
| `CUSTOM/LOCK ENT=DEL` | `Enter` explicitly deletes this protected hit. `Esc` cancels. Reconnecting, starting playback or refreshing that lane cancels the prompt. Check the pattern and step again before editing. |
| `--` or `NO CC DATA` in HUB | Volume or mute is unknown. A second press confirms the proposed first request. |
| `VOL REQUESTED`, `MUTE REQUESTED` or `REQUESTED` | Check the device itself. These labels only record what GroovePuter requested. |
| `MIDI BUSY - RETRY` | HUB rejected the new control request. Wait for the current transfer to finish, then retry that control. |

Use a spare project for tests. A multi-step operation can leave earlier writes in place. Local `Ctrl+Z` cannot undo changes already sent to the instrument. Direct USB and drum microtiming still need [hardware verification](../releases/0_9_58_READINESS.md).
