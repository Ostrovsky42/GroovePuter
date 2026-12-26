# Live MIDI on Cardputer ADV · 0.9.75-dev

## First connection

1. Turn the volume down and save a copy of your project before trying the experimental image. Start with TB303 on SYN A.
2. In **PROJECT → MIDI**, highlight **MIDI Input**. Enable input with Left/Right. Press **B** on that row to start the BLE receiver. The radio starts OFF on every boot. WAIT means advertising, ON means a link exists and ERROR means the radio failed to start or stop.
3. On GrooveFM open PERFORMANCE with **HOME + SEL**. Select **HOST** (central), scan and choose **GP75**. Enable **KEY OUT**, select BLE output and CH1. Use a single output for the first test. Avoid sending the same notes over both ports.
4. In **PERFORM → INPUT**, select CH1 on LISTEN CH. Choose SYN A on SEND TO. For a USB keyboard instead, set USB Role to KEYBOARD, save and reboot. BLE can remain the controller input when USB is occupied.
5. On **MIDI IN**, press Enter. Use **P** to select GROOVEFM after connection. If it was already selected for USB, toggle to CUSTOM and back. Factory bindings follow the connected BLE input or default to USB. Learned overrides retain their own source. Move K1 through the displayed Cutoff. BT01 denotes BLE channel 1. Verify the displayed value follows the knob.

GP75 is a single-client BLE MIDI peripheral with input for channel messages. It does not send MIDI back over BLE or follow BLE clock. BLE SysEx and packets larger than 64 bytes are unsupported. The desktop replay tests use generated BLE timestamps. The v1 TSV contains raw MIDI messages from the sender simulator. A physical connection, reconnection, audio headroom and latency still need testing.

## Cardputer ADV memory diagnostics · 0.9.75.2

On **PROJECT → MIDI → MIDI Input**, press **M** to cycle through two memory pages and return to the input row. The figures show free internal RAM and the largest contiguous block in bytes. The first page covers display, I2S, audio, delay buffers and SD. The second covers MIDI and encoder setup, the engine, UI, first draw and the most recent BLE attempt. A dash means the stage has not run.

Press **B** to start BLE. **PRE FREE** means fewer than 20,480 bytes were available before starting NimBLE. **PRE BLOCK** means the largest contiguous block was too small. **POST FREE** means fewer than 8,192 bytes remained after initialization. The error screen holds the failing sample even after cleanup. **WAIT** means GP75 is advertising. **ON** indicates a connection. Neither status proves MIDI delivery. Verify notes and CC pickup separately.

## Controller banks

**Up/Down** selects a row. **Left/Right** stages a destination. **Enter**, then move a knob to teach its port, cable, channel and CC. Confirm a conflict with **Enter**. **X** clears one row and **Esc** cancels or closes. **Tab** selects SYN A/B. **B** cycles banks. CUSTOM uses the active bank. GROOVEFM recognizes the incoming CC across banks. Pick up the current value before the first change.

| Bank | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- |
| SOUND | 74 Cutoff | 71 Resonance | 73 Env amount | 72 Decay |
| GEN | 24 Density | 25 Chaos | 26 Variation | 27 Swing |
| MIX | 20 Synth A | 21 Synth B | 22 Drums | Master, locked |
| FX | Delay mix | Feedback | Drum reverb | Drive |
| PERF | Arp rate | Gate | Strum | Ratchet |
| EUCLID | Hits | Steps | Rotation | Probability |

Numbers are the factory GrooveFM CCs. Teach the other rows with free CCs. On GrooveFM v1, K3 and K4 in SOUND are labelled Attack and Release. TB303 uses the destinations above. WAVEMORPH has no K3 mapping. GEN K1–K3 affect the next generation. Chaos varies eligible ideas while preserving their response pattern. P1 and faithful generation retain the base idea. Swing takes effect at the next bar during playback.

**Master** has no default CC. Select MIX K4, press Enter, move CC23 or another eligible knob and confirm with Enter. Meet the displayed value before moving it. Gain changes are limited to four MIDI units per 20 ms. The startup volume is preserved. Master cannot be automated. Re-authorize it after a restart, reconnection, profile or target change, or scene recall. CC7, CC11 and CC23 alone never authorize it.

## Routing and performance

- On **LISTEN CH**, Enter opens MULTI. Tab switches USB/BLE. Use Up/Down for channel, Left/Right for OFF, A, B, A+B, DRUMS, PERFORM or CC only. P fills the selected port with CH1 A, CH2 B, CH3 PERFORM and CH10 drums. Enter applies and Esc discards. Editing LISTEN CH with Left/Right returns to single routing.
- Route notes to PERFORM and enable the arpeggiator to play chords from an external keyboard. Direct A/B routes bypass it. On SEND TO, Enter toggles PLAY/STEP. Hold **Alt** first and press **Space** for global Panic.
- In Learn, **L** selects 1, 2, 4 or 8 bars. **R** arms four rows and **D** arms the selected row. Start playback or wait for the next bar and move the knobs. Press R or D again to cancel. **V** toggles replay, **U** undoes and **C** then **Enter** clears the take. The four lanes share 256 points. FULL keeps the previous take. Save the scene to keep motion.

## Sounds, effects and Song

- **SYN → MORE → S** opens 16 sound slots. Left/Right selects a slot. S, name, Enter stores the current patch. Enter links the slot to the current material. X detaches it. M cycles FOLLOW (recall the linked sound), LOCK (keep the current sound) and LIVE (keep manually adjusted parameters). C clears live edits.
- In TB303 KNOBS, **L** cycles OFF, FULL and FINGERED. **J/K** changes glide time by 25 ms from 0 to 1000 ms. FINGERED needs overlapping notes.
- **Learn → F** opens eight FX slots independent of sound selection. Choose a slot with the arrows. **S** then **Enter** stores, **N** renames, **C** then select a destination and press **Enter** to copy. **Enter** recalls a slot and ramps the levels. It contains both synth delay mixes and feedback, drum reverb and drive with their applicable bypass states.
- **SONG → Z** shows four lanes of the playback Song in a window of up to eight columns. **A/D** moves the window and **S/W** shrinks or expands it. Use arrows to select a column and Tab to cycle NOW, BEAT, BAR or PHRASE. NOW takes effect on the next sixteenth. PHRASE follows A, then B if A has no phrase, then the row end if neither has one. A running Pattern switches at END. **Enter** queues the launch or selects a start position while stopped. **Esc** cancels the pending request, then closes the view. **Z** closes directly. BUSY or NOT READY leaves the current material in place. Resolve pending edits or load the required page before retrying.

## Reproduce the checks

Run from the source root. The SDL tests require SDL2, SDL2_gfx, a C++17 compiler and Make. They use scratch settings and write captures to `build/live-sdl`.

```bash
bash tests/run_0975_sdl.sh
python3 tests/test_global_help_source_regressions.py
```

The ADV build uses the M5Stack ESP32 3.2.2 core, the existing FS1B prerequisites and NimBLE-Arduino 2.6.0. Point GROOVEPUTER_NIMBLE_PATH at the library directory containing library.properties.

```bash
export GROOVEPUTER_NIMBLE_PATH=/path/to/NimBLE-Arduino
export GROOVEPUTER_BUILD_VERSION=0.9.75-dev
export GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS=-DGROOVEPUTER_TILT=1
export FQBN='m5stack:esp32:m5stack_cardputer:PSRAM=disabled,PartitionScheme=huge_app,USBMode=default,CDCOnBoot=default,UploadMode=cdc'
bash scripts/build_cardputer_dynbuffers.sh --jobs 6
```

The ADV image omits unused USB device drivers for MSC, NCM and in-app DFU to recover static memory. MIDI, CDC, DFU runtime and USB host drivers remain linked. Revisit the stubs in `src/platform/cardputer_usb_unused_classes.cpp` before advertising any of the omitted interfaces.
