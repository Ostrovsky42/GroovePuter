# CLEAN / CYBER: colour refinement of the 0.9.58 redesign

Base: `67566a7e` plus the uncommitted redesign in this worktree. Keep the redesign's layout,
keys and behaviour. This pass returns the voice colours of the previous firmware and fixes details.
Design decisions below are final; implement them, do not redesign.

## Problem

`src/ui/arrangement_style.h` holds its own hex values and bypasses `themePalette()`. Result:
- CYBER lost voice identity (A cyan, B magenta, drums yellow) and the orange rules.
- One cyan now means voice A, playhead, active tab and hint. Pink cursor is close to voice B magenta.
- CLEAN uses cold blue greys instead of its warm greys, and orange marks the cursor, although
  `docs/design/CLEAN_THEME_SPEC.md` reserves orange for live state and an inverted block for focus.

## Colour roles

Add `voiceA, voiceB, drums, live, chip, chipText, cellOff, cellBeat` to `ArrangementStyle`, plus
`IGfxColor track(int i) const` (0 = A, 1 = B, otherwise drums). `ink` stays the neutral UI accent.
Take values from `themePalette()` / `RetroTheme` wherever a token exists.

| Role | CYBER | CLEAN |
|---|---|---|
| background | BG_DEEP_BLACK | 000000 |
| text / secondary | TEXT_PRIMARY / TEXT_SECONDARY | E7E3DE / 9C9A94 |
| rule | GRID_BRIGHT 3A5065 | 393734 |
| divider (header and footer line) | NEON_ORANGE | 6B6963 |
| cursor (focus only) | TEXT_PRIMARY, inverted block | E7E3DE, inverted block |
| ink | NEON_CYAN | E7E3DE |
| live (playhead, sounding, recording) | NEON_GREEN | FF7931 |
| warning | NEON_YELLOW | FF7931 |
| voiceA / voiceB / drums | NEON_CYAN / NEON_MAGENTA / NEON_YELLOW | all E7E3DE |
| chip / chipText (active, not focused) | NEON_CYAN / background | 393734 / E7E3DE |
| cellOff / cellBeat (empty steps) | 16232F / 22323F | 1C1B19 / 2A2825 |

The only bright white filled block on a screen is the cursor. An active tab, bank or slot is a chip.
Where a chip belongs to a synth voice in CYBER, fill it with that voice colour.

## Changes

1. **Shared**: replace the local `cyber ? 0x.. : 0x..` pairs in `drum_grid_view.h`, `track_row.h`,
   `pattern_edit_page_legacy.h`, `tb303_params_page.cpp`, `song_page.cpp`, `song_page_form.inc`,
   `song_page_join.inc`, `genre_page_take.inc` with roles. Range tints (loop, form focus) may stay
   local, but neutral dark in CLEAN (warm, not blue) and derived from the cyan family in CYBER.
   Remove the stray blue `0xFF8A3D`/`0x33C8FF`/`0xFF4FCB` style literals on SYNTH, SEQTRAK and rolls:
   use `voiceA/voiceB`, and `live` for a playhead.
2. **Header**: `///` = voiceA, voiceB, drums in CYBER; three `live` strokes in CLEAN. PLAY/REC state
   word in `live`, the rest `text`. DRUMS, SEQTRAK MELODY and SEQTRAK DRUMS use the same header
   geometry (`///`, title, rule colour) as the other pages; keep their address and lock state.
3. **OVERVIEW**: hits by track colour; the activity square by track colour; playhead `live`.
4. **DRUMS**: every hit uses `drums` scaled by velocity. No separate cyan/white/grey row groups:
   grey read as "muted". Accent mark and timing ticks must be distinguishable from the yellow hit
   (use `text` for ticks and `warning` = orange NEON_ORANGE for settings on this grid). Playhead `live`.
5. **SYNTH**: note text in the voice colour (B is magenta); accent `+` and slide mark NEON_ORANGE in
   CYBER, `live` in CLEAN; playing cell marked with `live`.
6. **SONG**: values and headers by column: A, B, drums; the inactive pane stays dim. Playing row `live`.
   `--` in `rule`. JOIN, FORM, MATERIAL, TAKE, JAM lanes use the same three colours.
7. **PERFORM**: held keys use the target voice colour in CYBER, `live` in CLEAN. White keys use
   `secondary`, no blue grey in CLEAN.
8. **HUD strip** (`ui_common.cpp`): the trace runs through the mute digits. Clip it so it never enters
   the digits' columns (x >= 138); with no room between route and digits, do not draw it.
   Put a visible gap between owner and output (`SONGBOTH` -> `SONG BOTH`). Digits: 1 voiceA, 2 voiceB,
   3-0 drums; muted = `rule`-dim with a strike line, not a hue alone. The feel pulse uses
   chip/chipText (CLEAN shows a blue block today).
9. **Popups and Rhythm Browser**: border `divider`, title `text`, focused row = `cursor` block, preview
   hits `drums`. The browser must show the standard header, not the old `DRM 1A1 ...` line.
   Focus is a full-width inverted row, not only coloured text. Replace the duplicate key hints:
   a hint shown in the footer must not repeat in the body.
10. **Launcher, HELP, PROJECT, TEMPO**: same cursor and divider roles; no COLOR_ACCENT/COLOR_INFO
    blue left on any screen in CLEAN.

## Limits

- No key, behaviour, audio, MIDI or storage change. No allocation, no new static buffers.
- CLEAN shows no hue other than FF7931. Focus, live and mute stay readable in greyscale.
- Do not run git commit, checkout, stash, reset or clean. The tree holds uncommitted work.
- Do not flash a device. Do not touch AMBER branches beyond what compiles.

## Acceptance

- Host tests: theme, chrome, content bounds, drum grid, roll pixels, song and SEQTRAK UI suites.
  Update a colour assertion only when this table changes that colour; list every such edit.
- New host test: CLEAN roles have no hue but FF7931 (max-min channel spread <= 10 otherwise);
  CYBER cursor, live and three tracks are pairwise distinct in RGB565.
- `platform_sdl` builds. Capture raw 240x135 frames for each page in both themes into
  `build/theme-refinement/{clean,cyber}/` (OVERVIEW, DRUMS, step popup, Rhythms, SYNTH A, SYNTH B,
  KNOBS, roll, note list, SONG, JOIN, FORM, GENERATE, TAKE, JAM, MATERIAL, PERFORM, HUB MIDI, GRAB,
  PROJECT, launcher, TEMPO, HELP, SEQTRAK melody and drums), playing and stopped where it matters.
- `docs/design/CLEAN_THEME_SPEC.md` status and palette updated to the shipped values.
- Leave `docs/screenshots` untouched until the owner approves the frames.
