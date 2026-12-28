# SEQTRAK write safety

Use a spare Yamaha project. Stop both transports and press `R` to read the destination. Check the project, part and active pattern before changing it. Keep other editors idle. Local Undo cannot recover a device write.

## Operations in the normal build

| Action | What can change | Guard |
| --- | --- | --- |
| Read, copy, import into a local slot | No Yamaha pattern writes | Audition notes and controller changes are live MIDI. They can still be heard. |
| Enter on an empty Melody step | Immediately adds one note | Use `N` or `Alt+E` for a draft. Pitch overlap, time and gate are checked. |
| Edit pitch, velocity, gate or start time | One note after confirmation | A fresh comparison must match the original event and pattern. A duplicate or deletion also needs confirmation. |
| `L` or `Alt+L`, then Enter | Length of the displayed pattern | Check the pattern number, old and new lengths, and the REMOVE and CUT counts. The proposal must appear before confirmation. Shortening is refused if a note starts outside or rings past the new end. Verification checks the requested length and every original event. |
| Melody bar or whole Melody paste | One verified addition at a time | A bar needs an empty span. Whole Melody shows removals and additions as `OLD` and `NEW`, or as `-` and `+` alongside a `CUT` count. A note held from the preceding bar can require a `CUT` even with zero deletions. Any removal or cut of an existing note makes the preview read-only. |
| Enter on the drum grid | Immediately adds a centered hit or deletes a hit. Backspace can also delete. | The device must report the expected occupancy. An unreadable lock check refuses the operation. A custom or locked hit needs another Enter. The second check must match the original hit bytes. |
| Drum bar paste or rhythm import | Adds centered hits to empty steps | Any removal or replacement blocks the entire write. Check the seven pattern numbers and skipped lanes. Hit timing writes are disabled, including a timed second command after Add. |

The [normal policy](../../src/midi/seqtrak/config.h) disables bench writes on Arduino. The [Melody editor](../../src/ui/seqtrak_editor.h) and [drum editor](../../src/midi/seqtrak/drum_edit.h) check the plan before transmission. Each synth edit compares two fresh reads around the change. Drum verification reads the target, a neighbor when present and the pattern context. Neither protocol provides an atomic transaction.

## After an interruption

1. Stop both transports. If the wire is locked, reconnect the same SEQTRAK. Select the original project, part and pattern. A new USB session rejects replies from the old one. The protocol does not identify a physical unit or detect every reload at the same project number.
2. At `CHECK DEVICE`, read again with `R`. A different project, part or pattern cannot clear an unknown result. Reading never resends the write.
3. For an interrupted additions-only Melody paste, `READ P1 +2/3  1 MISSING` means two planned additions are present in the fresh read of pattern 1. `CHANGED / CHECK NOTES` means other differences prevent that comparison. Inspect the notes before making a new preview. For drums, inspect the affected lane and compare the hits. Previously accepted edits remain on the device.

## Offline evidence and hardware gate

Run `JOBS=2 bash tests/run_seqtrak_safe_writes.sh` for production protections and `JOBS=2 bash tests/run_seqtrak.sh` for the full synthetic suite. The latter also enables destructive cases on a desktop peer. The reader and drum tests interrupt each outbound USB packet through preflight, write and readback. The production UI test checks a preceding-bar sustain, an interrupted three-note paste, the wrong pattern and a fresh preview of the remaining note. The drum grid test changes a hit silently between confirmations.

Hardware recovery remains unverified. Before enabling any blocked write, capture the original events and all affected pattern numbers on a disposable copy. Interrupt each operation, reconnect, read again and compare every event, gate and lock. Keep the operation disabled until restoration is proven.
