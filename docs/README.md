# GroovePuter Documentation

This directory contains both **current product documentation** and a large **historical engineering / research record**.

The distinction matters: a document can be valuable evidence without describing the current UI or release behavior.

## Start here

### User

For the published **v0.9.38** binary, use the documents from the same tag:

- [Quickstart](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/docs/user/QUICKSTART.md)
- [Manual](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/MANUAL.md)
- [Cardputer ADV key map](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/src/ui/docs/keys.md)
- [Release notes and SD migration](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/docs/releases/0_9_38_RELEASE.md)

The `main` copies of the [quickstart](user/QUICKSTART.md), [manual](../MANUAL.md) and [key map](../src/ui/docs/keys.md) can change before a new binary ships. [MIDI setup](user/MIDI_SETUP.md), [troubleshooting](user/TROUBLESHOOTING.md) and [Song page quickstart](SONG_PAGE_QUICKSTART.md) provide focused reference. Use the release-tagged versions if the controls differ.

The released workflow is `GENERATE → KEEP/EDIT → DEVELOP → FORM/SONG → PERFORM → SAVE/LOAD → EXPORT`. `GEN` is a local panel inside GENRE: `Tab` opens it and the next `Tab` continues to FEEL.

### Developer

- [Repository maintenance](MAINTENANCE.md) — active branches, review gates and safe branch cleanup.
- [Contributor guide](../agents_guide.md) — platform rules, key-map ownership and verification commands.

- [`PRODUCT_POSITIONING.md`](PRODUCT_POSITIONING.md) — product boundaries and priority direction.
- [`implementation/0.9.25-0.9.35/RELEASE_READINESS.md`](implementation/0.9.25-0.9.35/RELEASE_READINESS.md) — historical 0.9.25–0.9.35 package pipeline and candidate gates.
- [`implementation/0.9.25-0.9.35/MIDI_EXPORT.md`](implementation/0.9.25-0.9.35/MIDI_EXPORT.md) — committed-Song SMF export contract and verification evidence.
- [`ci/CI_ORCHESTRATION.md`](ci/CI_ORCHESTRATION.md) — ownership of the seven canonical GitHub Actions pipelines.
- [`architecture/`](architecture/) — architectural contracts and design notes.
- [`testing/`](testing/) — acceptance and regression procedures.
- [`releases/`](releases/) — release-specific evidence and hardware records.
- [`../PLAN.md`](../PLAN.md) — product principles and historical execution roadmap.

### Historical evidence and research

- [v0.9.16 Foundation Freeze](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.16) and [USB Host acceptance](releases/0.9.15-hardware-acceptance.md) — earlier hardware baseline; not evidence for a newer build.
- [0.9.35 owner acceptance checklist](implementation/0.9.25-0.9.35/HARDWARE_TEST_0_9_35.md) — historical procedure, not a record of completed tests.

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
