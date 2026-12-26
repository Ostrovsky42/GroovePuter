# GroovePuter 0.9.66 · BLE MIDI feasibility check

This is a diagnostic build. The regular ADV image has no radio hook when
`GROOVEPUTER_BLE_PROBE` is undefined. The probe only counts messages. It never
plays a note, changes a parameter or forwards incoming data. It is unsuitable
for performance and is separate from the product image.

Run from the source root:

```sh
bash tools/ble_probe/build.sh
```

The script tests the parser on the host and builds the full Cardputer ADV
sketch in `build/ble-066/` using the FS1B archive, PSRAM disabled, TILT enabled,
CDCOnBoot=default and four compiler jobs. It neither synchronizes sources nor
flashes a device. Inspect the existing firmware budget check and the BLE
marker in the ELF. The budget is 191488 bytes of static DRAM. A successful
link cannot establish the available runtime heap or radio performance.

## What can be checked without a radio

`tests/test_0966_ble_probe.cpp` covers one or more explicit three-byte events
with a timestamp per message. It also checks Note On with velocity zero,
invalid data, truncation, non-supported status and the twelve simulated
GrooveFM PERFORMANCE v1 controller values. The BLE headers and timestamps are
synthetic. Running status, clock, mixed packet types and SysEx do not belong
to this probe. An unrecognized packet increments the unsupported counter and
does not partially update note or controller counts.

## Physical test still required

1. After separate permission for a physical installation, collect the
   diagnostic UART log at 115200 baud. Record the boot line with the build
   identity, then the `[BLE066]` lines before and after initialization. The
   first loop pass requests peripheral advertising as GP066. Verify discovery
   on a BLE MIDI central independently. A start message alone does not prove
   discoverability.
2. On GrooveFM choose BLE HOST, enable KEY OUT to BLE only, connect to GP066
   and play and release C4. Inspect `connected`, `sessions`, `on`, `off` and
   `unsupported`. Turn each knob separately, waiting five seconds per value
   to see the last CC number and value. The expected banks are 74/71/73/72,
   20/21/22/23 and 24/25/26/27. CC23 must have no audible effect.
3. Record free internal heap, minimum since boot, largest free block and
   loop stack headroom. Repeat with an active SONG, SD accesses and TAKE.
   Compare the periodic `[PERF]` underrun counter against the same project
   without the probe. Disconnect and reconnect ten times, confirming each
   new session. Capture any init failure or reset. Do not accept the link
   until discovery, actual writes, reconnection and stable audio are observed.

## Measured 2026-12-26

The first probe used the 0.9.65-dev M3.5 source snapshot at `79cc1048` with
only the probe hook and receiver added to production sources, before the
Learn implementation. Rebuilding this command on the completed 0.9.66 tree
will measure that newer tree. The installed M5Stack ESP32 3.2.2 core uses
Bluedroid with GATTS. NimBLE is disabled in this SDK configuration.

| Check | Result |
|---|---|
| Host decoder with ASan and UBSan | PASS |
| FS1B dynamic archive only, ELF and app image linked | PASS |
| BLE service, characteristic UUIDs and diagnostic string in ELF | PASS |
| Flash | 2,696,850 / 3,145,728 bytes |
| Static DRAM | **FAIL** · 50,380 data + 144,008 BSS = 194,388 bytes, 2,900 above 191,488 |
| Radio discovery, runtime heap, TAKE, audio, reconnect | NOT RUN |

The budget check correctly returned 1. **Do not release the diagnostic image.**
Leave BLE disabled in product builds. Recover at least the measured overage
plus the cost of new features, or measure a leaner BLE stack. Then rebuild on
the final source and repeat the physical test. The prior M3.5 image used a
different CDC setting and is not a valid control for measuring BLE overhead.

Diagnostic application image SHA-256
`4bab47e47c3c1ad1f0b5c2e6252713182b6fbbb235a9b1e349e17498a3bb7f1e`.
