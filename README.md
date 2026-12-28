# GroovePuter

**A pocket groovebox for the M5Stack Cardputer ADV.** Jam with two synths and eight drum lanes, lift a melody from a MIDI file and export your song to a DAW.

[First five minutes](docs/user/QUICKSTART.md) · [Быстрый старт](docs/user/QUICKSTART.ru.md) · [Manual](MANUAL.md) · [Key map](src/ui/docs/keys.md) · [MIDI setup](docs/user/MIDI_SETUP.md)

**[Instrument Polish · 0.9.75-polish.1](docs/releases/INSTRUMENT_POLISH.md)** brings the Live MIDI, Melody comparison and Live Control changes together for testing. Start here for the combined build, write protections and the one-hour hardware check.

**[0.9.75-dev · Live MIDI](docs/user/LIVE_MIDI_075.md)** adds a BLE MIDI receiver, six Learn banks, per-channel USB/BLE routing, external ARP, knob recording, linked sounds, independent FX, TB303 glide and live Song launches. On PROJECT → MIDI → MIDI Input press B, then connect from GrooveFM in HOST mode to GP75. Master requires explicit confirmation. Radio testing on physical hardware is pending.

The [0.9.65-dev M2 build](docs/releases/0_9_65_M2.md) gives House and Electro new melodic hooks at P2 and P3. It keeps the [M1 depth controls](docs/releases/0_9_65_M1.md) and [M0 interface](docs/releases/0_9_65_M0.md).

**[0.9.58-dev](docs/releases/0_9_58_RELEASE.md)** is the UI version shown in the screenshots. **[v0.9.38](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.38)** is the latest published and packaged release.

<picture>
  <source media="(max-width: 640px)" srcset="docs/screenshots/0.9.58-dev/grooveputer-mobile.png">
  <img src="docs/screenshots/0.9.58-dev/grooveputer.png" alt="GroovePuter in action. CLEAN shows the filter controls in orange. CYBER shows a four-bar JAM with two cells locked against regeneration.">
</picture>

*SDL captures of the 240 × 135 display. Press `Alt+\` to switch between CLEAN and CYBER.*

**Live Control** · Open `Alt+U` to solo tracks, try temporary mutes or hold a macro punch. `Esc` restores the mix. [Controls and checks](docs/testing/LIVE_CONTROL_ACCEPTANCE.md) · [Compare a saved Melody with working edits](docs/local-melody-compare.md)

## Start a four-bar jam

Use a writable microSD card, the internal clock and the built-in instruments. Start with playback stopped.

1. Press `Alt+0` and use `Tab` to reach **SCENES**. Save any open project, then choose **New** and confirm the name.
2. Press `Alt+5` for **SONG**. On the first row, press `J`. Four bars start playing. JAM needs four consecutive free pattern slots.
3. Use the arrows to select **BASS** in bar 1. Press `Enter` to lock it. Do the same for **DRUM** in bar 2. The display now reads `KEEP 2/12`. Press `G` to hear a new take around those parts. Playback restarts at the first enabled bar.
4. Press `J` to review the take, then `Enter` to see the destination. Check that rows 001–004 are empty and press `Enter` to place the music. Use `Esc` to go back.

**JAM places every enabled part in the song.** The locks protect your choices while you try variations. To place only the cells you mark, start a [TAKE](MANUAL.md#genre-take-grid) with `Alt+J` from SONG.

## Take a melody from a MIDI file

The example below takes 22 notes from bars 17–20 of **SAW LEAD**. The preview shows the notes, the free slot **B1** and the destination **SYNTH A** before you save.

<picture>
  <source media="(max-width: 640px)" srcset="docs/screenshots/0.9.58-dev/grab-mobile.png">
  <img src="docs/screenshots/0.9.58-dev/grab.png" alt="HUB MIDI brackets four bars on the fourth track. GRAB previews the phrase in a piano roll with the destination highlighted.">
</picture>

1. Put a `.mid` file in `/grooveputer/midi/` on the card. Open **MIDI PLAYER** with `Alt+8` and load it with `Enter`. If needed, use `T` to switch to the file’s own tempo.
2. Press `H` for **HUB MIDI** and select a layer with `↑` or `↓`. With [MIDI output configured](docs/user/MIDI_SETUP.md), press `Space` to play and `S` to solo it. Press `A` on the first bar and `E` on the last.
3. Pause with `Space` and press `Y` to preview. `Tab` switches between SYNTH A and B. Press `Y` again to save in a free slot on the current page and open the piano roll. `Esc` cancels.

On SYNTH A/B, press `Opt` to switch between the piano roll and the 16-step grid. In SONG this lasts until the next row. To save the choice for a row, press `Opt` on its synth cell in SONG.

HUB MIDI shows up to nine layers. [GRAB](MANUAL.md#hub-midi) accepts up to eight bars and protects unsaved synth edits. Without an active A–B loop, it starts at the current bar and uses GEN LENGTH. A `+` marks an empty bar added to fit a 1, 2, 4 or 8-bar melody.

## Try a beat and move the snare

Open **DRUMS** with `Alt+3`. Press `Alt+R` and use ↑/↓ to pick a rhythm and ←/→ to try its variations. Press `Tab` to hear it with your track. Wait for **WITH SONG** before judging the groove. Press `Esc` to keep your original beat or `Enter` to replace **all eight drum lanes** in the displayed slot.

<picture>
  <source media="(max-width: 640px)" srcset="docs/screenshots/0.9.58-dev/drums-mobile.png">
  <img src="docs/screenshots/0.9.58-dev/drums.png" alt="RHYTHMS auditions Offbeat Open Hat with the song. STEP EDIT moves the snare on step 05 one tick early.">
</picture>

On the grid, select a snare hit and press `Alt+E`. Move down to **TIMING** and press ← once to pull the hit one tick early. Press `Backspace` to reset timing or `Enter` to close the editor.

## Turn a loop into a song

In **SONG**, press `D` to repeat a row. To give the repeat a different beat, stop playback, select its drum cell and press `Ctrl+U`. Edit that copy with `Enter`. Both synth parts stay linked to the original.

<picture>
  <source media="(max-width: 640px)" srcset="docs/screenshots/0.9.58-dev/arrange-mobile.png">
  <img src="docs/screenshots/0.9.58-dev/arrange.png" alt="JOIN plays the transition from row 02 to 03. FORM previews the drum, bass and lead parts of a Techno arrangement.">
</picture>

- **Listen to the join.** With playback stopped and Song mode on (`Alt+M`), select the row you want to hear next. `K` loops the transition into it. Press `K` again to restore the previous position and loop.
- **Shape the track.** Press `F` to preview the [song form](MANUAL.md#6-song). Follow the drum, bass and lead lanes to see where each part drops out or returns. Check the insertion point before pressing `G`.
- **Save the project.** Stop playback and choose **PROJECT → SCENES → Save**. If you see `WORKING UNSAVED`, review the synth edit. To keep it, press `Alt+Enter` in the synth editor and save the project again.
- **Open it in your DAW.** Choose [Export MIDI](MANUAL.md#12-export-midi) in SCENES. The `.mid` file in `/grooveputer/midi/` contains separate conductor, Synth A, Synth B and Drums tracks. Keep the project for your sounds and effects.

[SONG and JAM guide](docs/SONG_PAGE_QUICKSTART.md) · [Develop a take with MATERIAL](MANUAL.md#develop-a-four-bar-take) · [Perform and record a loop](MANUAL.md#9-perform-and-external-keyboard)

## Play with Yamaha SEQTRAK

Stop both devices and follow the [USB setup and first read](docs/user/MIDI_SETUP.md#first-seqtrak-read). From a routed synth or drum grid, `Alt+T` opens the matching SEQTRAK part or lane. Press it again to return to your local cursor. The two patterns stay separate.

<picture>
  <source media="(max-width: 640px)" srcset="docs/screenshots/0.9.58-dev/seqtrak-mobile.png">
  <img src="docs/screenshots/0.9.58-dev/seqtrak.png" alt="SEQTRAK Studio with simulated device data. The melody editor shows Synth 1 and the drum grid selects CLAP on step 5.">
</picture>

**Use a copy of your Yamaha project.** Some [Studio keys](keys_sheet.md) write directly to the instrument. Local Undo cannot restore those edits. The examples use simulated device data. USB operation and drum microtiming still need [hardware testing](docs/releases/0_9_58_READINESS.md).

## Find your way around

```text
Space     play or stop
Fn+M      workspace launcher
Alt+H     help for the current screen
Alt+1/2   Synth A or B
Alt+3     drums
Alt+4     track overview
Alt+5     song
Alt+6     perform
Alt+7     tempo and sync
Alt+8     MIDI player
Alt+9     genre
Alt+0     project, settings and export
```

GENERATE has two workflow pages, **GENRE** and **FEEL**. GEN is the optional middle panel inside GENRE. Press `Tab` once to choose a generation target, then again for timing and velocity controls.

<details>
<summary>Compare seven screens in CLEAN and CYBER · 0.9.58-dev</summary>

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

[Latest packaged GitHub release · v0.9.38](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.38) · [Install and migrate your SD card](docs/releases/0_9_38_RELEASE.md#install) · [v0.9.38 quick start](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/docs/user/QUICKSTART.md)

For M5Launcher, choose **`GroovePuter-0.9.38.bin`**. The full `.merged.bin` image overwrites the first 4 MB, including M5Launcher and your saved USB role. If upgrading from v0.9.24 or earlier, move `scenes`, `patterns`, `projects` and `midi` under `/grooveputer/` after making a backup.

## Build and test 0.9.65-dev M0

M1 and M2 use the same board configuration. See the [M2 listening and comparison checks](docs/releases/0_9_65_M2.md).

The local build uses the pinned Arduino dependencies and the FS1B build script. These commands leave the device untouched.

```bash
bash scripts/install_arduino_deps.sh
export FQBN="m5stack:esp32:m5stack_cardputer:PSRAM=disabled,PartitionScheme=huge_app,USBMode=default,CDCOnBoot=default,UploadMode=cdc"
export GROOVEPUTER_BUILD_VERSION=0.9.65-dev GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS="-DGROOVEPUTER_TILT=1"
bash scripts/build_cardputer_dynbuffers.sh --warnings all
```

With SDL2, SDL2_gfx and Python 3 installed, run the host checks and the JAM, GRAB and SEQTRAK scenarios.

```bash
bash tests/run_0_9_65_m0.sh
bash tests/run_host_tests.sh
bash tests/run_0_9_40_take_reroll_ui_tests.sh
bash tests/run_hub_midi_grab_ui.sh
bash tests/run_seqtrak.sh
```

The [release workflow](.github/workflows/release.yml) sets the product USB role and TILT flags. The [UI baseline checklist](docs/releases/0_9_58_READINESS.md) records build settings, known test failures and remaining checks on hardware.

## Contributing

Keep sound design independent of composition. The project shorthand is `GENRE != FEEL != SOUND`. A musician should be able to change a synth patch without changing the notes. Keep edits reversible where possible and check memory use on the standalone device.

[Documentation index](docs/README.md) · [Product goals](docs/PRODUCT_POSITIONING.md) · [CI coverage](docs/ci/CI_ORCHESTRATION.md) · [v0.9.16 foundation](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.16)

GroovePuter grew out of [urtubia/miniacid](https://github.com/urtubia/miniacid). Distributed under the [MIT License](LICENSE).
