# GroovePuter 0.9.77-dev screen captures

The [manual](../../../MANUAL.md) and [A5 guides](../../../scripts/manual/README.md) use the 240 × 135 display renderer. The CLEAN examples use an isolated desktop window at double size. These are software checks, with no Cardputer attached to the tests.

- **First session.** In CYBER, create NightRide and choose Electro → Electro Funk, AUTO and P3 at 124 BPM. The first take has four rows. GROW adds eight more. The save examples include a branch at four rows with edits on both synths and a reload from autosave.
- **Save checks.** The CLEAN sequence below uses a fresh card. Create an edit on both synths, save and cancel New. Accept A and save again. The B edit remains temporary. The [automated check](../../../tests/test_project_protection.cpp) also covers a hidden Melody, Clear, Load, the USB role restart and a corrupt recovery record.
- **SEQTRAK.** A simulated peer supplies the pattern, part and drum data. No write was sent to a Yamaha. [Write safeguards](../../testing/SEQTRAK_WRITE_SAFETY.md) describe the limits.
- **REAPER.** MIDI Health shows a simulated host with USB waiting. The screenshots of REAPER itself show real import and recording of a four-bar export over a virtual input on Linux. The import and recording both have 118 notes.
- The unchanged Melody audition, MAKE ROOM, player, HUB and protected drum examples are retained from [the previous set](../0.9.75-polish.1/README.md).

| Both parts temporary | New with Cancel selected |
| --- | --- |
| ![Both local synth edits remain](working.png) | ![Discard prompt](cancel.png) |
| ![Only B remains](working-b.png) | ![Save As requires a new name](save-as.png) |
