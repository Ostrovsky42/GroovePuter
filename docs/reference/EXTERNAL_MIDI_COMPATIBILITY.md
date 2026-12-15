# External MIDI compatibility

GroovePuter acts as a class-compliant USB-MIDI **device**. A direct USB connection works only when the receiving instrument can act as a USB **host** and accepts a class-compliant MIDI device.

This document separates hardware-tested results from protocol-level candidates. A device is never promoted to `TESTED` from manuals alone.

## Status vocabulary

| Status | Meaning |
|---|---|
| **TESTED** | Direct hardware acceptance exists for an exact GroovePuter SHA, target firmware version, and connection topology. |
| **LIKELY** | Public documentation supports the required standard MIDI messages, but GroovePuter has not been connected and tested. |
| **BRIDGE REQUIRED** | The target documents MIDI support, but its physical/USB role does not allow direct GroovePuter USB-device connection; use DIN/TRS or a USB-MIDI host bridge. |
| **UNSUPPORTED** | Required messages, routing, electrical interface, or host role are unavailable or known not to work. |

`LIKELY` never means direct USB-C device-to-device operation has been tested.

## Tested

### Yamaha SEQTRAK, OS 2.00

**Status:** `TESTED`  
**GroovePuter SHA:** `b256ff180165e8db37e61be8658b13c0ae2bcd5c`  
**Connection:** direct USB-C  
**USB roles:** GroovePuter device; SEQTRAK host

Validated:

- USB enumeration;
- Note On / Note Off;
- native SEQTRAK 11-track routing;
- MIDI Clock;
- Start / Stop;
- SEQTRAK external-master follow;
- PROJECT SMF synchronization.

SEQTRAK did not transmit MIDI Continue (`0xFB`) during a physical Stop -> Play sequence. The following Play behaved as Start, so an active PROJECT SMF restarted from MUSIC START. GroovePuter still supports position-preserving Continue when another controller actually transmits `0xFB`.

Full record: [`../tests/EXTERNAL_MIDI_COMPATIBILITY_ACCEPTANCE.md`](../tests/EXTERNAL_MIDI_COMPATIBILITY_ACCEPTANCE.md).

## Protocol-compatible candidates — not hardware validated

### REAPER DAW

**Status:** `LIKELY` — **NOT `TESTED`** (direct USB; protocol candidate only).  
**Connection:** direct USB (`DirectUsb` topology, `Usb` recommended wire)  
**USB roles:** GroovePuter class-compliant USB-MIDI device; computer running REAPER acts as USB host.

Built-in profile (`MidiDeviceProfile::Reaper`, `"REAPER DAW"` / `"REAPER"`):

- CH1 (`0`): GM percussion notes (`36, 38, 42, 46, 43, 47, 37, 39`);
- CH2 (`1`): Synth A; CH4 (`3`): Synth B; CH3 (`2`): DX;
- Standard CC surface and standard GENRE sound presets (`supportsStandardSoundPresets = true`);
- No SEQTRAK vendor EQ (`CC20`/`CC21`) and no SEQTRAK `CC26` Mono/Poly receiver-mode switching;
- Outbound Clock, Start, Stop, Continue, and Song Position Pointer (`ContinueFromPosition`).

Before promotion to `TESTED`, verify on Cardputer + REAPER:

- USB-MIDI enumeration on the host OS;
- Note On / Note Off across CH1–CH4 and distinct GM drum notes on CH1;
- Standard CC delivery without unsolicited vendor CCs;
- Clock, Start, Stop, Continue, and SPP sync;
- Panic and USB reconnect cleanup.

### FM-1

**Status:** `BRIDGE REQUIRED` — explicitly **NOT `TESTED`** until Cardputer hardware acceptance.  
**Connection:** DIN/TRS MIDI (`DinTrs` topology, `Din` recommended wire) via M5Stack Unit MIDI (or a USB-MIDI host bridge to DIN/TRS MIDI In).

No direct GroovePuter USB-device connection is claimed.

Built-in profile (`MidiDeviceProfile::Fm1`, `"FM-1 DIN"` / `"FM-1"`):

- CH1 (`0`): Synth A; CH2 (`1`): Synth B; CH3 (`2`): DX;
- Drums disabled (`makeDisabledDrumRoutes()`);
- Standard CC surface and standard GENRE sound presets (`supportsStandardSoundPresets = true`);
- No SEQTRAK vendor EQ (`CC20`/`CC21`) and no SEQTRAK `CC26` Mono/Poly receiver-mode switching;
- Outbound Clock, Start, and Stop (`RestartFromBeginning`).

Before promotion to `TESTED`, verify on Cardputer + M5Stack Unit MIDI + FM-1 hardware:

- DIN/TRS physical wiring and Unit MIDI UART/MIDI electrical link;
- Note On / Note Off on CH1–CH3 with no drum leakage;
- Standard CC and sound preset delivery;
- Clock, Start, and Stop transport behavior;
- Panic and disconnect cleanup.

### Akai MPC standalone models with USB host ports

**Status:** `LIKELY` for direct class-compliant note input; Clock/transport not claimed.

Akai documents that MPC standalone USB-A host ports accept class-compliant USB MIDI controllers. This makes direct enumeration plausible for models and OS versions that expose those host ports.

Before promotion to `TESTED`, verify:

- exact MPC model and OS;
- GroovePuter enumeration as an input port;
- Note On / Note Off;
- outbound GroovePuter Clock/Start/Stop reception;
- reverse clock ownership if claimed;
- Continue and SPP behavior;
- panic and reconnect cleanup.

Official references:

- https://support.akaipro.com/en/support/solutions/articles/69000858914-mpc-standalone-how-to-test-external-midi-controllers
- https://support.akaipro.com/en/support/solutions/articles/69000809463-akai-pro-mpc-live-syncing-a-midi-controller-with-an-mpc-live

### Novation Circuit Tracks

**Status:** `BRIDGE REQUIRED` (explicitly **NOT `TESTED`** until hardware acceptance).  
**Built-in profile (`MidiDeviceProfile::CircuitTracks`, `"CIRCUIT TRACKS"` / `"CIRCUIT"`):** Synth 1 CH1 (`0`), Synth 2 CH2 (`1`), MIDI 1 / DX CH3 (`2`), Drums CH10 (`9`, official drum notes `60, 62, 64, 65`). Conservative transport (`Clock/Start/Stop` TX) and standard CC list without GENRE preset assumptions.

Circuit Tracks documents Note, CC, Program Change, and MIDI Clock receive/transmit over USB and 5-pin DIN. Its USB-C port is documented as a class-compliant interface, but GroovePuter is also a USB device; direct device-to-device USB is therefore not claimed.

Preferred test path:

```text
GroovePuter USB device
  -> USB-MIDI host bridge
  -> Circuit Tracks 5-pin MIDI In
```

or a future GroovePuter DIN backend directly into Circuit Tracks MIDI In.

Official references:

- https://userguides.novationmusic.com/hc/en-gb/articles/25494476280850-Circuit-Tracks-hardware-overview
- https://userguides.novationmusic.com/hc/en-gb/articles/25494477003154-Circuit-Tracks-appendix

### Novation Circuit Rhythm

**Status:** `BRIDGE REQUIRED` until direct USB-host behavior is demonstrated.

Circuit Rhythm documents Note, CC, Program Change, and MIDI Clock receive/transmit over USB and 5-pin DIN. As with Circuit Tracks, no direct GroovePuter USB-device connection is claimed without a demonstrated USB host role.

Official references:

- https://userguides.novationmusic.com/hc/en-gb/articles/25494352288146-Circuit-Rhythm-hardware-overview
- https://userguides.novationmusic.com/hc/en-gb/articles/25494352755730-Circuit-Rhythm-appendix

### Roland MC-707

**Status:** `BRIDGE REQUIRED`.

MC-707 has 5-pin MIDI In/Out and a USB-B audio/MIDI device port. The USB-B port is not a host connection for GroovePuter, so use DIN MIDI or a USB-MIDI host bridge.

Official references:

- https://www.roland.com/global/products/mc-707/support/
- https://www.roland.com/global/support/by_product/mc-707/owners_manuals/

### Roland SH-4d

**Status:** `BRIDGE REQUIRED`.

Roland explicitly states that SH-4d's USB-C port has no USB host feature. A direct GroovePuter USB-device connection cannot work. Use the documented MIDI connectors through the appropriate cable/bridge.

Official reference:

- https://support.roland.com/hc/en-us/articles/16508634472987-SH-4d-Can-I-use-a-MIDI-controller-via-a-USB-connection

### Roland P-6

**Status:** `BRIDGE REQUIRED` (explicitly **NOT `TESTED`** until hardware acceptance).  
**Built-in profile (`MidiDeviceProfile::RolandP6`, `"ROLAND P-6"` / `"P-6"`):** Granular Synth CH4 (`3`), Synth B CH3 (`2`), Sample Pads CH11 (`10`, notes `48..55`). Conservative transport (`Clock/Start/Stop` TX, no Continue/SPP) without GENRE synth preset assumptions.

P-6 is class-compliant as a USB audio/MIDI device and supports external MIDI through its TRS MIDI connection. No direct P-6 USB-host role is claimed. Its MIDI implementation recognizes Clock, Start, Continue, and Stop, but Continue is documented as behaving like Start; Song Position is not supported.

This makes P-6 a useful compatibility target, but not a model for position-preserving Continue.

Official references:

- https://static.roland.com/manuals/p-6/en-US/141557771143073803.html
- https://static.roland.com/manuals/p-6/en-US/144771723145436939.html

### Roland S-1

**Status:** `BRIDGE REQUIRED` (explicitly **NOT `TESTED`** until hardware acceptance).  
**Built-in profile (`MidiDeviceProfile::RolandS1`, `"ROLAND S-1"` / `"S-1"`):** Synth CH3 (`2`, official default), Synth B CH4 (`3`), DX CH3 (`2`), drums disabled, standard CCs + GENRE presets enabled (`CC74/71/73/75/91`), conservative transport (`Clock/Start/Stop` TX).

S-1 supports MIDI over USB and external MIDI, but the published implementation chart transmits and recognizes Clock, Start, and Stop while Continue and Song Position are unsupported. Use TRS MIDI or a USB host bridge; do not claim position-preserving Continue.

Official references:

- https://static.roland.com/manuals/s-1_manual_v102/eng/87294690.html
- https://support.roland.com/hc/en-us/articles/32862076336283-S-1-I-can-t-start-stop-the-S-1-sequencer-with-an-external-MIDI-foot-switch

## Connection rule

Before adding a candidate, answer these separately:

1. Does the target recognize standard MIDI Note On / Note Off?
2. Does it recognize Clock, Start, Stop, Continue, or SPP?
3. Which physical connection carries those messages?
4. Which side is the USB host?
5. Is a bridge required?
6. Has that exact topology been tested with a recorded firmware SHA?

A positive answer to question 1 does not imply a positive answer to questions 3–6.

## Profile model required before broad compatibility claims

The runtime and documentation must distinguish at least:

```text
SEQTRAK_NATIVE_11
GM_16
GENERIC_16
REAPER_DAW
FM1_DIN
ROLAND_S1
ROLAND_P6
CIRCUIT_TRACKS
```

- `SEQTRAK_NATIVE_11` owns Yamaha's fixed CH1–11 track layout and target-specific CC/studio capabilities.
- `GM_16` uses the General MIDI channel/note conventions, including GM percussion behavior.
- `GENERIC_16` preserves ordinary 16-channel MIDI without silently assuming either Yamaha or GM semantics.
- `REAPER_DAW` targets direct-USB DAW routing (CH1 GM drum notes, CH2/CH4/CH3 melodic/DX) with standard CCs and transport TX.
- `FM1_DIN` targets DIN/TRS synth routing via M5Stack Unit MIDI (CH1–CH3 melodic/DX, drums off) with standard CCs.
- `ROLAND_S1` targets TRS/bridge S-1 synth routing (CH3 default, drums off, standard CCs + GENRE presets, Clock/Start/Stop TX).
- `ROLAND_P6` targets TRS/bridge P-6 granular/pad routing (CH4 granular, CH11 pads 48..55, Clock/Start/Stop TX).
- `CIRCUIT_TRACKS` targets DIN/bridge Circuit Tracks routing (CH1 Synth 1, CH2 Synth 2, CH3 MIDI 1, CH10 drums 60/62/64/65).

The current `Custom` profile must not be treated as an undocumented substitute for a stable `GENERIC_16` contract. Migration and naming should be handled in a focused compatibility PR with backward-compatible settings defaults.

## Extension boundary: `ExternalDeviceStudio` / `ExternalDeviceSysEx`

- `ExternalDeviceStudio` (`src/ui/external_device_studio.h`) is the profile-agnostic, zero-static-DRAM UI facade over deep device studio views (Hub, Melody, Drums). Callers such as `SynthMidiPage` query `ExternalDeviceStudio::offered()` rather than gating on a specific device enum, driven by `MidiDeviceCapabilities::hasDeepStudio` (currently `true` only for `SeqtrakNative`).
- `ExternalDeviceSysEx` separates vendor-specific SysEx bulk/parameter protocols from standard MIDI note, CC, transport, and `supportsStandardSoundPresets` paths so adding another hardware target's SysEx editor does not leak vendor assumptions into `UsbMidiOutput` or standard UI pages.

## Community Protocol References (Unverified)

These third-party repositories document MIDI channels, CC maps, transport quirks, or SysEx layouts for candidate targets. None of them promote any target to `TESTED`; each claim remains unverified until a physical Cardputer ADV acceptance pass is recorded.

| Repository | Target / Domain | Profile / Status | Useful Scope & Caveats |
| --- | --- | --- | --- |
| `joakimeriksson/fm1-emu` | M-VAVE FM-1 | `Fm1` (`BRIDGE REQUIRED` — DIN/TRS) | Emulator & MIDI-learn notes: stock firmware defaults to CH2, whereas alternative firmwares (e.g. Felucca) use CH1–4 (aligns with GroovePuter `Fm1` CH1–CH3 melodic defaults; verify target firmware). |
| `zvenson/dinghy` | M-VAVE FM-1 (custom FW) | `Fm1` (`BRIDGE REQUIRED` — DIN/TRS) | Clean custom FM-1 firmware plumbing (USB-MIDI, settings, controls) useful as a multi-channel/CC layout reference. |
| `bcrowe306/MPC-One-Control-Mode-MIDI-Protocol` | Akai MPC standalone | Future MPC profile (`LIKELY`) | Reverse-engineered Control Mode MIDI/SysEx layout beyond basic USB note input. |
| `LANEW1995/RolandP6-Granular-Midi-controller-webpage` | Roland AIRA Compact P-6 | `RolandP6` (`BRIDGE REQUIRED`) | Web-MIDI CC mapping reference for P-6 granular/envelope parameters. |
| `denzlobin/S1Utility` | Roland AIRA Compact S-1 | `RolandS1` (`BRIDGE REQUIRED`) | Desktop MIDI CC & patch utility reference for S-1 synth parameters. |
| `h1romas4/sh4d-chain` | Roland SH-4d | Future SH-4d profile (`BRIDGE REQUIRED`) | MIDI clock + Bank Select (CC0/CC32) + Program Change pattern chaining behavior. |
| `HolikStudios/circuit-tracks-midi-bridge` | Novation Circuit Tracks | `CircuitTracks` (`BRIDGE REQUIRED`) | Synth/drum track channel & CC bridge mapping reference. |
| `douglas-carmichael/mc-programmer` | Roland MC-707 / MC-101 | Future MC-707 profile (`BRIDGE REQUIRED`) | Python/Swift ZEN-Core SysEx clip/scene/tone reference if `ExternalDeviceSysEx` is extended later. |
| `james-westwood/synclock` | Clock / 24 PPQN sync | Transport reference | USB-MIDI 24 PPQN clock pacing and timing reference. |

## Public README rule

The README may list:

- `TESTED` devices with exact acceptance links;
- `LIKELY` candidates only with a conspicuous not-tested label;
- `BRIDGE REQUIRED` devices with the required connection topology;
- no unsupported direct-USB inference from class compliance alone.

Whenever runtime MIDI behavior changes, the compatibility claims remain tied to their recorded SHA until the acceptance matrix is rerun.
