# 0.9.7-R2 — MIDI Device Capability Model

## Purpose

Extend the existing `MidiDeviceProfile` owner without creating a second profile framework. R2 separates **Generic MIDI** from **General MIDI**, adds a small capability descriptor, and keeps runtime routing/UI/persistence selection out of scope.

Base stack:

```text
dev_0.9.4 @ d3db4e48ebc08862bdaf9f62532414f009839192
  -> 0.9.7-R1 @ 246ff995f962d285fe7d986e16c63607054931b5
  -> 0.9.7-R2
```

## Existing ownership retained

`MidiDeviceProfile` remains the profile identity owner. Existing persisted values stay stable:

```text
0 = SeqtrakNative
1 = GeneralMidi
2 = Custom
3 = GenericMidi   // new in R2
4 = Reaper        // REAPER DAW (Direct USB, GM-note drums on CH1)
5 = Fm1           // FM-1 DIN (DIN/TRS, drums disabled)
```

R2 does not add a second device/profile enum and does not move routing ownership out of `MidiOutputSettings`.

## Capability model

`MidiDeviceCapabilities` describes only device/profile facts:

- drum mapping kind;
- transport capabilities;
- whether synth channel defaults are device-fixed defaults;
- whether the profile has vendor-specific controls.

It does **not** own:

- output enable/disable intent;
- current live target;
- Pattern/Phrase/Song content;
- drum INTERNAL/SAMPLE/BOTH/MIDI ownership;
- active notes or queued MIDI events;
- SMF per-track route state;
- master/follower user choice.

### Built-in profiles

| Profile | Drum mapping | Fixed synth defaults | Vendor controls | Standard sound presets | Deep studio | Topology / Wire | Transport policy |
|---|---|---:|---:|---:|---:|---|---|
| `SeqtrakNative` | SEQTRAK native (CH1–7, note 60) | yes | yes | yes | yes | `DirectUsb` / `Usb` | existing hardware-validated conservative set |
| `GeneralMidi` | GM percussion CH10 | yes | no | yes | no | `BridgeRequired` / `UsbAndDin` | historical behavior preserved in R2 |
| `GenericMidi` | none | no | no | no | no | `BridgeRequired` / `UsbAndDin` | Clock/Start/Stop TX only; no Continue/SPP/RX claims |
| `Custom` | user-defined | no | no | no | no | `BridgeRequired` / `UsbAndDin` | existing conservative custom policy |
| `Reaper` | GM percussion CH1 (notes 36,38,42,46,43,47,37,39) | yes | no | yes | no | `DirectUsb` / `Usb` | Clock/Start/Stop/Continue/SPP TX (`ContinueFromPosition`) |
| `Fm1` | none (disabled) | yes | no | yes | no | `DinTrs` / `Din` | Clock/Start/Stop TX only (`RestartFromBeginning`) |
| `RolandS1` | none (disabled) | yes | no | yes | no | `DinTrs` / `Din` | Clock/Start/Stop TX only (`RestartFromBeginning`) |
| `RolandP6` | device-specific CH11 pads (`48..55`) | yes | no | no | no | `DinTrs` / `Din` | Clock/Start/Stop TX only (`RestartFromBeginning`) |
| `CircuitTracks` | device-specific CH10 (`60,62,64,65`) | yes | no | no | no | `DinTrs` / `Din` | Clock/Start/Stop TX only (`RestartFromBeginning`) |

`GenericMidi` and `Fm1` deliberately disable all default drum routes. A generic or synth-only endpoint must not silently receive GM percussion notes.

## Unified flash registry (`DeviceProfileDescriptor`)

`src/midi/midi_device_profile_descriptor.h` defines the single `constexpr` flash registry `kDeviceProfileDescriptors` (0 B static DRAM) indexed by `MidiDeviceProfile`:

- Identity and labels: `id`, `name`, `shortName`, `externalClockLabel`, `selectable` (`kSelectableMidiDeviceProfiles` exposes `SeqtrakNative`, `GeneralMidi`, `GenericMidi`, `Reaper`, `Fm1`, `RolandS1`, `RolandP6`, `CircuitTracks`; `Custom` has `selectable = false`).
- Default routes: `synthAChannel`, `synthBChannel`, `dxChannel` (0-based), and `drumRoutes` (`std::array<DrumMidiRoute, kMidiDrumVoiceCount>`).
  - `Reaper` (`4`): Synth A CH2 (`1`), Synth B CH4 (`3`), DX CH3 (`2`), GM percussion notes on CH1 (`0`).
  - `Fm1` (`5`): Synth A CH1 (`0`), Synth B CH2 (`1`), DX CH3 (`2`), drums disabled.
  - `RolandS1` (`6`): Synth A CH3 (`2`), Synth B CH4 (`3`), DX CH3 (`2`), drums disabled.
  - `RolandP6` (`7`): Synth A CH4 (`3`, granular), Synth B CH3 (`2`), DX CH4 (`3`), CH11 (`10`) sample pads `48..55`.
  - `CircuitTracks` (`8`): Synth A CH1 (`0`), Synth B CH2 (`1`), DX CH3 (`2`), CH10 (`9`) notes `60, 62, 64, 65`.
- Capability and topology flags projected into `MidiDeviceCapabilities` (`src/midi/midi_device_capabilities.h`):
  - `fixedSynthChannelDefaults`: profile locks its synth channel defaults.
  - `vendorSpecificControls`: enables vendor-only CCs (e.g. EQ HI/LO CC20/CC21 via `controllerOfferedForProfile()` in `src/midi/cutoff_sweep.h`) and SEQTRAK CC26 receiver-mode control.
  - `supportsStandardSoundPresets`: `true` for `SeqtrakNative`, `GeneralMidi`, `Reaper`, `Fm1`, and `RolandS1`; `false` for `GenericMidi`, `Custom`, `RolandP6`, and `CircuitTracks`. Gates GENRE standard sound preset sending (`GenrePage::startSoundSend()` and `GenreUi::applyEnterHint()`).
  - `hasDeepStudio`: `true` only for `SeqtrakNative`; gates device-specific studio views (`ExternalDeviceStudio`).
  - `topology` (`MidiPhysicalTopology`: `DirectUsb`, `DinTrs`, `BridgeRequired`) and `recommendedWire` (`MidiRecommendedWire`: `Usb`, `Din`, `UsbAndDin`).

## Persistence compatibility boundary

`MidiSettingsCodec` remains schema v2 with the same payload/record size. R2 only extends the semantic range of the existing one-byte profile field.

No Cardputer runtime selection path can choose `GenericMidi` in R2, so existing saved settings are unchanged in normal firmware operation. Production 0.9.7 must still make an explicit persistence/downgrade decision before exposing Generic MIDI in UI; older firmware does not know profile value `3`.

## Hardware list

- No hardware is required for the R2 host contract.
- Cardputer ADV and SEQTRAK are not needed to validate this checkpoint.

## Wiring

None. R2 changes no GPIO, USB wiring, I2C, I2S, SD, audio, or MIDI physical connection.

## Build / test

From repository root:

```bash
bash tests/run_midi_device_capabilities_0_9_7_tests.sh
```

The runner also executes the R1 contract before compiling the R2 executable test.

## Expected behavior

- R1 contract remains green.
- `GenericMidi` is distinct from `GeneralMidi`.
- GM CH10 percussion defaults remain unchanged for `GeneralMidi`.
- `GenericMidi` has no default drum routes.
- SEQTRAK capabilities remain unchanged.
- Applying Generic MIDI preserves user-owned enable flags, live target, clock-source choice, and external-follow choice.
- Cardputer session still has no Generic profile-selection path.

## Troubleshooting

If the R2 source regression fails because `GenericMidi` appears in `cardputer_midi_settings_session.cpp`, runtime-selection work has leaked into the capability checkpoint and must be moved to R3.

If old `GeneralMidi` tests fail, R2 has accidentally changed legacy profile behavior; restore it and keep semantic migration separate.

If Generic MIDI enables drum routes, the implementation is again conflating Generic MIDI with General MIDI.

## Acceptance checklist

- [ ] Existing enum IDs `0/1/2` unchanged; `GenericMidi == 3`.
- [ ] Schema-v2 shape unchanged.
- [ ] SEQTRAK native mapping/capabilities unchanged.
- [ ] General MIDI percussion mapping unchanged.
- [ ] Generic MIDI exposes no fixed drum mapping.
- [ ] Generic MIDI does not claim Continue/SPP/RX support.
- [ ] User-owned routing/transport intent survives profile application.
- [ ] No Cardputer runtime/UI selection introduced.
- [ ] No USB-MIDI/audio/realtime path changed.
- [ ] R1 + R2 dedicated host tests pass.

## Next

R3 may add one bounded runtime profile owner/apply path. R4 owns persistence exposure/migration policy. UI and SEQTRAK hardware acceptance come only after those ownership boundaries are fixed.
