# GroovePuter 0.9.58-dev · Arrange a take and edit a connected SEQTRAK

**Unpublished candidate for M5Stack Cardputer ADV.** These notes cover changes since [v0.9.38](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.38), the latest packaged release. No 0.9.58 firmware download is available here. [Verification status](0_9_58_READINESS.md)

## Build a Song on the Cardputer

Start with **PROJECT → SCENES → New**. Keep the suggested name or type one of your own. Try **Electro → Electro Funk** with **RHYTHM AUTO** in GENRE. In MATERIAL, generate a four-bar P3 take with `G` and press `D` to grow it. Some rhythms use **SONG → F** for a longer form.

![A four-bar take followed by eight more bars, shown in CYBER in the SDL simulator.](../screenshots/0.9.58-dev/start-cyber.png)

| In SONG | What changes |
| --- | --- |
| `J` | Start a four-bar JAM. Protect parts with `Enter`, reroll the others with `G` and exclude a bar with `O`. Press `J` to review placement. |
| `D` | Insert a linked repeat. Edits to the shared pattern sound in both places. |
| `Ctrl+D` or `Ctrl+U` at stop | Give a new row its own patterns, or separate just the selected cell in place. |
| `L` | Loop a selection or the four-row block under the cursor. |
| `K` at stop | Listen to the transition into this row. Repeat `K` to return to the previous position and loop. |

In a **Melody** editor, `Ctrl+C` copies a bar and `Ctrl+Fn+C` copies the full melody. Check the destination before `Ctrl+V`. A whole melody can replace several bars.

[First session](../user/QUICKSTART.md) · [По-русски](../user/QUICKSTART.ru.md) · [SONG and JAM](../SONG_PAGE_QUICKSTART.md)

## Follow the track into SEQTRAK Studio

On a routed synth or drum lane, `Alt+T` opens the matching part or lane. Press it again to return to your local cursor. Navigation leaves both patterns intact. From OVERVIEW the shortcut opens the channel in HUB. In SONG it stores marker 4, so use `Fn+M → SEQTRAK` to open Studio there.

![Local and simulated SEQTRAK editors at the same position.](../screenshots/0.9.58-dev/linked.png)

- Switch between Roll and List with `V`. Use `C` to choose a note in a chord. Check the pattern number before editing.
- `GP MUTE` affects local tracks. `HEAR` changes what you hear during an audition. `SQ MUTE` sends a device request. `REQUESTED` leaves the actual device state unconfirmed.
- The drum editor can preview a seven-lane bar paste, audition rhythms and adjust individual hits.

**Use a copy of your Yamaha project.** Some edits write immediately. Drum paste starts with **TIMING ON**. Microtiming still needs physical verification. Press `T` in the preview to turn timing off and check the setting before every paste. Losing USB during a write can leave part of a change on the instrument. If you see `CHECK DEVICE`, inspect the pattern and read it again before sending anything else. Local Undo cannot restore the Yamaha project.

[First read and routing](../user/MIDI_SETUP.md) · [Studio keys](../../keys_sheet.md) · [Troubleshooting](../user/TROUBLESHOOTING.md)

## Before trying a build

Back up the entire microSD card and work on a copy. If coming from v0.9.24 or earlier, move `scenes`, `patterns`, `projects` and `midi` under `/grooveputer/` as described in the [SD migration instructions](0_9_38_RELEASE.md). A card already set up for v0.9.38 uses that layout.

Playback, saving and reloading on Cardputer ADV and direct USB operation with SEQTRAK still need testing on the combined build. The examples above use the simulator.

[Manual](../../MANUAL.md) · [All Cardputer shortcuts](../../src/ui/docs/keys.md) · [Documentation index](../README.md)
