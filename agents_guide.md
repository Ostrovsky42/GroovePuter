# GroovePuter Contributor Guide

## Read first

- [Repository maintenance](docs/MAINTENANCE.md): active branch roles and acceptance gates.
- [Documentation index](docs/README.md): release manuals, architecture and historical evidence.
- [Cardputer ADV key map](src/ui/docs/keys.md): use the copy from the branch or tag you change. Development shortcuts can differ from release shortcuts.

## Platform constraints

- Target **M5Stack Cardputer ADV (ESP32-S3)**; keep the normal product path DRAM-only, without a PSRAM dependency.
- Do not allocate, perform blocking I/O or create duplicate note/transport ownership in the audio callback.
- Keep standalone workflow usable without external MIDI hardware.
- Keep firmware behavior, on-device help, key map and applicable user docs aligned in the same change. Do not copy candidate behavior into a published release manual.

## Build and verify

```bash
bash scripts/install_arduino_deps.sh
bash tests/run_host_tests.sh
bash scripts/build.sh --warnings all
```

Use [CI orchestration](docs/ci/CI_ORCHESTRATION.md) for the required lane. Record the commit and whether the tree was dirty; host or emulator results do not substitute for a Cardputer ADV or SEQTRAK run. Do not flash or publish a release while only updating docs.
