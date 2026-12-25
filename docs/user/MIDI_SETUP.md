# MIDI setup and Song export

**GroovePuter 0.9.58-dev · Cardputer ADV** · [First session](QUICKSTART.md) · [Studio key reference](../../keys_sheet.md) · [Troubleshooting](TROUBLESHOOTING.md)

## Choose what you want to do

| Goal | Start here |
| --- | --- |
| Hear only the built-in instruments | Set **External MIDI** to `INTERNAL`. The input settings are independent. |
| Send notes and clock to a synth | Select its **Device Profile**, enable `INT + MIDI` and choose **MIDI OUT** for the connected port. |
| Play from a USB keyboard | Choose **USB Role → KEYBOARD**, save and restart. Enable MIDI Input and choose its channel and route. Use DIN for outgoing hardware MIDI while USB hosts the keyboard. |
| Inspect Yamaha SEQTRAK patterns | Use the [first read](#first-seqtrak-read) below. Studio needs USB and the SEQTRAK profile. |
| Open a Song in a DAW | [Export a MIDI file](#export-the-committed-song). A live USB connection is optional. |

## Configure the Cardputer

Stop playback. Press `Alt+0` and use `Tab` to reach **PROJECT → MIDI**. Select a row with up/down and change its value with left/right.

| Row | What it controls | When it takes effect |
| --- | --- | --- |
| USB Role | `COMPUTER` makes Cardputer a USB device. `KEYBOARD` makes it the host. `OFF` disables the role. Some builds lock the role to COMPUTER. | Press `Enter` to save, then restart the Cardputer. |
| Device Profile | Channel assignments, drum map and supported controls for `SEQTRAK`, `GM`, `GENERIC`, `REAPER`, `FM-1`, `S-1`, `P-6` or `CIRCUIT`. | A star marks an unsaved selection. Press `Enter` and restart if prompted. |
| External MIDI | `INTERNAL` or `INT + MIDI`. Internal sound stays active in both. Selecting a new profile leaves this switch alone. | Press `Enter` to save. Restart if prompted. |
| MIDI OUT | `USB`, `DIN` through the Grove port, or `USB+DIN`. Use a MIDI adapter for the Grove port. | Changes immediately. Save the project to keep the choice. Start playback again to send clock to a newly enabled port. |

See the [profile table](../../MANUAL.md#device-profiles-what-they-cover-and-what-is-seqtrak-only) for channel numbers and hardware status. The profile in effect at startup determines pattern routing. Changing a profile leaves the notes in your Song intact.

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

![Local and device examples, with CLAP selected above and D4 below.](../screenshots/0.9.58-dev/linked.png)

### Before sending anything

- `Fn+digit` changes a local mute. During rhythm audition it temporarily changes what you hear. `M` in HUB requests a device mute. The first request for an unknown value needs a second press. `REQUESTED` records a request without device readback.
- In MELODY, `Alt+E` opens note fields. `Esc` cancels the draft. `Enter` can send a write. In DRUMS, `Alt+E` opens hit timing. **Hardware verification of microtiming is pending.** Drum bar paste starts with TIMING ON. Check the preview and use `T` to switch it off. The choice carries over to the next paste.
- In the SQ rhythm browser `Tab` auditions the rhythm, `Enter` previews the mapping and a second `Enter` confirms the writes. Read the project, pattern digits and operation count again after `PLAN UPDATED`.
- Leave the project and pattern unchanged during `VERIFY`. `CHECK DEVICE` means the outcome is unknown. Inspect the instrument and read again before deciding what to do. A multi-step write can stop partway through. Local Undo cannot reverse a device write.

Physical acceptance of the combined firmware is pending. See the [test procedure](../research/seqtrak/ACCEPTANCE.md) for the scope of the remaining checks.

## Export the committed Song

1. Stop playback and save the project. Check the selected Song and its referenced slots.
2. Choose **PROJECT → SCENES → Export MIDI** and press `Enter`.
3. Look in `/grooveputer/midi/` on the card. The exporter uses a new name if one is already taken. Wait for success before removing the card.

The Standard MIDI File carries tempo and separate Synth A, Synth B and Drums tracks. Export follows the active profile and the committed Song. A pending profile change takes effect after reboot.

Conditional and probability events become authored notes with markers. Temporary performance macros, Voice audio, drum effects and internal drum automation stay out of the file. Keep the original GroovePuter project to continue editing.
