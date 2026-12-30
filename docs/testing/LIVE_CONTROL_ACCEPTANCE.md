# Live Control — development acceptance

## Audit and scope

Base inspected: `main` at `fe374e3cc00dee30429da957cc75d03e4985a7db`
(merge of #535). The latest packaged release visible at this base is 0.9.38;
the main branch has subsequent recipe work.

| Capability | Existing implementation | Change |
|---|---|---|
| Track mute | Ten physical tracks, regular mixer, MIDI Player solo separately | Session-only playback mask, 4 mix slots, held multi-track solo |
| Performance macros | Signed Tension, Energy, Space, Mutation, optional CC link | 4 user slots, held independent punches, panel editing |
| Tilt | Apostrophe latches tilt, INPUT controls axis routing and calibration | Held T clutch in the panel, sensor failure recovery |
| Rotate | Synth STEPS Alt+Left/Right, canonical mutation owner | Shared Ctrl+J/K in synth STEPS and focused drum lane |
| Reset | TB303 shortcut resets, step/edit field resets | Ctrl+R on a continuous synth parameter |

Input review covered the Cardputer HID/word adapters, display dispatch, page handlers
and SDL event loop. The hardware adapter intentionally sets UIEvent.shift false.
Alt+U was unused; new plain/Ctrl chords are consumed only by the open panel.
Ctrl+J/K and Ctrl+R are scoped to editor surfaces. No new project storage schema,
synth engine, audio effect, or independently saved scene is required.

## Host checks

Run `bash tests/run_performance_macro_engine_tests.sh` (also invoked by
`tests/run_host_tests.sh`). It covers macro engine, CC, Live Control macro snapshots,
mix groups/solo and SP12 mapping, step rotation/parameter selection helpers and tilt
activation. The existing performance boundary UI gate additionally drives the real
display and engine: modal open, group recall, simultaneous solos/punches, partial
release, preset recall and close, checking the project revision stays unchanged.

## Hardware checklist (Cardputer ADV and SEQTRAK)

Perform on a disposable project, with a copy of the SD card. These items require physical
acceptance. The PR does not claim they have passed.

1. Open Alt+U while the project plays. Confirm the ten cells match the normal mixer.
   Ctrl+3 toggles DX and Ctrl+4 toggles kick. Hold 1 and 3, release 1, release 3. Confirm the
   solo union and return to the exact live mix; verify a previously muted track can
   be temporarily soloed. Check that SP12 uses the same keys. Mute just Rim, then toggle Ctrl+9 twice and check that only Rim remains muted.
2. Save four distinct mixes with Ctrl+A/S/D/F; recall A/S/D/F during playback.
   Close with Esc, and confirm the original project mute flags remain. Save/load a
   project while stopped after using Live Control; confirm no overlay state was saved.
3. Use arrows to select each macro, set both negative and positive values, and save
   Ctrl+Z/X/C/V. Hold Q/W/E/R singly and in pairs; release in both orders. Recall a
   macro slot and confirm that it remains the baseline after closing. Confirm that
   a stronger existing positive value is not reduced by a punch.
4. While MIDI CC link is enabled, monitor output on the SEQTRAK. Confirm no hanging
   synth notes when tracks are muted, normal drum gates when re-enabled, and CC
   values returning after punch release. The panel is for project tracks, not SMF.
5. Hold T at different initial orientations on an IMU-enabled build. Verify zeroing,
   smooth offsets and return to baseline on release. With latched tilt already on,
   holding/releasing T must not change the latch. Test unstable calibration, sensor
   loss, modifier press, leaving the panel and stopping the transport.
6. Press Space and hardware BtnA; test external MIDI Stop and page transition.
   Confirm held overrides clear. On SDL, switch application focus while keys are
   held, then return. No held state should remain.
7. On STEPS and DRUMS GRID Ctrl+J/K rotates by one step and Ctrl+Z restores. Put
   velocity, probability, timing, accents and FX on boundary steps and verify
   attributes move together. In DRUMS only the focused lane moves. Verify the
   existing synth Alt+Left/Right still works and unsupported/owned material refuses.
8. On SYNTH KNOBS/MORE change a continuous engine parameter then Ctrl+R.
   Confirm that the declared default is restored, other knobs stay unchanged,
   and selectors/presets/effects do not accidentally change.
9. Repeat under the normal release image with diagnostics disabled. Compare audio
   underruns, available heap and MIDI queue health with the base release. Check
   keyboard rollover for the simultaneous hold combinations that will be used live.

## Boundaries

Mix groups and macro preset slots are session-only and initially empty. Mix groups
apply immediately in the panel; no beat/bar queuing or saved-scene mutation is
introduced. Macros affect the existing sequenced-material path. Rotation uses the
existing editor owner and its Undo rather than changing live melody/phrase material.

This change does not implement retrospective MIDI capture, temporary whole-project
snapshots, queued mute, or tilt latch/spring modes. These are separate future tasks.
