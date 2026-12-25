# GroovePuter 0.9.58-dev · release checklist

**HOLD · 21 December 2026** · [Candidate notes](0_9_58_RELEASE.md) · [Integration history](../research/seqtrak/INTEGRATION-058.md)

The local check used `integration/seqtrak-take` at `67566a7e` **plus uncommitted integration changes**. The SHA alone cannot reproduce this tree. This build carries the local `0.0.0-dev` identity. No 0.9.58 package has been published.

**Highest risk:** seven-lane SEQTRAK paste starts with TIMING ON. Microtiming writes are unverified on physical hardware. A replacement can remove an existing hit before the new one succeeds. Validate on a disposable Yamaha project before enabling this path in a public build. If that evidence is unavailable, keep unverified writes out of the public build. A warning alone cannot restore a lost hit.

## Local evidence

| Check | Result |
| --- | --- |
| FS1B firmware, TILT enabled | Two clean builds in the same absolute build directory produced identical application binaries. Size 2,083,264 bytes. |
| Cardputer ADV globals | 160,044 of 191,488 bytes. Data 37,260 and BSS 122,784. Headroom 31,444 bytes. The budget script still reports a provisional exception for threshold items 5–7. This figure measures static memory only. |
| Product ELF | No `ROLE %s att=%lu det=%lu on=%lu` diagnostic marker. |
| TAKE, JAM and recipes | TAKE host and SDL UI suites passed, including loop and transition preview. Recipe catalog matrix passed for 59 profiles. |
| Linked Studio | [Local and device editor checks](../tests/LOCAL_SEQTRAK_EDITORS.md) cover both themes, routing, cursor return and mocked device operations. The report records 45 PASS results across two runs. |
| SD and CC recovery | [Preflight report](../superpowers/reports/2026-12-20-058-preflight.md) covers simulated Clear Project failures and a full MIDI control queue. Physical checks remain open. |
| Packaging tests | All 12 hardware-candidate packaging unit tests and the workflow surface check passed. Packaging tests use fixtures. |
| Looper | Engine, record sound and layer tests passed. The separate source regression below still fails. |

Application binary `GroovePuter.ino.bin`, SHA-256 for the local comparison only

```text
219aae0fb81db539d1ff4fba00d0b720414a645cc9bbf74c4121ea391223c8e5
```

### Reproduce the local checks

From the repository root with the pinned Arduino and SDL dependencies installed, use a dedicated build path. The reproducibility script fixes `SOURCE_DATE_EPOCH` to the HEAD timestamp and uses the Cardputer target with PSRAM disabled, Huge APP and `CDCOnBoot=default`.

```bash
export GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS="-DGROOVEPUTER_TILT=1"
export BUILD_PATH="$PWD/build/release-docs-058/firmware"
bash tests/test_release_firmware_reproducibility.sh
bash scripts/check_cardputer_dram_budget.sh "$BUILD_PATH/GroovePuter.ino.elf"
sha256sum "$BUILD_PATH/GroovePuter.ino.bin"
bash tests/run_gf2_0r_recipe_catalog_tests.sh
bash tests/run_0_9_40_take_reroll_tests.sh
bash tests/run_0_9_40_take_reroll_ui_tests.sh
python3 scripts/ci/check_workflow_surface.py
python3 tests/test_hardware_candidate_packaging.py
```

### Open test failure

`bash tests/run_smart_play_tests.sh looper_engine looper_record_sound looper_layer` runs all three C++ checks and then fails in [test_looper_source_regressions.py](../../tests/test_looper_source_regressions.py) at the unchanged-files assertion. The test compares audio and SDL files against `44bc76b3` and `0d4d5c99`. All nine paths already differ at `67566a7e`. The manual and key-map assertions passed when evaluated separately. Review the historical scope of that check and rerun the full test before claiming a green suite.

### First session in SDL

The [walkthrough](../user/QUICKSTART.md) used a new named project, internal transport and temporary SD storage. Electro → Electro Funk, AUTO, 4B, P3 and APPEND gave A02–A05 followed by A06–A13. `NO SLOTS` then described the next insert. Save, Load Scene and Export MIDI produced a format 1 file with four tracks and 1,536 ticks per quarter note.

Observed results for 14 fresh sessions with one recipe per session. These are examples for the guide. Other settings or takes can change the result.

| Result of `D` | Genre / recipe |
| --- | --- |
| Eight bars, develop and break | Electro / Electro Funk, Chip / Arcade, Hip-Hop / Boom Bap, Funk/Soul / Pocket, Drum & Bass / Two-Step |
| Four bars, break only | Breaks / Broken Beat, UK Garage / 2-Step |
| `CAN'T GROW: SONG F FORM` | Synthwave / Retro Drive, Darksynth / Night Drive, Rave / Break Rave, Dub/Reggae / Roots, Trip-Hop / Slow Break, House / Club Groove, Techno / Warehouse |

## Before publication

- [ ] Freeze a clean revision that contains the intended code, docs and screenshots. Resolve the version and source identity. Run the full [release workflow](../../.github/workflows/release.yml), including Core, MIDI targets, repeat builds, DRAM and diagnostic checks. Record the release artifact hashes and provenance for that revision.
- [ ] On a spare card, save, restart, reload and export. Verify Clear Project recovery and timing with a large test project. Keep the original SD untouched.
- [ ] Run [SONG and JAM on Cardputer ADV](../tests/SONG_JAM_CARDPUTER_ADV.md). Check physical shortcuts, audible tails at joins, loop restoration and persistence.
- [ ] Complete [SEQTRAK H1–H6](../research/seqtrak/ACCEPTANCE.md) on a copy. Include identity, readback, interruption after send, reconnect, dropped notes and clock under USB load. Exercise mute requests on CH01–11.
- [ ] Verify hit timing on the instrument and after reload. Compare adjacent hits, locked steps and interrupted replacements with timing on and off. Record firmware, USB role, source revision and observed results.
- [ ] Only after acceptance, update version labels, installation and download links, checksums and hardware status together. Keep [v0.9.38 instructions](0_9_38_RELEASE.md) accessible.
