# Genre-lab: GRAPH harmony in every genre

Date: 2026-12-09. Branch `agent/20261209-genre-lab-graph-coverage` from main `af7ad2f3`.
Status: host-verified. Not listened to or flashed on the Cardputer.

## Problem

`HARMONY = GRAPH` sounded better on the device than the genre progression source.
Nine of the 16 generative modes showed `LEGACY / N/A` because
`mapBaseMode()` (`src/generation/harmony/genre_harmonic_policy.cpp`) gave them no
harmonic style: Darksynth, Rave, Reggae, TripHop, Broken, Chip, House, Techno and
FunkSoul. Three variants had no style either: Psytrance (4), Chicago Jack (6) and
LoFi House (14).

## What a harmonic style is

`HarmonicStyleId` selects one immutable `GenreHarmonicPolicy` row in
`generated/genre_harmonic_policy_data.h`, generated from
`tools/harmony/genre_policy_source.json`. A row holds:

- quality and scale tiers (masks);
- nine prior weights;
- section budgets: changes, outside notes, modulations, colour, portals.

The candidate graph and the corpus prior are shared by all styles. The harmonic
rhythm comes from the genre profile. A style therefore cannot hold a chord
dictionary or a fixed progression. Adding a style means a new enum value, a new
codec byte value and changes to the generator and the evidence package. Mapping a
mode to an existing style needs none of these. That is why every genre was mapped
(option a), and no new style was added.

## Mapping (approved)

| mode | style | reason |
|---|---|---|
| 2 Darksynth | EBM | minor, chromatic, modal, no ninths |
| 4 Rave | Jungle | hardcore → jungle lineage; static minor stabs |
| 5 Reggae | Dub Techno | same style as its variants 5/10/11; offbeat is rhythm, not harmony |
| 6 Trip-Hop | Chillout | downtempo sibling: minor, sus colour |
| 7 Broken | UK Garage | same style as its variants 1/8/9 |
| 8 Chip | Synthwave | diatonic 80s pop |
| 9 House | Deep House | m7/m9 stab vamps |
| 10 Techno | Dub Techno | one or two chords, modal |
| 12 Funk/Soul | Salsa | most functional row; dominant sevenths allowed |
| recipe 4 Psytrance | Acid | static phrygian drone |
| recipe 6 Chicago Jack | Acid | acid house sibling |
| recipe 14 LoFi House | Deep House | |

Existing mappings, style rows, style IDs, the generated header and its sha256 are
unchanged. The `host_profile_only` flag was left as it is: EBM, Jungle, Chillout,
Deep House and Salsa are still flagged host-only. Only `tests/tools/hgs_trace.cpp`
reads that flag.
The HGS traces therefore still label these five styles `HOST_PROFILE_ONLY`.
Relabelling them changes the generated header and its sha, so it is a separate step.

Genre-lab Corpus recipes 22–37 already resolve through `mapBaseMode(own mode)`.
Recipes 22, 23, 24, 28, 30–33 and 35 therefore gained GRAPH with their BASE. Outside
its own mode, a Corpus recipe is still `Unsupported`. The tests now use this as the
unsupported example.

## Compatibility

- The project file stores only `hsm` (0/1) and `hma` (AUTO). The style is computed
  when material is generated, so the format is unchanged.
- The Song harmonic state stores the style byte. Every style used here already
  existed (IDs 0..16), so older firmware can read these files.
- A behaviour change: a project saved with `AUTO` in one of the nine genres used to
  resolve to Legacy. On its next `G` it now gets GRAPH. Material that already exists
  is not changed.
- Default `GENRE` (Legacy) generation is byte-identical to `af7ad2f3` (see below).

## Evidence (host)

### Legacy unchanged

`af7ad2f3` was built from `git archive`. `tools/gen_probe/genrefeatures.cpp` was
built on both trees. The `compare_takes_between_builds.sh` recipe list was widened
to every recipe 0..37: Corpus 29–37 are released on main now, so the script checks
them as old recipes (committed with this change):

- 16 modes × MATERIAL and GENRE paths × 8 takes;
- result: `PASS: 32 mode/path sets byte-identical`.

### GRAPH coverage

New test: `tests/test_genre_lab_graph_coverage.cpp`, run by
`tests/run_genre_lab_graph_coverage_tests.sh` and added to `run_host_tests.sh`.

- Cases: 35 (mode, recipe) cases × scales MIN..LOC × 4 project seeds.
- Path: real MATERIAL G (`GeneratedPhraseSong::generate`, 4 bars, P3) with
  `harmonicStrategy = 1`.
- Checks:
  - the stored Song harmonic state has the expected style;
  - no `GraphSourceFailure`;
  - every scale the policy forbids reads `UnsupportedScale`.

Result: 836 phrases, 0 failures, 144 N/A. The N/A cases are LYD and LOC for the
tier-1 styles: Acid, Electro, EBM, Jungle, Dub Techno, DnB and Salsa.

Chord changes per 4-bar TAKE, averaged over 4 seeds × allowed scales. BASE and
Corpus give the same values:

| mode | style | events/phrase | changes/phrase | N/A scales |
|---|---|---|---|---|
| Darksynth | EBM | 7.2 (Corpus 6.4) | 1.15 | LYD, LOC |
| Rave | Jungle | 4.0 | 0.25 | LYD, LOC |
| Psytrance (Rave 4) | Acid | 4.0 | 0.20 | LYD, LOC |
| Dub/Reggae | Dub Techno | 4.8 | 0.20 | LYD, LOC |
| Trip-Hop | Chillout | 7.6 | 2.21 | none |
| Breaks | UK Garage | 6.7 | 3.14 | none |
| Chip | Synthwave | 6.6 | 2.39 | none |
| House | Deep House | 7.6 (Corpus 7.0) | 2.39 | none |
| Techno | Dub Techno | 4.0 | 0.20 | LYD, LOC |
| Funk/Soul | Salsa | 8.0 | 3.45 | LYD, LOC |
| Chicago Jack (Acid 6) | Acid | 4.0 | 0.20 | LYD, LOC |
| LoFi House (Lo-Fi 14) | Deep House | 7.4 | 2.36 | none |

Reference values for the genres that already had GRAPH:

| genre | changes/phrase |
|---|---|
| Acid | 0.20 |
| Synthwave | 2.32 |
| Electro | 2.25 |
| Hip-Hop | 2.29 |
| UK Garage | 3.29 |
| Drum&Bass | 0.10 |
| Lo-Fi | 2.25 |

The static styles (Rave, Reggae, Techno, Psytrance, Chicago Jack) mostly hold one
chord per TAKE.

### Listening takes

`genrefeatures --emit-takes-jsonl ... --graph` (new flag, off by default) was run
with 8 takes for each of the nine modes, plus the same takes without `--graph`:

- every GRAPH set differs from its Legacy set;
- 8 of 8 takes are distinct in each mode.

The JSONL files and any renders stay outside the repository.

## Not verified

- Listening and hardware: nothing has been heard or flashed. Whether EBM suits
  Darksynth, Jungle suits Rave, or Salsa suits Funk/Soul is still a hypothesis for
  the owner's ears.
- Time to build a route on the ESP32-S3. All styles used are tier ≤ 2, the same
  tiers as the genres that already had GRAPH, but nothing was measured.
- Riff-oriented idioms (TechnoBase for Darksynth, RaveBase for Rave) are checked
  only for a successful commit and a stored state, not for musical fit.
- Song cycle (DEVELOP/BREAK) with GRAPH on the new genres was not run. Coverage
  uses the MATERIAL TAKE path only.

## Test runs (host)

- `tests/run_hgs_tests.sh`: PASS.
- `tests/run_host_tests.sh` (full, includes the new GRAPH coverage gate): rc=0.
- Also run separately: `run_performance_boundary_ui_tests.sh` PASS, `run_0_9_14_p0_cycle_tests.sh`
  PASS, `run_0_9_9_phrase_p1r_tests.sh` P1R gates OK.
- Pre-existing failure, not part of this change: `tests/run_0_9_9_m1_p1_tests.sh` aborts at
  `test_0_9_9_m1_p1_multibar_phrase.cpp:80` (`melodicRhythmId == SparseCall`). It fails
  identically on `af7ad2f3`. It is not in `run_host_tests.sh`.

## Default AUTO, LEGACY name

Owner decision, stage 3:

1. The first item of the HARMONY list is now called `LEGACY` (was `GENRE`). The list
   reads `LEGACY / AUTO / GRAPH`.
2. New projects start on `AUTO`.

### Name

The strategy name appears on screen in exactly two places, both in
`src/ui/pages/genre_page.cpp`:

- the `HARMONY SELECT` labels;
- the `H:` suffix of the `KEY` row.

Both now say `LEGACY`. No `LEGACY / N/A:...` string exists in the code. When GRAPH is
unavailable it is left out of the list (test: `!gfx.has("GRAPH")`). MANUAL.md described
an `N/A` row that the code never drew; the paragraph now describes the real UI.

Other `GENRE` strings (page title, `GENRE` value row, `GENRE/OVERRIDE` link state) are
unchanged.

### Default

`GenreSettings::harmonicAuto` stays `false`. It is the decode default: `clearSceneData()`
resets the scene to it before every load.

The new helper `applyNewSceneHarmony()` (scenes.h) sets AUTO on the paths that create a
scene, next to `applyNewSceneMix()`:

- `SceneManager::loadDefaultScene()`: first boot without a project, `PROJECT RESET`, and
  a failed load;
- `SceneManager::wipeToZero()`: `createNewSceneWithName`, i.e. a new project.

### Old projects

Both writers (ArduinoJson and streaming) always write `"hsm"` (0/1), but write `"hma"`
only when it is true. So "no `hma` key" means one of two things: the project was saved
as LEGACY/GRAPH by any build, or it was saved before AUTO existed. The two cases cannot
be told apart.

Loading a missing key as AUTO would silently switch every saved LEGACY project to AUTO,
and its next `G` would become GRAPH. Instead, both loaders keep a missing key as
`false`:

- DOM: `is<bool>() && as<bool>()`;
- streaming: the `clearSceneData` default, which is still `false`.

What each kind of saved project gets:

| saved file | opens as |
|---|---|
| `"hma":true` | AUTO |
| `"hsm":1`, no `hma` | GRAPH |
| `"hsm":0`, no `hma` | LEGACY |
| older file without either key | LEGACY |

The writers are unchanged, so saved-file bytes are unchanged, and no saved-project
reference had to change.

### Goldens

No golden or reference file was changed.

- Host tests that construct `MiniAcid` without storage never run a new-project path, so
  they stay LEGACY.
- `gen_probe genrefeatures --emit-takes-jsonl` now pins `harmonicAuto = false` and
  `harmonicStrategy = --graph ? 1 : 0` explicitly. With storage, its fresh project would
  otherwise take the new-project AUTO.
- `tools/gen_probe/compare_takes_between_builds.sh` against `af7ad2f3`, all recipes
  0..37: `PASS: 32 mode/path sets byte-identical`.
- The other gen_probe tools (genprobe, matprobe, takerender, ...) now generate under the
  device's new-project AUTO when they create a project through storage. They are
  analysis tools, not comparison gates. Not pinned.

### Tests

`tests/test_performance_boundary_ui.cpp` checks:

- the `KEY` row shows `H:LEGACY` (and no `H:GENRE`);
- the list shows `LEGACY`, `AUTO` and `GRAPH`;
- a file without `hma` loads as LEGACY in both loaders;
- an explicit LEGACY project is written without `hma` with `hsm:0` and reloads as LEGACY;
- `wipeToZero()` and `loadDefaultScene()` give AUTO even after a LEGACY project;
- the page then shows `H:AUTO`.

### Not verified

- On the device: the first boot shows `H:AUTO`, and `LEGACY` fits the `KEY` row next to
  the longest scale name (`C# PMAJ  H:LEGACY`).
- A new project inherits genre, mode and recipe from the previous one (unchanged
  behaviour). Only the HARMONY preference is reset to AUTO.

### Test runs (stage 3)

`run_host_tests.sh` rc=0, `run_hgs_tests.sh` PASS, `run_performance_boundary_ui_tests.sh`
PASS, compare_takes against `af7ad2f3` byte-identical (above).

### Review fix: the GENRE page follows the scene's HARMONY

The review of `044169b5` found a stale pending HARMONY choice on the GENRE page.
`pendingHarmonyStrategy_` was set only by `updateFromEngine()`, which runs from the
constructor and after undo. A live page therefore kept showing (and on `G` wrote back)
the previous project's strategy after:

- `PROJECT RESET` (`loadDefaultScene` + `reset`, page alive);
- a new project;
- loading another project while the page stayed in memory.

Fix in `genre_page.cpp`, `syncHarmonyFromScene(force)`:

- `onEnter()` re-reads HARMONY from the scene (new override; the page had none).
- `draw()` and `handleEvent()` compare the scene's HARMONY with the value seen at the
  last sync. If it changed and is not what this page would apply for its pending choice,
  the change came from outside, and the pending choice follows the scene.
- The page's own APPLY/G, a QUANTIZED commit at the next bar, and the explicit-GRAPH
  fallback to 0 do not count as outside changes. An unapplied HARMONY choice stays while
  the scene keeps its value.

GENRE, RECIPE and RHYTHM are not re-read. They stay pending across pages on purpose:
`onExit` says "NOT APPLIED: STILL ...", and the choice stays until APPLY. Re-reading
them on enter would break that, so they behave as before. The same staleness after a
project change still applies to them.

The `"GENRE ON NEXT PHRASE"` toast is now `"LEGACY ON NEXT PHRASE"`. No other on-screen
string names the strategy GENRE.

Tests (`test_performance_boundary_ui.cpp`):

- the HARMONY popup items are checked exactly: the strings between the popup title and
  its footer must be `LEGACY, AUTO, GRAPH`, with no `GENRE`;
- live page in LEGACY, then `loadDefaultScene()` + `reset()`: the page shows `H:AUTO`,
  and `G` keeps `harmonicAuto` and writes `"hma":true`;
- live page, then `wipeToZero()`: the page shows `H:AUTO`, and `G` keeps AUTO;
- live page in AUTO, then load a LEGACY project: the page shows `H:LEGACY`, and `G`
  writes no `hma`;
- an unapplied AUTO choice survives a redraw; `onEnter()` re-reads the scene.

With the sync disabled, the test fails at the `PROJECT RESET` assertion.
