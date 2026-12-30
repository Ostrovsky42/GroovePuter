# GroovePuter 0.9.65-dev · GENRE

## Goal

A player returning from GEN can tell what G will change, how much material it
targets and which drums are protected. The selected recipe, the profile in the
scene and a change waiting for the next bar are distinguishable at 240 × 135.

## Acceptance

- Preserve the six existing fields, keyboard navigation, popup lists and TAKE
  ALL / BAR editing. Drawing and browsing must leave the musical material alone.
- Show a large genre name, tempo range and position, focused field, pending
  edits, P1–P3 and a musically relevant hint when the current request supports it.
- Keep the G action visible for STEPS, MELODY A/B and TAKE. Distinguish Enter,
  G and the drum protection setting. Keep the grid actions above the transport.
- Verify the main states with host tests, SDL captures and both ADV builds.
  Device readability, physical controls, timing, audio and MIDI remain separate
  hardware checks. No flashing or release publication is part of this change.
