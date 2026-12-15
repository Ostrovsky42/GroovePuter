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
