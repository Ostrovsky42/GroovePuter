# GroovePuter — First Five Minutes

**v0.9.78-rc.1 · M5Stack Cardputer ADV** · [По-русски](QUICKSTART.ru.md) · [Manual](../../MANUAL.md)

Use headphones at low volume and a writable microSD card with a backup. Leave external MIDI disconnected. This walkthrough starts with your own playing.

## 1. Open a blank project

On a clean start you see OVERVIEW. For an existing project, open **PROJECT** with `Alt+0`, then `Tab` to **SCENES**. Choose Save and press `A` for Save As. Use a fresh name. At `NAME USED: ENTER REPLACES`, press `Esc` to keep the existing file. If you see `WORKING UNSAVED`, keep the edits with `Alt+Enter` in the synth editor and save again. Select **New**, enter a name and confirm. Use INTERNAL in `Alt+Y`.

![OVERVIEW on first launch](../screenshots/0.9.78-rc.1/overview.png)

## 2. Play a line and keep the timing

Press `Fn+7` for PERFORM. Use `Tab` to open the tools and move between tabs. In KEY choose TARGET A. Check the internal output with `Alt+O`. In LOOP set one bar, LOOP CH to TARGET and QUANTIZE to 0%. Close the tools with `Esc`.

Press `Z`, wait for the one-bar COUNT IN and play on the two letter rows. Listen as the bar repeats. Use `Z` for an overdub and `V` to undo that pass. Stop the loop with `C`. In LOOP select **TO MELODY**, press `Enter`, check the target and press `Enter` again within four seconds. At `Fn+1`, keep the result with `Alt+Enter`. Saving the project is still required.

## 3. Move a few notes and add drums

In MELODY press `Ctrl+B` at a note, then use the arrows to extend the frame. `Ctrl+X` previews a move. Aim with the arrows and press `Ctrl+V` to place, or `Esc` to cancel. Only notes starting inside the frame move. Use `Ctrl+Z` to undo and `Fn+Ctrl+Z` or `Ctrl+Y` to redo. Hold the modifiers and tap Z once per edit. A new edit after Undo clears the remaining Redo steps. Keep the edit with `Alt+Enter`.

![Selected notes inside a solid frame](../screenshots/0.9.78-rc.1/clean-block.png)
![Destination before placing](../screenshots/0.9.78-rc.1/cyber-destination.png)

Press `Fn+4` and press Up to focus KICK on a fresh grid. Use the arrows and `Enter` to place hits. Add a second lane. Press `Space` to listen and stop.

## 4. Make a second bar sound different

In `Fn+6` switch to PATTERN with `Alt+M` if needed. Press `C`, check the slots and row, then `Enter`. MUTE and EMPTY mean a rest. Individual drum mutes remain shared. Press `D` on that row for a linked repeat. Stop, select DR on the second row and press `Ctrl+U` to give only that cell a separate slot. Open it with `Enter` and change one hit. The bass stays linked. Back in SONG, turn on Song mode and listen with `Space`. At STOP try `K` on row two to hear the join and `Esc` to return.

![Review the loop before placing it](../screenshots/0.9.78-rc.1/capture.png)

## 5. Save, reopen and export

Stop. Go to PROJECT → SCENES → Save. Press `Enter` and wait for a success message. In **Load Scene** reopen the same name. Check both rows and listen for your change. **Export MIDI** writes a separate file under `/grooveputer/midi/` on the card. A recording left only in the looper disappears at power-off.

`Alt+H` shows page help. `Alt+V` opens GENRE for key and scale. `Tab` opens INPUT 2/3 for MIDI GRAB, then FEEL. `Fn+M` → GENERATE [OFF] opens PROJECT → DEVICE → Generation. ATLAS 4 data is unavailable. No generator is enabled.
