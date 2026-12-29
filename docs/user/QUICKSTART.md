# GroovePuter — First Five Minutes

**v0.9.78-dev · M5Stack Cardputer ADV** · [По-русски](QUICKSTART.ru.md) · [Full manual](../../MANUAL.md)

Make a four-bar Electro Funk groove, add a contrasting section and export the Song as MIDI. You need a writable microSD card. The built-in instruments provide the sound. Leave external MIDI equipment disconnected for this first session.

If the Save row shows `SAVED | WORKING A+B*`, both synth edits still need a decision. Press `Esc` at a discard prompt. Review each local synth and press `Alt+Enter` to accept it, then save again.

## 1. Start in a fresh project

Insert the card before powering on. Press `Alt+0` to open PROJECT. Use `Tab` to find DEVICE and start with **Main Volume** low. Switch to **SCENES** with `Tab`.

**Check the open project first.** GroovePuter may have reopened a previous scene. On **Save**, press `A` and enter an unused name for a separate copy, or press `Enter` to update the original. At `NAME USED: ENTER REPLACES`, press `Esc` to avoid overwriting another project. If you see `WORKING UNSAVED`, follow [step 5](#5-save-reopen-and-export) before continuing.

Choose **New**, press `Enter`, keep the suggested name or enter your own and press `Enter` again. Wait for `Blank project created`.

## 2. Choose the groove

1. Open TEMPO with `Alt+Y`. Press `Down` then `Left` to select **INTERNAL** clock. Press `Up` and use left/right to set **124 BPM**. Close with `Esc`.
2. `Alt+V` opens GENRE. Use up/down to choose a field and left/right to change it. Set **GENRE Electro**, **RECIPE Electro Funk** and **RHYTHM AUTO**. Press `P` until STYLE reads **P3**.
3. Select the **APPLY** row. Use `M` until it reads **PROFILE ONLY**, then press `Enter`. Leave `G` for MATERIAL. Generating a bar here would use slots needed for the arrangement.

![GENRE with Electro, Electro Funk, AUTO rhythm and P3 selected.](../screenshots/0.9.78-dev/genre.png)

`Tab` opens the middle **GEN** panel. You do not need this panel for this take. If you opened it, press `Esc` to return.

## 3. Put four bars in the Song

Press `Fn+M`. Choose **SONG** with up/down, then **MATERIAL** with left/right and press `Enter`. Set `LENGTH 4B` and `STYLE P3`. If `TO` says `EXPLICIT`, select that row and press `Enter` to restore `APPEND`. In the blank project, look for `APPEND A1` and `FREE`.

![MATERIAL before generation. The first four bars will start at row 1 of Song A.](../screenshots/0.9.78-dev/material.png)

Press `G` once. `LAST A01-A04` shows the four rows you just made. `APPEND A5` is where the next take would go. Song mode turns on automatically. Press `Space` to listen, raise the volume as needed, then press `Space` again to stop.

![MATERIAL after G. LAST covers rows 1–4 and the next destination is A5.](../screenshots/0.9.78-dev/take.png)

## 4. Develop the take

While still on **MATERIAL**, press `D` before changing the take or its settings. In this example, `GROW 8B` adds rows 5–12 to the first four bars. You may get only a break or only a development section. Press `Space` to hear the new part and stop again. `Ctrl+Z` on MATERIAL undoes the last supported change.

![GROW adds eight bars to Song A, starting at row 5 and ending at row 12.](../screenshots/0.9.78-dev/grow.png)

To hear the transition, open SONG with `Alt+6`, select row 5 while stopped and press `K`. Listen to rows 4 and 5 repeating, then press `K` again to leave the preview. If asked to enable Song mode, press `Alt+M` for `Song: ON`. On SONG, `D` makes a linked repeat. `Alt+H` shows the controls for the current page.

## 5. Save, reopen and export

1. Stop playback. Open **PROJECT → SCENES** with `Alt+0` and `Tab`. Select **Save**, press `Enter` and wait for `Project and songs saved`. If you see `WORKING UNSAVED`, review the local synth edit. Press `Alt+Enter` on that synth to keep it, then save the project again. If a save failed, keep the current project open and retry the save before loading anything.

   ![PROJECT, SCENES, with Save selected. Enter saves and A opens Save As.](../screenshots/0.9.78-dev/save.png)

2. Choose **Load Scene**, select your project name and press `Enter`. Open SONG with `Alt+6` and check the rows.
3. Stop and return to **PROJECT → SCENES**. Choose **Export MIDI** and press `Enter`. On the first export, **MIDI EXPORT MAP** suggests channels for the file. For this take, keep the suggested free DX channel and press `Enter` again. `Esc` cancels.
4. Wait for `MIDI EXPORTED` and the filename. Find the new `.mid` file in `/grooveputer/midi/`. Save the project again to keep the map. Later, `Enter` exports directly and left/right reopens the [map](MIDI_SETUP.md#export-the-committed-song).

**Optional DX part** · Press `Fn+3` for DX. On STEPS, choose an empty slot with `Q..I` and press `Enter` to add a note. Press `Fn+6` for SONG. In ALL view select the DX cell on a row and use the same bank and slot key to link it. `B` switches banks. You can export even with `NO ROUTE` or `USB OFFLINE`. On the DX MIDI tab, `DIN OPEN` confirms only that the local port is open.

![Export MIDI selected in SCENES.](../screenshots/0.9.78-dev/export.png)

### If the next take will not fit

| Message | What to do |
| --- | --- |
| `NO SLOTS` or `ALT+] NEXT PAGE` | Check `LAST` first. The existing take is still there. Use `Alt+]` for a new page and `G` for a fresh take. `R` shows [reuse options](../../MANUAL.md#make-room). |
| `SET 4B, PRESS G` or `P: SET P3, THEN G` | Select 4B and P3 before generating a fresh take. |
| `CAN'T GROW: SONG F FORM` | Press `Alt+6`, then `F` to arrange existing material with FORM. |
| `EDITED TAKE: PRESS G` | Leave the edited take in place. Check the append destination and generate a new take for `D`. |

[Song and JAM](../SONG_PAGE_QUICKSTART.md) · [Record in REAPER](MIDI_SETUP.md#record-live-midi-in-reaper) · [SEQTRAK](MIDI_SETUP.md#first-seqtrak-read) · [Troubleshooting](TROUBLESHOOTING.md) · [Key map](../../src/ui/docs/keys.md)
