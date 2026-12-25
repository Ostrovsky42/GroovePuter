# One Rhythm Browser for local DRUMS and SEQTRAK DRUMS

Base: `fe761bf3`. Branch: `integration/seqtrak-rhythm-browser`.
Owner's request (2026-12-17): open the browser with `Aa` on drums too, bring the
local audition logic to SEQTRAK, remove duplicated logic so it can be reused.

## Comparison

| Part | Local (`drum_sequencer_page.cpp`) | SEQTRAK (`seqtrak_drum_import.h`) | Decision |
|---|---|---|---|
| Rhythm, variant and group selection | `selectBrowserStep_`, `browserSelectionInGroup_` | `stepSelection`, `selectionInGroup` | share |
| Group labels, neighbour search, list drawing | in `drawBrowser_` | own copy in `draw` | share |
| Entering a group with G | keeps the current rhythm if it fits | always jumps to the first one | share the local rule |
| Variant on Up/Down | resets to 1 | kept if valid | share the local rule |
| Position after closing | remembered | lost | share the local rule |
| Candidate and fixed seed | `materializeBrowserCandidate_` | `refreshCandidate` | share |
| Miniature drawing | 8 rows, soft hits | 7 rows, skipped lanes grey | share the drawing, rows from the adapter |
| Audition, SOLO, pending state | yes | none | move to a shared session, use in both |
| Mutes while hearing | local tracks 1-8 | none | stays local |
| Apply | one undoable pattern write | plan, preview, verified USB writes | stays separate |

## Structure

1. `RhythmBrowser::Selection` (no UI, no engine): index, variant, group, moves, neighbours, labels.
2. `RhythmBrowserView`: draws title, list, VAR/BPM and a miniature of N rows from plain data.
3. `RhythmAuditionSession`: begin, stage, retry, stop, SOLO, whether it started the transport, validity.
4. Two thin owners: the local page (mutes, undoable apply) and SEQTRAK import (bar range, 8->7 mapping, write queue).

No virtual base class and no framework: a third target needs only its own mapping and apply.

## Stages (each builds and passes tests by itself)

1. Characterisation tests for the present local behaviour, then Selection; both owners use it.
2. Shared view. Local pixels unchanged.
3. Shared audition session; local page uses it with unchanged behaviour.
4. SEQTRAK audition. `Space`/`Tab` hear and stop, changing rhythm or variant restages, `M` SOLO.
5. `Aa` opens and closes the browser on both drum screens. `Opt` and `Alt+R` stay.
6. Docs and help.

## Rules for the SEQTRAK audition

- It must sound on SEQTRAK drum tracks and must not start the pattern stored in SEQTRAK. A MIDI Start from `MiniAcid::start()` would play both at once.
- No SysEx write while hearing. Preview and Enter stop the audition first, wait for the stop, then need a fresh grid if the lanes changed.
- Closing, leaving the Studio, USB loss and external clock end the audition, with no stuck notes.
- Hearing never changes the local Scene, Undo, mutes or SD.

## Acceptance

- Existing browser and SEQTRAK tests pass without weaker assertions.
- Static DRAM does not grow by more than 64 bytes; no allocation in audio or draw.
- Less code in the two owners than before, with numbers in the report.
- The owner checks the sound on the device.
