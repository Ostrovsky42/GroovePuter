# GroovePuter Documentation

[Standalone candidate and rollback](releases/RC_0_9_78.en.md) · [Изменения и откат](releases/RC_0_9_78.ru.md) · [Device checks](testing/RC_ADV.en.md) · [Протокол ADV](testing/RC_ADV.ru.md)

## DX hardware candidate · v0.9.78-rc.1

A, B and DX share [LOCAL and MIDI controls](../MANUAL.md#local-and-midi). The DX MIDI page now opens on the controls. Press `O` for output status. See the [current manual](../MANUAL.md), [key map](../src/ui/docs/keys.md) and [Cardputer ADV acceptance steps in Russian](testing/DX_MIDI_11.ru.md). Hardware verification is pending. Use a spare microSD and copies of your projects.

## Instrument Polish · v0.9.78-dev

This pre-release is for M5Stack Cardputer ADV. The firmware package includes PDF manuals in English and Russian. Both quick starts and their original SDL captures cover this earlier preview. The online manual now covers the DX branch. [Hardware checks for this build](releases/INSTRUMENT_POLISH.md#one-hour-physical-acceptance) are still pending.

**Using the stable [v0.9.38 release](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.38)?** Open its [manual](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/MANUAL.md), [first-session guide](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/docs/user/QUICKSTART.md) or [installation and SD migration notes](releases/0_9_38_RELEASE.md). Back up the entire card before upgrading. A card set up for v0.9.38 already uses the current folder layout.

### Start here

| I want to… | Open |
| --- | --- |
| Write and export a first Song | [First five minutes in English](user/QUICKSTART.md) · [Быстрый старт на русском](user/QUICKSTART.ru.md) |
| Learn the whole instrument | [Manual](../MANUAL.md) |
| Look up a shortcut | [Cardputer ADV key map](../src/ui/docs/keys.md) |
| Capture a loop and separate one repeat | [SONG](../MANUAL.md#6-song) |
| Connect a keyboard or SEQTRAK | [MIDI setup and first read](user/MIDI_SETUP.md) · [Studio keys](../keys_sheet.md) |
| Record live MIDI in REAPER | [Set up USB and arm the tracks](user/MIDI_SETUP.md#record-live-midi-in-reaper) |
| Save a copy or recover after a failed save | [Save and Undo](../MANUAL.md#11-save-and-undo) |
| Test temporary mutes and punches | [Live Control](testing/LIVE_CONTROL_ACCEPTANCE.md) |
| Compare a Melody | [Saved and Working](local-melody-compare.md) |
| Recover from an error | [Troubleshooting](user/TROUBLESHOOTING.md) |

### Release and verification

- [Instrument Polish · 0.9.76–0.9.85.n](superpowers/plans/2026-12-28-0985-instrument-polish.md) covers assignments, dependencies, test cases and release criteria in Russian.

- [Instrument Polish · v0.9.78-dev](releases/INSTRUMENT_POLISH.md) covers write protection, repeatable tests and the one-hour hardware session.
- Historical [SONG and JAM on Cardputer ADV](tests/SONG_JAM_CARDPUTER_ADV.md) and [SEQTRAK device checks](research/seqtrak/ACCEPTANCE.md) describe the physical tests.

### Earlier builds

- [0.9.65-dev M2 · House and Electro melodic hooks](releases/0_9_65_M2.md)
- [0.9.65-dev M1 · House and Electro levels](releases/0_9_65_M1.md)
- [0.9.65-dev M0 integration checks](releases/0_9_65_M0.md)
- [0.9.58-dev candidate notes](releases/0_9_58_RELEASE.md) and [release checklist](releases/0_9_58_READINESS.md)
- [Local and linked editors in CLEAN and CYBER](tests/LOCAL_SEQTRAK_EDITORS.md) — simulated device data
- [USB Host keyboard acceptance](releases/0.9.15-hardware-acceptance.md) — historical evidence for the earlier foundation

### Developer

- [`PRODUCT_POSITIONING.md`](PRODUCT_POSITIONING.md) — product boundaries and priority direction.
- [`implementation/0.9.25-0.9.35/RELEASE_READINESS.md`](implementation/0.9.25-0.9.35/RELEASE_READINESS.md) — historical packaging and test notes for internal candidates .33–.35.
- [`implementation/0.9.25-0.9.35/MIDI_EXPORT.md`](implementation/0.9.25-0.9.35/MIDI_EXPORT.md) — committed-Song SMF export contract and verification evidence.
- [`ci/CI_ORCHESTRATION.md`](ci/CI_ORCHESTRATION.md) — ownership of the seven canonical GitHub Actions pipelines.
- [`architecture/`](architecture/) — architectural contracts and design notes.
- [`testing/`](testing/) — acceptance and regression procedures.
- [`releases/`](releases/) — release-specific evidence and hardware records.
- [`../PLAN.md`](../PLAN.md) — repository-level execution/product plan where applicable.

### Research

- [`0.9.14/`](0.9.14/) — musical-development / semantic work incorporated into the Foundation Freeze line.
- [`research/`](research/) — cross-cutting research records.
- [`gf2/`](gf2/) — GF2 semantic-development research.
- [`stages/`](stages/) — historical implementation stages and acceptance checkpoints.
- older top-level `0.9.x` documents — preserved historical checkpoints and contracts.

## Documentation policy

Use this order of authority when two documents appear to disagree:

1. **exact candidate/release source and tests**;
2. **exact release/hardware acceptance document**;
3. **canonical current key map** (`src/ui/docs/keys.md`);
4. current product documentation;
5. historical stage/research documents.

A historical file is not deleted merely because the implementation moved on. It should remain available for provenance, but it should not silently masquerade as current product documentation.

## Product-facing documentation shape

The compatibility-safe public facade is converging toward:

```text
docs/
  user/
    QUICKSTART.md
    ...

  developer/
    ...

  research/
    ...

  archive/
    ...
```

The repository is **not** being mass-moved into that layout in one change because hundreds of historical links and evidence paths already exist. Navigation is being made understandable before physical reorganization.

## What belongs where

**User-facing docs** answer actions a musician takes: install, play, generate, keep, edit, develop, save and connect MIDI.

**Developer docs** explain ownership, build/test procedures, realtime constraints, storage and release gates.

**Research docs** may describe experiments, unknowns, rejected models, evidence and purpose-specific semantic claims. They are allowed to be detailed, but should not be presented as shipped behavior without release evidence.
