# GroovePuter

**Edit history.** Hold Ctrl and tap Z to undo. Hold Fn and Ctrl and tap Z to redo.
Ctrl+Y also works. A new edit after Undo replaces the unused redo steps.
Press `Alt+H` for help on the current page. Use `Tab` to jump between sections, `Up/Down` to scroll and `Esc` to close.

**Local G1 · ANSWER.** In A/B MELODY, play or write one bar, then press
`Alt+F`. Use Left/Right for Resolve, Continue or Return. Wait for **HEARD**,
then Enter keeps bar two in Working; Esc cancels. [How it works](docs/G1_MUSIC.md).

**A pocket groovebox for the M5Stack Cardputer ADV.** Play A, B and DX, add drums, move notes as a block and turn your loop into a song. Start with [your own playing](docs/user/QUICKSTART.md) · [Своя партия за пять минут](docs/user/QUICKSTART.ru.md).

**Release on hold.** This local candidate needs a check on the device. Generation is OFF. `Fn+M` → GENERATE [OFF] opens PROJECT → DEVICE. The [Atlas 4 data source](docs/atlas4/README.ru.md) is missing. The older catalog cannot turn it on.
[Release notes and rollback](docs/releases/RC_0_9_78.en.md) · [Изменения и откат](docs/releases/RC_0_9_78.ru.md) · [Cardputer ADV bench sheet](docs/testing/RC_ADV.en.md)


**Standalone candidate · 0.9.78-rc.1** · Open [DX](MANUAL.md#dx-midi-track) with `Fn+3` or `Alt+3`. Edit STEPS or MELODY and [export the Song](MANUAL.md#12-export-midi) even with MIDI output disabled. On DX, press `Alt+O` to toggle the local TB-303. On the DX MIDI tab, press `O` for ports, `D` for timing, `P` for the audio breakdown or `C` for core usage. Cardputer starts in DUAL if available. Press `Enter` on C while stopped to compare SERIAL, DUAL and DETAIL. Use `J` for DUAL timings and `T` for outgoing Clock counts. To play an external instrument, choose SEQTRAK (CH10) or REAPER (CH3) and enable INT + MIDI. In `Alt+Y` choose INTERNAL, USB or DIN for clock. Older external-clock settings load as USB. DIN users need to select DIN once.

**[Synth controls](MANUAL.md#local-and-midi)** · On A, B and DX, press `Tab` from NOTES to edit local sound or `Alt+Tab` to send MIDI CC. Left/right select a parameter, up/down change it. Hold `Ctrl` for fine changes. Press `Esc` to go back.

**Before importing MIDI**, make a copy with Save As. Press `Tab` in the track list and use `F` on Method to search for a block free on every selected track. Check the destination before executing. [Import and replacement controls](MANUAL.md#import-a-midi-file)

**Try different engines on A and B.** From NOTES, press `Tab` then `Enter` for MORE. On TYPE, choose with up/down and confirm with `Enter`. You can switch during playback. The two sounds overlap for 10 ms, so a switch briefly costs more CPU. All seven engines and all 49 A/B pairings were tested on desktop. Timing on Cardputer ADV still needs a hardware check.

**If the beat slows down or keys lag**, try the busiest part of your song with the same sounds and effects. After Stop, open `Fn+3 → Alt+Tab → D` to see how often audio ran late. Press `P` to see which parts took the most time in the slowest block. If you use external DX, turning off its local voice with `Alt+O` keeps the MIDI part playing. [How to compare runs at 97 BPM](docs/testing/DX_MIDI_11.ru.md).

**Project mutes.** In HUB OVERVIEW (`Fn+5`), tap `1` for A, `2` for B or `3` for DX. The drum keys are `4` Kick, `5` Snare, `6` Clap, `7` Hat 1, `8` Hat 2, `9` Perc 1 and `0` Perc 2. Tap again to unmute. `-` and `=` adjust the selected level where available.

On the DRUMS grid, select a Perc step and press `V` to change its sound. Perc 1 switches between Mid Tom and Rim, Perc 2 between High Tom and Cymbal. You can choose the sound before placing a hit with `Enter`. Old projects keep both Mid Tom and Rim when they share a step. [How to edit layers](MANUAL.md#percussion-step-sounds)

[DX hardware checklist](docs/testing/DX_MIDI_11.ru.md) · [Целевая архитектура MIDI в C4](docs/architecture/GROOVEPUTER_MIDI_C4.ru.md) · [План и статус P0–P3](docs/superpowers/plans/2026-12-29-midi-routing.md)

[First five minutes](docs/user/QUICKSTART.md) · [Быстрый старт](docs/user/QUICKSTART.ru.md) · [Manual](MANUAL.md) · [Key map](src/ui/docs/keys.md) · [MIDI setup](docs/user/MIDI_SETUP.md)

**[v0.9.38](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.38)** is the latest published and packaged release. For that version, use the [v0.9.38 quick start](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/docs/user/QUICKSTART.md).

The walkthroughs and screenshots below cover **[Instrument Polish · 0.9.78-dev](docs/releases/INSTRUMENT_POLISH.md)**, a local preview for Cardputer ADV. The screenshots predate the DX column in SONG. Hardware acceptance is pending. Use a spare microSD card and a copy of your Yamaha project.

The preview bundle includes two printable manuals, `GroovePuter_0.9.78-dev_Manual_EN.pdf` in English and `GroovePuter_0.9.78-dev_Manual_RU.pdf` in Russian.

| Track overview | Live row launch |
| --- | --- |
| ![Tracks and drum hits at 124 BPM](docs/screenshots/0.9.78-dev/overview.png) | ![Song A with row 5 selected and BAR as the launch boundary](docs/screenshots/0.9.78-dev/launch.png) |

*SDL captures of the 240 × 135 display. Press `Alt+\` to switch between CLEAN and CYBER.*

- **Play a transition.** In SONG, press `Z` for LIVE. Choose a row with the arrows and use `Tab` to set the boundary. During playback, `Enter` queues the row. Look for `PLAY` on the current row and `Q` on the next one.
- **Try a different mix.** Open [Live Control](docs/testing/LIVE_CONTROL_ACCEPTANCE.md) with `Alt+U`. Use `Ctrl+1..0` to mute tracks temporarily. Hold digits for solo or `Q/W/E/R` for a macro punch. `Esc` releases temporary controls, including mutes.
- **Compare a Melody.** With internal clock and Song mode off, edit a saved Melody on Synth A or B and stop playback. Press `Alt+I` then `Space` to [hear Saved while viewing Working](MANUAL.md#compare-working-and-saved). Stop to return to Working.

## Record a loop

1. Use a backed-up microSD card, low headphone volume and internal clock. Save any work under an unused name before choosing **New**.
2. In `Fn+7` choose KEY → TARGET A and internal sound. In LOOP set one bar and LOOP CH to TARGET. Press `Z`, wait through the count-in and play. `V` undoes an overdub.
3. Stop the loop with `C`. Select TO MELODY, check the target and confirm twice. In `Fn+1` press `Alt+Enter` to keep it. Add hits in `Fn+4` with the arrows and `Enter`.
4. In `Fn+6` with Song mode off, press `C`, check the row and press `Enter`. For a linked repeat use `D`. To change just one drum bar, use `Ctrl+U` on that drum cell at STOP. Save the project.

| Select notes with `Ctrl+B` | Preview a move with `Ctrl+X` | Check the Song row |
| --- | --- | --- |
| ![MELODY block](docs/screenshots/0.9.78-rc.1/clean-block.png) | ![Move preview](docs/screenshots/0.9.78-rc.1/cyber-destination.png) | ![SONG preview](docs/screenshots/0.9.78-rc.1/capture.png) |

## Take a melody from a MIDI file

The example below takes 22 notes from bars 17–20 of **SAW LEAD**. The preview shows the notes, the free slot **B1** and the destination **SYNTH A** before you save.

| HUB MIDI · select four bars | GRAB · check the destination |
| --- | --- |
| ![SAW LEAD selected with a loop from bar 17 through bar 20](docs/screenshots/0.9.78-dev/hub-midi.png) | ![Preview of 22 notes for Synth A in a new slot B1](docs/screenshots/0.9.78-dev/hub-grab.png) |

1. Put a `.mid` file in `/grooveputer/midi/` on the card. Open **MIDI PLAYER** with `Alt+8` and press `Enter` on the file to play it. If needed, use `T` to switch to the file’s own tempo.
2. Press `H` for **HUB MIDI** and select a layer with `↑` or `↓`. With [MIDI output configured](docs/user/MIDI_SETUP.md), press `Space` to play and `S` to solo it. Press `A` on the first bar and `E` on the last.
3. Pause with `Space` and press `Y` to preview. `Tab` switches between SYNTH A and B. Press `Y` again to save in a free slot on the current page and open the piano roll. `Esc` cancels.

On SYNTH A/B, press `Opt` to switch between the piano roll and the 16-step grid. In SONG this lasts until the next row. To save the choice for a row, press `Opt` on its synth cell in SONG.

HUB MIDI shows up to nine layers. [GRAB](MANUAL.md#hub-midi) accepts up to eight bars and protects unsaved synth edits. Without an active A–B loop, it starts at the current bar and uses GEN LENGTH. A `+` marks an empty bar added to fit a 1, 2, 4 or 8-bar melody.

## Try a beat and move the snare

Open **DRUMS** with `Alt+4`. Press `Alt+R` and use ↑/↓ to pick a rhythm and ←/→ to try its variations. Press `Tab` to hear it with your track. Wait for **WITH SONG** before judging the groove. Press `Esc` to keep your original beat or `Enter` to replace **all seven drum lanes** in the displayed slot.

| DRUMS · edit hits (pre-DX layout) | SOUND · set the groove |
| --- | --- |
| ![Eight drum lanes on a sixteen-step grid](docs/screenshots/0.9.78-dev/drums.png) | ![Drum swing at 25% and humanization set to AUTO](docs/screenshots/0.9.78-dev/swing.png) |

For swing, press `Tab` on DRUMS to open **SOUND**. Select **SWING** and use ←/→ to compare 0% and 25% on a repeating sixteenth-note hi-hat. The second and fourth hits of each beat play later at 25%. Press `Enter` to follow FEEL again.

Back on the local grid, select a snare hit and press `Alt+E`. Move down to **TIMING** and press ← once to pull the hit one tick early. Press `Backspace` to reset timing or `Enter` to close the editor.

## Turn a loop into a song

In **SONG**, press `D` to repeat a row. To give the repeat a different beat, stop playback, select its drum cell and press `Ctrl+U`. Edit that copy with `Enter`. Both synth parts stay linked to the original.

| SONG · arrange rows | FORM · preview new sections |
| --- | --- |
| ![Pattern references in Song A with row 5 selected](docs/screenshots/0.9.78-dev/song.png) | ![Electro form preview with separate drum, bass and lead lanes](docs/screenshots/0.9.78-dev/form.png) |

- **Listen to the join.** Stop playback. If Song mode is off, press `Alt+M` for `Song: ON`. Select the next row and press `K` to repeat the transition into it. Press `K` again to restore the previous position and loop.
- **Shape the track.** Press `F` to preview the [song form](MANUAL.md#form). Follow the drum, bass and lead lanes to see where each part drops out or returns. Check the insertion point before pressing `G`.
- **Save the project.** Stop playback and choose **PROJECT → SCENES → Save**. If you see `WORKING UNSAVED`, review the synth edit. To keep it, press `Alt+Enter` in the synth editor and save the project again. If a save fails, keep the project open, check the card and retry before loading another project.
- **Open it in your DAW.** Stop playback and choose [Export MIDI](MANUAL.md#12-export-midi) in SCENES. On the first export press `Enter` to review the channels, then `Enter` again to write the file to `/grooveputer/midi/`. A Song with DX notes gets one extra DX track. Save the project again to keep the map.

[SONG controls](MANUAL.md#6-song) · [Copy or move notes](MANUAL.md#2-blocks-and-history) · [Save and reopen](MANUAL.md#11-save-and-undo)

## Record live MIDI in REAPER

For a live take, follow the [REAPER setup](docs/user/MIDI_SETUP.md#record-live-midi-in-reaper). Select the REAPER profile and USB output, then arm three MIDI tracks in REAPER. Use channel 1 for drums, 2 for Synth A and 4 for Synth B. Record audio separately to keep the sounds and effects you hear on the Cardputer.

Press `Alt+P` then `D` for [MIDI Health](MANUAL.md#midi-health). Check the active profile, clock and USB activity. `DIN OPEN` only reports the local port state. Check for incoming notes at the receiver. Use `Space` to stop internal playback and `Alt+Space` for emergency note release.

## Play with Yamaha SEQTRAK

Stop both devices and follow the [USB setup and first read](docs/user/MIDI_SETUP.md#first-seqtrak-read). From a routed synth or drum grid, `Alt+T` opens the matching SEQTRAK part or lane. Press it again to return to your local cursor. The two patterns stay separate.

| SEQTRAK · melody | SEQTRAK · drums |
| --- | --- |
| ![Piano roll for Synth 2 in the simulated Yamaha project](docs/screenshots/0.9.78-dev/melody-roll.png) | ![Kick lane selected on the simulated Yamaha drum grid](docs/screenshots/0.9.78-dev/drums-kick.png) |

These screenshots use simulated device data. **Individual [Studio edits](keys_sheet.md) can change the Yamaha project immediately.** Local Undo cannot restore them.

This preview blocks batch edits that would remove, replace or shorten existing notes. At `READ ONLY`, choose empty bars clear of sustained notes. New drum hits land on the grid and hit timing writes are disabled. If a transfer stops partway through, read the device again with `R` and check which notes arrived before retrying.

## Find your way around

```text
Space     play or stop with internal clock
Alt+Space emergency note release
Alt+M     switch between Song and Pattern playback
Fn+M      workspace launcher
Alt+H     help for the current screen
Alt+1/2   Synth A or B
Alt+3     DX (MIDI and optional local TB-303)
Alt+4     drums
Alt+5     track overview
Alt+6     song
Alt+7     perform
Alt+Y     tempo and sync
Alt+8     MIDI player
Alt+9     genre
Alt+0     project, settings and export
```

`Alt+V` opens GENRE. GENRE and FEEL remain two workflow pages. The INPUT 2/3 panel inside GENRE controls the default target and length for MIDI GRAB.

<details>
<summary>Compare seven screens in CLEAN and CYBER · 0.9.75-polish.1</summary>

| Screen | Side by side | CLEAN | CYBER |
| --- | --- | --- | --- |
| GENRE | [Compare](docs/screenshots/themes/genre-themes.svg) | [CLEAN](docs/screenshots/themes/genre-clean.png) | [CYBER](docs/screenshots/themes/genre-cyber.png) |
| OVERVIEW | [Compare](docs/screenshots/themes/overview-themes.svg) | [CLEAN](docs/screenshots/themes/overview-clean.png) | [CYBER](docs/screenshots/themes/overview-cyber.png) |
| SYNTH | [Compare](docs/screenshots/themes/synth-themes.svg) | [CLEAN](docs/screenshots/themes/synth-clean.png) | [CYBER](docs/screenshots/themes/synth-cyber.png) |
| DRUMS | [Compare](docs/screenshots/themes/drums-themes.svg) | [CLEAN](docs/screenshots/themes/drums-clean.png) | [CYBER](docs/screenshots/themes/drums-cyber.png) |
| SONG | [Compare](docs/screenshots/themes/song-themes.svg) | [CLEAN](docs/screenshots/themes/song-clean.png) | [CYBER](docs/screenshots/themes/song-cyber.png) |
| PERFORM | [Compare](docs/screenshots/themes/perform-themes.svg) | [CLEAN](docs/screenshots/themes/perform-clean.png) | [CYBER](docs/screenshots/themes/perform-cyber.png) |
| PROJECT | [Compare](docs/screenshots/themes/project-themes.svg) | [CLEAN](docs/screenshots/themes/project-clean.png) | [CYBER](docs/screenshots/themes/project-cyber.png) |

</details>

## Hardware and installation

- **M5Stack Cardputer ADV** with an ESP32-S3, built-in keyboard, display and speaker. GroovePuter runs without PSRAM.
- **microSD** for projects, patterns and MIDI files. Back up the card before testing a development build.
- **Optional MIDI** over USB or a Grove MIDI adapter for DIN. [Routing and troubleshooting](docs/user/TROUBLESHOOTING.md)

[Latest packaged GitHub release · v0.9.38](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.38) · [Install and migrate your SD card](docs/releases/0_9_38_RELEASE.md#install)

For M5Launcher, choose **`GroovePuter-0.9.38.bin`**. The full `.merged.bin` image overwrites the first 4 MB, including M5Launcher and your saved USB role. If upgrading from v0.9.24 or earlier, move `scenes`, `patterns`, `projects` and `midi` under `/grooveputer/` after making a backup.

## Build and test 0.9.78-rc.1

Use Arduino CLI for the Cardputer ADV build. The installer pins the M5Stack board package and libraries, including NimBLE-Arduino 2.6.0. If your Arduino libraries are outside the default sketchbook, point `GROOVEPUTER_NIMBLE_PATH` at the NimBLE-Arduino 2.6.0 library directory. These commands build the firmware without flashing the device.

```bash
bash scripts/install_arduino_deps.sh
export FQBN="m5stack:esp32:m5stack_cardputer:PSRAM=disabled,PartitionScheme=huge_app,USBMode=default,CDCOnBoot=default,UploadMode=cdc"
export GROOVEPUTER_BUILD_VERSION="$(cat VERSION)"
export GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS="-DGROOVEPUTER_TILT=1"
export BUILD_PATH="$PWD/build/cardputer-adv-dynbuffers"
bash scripts/build_cardputer_dynbuffers.sh --jobs 3
```

With a C++17 compiler, Make, SDL2, SDL2_gfx and Python 3 installed, run these host checks on the same checkout.

```bash
bash tests/run_instrument_polish.sh
bash tests/run_seqtrak.sh
bash tests/run_drum_parallel.sh
bash tests/run_genre_development_tests.sh
bash tests/run_rhythm_stage5_tests.sh
bash tests/run_smart_play_tests.sh cr_phase8
```

The [Instrument Polish instructions](docs/releases/INSTRUMENT_POLISH.md) explain how to identify the exact build and check a one-hour session on hardware. See [Live MIDI](docs/user/LIVE_MIDI_075.md) for BLE, MIDI Learn and per-channel routing.

## Contributing

Keep sound design independent of composition. The project shorthand is `GENRE != FEEL != SOUND`. A musician should be able to change a synth patch without changing the notes. Keep edits reversible where possible and check memory use on the standalone device.

[Documentation index](docs/README.md) · [Product goals](docs/PRODUCT_POSITIONING.md) · [CI coverage](docs/ci/CI_ORCHESTRATION.md) · [v0.9.16 foundation](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.16)

GroovePuter grew out of [urtubia/miniacid](https://github.com/urtubia/miniacid). Distributed under the [MIT License](LICENSE).
