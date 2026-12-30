# GroovePuter 0.9.65-take.1

Unpublished integration candidate. Use the source commit printed at boot to identify a test build. No release tag or device acceptance is implied.

| Line | Source | Scope |
| --- | --- | --- |
| Packaged | v0.9.38 | Existing published release |
| Main at the start of this work | fe374e3c | 0.9.39 |
| SEQTRAK + TAKE | #536, 3eb4ef47 | 0.9.58-dev with the JAM grid, updated help, Melody, browser and JAM checks, and memory instrumentation |
| Genre development | 2bc1464f on ce48e432 | 0.9.65-dev generation, GENRE controls and regression fixtures |
| This candidate | [VERSION](../../VERSION) | TAKE plus the genre changes, pending integration tests |

The two source lines diverged at ce48e432. Build this branch directly. The patch instructions and counts in [the original genre notes](0_9_65_GENRES.md) describe the source experiment only. Do not apply its patches again. The [0.9.58 screenshots](../../README.md) predate the new GENRE panel.

## Which controls are active

- GENRE displays the selected recipe, action, drum protection, tempo range and pending state. G follows the selected target. Enter follows APPLY.
- Use the TAKE grid from #536. A padlock marks KEEP. The highlighted bar and step markers follow playback. In an ordinary TAKE, open cells become rests on placement.
- From SONG, J starts JAM. KEEP protects parts during generation. J reviews every enabled bar, including open cells, before placement.
- The global tempo overlay retains the #536 theme. GENRE uses the larger text for the selected profile.

## Build identity

The standard Cardputer build reads the default version from the root VERSION file. An explicit GROOVEPUTER_BUILD_VERSION takes precedence for packaging and diagnostics. Keep the source SHA and dirty flag with every test log. A direct Arduino IDE build without the staging script retains the unknown development fallback.

## Integration checks

- With no tonal context, pitch redistribution preserves the projected attacks and tied cells. P2 and P3 may add genre responses in tonal generation.
- In Smart Play, House and the Techno ostinato use the supplied step chords, or the tonic without a progression. Only an Idiom origin can provide a template for chord lookahead.
- The local comparison against the original 0.9.65 fixtures matched 1,588 bars. The UI tests exercised 354 GENRE frames, JAM, placement and undo with a headless display. These checks do not establish device acceptance.

## Verification before promotion

Run the Core, Memory, Cardputer ADV and MIDI Targets checks on the exact candidate SHA. In addition to CI run the genre development suite, the House checks, and the [SONG/JAM hardware walk-through](../tests/SONG_JAM_CARDPUTER_ADV.md) on a copy of a project. Verify a regular TAKE, JAM, undo, old-scene reload and SEQTRAK playback. Review both memory profiles before any hardware decision.

This branch does not include the independent Melody or Live Control proposals. A future DX adapter must preserve saved track identities, separate local and external note ownership and pass the same transport and project checks. No DX binary, profile changes or Atlas generator are part of this candidate.
