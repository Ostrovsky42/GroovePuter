# SONG and JAM on Cardputer ADV

**0.9.58-dev · next step · hardware pending.** SDL passed the [TAKE and
transport checks](../../tests/test_0_9_40_take_reroll_ui.cpp) and [SONG copy
checks](../../tests/test_song_cell_source_opt.cpp). The simulator used dummy
audio. The next run checks physical keys, audible transitions and persistence
on a real SD card.

## Prepare a test copy

Use a spare SD card and a **copy** of a seven-row song. Use local transport,
enable SONG with `Alt+M` if needed and match the edit and playback song slots.
Start stopped, forward, with looping off. Finish pending synth edits and pair
play. Set FEEL → FEEL CYCLE to `2 BARS` and note the current mutes.

Use one loaded pattern page. Leave four consecutive free slots for JAM.
For the edits below, also leave one free slot each for Synth A and B and
two for drums. Put a saved Synth A Melody, Synth B and drums on row 1,
with no VOICE. Make rows 2–4 easy to tell apart, with a long
note ending near the end of row 2 and an audible delay or reverb tail. Put
disposable material on rows 5–7. Save the test copy before starting.

## Run in SONG

- [ ] **Section Loop.** Press `L` on row 6. Expect rows 5–7, clipped at the
  song end. Press `L` again to turn it off. Select rows 2–3 with Ctrl+arrows,
  press `L`, then `Esc`. The selection clears and the loop stays. Play one
  lap and count four bars. Stop and use `Ctrl+L` without a selection to clear it.
- [ ] **Transition Preview.** Press `L` on row 3 for rows 1–4. Note the
  playhead position. Listen to 2 → 3 during normal playback first. Stop,
  check the position again, then press `K` on row 3. Expect `JOIN 2>3`
  repeating. Compare several crossings with normal playback. Check for
  clicks, extra attacks, stuck notes and unexpectedly cut effect tails.
  `Space` must stop preview and restore the previous position and loop.
  Repeat with `K` and `Esc` as exits. Tap `Ctrl+R` at STOP and preview row 3
  again. Expect 4 → 3. Exit, restore forward playback and clear the loop.
- [ ] **JAM.** Press `J` on row 5. The four-bar TAKE starts immediately.
  Select a single BASS cell in bar 1, press `Enter` to protect it and `G`
  to reroll. The protected part stays. Press `O` on bar 2 and toggle the
  kick with `3`. Press `J` for the summary. Expect three rows at two bars
  each, with all three parts from bars 1, 3 and 4, including unprotected
  cells. Press `Enter` to review placement. Check `OVERWRITE ROWS 5-7?`
  before confirming with a fresh `Enter`. This replaces **whole rows**,
  including VOICE and STEPS overrides. Rows 1–4, project mutes and the
  two-bar row length must survive.
- [ ] **Repeat and vary.** At STOP, press `D` on row 1. Row 2 shares all
  three slots. Focus DR on row 2, press `Ctrl+U` and add a hit. Only row 2
  gains the hit. A and B stay linked. Back in SONG, press `Ctrl+D` on row 2.
  Row 3 gets three independent slots. Press `Ctrl+Z` twice to undo and redo
  before making another edit. Change and save a Melody note on row 3.
  Rows 1–2 must keep the original note. Synth patches and mixer remain shared.
- [ ] **Save and reload.** Save the project, wait for completion, restart
  the Cardputer and explicitly load the saved copy. Verify nine rows, the
  slot links and edits above, Melody timing, two bars per row and the JAM
  material now on rows 7–9. The original transition from 2 → 3 is now
  4 → 5. Press `K` on row 5 and compare it with the first listening test.

## Record the result

Record the firmware version and binary SHA-256, SD card, tempo and a result
for each checkbox. For any failure include the row, direction, loop, exact
keys, expected and actual behavior, and whether it repeats after reload.
Attach a short audio clip for a bad join or a serial log for a reset.

- **If a check fails**, keep the failing copy and evidence, fix the cause
  and repeat the checklist on a fresh test copy with the new build.
- **If all five checks pass on the same build**, mark SONG/JAM accepted for
  that build. Track the [other 0.9.58-dev checks](../research/seqtrak/INTEGRATION-058.md)
  separately, including SEQTRAK H1–H6 and USB recovery.
