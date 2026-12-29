# SONG and JAM on Cardputer ADV

**DX** · Open the [MIDI-only track](../MANUAL.md#dx-midi-track) with `Fn+3`. Press `Fn+6` for SONG and `V` until you see ALL. Select a DX cell. Use `B` for bank A (01–08) or B (09–16) and `Q..I` to assign a slot. `Alt+Up/Down` changes the slot number. `Backspace` unlinks the cell. `Enter` opens the linked slot or, for a blank cell, the current DX slot. Editing works offline.

To include DX in the [MIDI file](user/MIDI_SETUP.md#export-the-committed-song), link a pattern with notes to a row in the selected Song. The file gets one DX track, even if DX is muted or has `NO ROUTE`.

**0.9.58-dev** · [First session](user/QUICKSTART.md) · [Song manual](../MANUAL.md#6-song) · [All keys](../src/ui/docs/keys.md)

Press `Alt+6` to open SONG. Start with a saved project and a few rows of music. For a new take use `Fn+M`, select **SONG** with up/down, **MATERIAL** with left/right and press `Enter`.

## Repeat a row or vary one part

Each cell points to a pattern slot. Two cells pointing to the same slot play the same edits.

1. Use up/down to choose a row. Move left/right between **Synth A**, **Synth B**, **Drums** and **DX** in ALL view.
2. Press `D` to insert a linked repeat after the row. To change only the drums in the repeat, stop playback, select the new drum cell and press `Ctrl+U`. The synths stay linked.
3. Press `Enter` on the cell to open its editor. If you see `SAVE MELODY FIRST` or `SAVE STEPS FIRST`, save the working part before switching pages.
4. For an independent copy of a row without DX, use `Ctrl+D` at stop. This needs free pattern slots on the loaded page. For rows with DX, use `D` to keep the link. `Ctrl+U` can separate an A, B or drum cell. `Ctrl+Z` in SONG reverses the last supported copy and restores the loop range.

For a longer phrase, hold `Ctrl` and use the arrows to select a rectangle. `Ctrl+C` locks the frame. Move the destination with the arrows and press `Ctrl+V` to paste linked cells. `Esc` cancels the selection. `Backspace` clears the selected references. **`Ctrl+Backspace` clears the whole Song.**

## Hear the join

Enable Song mode with `Alt+M` if needed. `L` loops the selected rows, or the four-row block at the cursor. The last block stops at the end of the Song. Press `L` on the same range again to release it. `Ctrl+L` with no selection also clears the loop.

At stop, select the playing Song and put the cursor on the destination row. Press `K`. In forward playback, row 3 previews 2 → 3. In reverse, it previews 4 → 3. Both rows must be on the loaded page. `K`, `Esc` or `Space` restores the previous position and loop. Use local transport for this preview and JAM.

## Play across pattern pages

During automatic playback, SONG reads the next page and its required Melody files while the current row plays. It saves changed patterns before leaving the page. Keep the A, B and drum cells of each row on one page. DX slots are shared across all pages. Forward, reverse and loop playback use the same preparation step.

If the next page is late or an edit invalidates the prepared data, SONG stays on the current row for another bar. If you see **Page unavailable** or **Page save failed**, check that the project files are present and the card is writable. Loading retries automatically. Stop playback before removing the card. Manual page changes and the initial load can still take time.

## Improvise four bars

At stop, put the cursor where the new music should go. Check that four consecutive slots are free.

1. Press `J` to start JAM. Use `Tab` for TAKE settings and digits for audition mutes.
2. Protect a cell with `Enter`. Use `G` to reroll unprotected material and `O` to exclude an entire bar.
3. Press `J` for the summary. **All enabled bars will be placed**, including unprotected parts. `Esc` returns to the draft and `X` discards it from the summary.
4. Press `Enter` for placement. Check the row range before confirming an overwrite. Stop and save the project in **PROJECT → SCENES**.

For a draft that includes only kept cells, use `Alt+J` at stop. This opens GENRE with TARGET TAKE. Press `G` to generate, choose the cells to keep and review placement from the summary.

## Find the right slot and bank

| Key | Effect |
| --- | --- |
| Left/right past the outer track | Switch the Song you are editing between A and B. |
| `Ctrl+B` | Switch the playing Song at the next row. Press again before the boundary to cancel. |
| `B` then `Q` through `I` | Choose the visible PAT bank and assign one of its eight slots. |
| `Alt+B` | Flip the bank of stored references in the cell or selection. |
| `Alt+[` / `Alt+]` | Move between pattern pages. Each page holds 16 slots per track. |
| `P` | Move to the playhead. |
| `Alt+Q/E/R/T` | Store row markers 1–4. **In SONG, `Alt+T` stores marker 4.** Use `Fn+M → SEQTRAK` for Studio. |
| `Ctrl+Alt+Q/E/R/T` | Jump to the corresponding marker. |
| `Ctrl+W/S` or `Ctrl+Alt+W/S` | Move by 8 or 32 rows. |
| `Ctrl+1…8` | Switch edit page. |
| `Ctrl+Alt+Up/Down` | Go to the start or end. |

## More edits

| Key | Effect |
| --- | --- |
| `G` / double `G` / `Alt+G` | Generate a cell, the whole row or a selection. `Ctrl+G` cycles generator modes. |
| `F` | Open FORM. Select a source block first, review the energy curve, then press `G` to insert rows after it. [FORM controls](../MANUAL.md#form) |
| `Ctrl+N` / `Ctrl+M` | Insert or delete a row. |
| `Ctrl+R` | Reverse the playback order. |
| `V` / `X` | Cycle visible lanes or toggle split comparison. |
| `Alt+X` | Toggle LiveMix. |
