# GroovePuter Documentation

The latest packaged GitHub Release is **v0.9.38**. For that version use the [installation and SD migration notes](releases/0_9_38_RELEASE.md) and the [archived first-session guide for v0.9.38](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/docs/user/QUICKSTART.md).

## Start here

### Playing 0.9.65-dev

This branch contains an unpublished integration candidate. The screenshots show the SDL simulator.

| I want to… | Open |
| --- | --- |
| Write and export a first Song | [First five minutes](user/QUICKSTART.md) · [Быстрый старт](user/QUICKSTART.ru.md) |
| Learn the whole instrument | [Manual](../MANUAL.md) — user workflow manual for the 0.9.65-dev M0 candidate |
| Look up a shortcut | [Keys](../src/ui/docs/keys.md) — Cardputer ADV key map for the 0.9.65-dev M0 candidate |
| Repeat a section, make a variation or try JAM | [SONG and JAM](SONG_PAGE_QUICKSTART.md) |
| Connect a keyboard or SEQTRAK | [MIDI setup and first read](user/MIDI_SETUP.md) · [Studio keys](../keys_sheet.md) |
| Test temporary mutes and punches | [Live Control](testing/LIVE_CONTROL_ACCEPTANCE.md) |
| Compare a Melody | [Saved and Working](local-melody-compare.md) |
| Recover from an error | [Troubleshooting](user/TROUBLESHOOTING.md) |

### Release and verification

- [0.9.65-dev M2 · House and Electro melodic hooks](releases/0_9_65_M2.md)
- [0.9.65-dev M1 · House and Electro levels](releases/0_9_65_M1.md)
- [0.9.65-dev M0 integration checks](releases/0_9_65_M0.md)

- [Changes since v0.9.38](releases/0_9_58_RELEASE.md) and [release checklist](releases/0_9_58_READINESS.md)
- [Local and linked editors in CLEAN and CYBER](tests/LOCAL_SEQTRAK_EDITORS.md) — simulated device data
- [SONG and JAM on Cardputer ADV](tests/SONG_JAM_CARDPUTER_ADV.md) and [SEQTRAK device checks](research/seqtrak/ACCEPTANCE.md) — physical verification pending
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
