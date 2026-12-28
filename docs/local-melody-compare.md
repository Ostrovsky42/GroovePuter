# Compare a Working Melody with its saved original

This is the local SYNTH A/B → NOTES → MELODY editor, not SEQTRAK Studio.
Use Pattern mode with the local transport. If SONG is on, press **Alt+M** to switch it off. Start from a Melody
already saved with **Alt+Enter**, then edit it normally. The asterisk marks
your Working variant. The saved Melody stays unchanged while you edit.

1. Use **Space** to listen to the working variant; press **Space** to stop.
2. With the transport stopped, press **Alt+I**, then **Space**. The synth
   plays its saved Melody (all its notes, timing and length). The Roll/List
   still shows your Working notes. **Alt+I** again before playing disarms
   the audition.
3. Press **Space** to stop. This returns playback to Working. Press **Space**
   again for the variant. Repeat as needed without consuming a Ctrl+Z step.
4. **Alt+Enter** explicitly saves the variant into this slot, replacing its
   saved Melody; **Alt+Backspace** discards the variant and restores the saved
   Melody. The compare shortcut itself never creates a slot or saves a copy.

## Keep both in separate slots

While the variant is still Working, stop, then **Ctrl+Fn+C** to copy it whole.
Use **Alt+Backspace** to restore the original. Pick an unused slot with
**Q..I** (or **B** for the same number in the other bank). Check the
destination before continuing. Accepting a Melody there will replace its steps.
From 0.9.76-dev, a steps-only slot opens STEPS. Press **Alt+N** to start
an empty Working Melody. In 0.9.75-polish.1 this draft opens automatically.
Match the source length with **L** / **Alt+L** and place the cursor at
step 1 before **Ctrl+V**. A different length or cursor position is a region paste and
can move/wrap notes or shorten gates. Check the result and **Alt+Enter**
only when ready to save the new slot. Now you can also listen to the two
saved slots by selecting them in turn.

The compare shortcut is unavailable with a draft or NEXT/GO pending on that
synth, without unsaved notes and a readable saved Melody, or when external
clock owns transport. A local edit or leaving the editor ends the audition.
The other synth, drums, and selected output routing remain in use.
