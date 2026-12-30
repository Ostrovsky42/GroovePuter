# MIDI setup and Song export

**GroovePuter Instrument Polish candidate · Cardputer ADV** · [First session](QUICKSTART.md) · [Studio key reference](../../keys_sheet.md) · [Troubleshooting](TROUBLESHOOTING.md)

## Choose what you want to do

| Goal | Start here |
| --- | --- |
| Hear only the built-in instruments | Set **External MIDI** to `INTERNAL`. The input settings are independent. |
| Send notes and clock to a synth | Select its **Device Profile**, enable `INT + MIDI` and choose **MIDI OUT** for the connected port. |
| Play from a USB keyboard | Choose **USB Role → KEYBOARD**, save and restart. Enable MIDI Input and choose its channel and route. Use DIN for outgoing hardware MIDI while USB hosts the keyboard. |
| Inspect Yamaha SEQTRAK patterns | Use the [first read](#first-seqtrak-read) below. Studio needs USB and the SEQTRAK profile. |
| Record a performance in REAPER | [Record live MIDI over USB](#record-live-midi-in-reaper). |
| Open a Song in a DAW | [Export a MIDI file](#export-the-committed-song) with any profile, even without MIDI hardware. |

## Configure the Cardputer

Stop playback. Press `Alt+0` and use `Tab` to reach **PROJECT → MIDI**. Select a row with up/down and change its value with left/right.

| Row | What it controls | When it takes effect |
| --- | --- | --- |
| USB Role | `COMPUTER` makes Cardputer a USB device. `KEYBOARD` makes it the host. `OFF` disables the role. Some builds lock the role to COMPUTER. | Press `Enter` to save, then restart the Cardputer. |
| Device Profile | Channel assignments, drum map and supported controls for `SEQTRAK`, `GM`, `GENERIC`, `REAPER`, `FM-1`, `S-1`, `P-6` or `CIRCUIT`. | A star marks an unsaved selection. Press `Enter` and restart if prompted. |
| External MIDI | `INTERNAL` or `INT + MIDI`. Internal sound stays active in both. Selecting a new profile leaves this switch alone. | Press `Enter` to save. Restart if prompted. |
| MIDI OUT | `USB`, `DIN` through the Grove port, or `USB+DIN`. Use a MIDI adapter for the Grove port. | Changes immediately. Save the project to keep the choice. Start playback again to send clock to a newly enabled port. |

See the [profile table](../../MANUAL.md#device-profiles-what-they-cover-and-what-is-seqtrak-only) for channel numbers and hardware status. The profile in effect at startup determines pattern routing. Changing a profile leaves the notes in your Song intact.

## Clock input

Open TEMPO with `Alt+Y`. Press Down, then Left or Right to select INTERNAL, USB or DIN. `Enter` cycles the choices, as does `Y` from either row. Selecting USB or DIN here enables FOLLOW. Older external settings load as USB. Select DIN once if your clock arrives through the Grove MIDI adapter.

Only the selected input drives Clock, Start, Continue and Stop. The other input cannot take over automatically. If the signal disappears, check the indicated cable and restart the sender. Switch to INTERNAL to resume using the project tempo. The input choice is independent of MIDI OUT, the note-input channel and the device profile. USB Start and Continue still invalidate a stopped-device Studio session for write safety.

In MIDI Player, `C` cycles the same sources while preserving FOLLOW. `G` toggles FOLLOW when an external source is selected. In `Alt+P` → `D`, check the source and the count of ignored messages from the other port. This is cumulative since startup. It does not measure dropped notes.

## DX output status

**Check project mutes first.** Press `Fn+5` for HUB OVERVIEW. Underlined keys are muted. Tap `1` for A, `2` for B or `3` for DX to restore a muted part. The drum keys are `4` Kick, `5` Snare, `6` Clap, `7` Hat 1, `8` Hat 2, `9` Perc 1 and `0` Perc 2. The SEQTRAK profile sends both Perc 1 layers to CH6 and both Perc 2 sounds to CH7. Selecting a local step sound sends no patch change. A flashing key shows a sequencer hit even if the part is muted.

Press `Fn+3` for DX, then `Alt+Tab` to open MIDI from NOTES. Use left/right to select a CC and up/down to send it. Hold `Ctrl` for single steps. Press `O` to check the pattern route. `MIDI OFF` means output is disabled. `NO ROUTE` means the part has no external MIDI destination. You can still edit, save and [export it](#export-the-committed-song). For external DX, enable `INT + MIDI` with SEQTRAK (CH10) or REAPER (CH3). On the DX page, `Alt+O` toggles a separate local TB-303 for the sequencer. It plays the top note of a chord and leaves MIDI chords intact. It starts off after reboot.

The DX MIDI OUT view shows the active ports. Press `O` again to return to the controls. `USB+DIN` sends the same notes and channels to both. `NEXT` shows a pending MIDI OUT change. Press `M` here to check device memory. Since dx.6, `D` on the DX MIDI tab shows audio block and UI timing across all tracks. OVER BUDGET shows the percentage and count of late blocks. Press `P` on this tab for average times and a breakdown of the slowest block. Press `C` to inspect core usage. While stopped, press `Enter` there to select SERIAL, DUAL (the Cardputer default when available) or DETAIL for the next run. Only DETAIL collects individual drum times for `K`. A and B include their own delay and distortion. Stop holds the last run. The next playback resets the measurements.

CORE 0 IDLE estimates the share of scheduler ticks spent idle. N/A means there is no estimate. In DUAL, FRAMES ON CORE 0 shows how much of the drum track ran on the second core. DRUM+FX MS overlaps the synth work. WAIT MS measures the audio task waiting for that core. On `P`, WAIT+LOCAL includes that wait and drum voices rendered on the audio core. BUS FX includes the remaining effects on the audio core and the master output. WORST shows the same slowest overall block on all screens.

Press `J` after a DUAL run. DISPATCH measures the delay before a drum job starts. DRUM VOICES and DRUM FX divide its running time. RESUME measures the return to a waiting audio task after the job finishes. WAIT already includes that delay. PEAK identifies the longest job’s step in the slowest block. LATE STEP counts the most frequent such step across late blocks, pooling steps 1–16 across bars.

Press `T` for outgoing Clock since the last internal Start or Continue. Compare PLANNED, SENT and USB ACCEPTED after Stop. USB acceptance means the board accepted the packet. Use a host capture to check delivery. TOO LATE counts missed deadlines over 5 ms, REJECTED counts output failures, QUEUE FULL counts failed enqueues and CANCELLED includes transport changes. LATE MAX US is in microseconds. A correction of up to one audio block during recovery from a slow render keeps adjacent internal MIDI deadlines from shifting abruptly. External clock timing is unchanged. See the [comparison procedure](../testing/DX_MIDI_11.ru.md).

**If SEQTRAK drums play but Synth A or B is silent**, check the output on `Fn+1` and `Fn+2`. In the status row, `SND` keeps that synth local. Use `Alt+O` to select `LAYER` (shown as `BOTH`) or `MIDI`. The global `INT + MIDI` switch alone does not override a local track. SEQTRAK expects A on CH8, B on CH9 and DX on CH10. Check an assigned pattern with notes and the mute indicators in HUB.

For a Grove MIDI adapter, stop playback and compare `DIN` with `USB+DIN` using the same pattern. Start again after each change. With mirrored outputs, dx.3 can send melodic pattern notes to DIN when USB refuses an attack. Only DIN receives the corresponding release in that case. This fallback does not give the two ports independent channels, Clock or controller settings.

| Display | Meaning |
| --- | --- |
| `USB OFF` or `DIN OFF` | MIDI OUT excludes this port. |
| `USB OFFLINE` | USB MIDI output is unavailable. Check the COMPUTER role, data cable and host. |
| `USB SLEEP` or `USB BLOCKED` | USB is suspended or transfers have stalled. Wake the host or check the connection. |
| `USB READY` | USB MIDI output is available. Check reception in the DAW or instrument. |
| `DIN WAIT` or `DIN OPEN` | The local port is waiting or open. GroovePuter cannot detect a DIN cable or receiver. |

## Record live MIDI in REAPER

**To include DX**, add a fourth armed instrument track on **CH3**. Press `Fn+3` and on STEPS use `Enter` to add a note or `G` to fill an empty slot. Press `Fn+6` for SONG. In the ALL view, select a row and move right to DX. Use `B` and `Q..I` to assign the matching bank and slot. See the [DX test guide](../testing/DX_MIDI_11.ru.md).

| REAPER profile with USB output | REAPER selected, waiting for USB |
| --- | --- |
| ![REAPER profile with USB output](../screenshots/0.9.78-dev/reaper-usb.png) | ![REAPER selected, waiting for USB](../screenshots/0.9.78-dev/reaper-health.png) |

1. Connect Cardputer to the computer with a USB data cable. In `Alt+0` → PROJECT → MIDI choose COMPUTER, REAPER, INT + MIDI and USB. Save the settings and project, restart as prompted and select internal clock with `Alt+Y`.
2. In REAPER preferences enable the Cardputer MIDI input. Create three tracks. Choose **Record input (audio or MIDI)** and select the Cardputer MIDI input on each track. The default REAPER profile sends GM drum notes on **CH1**, Synth A on **CH2** and Synth B on **CH4**. A route to DX uses **CH3**. Check any custom routes before recording.
3. Arm the tracks and leave MIDI output back to Cardputer disabled to avoid an echo. Match the project tempos for this unsynced test. Start recording in REAPER, then press `Space` on a GroovePuter project page. After two bars stop both and inspect the notes on each track. Internal audio needs a separate audio recording.
4. If a take is empty, open MIDI Player with `Alt+P`. Press `D` even if the file list is empty or the card is unavailable. Press it again to go back. The screen shows the active profile and clock, USB mount flag (`M`), TX/RX, rejected sends, busy/stall counts and the file queue (`Q`). `DIN OPEN` means the local output is open. The cable and receiver cannot be detected. Check that USB is mounted and TX increases during playback. An accepted send alone cannot confirm recording in REAPER.

![Three recorded parts in REAPER using a virtual MIDI input](../screenshots/0.9.78-dev/reaper-live.png)

*The example uses a virtual MIDI input and a four-bar Song. Verify the recording separately with your own Cardputer.*

If a note hangs after a cable change, reconnect the receiver, check **PROJECT → MIDI → MIDI OUT** and press `Alt+Space`. Check the sound at the receiver. On a disconnected DIN cable, even a successful local send cannot silence a note.

## First SEQTRAK read

**Use a copy of a Yamaha project and keep both transports stopped.** The following steps inspect a pattern. Some other keys write immediately, including `Enter` on an empty melody step and `Enter` on an ordinary drum cell.

1. Choose **USB Role → COMPUTER**, **Device Profile → SEQTRAK**, **External MIDI → INT + MIDI** and **MIDI OUT → USB** or **USB+DIN**. Save the settings and project, then restart. The direct test setup uses Cardputer as the USB device and SEQTRAK as host.
2. Open **SYNTH A** with `Alt+1`. Press `Alt+T`. Check the `SQ` part and pattern number before touching any editing controls. Press `R` to read again if needed.
3. Press `V` to switch List and Roll. Use `C` to inspect the next note of a chord. Press `Alt+T` again to return to the local cursor. This round trip does not copy notes or save a pattern.
4. For another channel, open `Fn+M → SEQTRAK → HUB`. Select a channel with up/down. `Enter` opens that channel. From MELODY, `4` opens DRUMS and `Esc` goes back one level.

| Starting point | Standard destination of `Alt+T` |
| --- | --- |
| SYNTH A / B | SYNTH 1 on CH08 / SYNTH 2 on CH09 |
| DRUMS → GRID | Matching lane and step. CLAP goes to CH03. RIM and MidTom share PERC1 on CH06, identified by `SHARED`. |
| DRUMS → SOUND / SAMPLES | HUB for the kit / HUB on CH11 SAMPLER |
| OVERVIEW | HUB on the corresponding channel |
| SONG | Stores marker 4. Use the launcher to enter Studio. |

The active pattern route takes precedence over the standard mapping. If the destination has fewer steps, `END OF PART` marks the last available one. `NO ROUTE` means you need to choose a part explicitly. A missing pitch at the linked position can leave the cursor on an empty cell.

| SEQTRAK HUB with simulated input | Read-only preview of a conflicting paste |
| --- | --- |
| ![SEQTRAK HUB with simulated input](../screenshots/0.9.78-dev/studio-hub.png) | ![Read-only preview of a conflicting paste](../screenshots/0.9.78-dev/paste-read-only.png) |

### Before sending anything

- `Fn+digit` changes a local mute. During rhythm audition it temporarily changes what you hear. `M` in HUB requests a device mute. The first request for an unknown value needs a second press. `REQUESTED` records a request without device readback.
- In MELODY, `Alt+E` opens note fields. `Esc` cancels the draft. `Enter` can send a write. Whole-melody paste is read-only if it would remove or shorten an existing note. Check the preview even when `OLD 0` is shown.
- In DRUMS, `Alt+E` reports `HIT TIMING READ ONLY`. Bar paste cannot replace or delete hits. New hits are centered. Manual single-step edits can still add or delete hits.
- In the SQ rhythm browser `Tab` auditions and `Enter` previews the mapping. Any removal blocks the whole import. Choose an empty bar. With `REMOVE 0` and playback stopped, confirm additions with `Enter`. Check the project, pattern digits and counts again after `PLAN UPDATED`.
- Leave the project and pattern unchanged during `VERIFY`. `CHECK DEVICE` means the outcome is unknown. Inspect the instrument and read again before deciding what to do. A multi-step write can stop partway through. Local Undo cannot reverse a device write.

If an additions-only paste stops, read the same part and pattern again. `READ P1 +2/3  1 MISSING` means the device now contains two of the three expected additions. Inspect those notes, then request a new preview for what remains. See [write safety](../testing/SEQTRAK_WRITE_SAFETY.md).

After an interrupted drum bar paste, reconnect the original device, project and patterns. Press `R` for a fresh comparison. In `READ +2/3  1 MISSING`, two hits have arrived. Check the indicated lane and step first. Use `Esc`, then `Ctrl+V` for a new preview. If you left the grid, copy the source again. A changed hit, wrong pattern or incomplete read needs inspection. See [the three screens](../../MANUAL.md#check-an-interrupted-drum-paste).

Physical acceptance of the combined firmware is pending. See the [test procedure](../research/seqtrak/ACCEPTANCE.md) for the scope of the remaining checks.

## Export the committed Song

1. Stop playback. Check the selected Song and accept any working edits you want to keep. Choose **PROJECT → SCENES → Export MIDI**.
2. When the row shows `SET MAP`, press `Enter` to open **MIDI EXPORT MAP**. The active profile supplies the first suggestion, including for older projects. If it lacks a drum map, the file uses editable General MIDI drum defaults.
3. Use up/down to select a row and left/right to change the channel. On a drum row, press `Tab` to switch between channel and note. `Esc` cancels without writing.
4. Reserve a free channel for DX. If the preferred channel is busy, the map suggests a free one. If you see `DX CHANNEL CONFLICT`, move DX off the channels used by Synth A, Synth B and all drums before exporting.
5. Press `Enter`. Wait for `MIDI EXPORTED` and the new filename in `/grooveputer/midi/`. Use **Save** or **Save As** to keep the map with both Song slots.

With a map in place, `Enter` exports immediately. On `L/R MAP`, press left or right to review or change the map. Map edits leave live routing unchanged. Switching profiles or ports and muting parts have no effect on the saved map.

The file contains the tempo track, Synth A, Synth B and Drums. A Song with notes in linked DX patterns gets one additional DX track, even when muted or routed to both ports.

Conditional and probability events become authored notes with markers. Temporary performance macros, Voice audio, drum effects and internal drum automation stay out of the file. Keep the original GroovePuter project to continue editing.

## USB MIDI Learn

Choose USB Role → KEYBOARD, save and restart. Connect a USB MIDI controller. In PERFORM → INPUT set LISTEN CH to the controller channel. SEND TO routes notes separately.

**PERFORM → INPUT → MIDI IN** — Left/Right enables input. Enter opens [MIDI Learn](LIVE_MIDI_075.md). Use Up/Down for K1–K4, Left/Right for a destination, B for the bank, Tab for SYN A/B and P for CUSTOM/GROOVEFM. Press Enter and turn a knob. Confirm Master or conflicts with Enter. X clears one row. Esc cancels or closes. Cross the displayed value for pickup.

**Live shortcuts** — B on PROJECT → MIDI → MIDI Input toggles BLE. Enter on LISTEN CH opens MULTI. In Learn, R/D arms all rows or one row, L sets length, V toggles play, U undoes and F opens FX. On A/B, Tab → Enter → S opens sounds from NOTES. TB303 LOCAL uses L and J/K for glide. SONG → Z opens LIVE. Alt+Space triggers Panic.

The first packet teaches the control without changing the sound. Wait for the pickup arrow to disappear. After a local edit or a change of target, cross the value again. A mapping only responds to the learned source, cable, channel and CC, even with OMNI listening.

| SOUND | GrooveFM CC | TB303 | WAVEMORPH |
| --- | --- | --- | --- |
| K1 | 74 | Cutoff | Cutoff |
| K2 | 71 | Resonance | Resonance |
| K3 | 73 | Env amount | Unavailable |
| K4 | 72 | Decay | Decay |

These are GroovePuter destinations. GrooveFM may label K3/K4 Attack and Release. Other engines show unavailable values. Select GROOVEFM with P to initialize the four defaults. CUSTOM starts empty. Both profiles can be edited. Assignments are stored on the device. Scenes reference the profile, and older files leave the profile unchanged. UNSAVED means a settings write failed.

Master starts locked. CC7, CC11 and CC23 have no automatic volume binding. Select Master, press Enter, turn the knob, then confirm with Enter. After pickup each further CC can change Master by at most four MIDI units every 20 ms. A fast sweep may require more movement. The saved startup level is unchanged. Repeat Learn and confirmation after a restart, reconnect, profile or target switch, or scene load.

CC1, 64, 80, 81, 94 and 120–127 are reserved. Use KEYBOARD for USB controller input. The [BLE receiver and routing guide](LIVE_MIDI_075.md) covers GrooveFM alongside USB.
