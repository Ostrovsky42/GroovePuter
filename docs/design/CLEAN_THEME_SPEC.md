# CLEAN theme design spec

Status: implemented in the 0.9.58 colour refinement. The palette below is used by the firmware UI and SDL simulator.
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
5. No glow, no gradients, no textures, no coloured panels.

Memory is not the goal of this theme. Clarity and professional finish are.

## 2. Palette

| Role | Hex | Use |
|---|---|---|
| Background and focus text | `000000` | Page surface and text in the inverted cursor |
| Text, cursor and track colours | `E7E3DE` | Values, titles, notes and focus blocks |
| Secondary | `9C9A94` | Labels, units, inactive values and help |
| Rule and active chip | `393734` | Grid lines, mute digits and active chip fill |
| Divider | `6B6963` | Header, footer and panel borders |
| Chip text | `E7E3DE` | Active tabs, banks and slots |
| Live and warning | `FF7931` | Playhead, recording, sounding markers and warnings |
| Empty cell | `1C1B19` | Empty steps |
| Empty beat cell | `2A2825` | Empty steps at beat boundaries |

The warm greys and orange are shared across pages. Rules and spacing separate surfaces.

## 3. State grammar (no colour needed to read it)

| State | How it looks | Why this form |
|---|---|---|
| Focus | inverted block (white fill, black text) | strongest shape on screen; survives any backlight level |
| Selected (not focused) | Dark chip with light text for an active tab, bank or slot | secondary to focus, still legible |
| Playing | accent 2 px bar on the top edge of the item, plus the accent playhead line | a marker, not a fill; does not compete with focus |
| Filled step / value | text-coloured glyph | no background needed |
| Empty step | low-contrast cell with brighter beat boundaries | presence of a grid without filling it |
| Muted | dim digit with a strike in the status strip, or an `M` on OVERVIEW | visible without relying on colour |
| Error | accent text prefixed `!` | one exception to the monochrome rule |

Focus and playing never share a form: focus is an inverted block, playing is an accent bar.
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

## 6. Page details

- SYNTH A/B: note cells become text on a plain grid with rule-coloured outlines; focus is the inverted cell; playhead is the accent bar on the cell's top edge.
- DRUMS: 8 voice rows with letters; filled = glyph, empty = dim dot; the playhead is a 1 px accent column.
- SONG: track columns labelled A/B/DR; the playing row is marked by an accent bar on its left edge; the focused cell is inverted.
- MATERIAL / BANK: slots A–D as labelled boxes; the active slot is marked and the focused slot is inverted.
- KEY / GENRE / FEEL: parameter rows; focus is the inverted row; values right-aligned.

## 7. Visual checks

- Read every page at 240x135, physical device, with the backlight at the two lowest levels and the highest.
- Focus must be identifiable in under two seconds when transport is stopped (project criterion).
- Playing must be distinct from focus with the colour removed (greyscale photo check).
- The accent must be the only hue on screen during normal use.
- Any text below 4.5:1 must be a label the user does not act on.
