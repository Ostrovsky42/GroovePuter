# GroovePuter — First Five Minutes

**0.9.65-dev M0 · M5Stack Cardputer ADV** · [По-русски](QUICKSTART.ru.md) · [Using v0.9.38? Open its guide](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/docs/user/QUICKSTART.md)

Build a four-bar take, add a related section and save the result. Use a writable microSD card, the built-in instruments and the internal clock. No MIDI equipment is required.

## 1. Start in a fresh project

Press `Alt+0`. In **PROJECT**, use `Tab` to reach **SCENES**. If you have work open, highlight **Save** and press `Enter` first. To save a copy under another name, highlight **Save** and press `A`.

Choose **New**, press `Enter` and accept the suggested name or type your own. Press `Enter` to create the project. `Esc` cancels. A blank project leaves space for the next two steps.

## 2. Choose the groove

`Alt+V` opens GENRE. Use up/down to choose a field and left/right to change it. For this walkthrough choose **Electro**, **RECIPE Electro Funk**, **RHYTHM AUTO** and **STYLE P3**. Check that the action row reads **G STEPS 1B DRUMS+A+B**.

`Tab` opens the middle **GEN** panel. You do not need this panel for a fresh project with the action shown above. If the target or drum setting differs, select **STEPS** and set **DRUMS** to **NEW** in GEN, then press `Esc` to return to GENRE.

Press `G` to generate one bar. Press `Space` to listen, then `Space` again to stop.

## 3. Put four bars in the Song

1. Press `Fn+M`. Select **SONG** using up/down. Use left/right to choose **MATERIAL** and press `Enter`. Look for `LENGTH`, `STYLE` and `TO`.
2. Set `LENGTH 4B` and `STYLE P3`. Set `TO` to `APPEND`. If it says `EXPLICIT`, select `TO` and press `Enter`. Check for `FREE`.
3. Press `G` once. The `LAST` row identifies the four bars you just added. `TO` already points to the next destination.

![Open SONG in the launcher, choose MATERIAL, then check the target row.](../screenshots/0.9.58-dev/material.png)

## 4. Develop the take

Press `D` on **MATERIAL** before changing the take, genre or sound. In this example `LAST A02–A05` grows by eight bars at A06–A13. You may also get just a break or a development section. Listen through the join with `Space`. Use `Ctrl+Z` to undo the most recent supported edit.

![Choose Electro Funk, add four bars, then look for DEVELOP + BREAK 8B IN SONG.](../screenshots/0.9.58-dev/start-clean.png)

| Message | What to do |
| --- | --- |
| `NO SLOTS: R` after a successful take | The last take is still there. The warning concerns the next one. `R` opens the reuse options. Review the slots before allowing reuse. `Esc` cancels. |
| `SET 4B, PRESS G` or `P: SET P3, THEN G` | Choose 4B and P3 before generating a new take. Changing them afterwards leaves the existing take unchanged. |
| `CAN'T GROW: SONG F FORM` | This rhythm cannot use this development path. Press `Alt+5`, then `F` to use the genre's form, or try the Electro example above in a new project. |
| `EDITED TAKE: PRESS G` | Keep the edited take. Check the append destination and make a fresh one for `D`. |

`G` uses the page you are on. In GENRE it applies a musical direction. In MATERIAL it adds a take to the Song. In SONG, `D` makes a linked repeat. `Alt+H` shows the actions for your current screen.

## 5. Save, reopen and export

1. Stop playback. Open `Alt+0 → SCENES → Save` and press `Enter`. If you see `WORKING UNSAVED`, return to the synth, review its working edit and accept it with `Alt+Enter` if you want to keep it. Save the project again.
2. Choose **Load Scene**, select the saved name and reopen it. Press `Alt+5` to check the arrangement.
3. To work in a DAW, stop playback and choose **PROJECT → SCENES → Export MIDI**. The file appears in `/grooveputer/midi/`. Keep the project for its sounds, effects and editable material.

[Song and JAM](../SONG_PAGE_QUICKSTART.md) · [MIDI and SEQTRAK](MIDI_SETUP.md) · [Troubleshooting](TROUBLESHOOTING.md) · [Manual](../../MANUAL.md) · [Key map](../../src/ui/docs/keys.md)
