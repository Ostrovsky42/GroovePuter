# SEQTRAK and SONG TAKE integration: 0.9.58-dev

This is an unpublished integration candidate, not a release or a hardware acceptance claim.
The latest tagged release in the local repository is v0.9.38. GitHub main
`fe374e3cc00dee30429da957cc75d03e4985a7db` includes the subsequent recipe 40–43
and RECIPE ordering changes, commonly referred to as 0.9.39.

The SONG TAKE 0.9.40 work and the SEQTRAK 0.9.41–0.9.57 plans describe parallel
development milestones. Their numbers are historical identifiers, not a claim
that firmware versions through 0.9.57 were published or fully accepted.
The combined candidate uses 0.9.58-dev so it does not reuse either line's
milestone numbers. Keep existing historical document and test filenames intact.

Integration order: snapshot the uncommitted SEQTRAK and SONG TAKE trees; merge
the verified main commit into the SEQTRAK snapshot; merge the TAKE snapshot;
resolve shared code while retaining both features. Use merge commits, never
rebase. Both original worktrees remain unchanged.

Before release: run SEQTRAK and TAKE host and SDL tests, the recipe regression
suite, and the FS1B release configuration with the 191488-byte DRAM gate. Check
both sets of shortcuts, SEQTRAK H1–H6 and USB recovery, and TAKE playback and
persistence on hardware. Never equate simulator results with hardware approval.
No tag, release, push, or firmware deployment is implied by this candidate.

## Status at 74de23ac

Documentation sync for the 0.9.58-dev candidate. This is not a release and not a hardware acceptance.

- SEQTRAK Studio: `Alt+T` opens HUB, MELODY or DRUMS; `[` and `]` switch between them.
- Rhythm browser on `Aa`, `Opt` or `Alt+R`. On SEQTRAK drum tracks it can be heard solo; mutes on `1..0` and `Fn+1..0` while hearing.
- Bar copy: a melody bar between local Melody and SEQTRAK melody; a SEQTRAK drum bar with velocity, gate and micro timing, through a verified preview and verified writes.
- Drum micro timing (`70 10|p`) is not confirmed on real SEQTRAK hardware. The drum paste starts with TIMING ON; `T` turns it off for the next paste.
- Fine note timing (`Alt+E`): SEQTRAK in ticks, 120 per 1/16; local Melody 24 per 1/16.
- SONG TAKE: four-bar draft grid, reroll, `Alt+J` from SONG. A key change in GENRE keeps PLAY running with an open TAKE draft.
