# CLEAN theme — design spec

Status: implemented, not yet checked on the device. The code is the source of the values:
`src/ui/ui_theme.h` (base palette) and `src/ui/arrangement_style.h` (roles).
`tests/test_theme_roles.cpp` checks the promises below on RGB565 values.
Public name: `CLEAN` (internal enum stays `VisualStyle::MINIMAL`). Cycle: `Alt+\` `CLEAN <-> CYBER`.

## 1. Intent

CLEAN is the instrument-grade theme. CYBER is the expressive one. Both use the same page
structure; CLEAN differs by palette and by how much it lets through.

Reference character: small hardware instruments with one neutral surface, one functional
accent, and information carried by type, position and inversion rather than colour.

Rules:
1. Monochrome first. Text, rules and fills are neutral greys on black.
2. One accent hue, used only for live state: playing, recording-like activity, errors.
3. Contrast is selective. The eye lands on: focus, the playhead, and the value being changed.
   Everything else recedes.
4. Voices and tracks are identified by label and position, never by colour alone.
5. No glow, no gradients, no textures.
6. Depth is crisp, not soft: a one-pixel lit edge above, a one-pixel dark edge below, flat
   fill between. On a 1.14" panel hairline outlines and faint tints merge with black.
   The helpers are in `src/ui/components/relief.h`.

Memory is not the goal of this theme. Clarity and professional finish are.

## 2. Colour roles (both themes)

Pages name a role, never a hex value.

| Role | Use | CLEAN | CYBER |
|---|---|---|---|
| cursor | inverted block, the only bright white fill | white, warm | white |
| live | playhead, PLAY word, held keys | orange `FF7931` | green |
| voiceA / voiceB / drums | who plays | one warm white; label and position identify the voice | cyan / magenta / yellow |
| chip | active tab, bank or slot that is not the cursor | grey `54514B` | cyan, or the colour of the voice |
| frame | line under the header and over the footer | grey | orange |
| mark | accent and timing marks on a hit | orange | orange |
| rule | section lines | `5A5751` | `48647E` |
| cellOff / cellBeat | empty step, empty step on a beat | `2A2824` / `524F49` | `202C40` / `305478` |
| cellFill / tint | filled cell, tinted row | `24221F` / `36332F` | `102A42` / `20445C` |
| band | strip behind the header and the footer | `282622` | `142840` |

CLEAN has one hue, orange. Every other CLEAN colour is a warm grey.

## 3. State grammar (no colour needed to read it)

| State | How it looks | Why this form |
|---|---|---|
| Focus | inverted block (white fill, black text); in lists also a band across the row | strongest shape on screen; survives any backlight level |
| Selected (not focused) | 1 px text-coloured outline around the item | secondary to focus, still legible |
| Playing | accent bar on the edge of the item, a lighter body, the accent playhead line, and PLAY on an accent chip in the header | never the white fill, so it does not compete with focus |
| Filled step / value | raised pad with a 2 px lit top edge | seen from arm's length |
| Empty step | sunken cell, brighter on a beat | the bar can be counted without notes |
| Muted | dim glyph with a short tag (`M`) | visible without relying on colour |
| Error | accent text prefixed `!` | one exception to the monochrome rule |

Focus and playing never share a form: focus is a white block, playing is the accent colour.
This directly answers audit F3 (cursor vs playhead in one colour).

## 4. Identity without hue

Where CYBER uses voice colours, CLEAN uses:
- a letter or index that is always shown next to the voice name (`A`, `B`, `DR`);
- the voice's column/row position, which never changes;
- stroke weight for the active voice (2 px rule under its header).

This keeps the information for the drum grid (8 voices) and the song tracks without
a palette of eight colours.

## 5. Typography and layout

- Labels: secondary, upper case, short. Values: text colour, one size.
- Header row (12 px): page name left, transport and tempo right, always in the same
  positions across pages.
- Footer (14 px): one hint line in secondary; `ALT+H HELP` at the right in secondary.
- Content: a 4 px margin, grid of 8 px cells on pages that need one.
- Rules: 1 px, rule colour, only between major sections. At most three rules per page.

## 6. What changes per page (direction only)

- SYNTH A/B: filled steps are pads in the voice colour with text on top, empty steps are sunken; focus is the inverted cell; playhead is the accent bar on the cell's top edge.
- DRUMS: 8 voice rows with letters; filled = raised hit, empty = sunken cell; the playhead is a 1 px accent column.
- SONG: track columns labelled A/B/DR; the playing row is marked by an accent bar on its left edge; the focused cell is inverted.
- MATERIAL / BANK: slots A–D as labelled boxes; the selected slot is outlined, the filled slot is inverted only when it is also focused.
- KEY / GENRE / FEEL: parameter rows; focus is the inverted row; values right-aligned.

## 7. Checks before locking

- Read every page at 240x135, physical device, with the backlight at the two lowest levels and the highest.
- Focus must be identifiable in under two seconds when transport is stopped (project criterion).
- Playing must be distinct from focus with the colour removed (greyscale photo check).
- The accent must be the only hue on screen during normal use.
- Dark greys must stay visible when the screen falls back to 8-bit colour (low memory).
- Any text below 4.5:1 must be a label the user does not act on.

## 8. Open question for the owner

Keep "CLEAN" as the public word? It is also a value of the MIDI import profile; the two are
unrelated but both appear on PROJECT.
