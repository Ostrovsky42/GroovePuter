# GroovePuter Manual — v0.9.58-dev integration candidate

This manual describes the unpublished **v0.9.58-dev integration candidate**; its SEQTRAK and SONG TAKE features still require hardware acceptance. Read the [v0.9.38 release notes](docs/releases/0_9_38_RELEASE.md) before you update from v0.9.24 or earlier: the data folders on the SD card have moved to `/grooveputer`. **v0.9.16 — Foundation Freeze** is the earlier hardware-accepted foundation.

If this is your first session, do **not** start by reading the whole manual. Use [`docs/user/QUICKSTART.md`](docs/user/QUICKSTART.md) first. Its first-session vocabulary is deliberately small: `Space`, `Fn+M`, `G`, `D`, `Ctrl+Z` and `Alt+H`.

For the exact key-by-key reference use [`src/ui/docs/keys.md`](src/ui/docs/keys.md). For the bounded generated musical-play implementation and its research evidence see [`docs/0.9.14/P0_MUSICAL_PLAY_SPEC.md`](docs/0.9.14/P0_MUSICAL_PLAY_SPEC.md).

## 1. Workflow map

```text
PERFORM:  MIDI KEYBOARD -> MIDI PLAYER
GENERATE: GENRE -> FEEL
HUB:      OVERVIEW -> SYNTH A -> SYNTH B -> DRUMS
SONG:     SONG -> MATERIAL -> MATERIAL BANK
PROJECT:  save/load -> MIDI setup -> Export MIDI
SETTINGS: PROJECT / SETUP
```

The main navigation model is:

- `Fn+M`: workspace launcher;
- `Fn+Tab`: next workflow;
- `[` / `]`: previous / next page inside the current workflow;
- `Fn+[` / `Fn+]`: previous / next workflow;
- `Alt+H`: page-aware on-device help;
- `Alt+V`: GENRE;
- `Alt+P`: MIDI Player;
- `Alt+X`: LiveMix;
- `Alt/Fn+1..0`: `1` SYNTH A, `2` SYNTH B, `3` DRUMS, `4` HUB OVERVIEW, `5` SONG, `6` PERFORM, `7` TEMPO (opens the MIDI sync overlay, as `Alt+Y`), `8` MIDI PLAYER, `9` GENRE, `0` PROJECT; MATERIAL has no digit (`]` from SONG). On MIDI PLAYER, Fn+digits mute tracks, so use Alt+digit to jump;
- `Alt+M`: Song mode;
- `Alt+\`: switch between the `CLEAN` and `CYBER` themes.

`Alt+V` opens GENRE directly. `Fn+M -> GENRE` is the discoverable launcher path to the same page.

### Screens and themes

GroovePuter has two visual themes: **CLEAN** uses light text on black, while
**CYBER** adds color to highlights and controls. Switch between them with
`Alt+\`, or select **Theme** in PROJECT → DEVICE. The diagonal previews below
show CLEAN on the left and CYBER on the right; each full-size link shows the
complete screen in that theme. Captures are from the 0.9.21 development SDL UI.

| Screen | CLEAN / CYBER | Complete screen |
|:---|:---|:---|
| GENRE | ![GENRE in CLEAN and CYBER](docs/screenshots/themes/genre-themes.svg) | [CLEAN](docs/screenshots/themes/genre-clean.png) · [CYBER](docs/screenshots/themes/genre-cyber.png) |
| OVERVIEW | ![OVERVIEW in CLEAN and CYBER](docs/screenshots/themes/overview-themes.svg) | [CLEAN](docs/screenshots/themes/overview-clean.png) · [CYBER](docs/screenshots/themes/overview-cyber.png) |
| SYNTH | ![SYNTH in CLEAN and CYBER](docs/screenshots/themes/synth-themes.svg) | [CLEAN](docs/screenshots/themes/synth-clean.png) · [CYBER](docs/screenshots/themes/synth-cyber.png) |
| DRUMS | ![DRUMS in CLEAN and CYBER](docs/screenshots/themes/drums-themes.svg) | [CLEAN](docs/screenshots/themes/drums-clean.png) · [CYBER](docs/screenshots/themes/drums-cyber.png) |
| SONG | ![SONG in CLEAN and CYBER](docs/screenshots/themes/song-themes.svg) | [CLEAN](docs/screenshots/themes/song-clean.png) · [CYBER](docs/screenshots/themes/song-cyber.png) |
| PERFORM | ![PERFORM in CLEAN and CYBER](docs/screenshots/themes/perform-themes.svg) | [CLEAN](docs/screenshots/themes/perform-clean.png) · [CYBER](docs/screenshots/themes/perform-cyber.png) |
| PROJECT | ![PROJECT in CLEAN and CYBER](docs/screenshots/themes/project-themes.svg) | [CLEAN](docs/screenshots/themes/project-clean.png) · [CYBER](docs/screenshots/themes/project-cyber.png) |

Hard-global Alt shortcuts run before page-local input. That is why a page must not document a local action on a chord already owned globally.

### Compatibility page IDs

The following persisted values remain decode/navigation aliases:

```text
GENERATION -> FEEL
TEXTURE    -> FEEL
Synth A SOUND -> SYNTH A
Synth B SOUND -> SYNTH B
```

There is no active standalone GENERATION, TEXTURE or SOUND workflow page. Synth sound editing lives in each Synth page's local `NOTES -> KNOBS -> MORE` tabs.

## 2. First-session key constitution

```text
Space     PLAY / STOP
Fn+M      choose GENRE / MATERIAL / other workspace
G         generate the thing on screen
D         DEVELOP on MATERIAL
Ctrl+Z    undo the last retained edit
Alt+H     help for this page
```

These are musician-facing rules, not a claim that every key is globally identical.

### `G` — Generate the thing you are looking at

- On GENRE, generate the target shown beside `G`.
- Synth A/B: generate that selected Synth lane when NOTE ENTRY is off;
- DRUMS: generate drums;
- SONG: generate/assign material in the selected Song context;
- MATERIAL: create a TAKE at the displayed destination.

### `D` — contextual, not global

In the First Five Minutes workflow, `D` means **DEVELOP** only on MATERIAL.

Elsewhere it has page-local expert meanings. MATERIAL BANK, for example, uses `D` for derive. Do not infer a global `D = develop` rule from the beginner path.

## 3. GENRE, GEN and FEEL

The ownership rule is:

```text
GENRE != FEEL != GENERATION REQUEST != SOUND
```

### GENRE 1/3

In **0.9.65-dev**, open GENRE with `Alt+V` and read the line beside **G**. It shows what the next press will generate. Use `Tab` to change the target in GEN and `Esc` to return.

| G target | What changes |
|---|---|
| `STEPS 1B` | Replace one bar of drums and both synths. To keep the beat, set DRUMS to KEEP in GEN and check for `KEEP DRUMS` beside G. |
| `MELODY A` or `MELODY B` | Write a phrase to that synth's Melody. Drums and steps stay intact. `SLOT` means the length depends on a saved Melody that has yet to load. |
| `TAKE 4B` | While stopped, preview a four-bar [draft](#genre-take-grid) before choosing what to put in SONG. |

Use `Up/Down` to choose a field and `Left/Right` to change it. `*` marks a genre, recipe, rhythm or harmony choice that differs from the active scene. While editing, `SCENE` identifies the current genre and recipe. A manual rhythm shows `MANUAL`. `P` cycles [STYLE](#p1--p2--p3). On KEY, `Left/Right` changes the project root and `M` changes the scale. Both take effect immediately.

**Enter can replace steps even when G shows MELODY or TAKE.** On RECIPE it opens a list and on KEY it opens the scale list. In a list, `Enter` confirms and `Esc` cancels. On the other GENRE rows and anywhere in GEN, `Enter` runs APPLY and sends a [sound preset](#sound-presets-seqtrak-gm-reaper-fm-1-s-1) when available.

On any GENRE row except KEY, `M` cycles APPLY. `+SOUND` marks an available preset sent when Enter applies this choice. `Profile only` keeps existing steps. `New steps` replaces one bar using the STEPS drum setting. Check the APPLY row for `ALL` (drums and both synths) or `KEEP DR` (synths only). The BPM option also sets the displayed tempo. `G` on STEPS generates even in `Profile only` and follows the BPM option. `G` on MELODY or TAKE leaves tempo alone.

The marker shows project tempo against the selected genre's range. `!` means the tempo falls outside that range. Browsing leaves BPM unchanged. With playback stopped, new steps take effect immediately. During PLAY, `QUEUED` means the new steps will start at the next bar.

Harmony strategy: the `KEY` row ends with `H:LEGACY`, `H:AUTO` or `H:GRAPH`; `H` on `KEY` opens `HARMONY SELECT` with `LEGACY / AUTO / GRAPH`; the choice is applied by `G` or `APPLY`, and leaving GENRE before that drops it with `H:<choice> NOT APPLIED: STILL <current>`. `LEGACY` keeps the genre's own progression source. `GRAPH` builds the harmony for the next generated Take from a graph (below). `AUTO` picks `GRAPH` for each next Take when the current genre and scale support it and `LEGACY` otherwise. If the current genre, scale, or home chord cannot be represented by the bounded materializer, `GRAPH` is not offered in the list. New projects and `PROJECT RESET` start on `AUTO`. A saved project keeps the strategy it was saved with; a project saved before `AUTO` existed opens as `LEGACY`. This setting affects newly generated material. It does not reinterpret notes in a Take that is already playing.

`GRAPH` builds harmony from the selected genre policy, a deterministic song variation, the current harmonic state, and legal neighbors. The generated harmonic events are saved with their exact Synth A/B participant identities so later Song operations can keep the same meaning. `BREAK` may still be conservative for styles such as Acid, Jungle, and DnB. A bounded route that cannot satisfy the request is rejected with its source material preserved.

`GRAPH` is available in every genre. Each genre borrows the harmonic profile that suits it: Acid → Acid, Synthwave → Synthwave, Darksynth → EBM, Electro → Electro, Rave → Jungle, Dub/Reggae → Dub Techno, Trip-Hop → Chillout, Breaks → UK Garage, Chip → Synthwave, House → Deep House, Techno → Dub Techno, Hip-Hop → Hip-Hop, Funk/Soul → Salsa, UK Garage → UK Garage, Drum&Bass → DnB, Lo-Fi → Lo-Fi. Four variants have their own profile: Psytrance (Rave) → Acid, Drum&Bass (Breaks) → DnB, Footwork (Breaks) → Footwork, Lo-Fi House (Lo-Fi) → Deep House; all other variants, `Corpus` included, use their genre's profile. The profile limits the scales. Acid, Electro, Darksynth (EBM), Rave (Jungle), Dub/Reggae and Techno (Dub Techno), Drum&Bass (DnB), Funk/Soul (Salsa) and the variants Psytrance (Acid), Drum&Bass (DnB) and Footwork (Footwork) of Breaks allow MIN, MAJ, DOR, PHR and MIX, so on LYD and LOC these genres have no `GRAPH` and `AUTO` uses `LEGACY`. Pentatonic and chromatic scales have no `GRAPH` in any genre. A project saved with `AUTO` in a genre that had no `GRAPH` before gets `GRAPH` harmony on its next `G`.

The development host package includes deterministic event traces for all 17 harmonic profiles. These traces are evidence for inspection, not rendered audio or a substitute for listening on the Cardputer.

### Recipes of each genre

The `RECIPE` row lists the drum recipe of the genre first, then (in six genres) the melody recipe, then `Original` and the other recipes. A genre you select with `Left/Right` starts on its drum recipe; the genre the scene already plays comes back with its own recipe. Saved projects keep the recipe they were saved with.

- A **drum recipe** changes only the drums; bass and Synth B are those of `Original`.
- A **melody recipe** plays the drums of the drum recipe and writes its own bass and Synth B.
- `Original` is the genre without a recipe (it was called `BASE`). With it the Rhythm row chooses the drums; a drum or melody recipe brings its own.

| Genre | Drum recipe | Melody recipe |
|---|---|---|
| House | `Club Groove` | — |
| Techno | `Warehouse` | — |
| Rave | `Break Rave` | — |
| Acid | `Acid Club` | — |
| Electro | `Electro Funk` | — |
| DnB | `Two-Step` | — |
| Darksynth | `Night Drive` | — |
| Synthwave | `Retro Drive` | `Neon Lead` |
| Dub/Reggae | `Roots` | — |
| Trip-Hop | `Slow Break` | `Smoke` |
| Breaks | `Broken Beat` | — |
| Chip | `Arcade` | `Game Theme` |
| Hip-Hop | `Boom Bap` | `Sample Loop` |
| Funk/Soul | `Pocket` | — |
| UK Garage | `2-Step` | `Skippy Stabs` |
| Lo-Fi | `Lazy Beat` | `Night Melody` |

Up to 0.9.38 every drum recipe was called `Corpus` and every melody recipe `Corpus+`.

### House: `Club Groove`

In Original and Club Groove, a new G chooses a piano bass, organ stab or deep offbeat idea. P1 keeps a steady pattern. P2 changes pickups and replies. P3 redistributes the syncopation between the bass and Synth B. LIVELY controls density separately. For an eight-bar excerpt select House, set MATERIAL to 4B and P3, press G and then D before editing. Play rows 1–8 of the resulting 8 or 12 bars in a new Song. To keep a manually edited TAKE, use SONG → F (FORM) instead.

At P3 with NORMAL or LIVELY, one Synth B reply can ring for an extra step.
The two kits reserve room for both kick patterns. KEEP drums uses the retained kick.
Compare the openings and the replies with A locked. CALM skips this extension.

With `G` on MATERIAL, `G` on GENRE and the TAKE grid, its bass and Synth B are the same as `Original` and only the drums differ:

- the kick plays four on the floor in every bar; a take may add a few extra kicks taken from a corpus of real House tracks;
- the clap (sometimes clap with snare, rarely snare alone) sits on beats 2 and 4, sometimes with a pickup; some phrase ideas end a 4-bar phrase with a short snare roll (never in `CALM`);
- on MATERIAL and GENRE each `G` picks one of six hi-hat patterns (open off-beat, eighths, sixteenths) and the next `G` picks a different one; the TAKE grid also reaches all six on P2 and P3 at NORMAL. Exception: P1 at NORMAL liveliness plays the plain pattern (four kicks, open hat on the off-beats, no extra kicks or pickups); CALM never adds kicks.

The kick comes from measurements of real tracks; the clap and hi-hat patterns are written from genre knowledge. On those three paths the Rhythm row does not change these drums. `G` on the DRUMS page still builds the usual House drums for any Variant. Keys are the same as for every Variant.

### Choosing a second take in 0.9.65

Start with P1 for the original figure. At NORMAL, compare P2 and P3 with the same recipe and key.
On Techno Original and Warehouse listen for the recurring bass figure. P3 moves a secondary
attack and delays the stab. The third bar brings the figure back.
On UK Garage Original and 2-Step listen to the last bass pickup and the answering stab.
Skippy Stabs also changes its answer on P3. Set swing in FEEL once.
For Acid, listen to A. P2 accents an interior attack. On P3 two adjacent notes can glide
when their final pitches differ and they share a harmonic event. Recipe 6 favours the
sixteenth before the beat, 7 the sixteenth after it. KEEP A preserves the original riff.
For Dub/Reggae, keep A and listen to B. A quieter offbeat can answer a short stab.
P3 can leave a rest in a busy skank. A silent B remains silent.
For Drum & Bass, keep the drums and listen to the sub. The kick guides gate lengths
and pickups. Recipe 18 favours long notes and a soft second attack, 19 shuffled pickups,
21 shorter gates. To hold the bass steady use KEEP A.
For Breaks, keep the drums. P2 can extend a bass attack by a sixteenth. P3 can
delay a secondary attack into a gap before a kick. The opening and any pickup
already placed by the phrase generator stay put.
For Hip-Hop, keep A. Compare the end of a sustained B note and the quieter reply
between the first and last attacks. P3 can repeat a two-note fragment if it fits
the chord and the free space. Sample Loop keeps single-note echoes.
For Funk/Soul, keep the drums. Listen to the space before a kick and the softer
plucks between beats. Original favours anticipation and Pocket favours an answer
after the kick. The second bar reverses that preference.
For Synthwave, keep A and listen to the ends of held notes on B. P3 can turn the
end of a note into a soft second attack in bar two. Neon Lead keeps the long line.
For Darksynth, keep drums and B. On A, compare a connected pulse at P2 with a
short rest at P3. Night Drive favours a response just after the kick.
For Electro, keep drums and B. Listen for changes in bass emphasis and length.
At P3, even a single GENRE loop can move an interior bass attack one step
within the chord. Compare 2B and 4B on MATERIAL. In a dense 4B response the
second bar can leave a rest. The fourth bar can answer differently. The
opening attack stays put. Direct MATERIAL G supports 2B and 4B in both House
and Electro. To develop a fresh 4B House take with room in the Song, press D.
For Rave, keep A and drums. A longer B stab at P2 can become a softer repeat in
the P3 answer. Compare Psytrance after the beat with Break Rave before the kick.
Other genres can echo an existing pitch, split a held note or leave a gap in B.
Breaks and DnB can also add a short bass pickup. Use KEEP on A to protect the bass.
TAKE retries a repeated result up to a total of 20 attempts. A fully locked grid stays unchanged.

### Techno: `Warehouse`

With `G` on MATERIAL, `G` on GENRE and the TAKE grid, its bass and Synth B are the same as `Original` and only the drums differ:

- the kick plays four on the floor in every bar; a take sometimes adds a pickup on one of the last two sixteenths (steps 15 or 16) or a double kick on the third beat;
- the clap is not always there: a take plays it on 2 and 4, on 4 only, on 2 and 4 with a pickup, or leaves it out; mostly clap, sometimes clap with snare or snare alone; no fills;
- five hi-hat patterns (sixteenths around an open off-beat, straight sixteenths, open off-beat only, eighths, dense sixteenths); on MATERIAL and GENRE the next `G` picks a different one; the TAKE grid uses all five, picked at random;
- percussion on the rim track in most takes (three patterns, or none); LIVELY always plays it.

Exception: P1 at NORMAL liveliness plays the plain pattern (four kicks, clap on 2 and 4, open hat on the off-beats, no percussion); CALM plays four kicks and the backbeat on 2 and 4, without percussion.

All `Warehouse` drums are written from genre knowledge: the kick of real Techno tracks could not be measured reliably. On those three paths the Rhythm row does not change the drums; `G` on the DRUMS page still builds the usual Techno drums. Keys are the same as for every Variant.

### Drum recipes of the other genres

The drum recipes of the other genres work like `Warehouse`: with `G` on MATERIAL, `G` on GENRE and the TAKE grid, bass and Synth B are the same as `Original`, only the drums change, and they are written from genre knowledge. Five hi-hat patterns per genre: on MATERIAL and GENRE the next `G` picks a different one; the TAKE grid uses all five. Percussion goes on the rim track (or is left out); LIVELY always plays it. P1 at NORMAL liveliness plays the plain pattern of the genre; the end-of-phrase roll, fill or pickup still plays there, except in Electro, Breaks and Trip-Hop (Acid has none). CALM plays the plain kick and backbeat without percussion and without fills. LAID BACK and PUSH/PULL do not move these drums.

- **Rave, `Break Rave`**: four on the floor, sometimes with a breakbeat kick; snare on 2 and 4, sometimes with a ghost note or a break figure; snare, snare with clap, or clap; a snare roll on the last three sixteenths of a four-bar phrase. Plain pattern: four kicks, snare on 2 and 4, open hat on the off-beats.
- **Acid, `Acid Club`**: four on the floor, sometimes with a pickup on step 15, a double kick on step 6 or a syncopation on step 12; clap on 2 and 4, sometimes with a ghost note or a pickup; percussion can play a cowbell figure. Plain pattern: four kicks, clap on 2 and 4, open hat on the off-beats.
- **Electro, `Electro Funk`**: broken kick (always on step 1, never on the backbeat); snare and clap on 2 and 4 with quiet ghost notes; toms on steps 14–16 in the last bar of a four-bar phrase. Plain pattern: kick on 1, 7 and 11, snare with clap on 2 and 4, sixteenth hats.
- **DnB, `Two-Step`**: two-step kick on 1 and 11, snare on 5 and 13, sometimes amen-style extra hits and ghost notes; eighth, sixteenth or shaker hats; a snare roll on steps 14–16 at the end of a four-bar phrase. Plain pattern: kick 1 and 11, snare 5 and 13, eighth hats with an open hat on 15.
- **Darksynth, `Night Drive`**: each take picks four on the floor, a rock beat or half-time (snare on 9 only); gated snare and clap; a tom fill on steps 13–16 at the end of a four-bar phrase. Plain pattern: four kicks, snare with clap on 2 and 4, eighth hats.
- **Synthwave, `Retro Drive`**: four on the floor, a rock kick (1, 9, 11), an 80s pop kick (1, 7, 9) or four on the floor with a pickup on step 15; gated snare and clap on 2 and 4, sometimes with a quiet ghost note or pickup; a tom run on steps 12, 14, 15 and 16 at the end of a four-bar phrase. Plain pattern: four kicks, snare with clap on 2 and 4, sixteenth hats with louder eighths.
- **Dub/Reggae, `Roots`**: kick and backbeat always meet on step 9 (beat 3); around it the kick plays one drop (step 9 alone), rockers (1 and 9) or steppers (1, 5, 9, 13); the backbeat is a cross-stick on the rim track, a snare, or both; percussion never lands on a backbeat step; a tom fill on steps 13–16 at the end of a four-bar phrase. Plain pattern: one drop with kick and cross-stick on 9, eighth hats. Bass and Synth B come from the `Original` route.
- **Trip-Hop, `Slow Break`**: slow breakbeat, kick always on 1 and never on the backbeat, snare on 5 and 13 with quiet ghost notes (the ghost notes are always on the snare); no half-time (`Original` can still play it); a snare pickup on 15 and 16 at the end of a four-bar phrase with the hats resting under it. Plain pattern: kick 1, 8, 11, snare 5 and 13, eighth hats. Bass and Synth B come from the `Original` route.
- **Breaks, `Broken Beat`**: broken-beat kick (always on step 1, never on 5, 9 or 13); snare on 2 and 4 with quiet ghost notes on 10 or 16; snare, snare with clap, or clap; quiet snares on 14 and 15 and a high tom on 16 at the end of a four-bar phrase. Plain pattern: kick 1, 8, 11, snare with clap on 2 and 4, sixteenth hats with an open hat on 15.
- **Chip, `Arcade`**: each take picks a game-style rock beat (kick 1, 9, 11, sometimes a gallop), four on the floor or half-time (snare on 9 only); a noise snare, sometimes with a clap and quiet ghost notes. As on a chip's single noise channel, a hi-hat never plays on a step where the snare, the clap or the roll plays. A snare roll on steps 13–16 ends a four-bar phrase. Plain pattern: kick 1, 9, 11, snare on 2 and 4, eighth hats.
- **Hip-Hop, `Boom Bap`**: boom-bap kick on 1 and 11, sometimes with an extra kick on 4, 8 or 16, or a Funky Drummer figure (1, 3, 7, 11, 14); snare on 5 and 13 with quiet ghost notes (always on the snare); a snare pickup on 15 and 16 at the end of a four-bar phrase. Plain pattern: kick 1 and 11, snare 5 and 13, eighth hats.
- **Funk/Soul, `Pocket`**: kick always on 1 and never on 5 or 13; snare on 5 and 13 with quiet ghost notes between them (the clap only doubles or replaces the backbeat); percussion can play a clave figure; a snare pickup on 14–16 at the end of a four-bar phrase. Plain pattern: kick 1, 3, 11, snare 5 and 13 with ghosts on 8 and 10, sixteenth hats with an open hat on 15; CALM plays kick 1 and 9 with a plain backbeat.
- **UK Garage, `2-Step`**: always 2-step: kick on 1 and 11, never on 5, 9 or 13, sometimes a skip on 4, 7, 14 or 15; the backbeat on 5 and 13 is led by the clap, with quiet snare ghosts; hats include the garage skip, speed-garage open off-beats, shuffled sixteenths and a shaker; a snare pickup on 15 and 16 at the end of a four-bar phrase. The shuffle comes from the scene's FEEL swing. Plain pattern: kick 1 and 11, clap 5 and 13, garage skip hats.
- **Lo-Fi, `Lazy Beat`**: lazy boom-bap: kick on 1 and 11 under the bass, snare or clap on 5 and 13, sometimes one more kick and quiet ghost snares; softer than the other genres; a quiet snare pickup on 15 and 16 at the end of a four-bar phrase. Plain pattern: kick 1 and 11, snare 5 and 13, eighth hats.

### Melody recipes: `Skippy Stabs` (UK Garage) and `Game Theme` (Chip)

With `G` on MATERIAL, `G` on GENRE and the TAKE grid a melody recipe plays the drums of the drum recipe, the same take, and writes its own bass and Synth B from short genre figures. Every note is a function of the chord of its step (root, third, fifth, seventh, or the ninth and fourth of the scale): with a harmony graph active the chords come from the graph, otherwise from the genre's progression, with the chord quality it declares. The kick shapes the bass, in each genre in its own way (below); with `DRUMS: KEEP`, and in a Melody (`DRUMS: KEEP (MELODY)`), that is the kick of the drums you keep. P1 at NORMAL liveliness always plays the plain figures of the genre and CALM always the simplest ones, so there another `G` changes only what the harmony and the kick change. At P2 and P3 with NORMAL, and at every level with LIVELY (the busiest figures), each `G` takes the next pair of figures, a bass and a Synth B: one of the two may stay, but not both, and any eight presses in a row give at least seven different pairs (so `G` on one synth alone can play the same figure again). LIVELY has few figures and goes round again after eight (Chip) or nine (UK Garage) presses. The TAKE grid takes the next pair in the same way. Keys are the same as for every Variant.

- **UK Garage**: a 2-step bass with a note on every kick, except on the backbeat (5 and 13), where it never plays: long roots, octave jumps, a pickup note at the end of the bar. Synth B plays short chord stabs (third, seventh, ninth) between the bass notes. A stab that would land on a bass step moves one step or is left out; only when no stab of the figure finds a free step is the figure played as written, and then it can land on the bass (possible with a kept kick or bass on unusual steps). The bass it goes around is the one written by the same `G`, or, when `G` on Synth B or Melody B writes Synth B alone, the one that keeps playing, Pattern or Melody. `G` on the bass alone keeps Synth B as it is, so the two can then meet. Plain figures: bass on 1, 8, 11 and 15, stabs on 3, 6, 10 and 14. CALM: two long bass roots and a quiet pad on 2 and 9.
- **Chip**: the bass starts every bar on the chord root and plays the root again under every new chord: octave eighths, a gallop, a walking bass, sixteenth drive or a half-time figure. The kick only decides which of these figures are used (rock beat, four on the floor or half-time); the bass notes are not tied to the kick steps. Synth B plays chip arpeggios (sixteenth runs up or up-down), a four-bar hook that answers itself in bar 4, or an octave ping. Plain figures: octave eighths and a sixteenth arpeggio. CALM: walking quarters and an octave ping.

### Melody recipes: `Night Melody` (Lo-Fi), `Smoke` (Trip-Hop), `Sample Loop` (Hip-Hop), `Neon Lead` (Synthwave)

Each plays the drum recipe of its genre, the same take; Synth B plays one melodic line that remembers itself: a phrase, an answer, the phrase again with another ending, and a cadence on the root or third of the chord. The line follows the chords (the graph when it is active, otherwise the genre's progression). In an eight-bar phrase the second half starts with the phrase turned upside down and takes another answer. At `NORMAL` and `LIVELY` each `G` takes the next rhythm and contour, so a line rarely comes back within eight presses; `CALM` keeps one rhythm and changes only the chord notes.

There is no extra setting. `LIVELY` decides what Synth B plays:

- `CALM`: two long notes a bar that outline the chord, and the simplest bass;
- `NORMAL`: the phrase, with a long chord note before the answer and the cadence when there is room;
- `LIVELY`: the phrase alone.

`P1` keeps to chord notes; `P2` and `P3` (the same here) add at most one passing note a bar. With a harmony graph some bass figures lead into the root of the next bar.

- **Lo-Fi**: in `NORMAL` most takes fall silent early somewhere: a shorter return, a one-note answer or an early cadence; in `LIVELY` one take in four.
- **Trip-Hop**: few, low notes and silence in every phrase.
- **Hip-Hop**: a loop: the same phrase rhythm three times, then the cadence.
- **Synthwave**: long notes over a bass of eighths; the two may start together.

The Rhythm row does not change these drums, and keys are the same as for every Variant.

### Sound presets (`SEQTRAK`, `GM`, `REAPER`, `FM-1`, `S-1`)

When `Enter` runs APPLY, it also requests the genre's sound on these profiles, even in `Profile only`. House, UK Garage, Techno, Acid, Dub/Reggae and Trip-Hop have [presets](src/ui/docs/keys.md#sound-presets). The two synths receive filter, attack, release, reverb and delay values (`CC 74/73/75/91/94`) one at a time. The previous controller selection is restored. `G` skips the sound preset.

### GEN 2/3

GEN is the optional local generation-target panel inside GENRE. `Tab` from GENRE opens GEN. `Tab` again opens FEEL. `Esc` returns to GENRE.

- TARGET chooses `STEPS`, `MELODY A`, `MELODY B` or `TAKE` for `G`.
- DRUMS on STEPS switches between `NEW` and `KEEP`. A Melody always keeps the drums. In a TAKE draft you choose which cells to keep in the grid.
- LENGTH sets 1, 2, 4 or 8 bars for MATERIAL and an empty one-bar Melody. A Melody with notes or more than one bar keeps its own length. STEPS stays at one bar and a GENRE TAKE draft stays at four.
- LIVELY controls density independently of STYLE. Choose `CALM`, `NORMAL` or `LIVELY`.
- NOTES sets generated Melody note lengths to short, mixed or long.

### FEEL 3/3

FEEL owns timing and velocity only:

- timing profile;
- swing;
- bounded FEEL amount;
- velocity variation;
- repeat cycle `1/2/4/8`;
- FEEL presets;
- the shared request level.

FEEL does not select notes, harmony, synth TYPE or timbre.

### P1 / P2 / P3

`P` cycles the request level used by the next `G`. The same three levels are used on every page:

- `P1`: faithful to the classic; keeps to the genre canon and the recipe.
- `P2`: variation; a recognisable pattern with limited changes.
- `P3`: rework; transforms the material more freely. It is the default since 0.9.17, and it is the only level on which the MATERIAL command `D` can develop a phrase. If the phrase is on `P2` and `D` is pressed, the toast reads `P: SET P3, THEN G`.

For STEPS and TAKE at P3 with NORMAL or LIVELY, the STYLE hint suggests what to listen for. In House with Original or Club Groove, compare the length of the Synth B reply (`Stab length`). In Electro with Original or Electro Funk, compare the placement of bass attacks (`Bass timing`). Each take can differ.

## 4. SYNTH A / SYNTH B

Current selectable engines include:

- `TB303`;
- `SID`;
- `AY`;
- `SH101`;
- `SN76489`;
- `WAVEMORPH`.

Each Synth page uses:

```text
NOTES -> KNOBS -> MORE
```

with `Tab` cycling the local tabs.

### NOTES

Important controls:

- `Q..I`: pattern slot `1..8` outside NOTE ENTRY;
- `B`: bank A/B;
- `Alt+[` / `Alt+]`: pattern page;
- arrows: step cursor;
- `N`: NOTE ENTRY on/off;
- `C`: repeat the last entered pitch at the current step while in NOTE ENTRY;
- `F`: audible step retrigger on/off;
- `Alt+Up/Down`: retrigger count;
- `G`: selected-Synth Genre/recipe/STYLE/harmony generation when NOTE ENTRY is off;
- `P`: `P1 / P2 / P3` for the next selected-Synth `G`;
- `Alt+G`: legacy selected-Synth generation without the shared STYLE request;
- `Ctrl+C/V`: Copy / Paste (a bar, or the whole melody when Ctrl+Fn+C copied one).
- `Ctrl+Fn+C`: copy the whole melody (1, 2, 4 or 8 bars; other lengths are refused). `Ctrl+V` pastes it from the cursor step and replaces only the bars it covers: the cursor's bar onward, as many whole bars as the copy needs, wrapping at the loop end. Other bars stay, and the destination length does not change. Notes that start in the covered bars are removed. A kept note from before the span that runs into it, including one that runs round the loop end into the span, is cut at the span start. If the span covers the whole melody, every note is replaced. Locally the paste is one Undo step (Ctrl+Z). `S` counts notes shortened: cut at the loop end or the span edges, or trimmed to a later note of the same pitch (each note once). `D` counts a repeated onset after the wrap (SEQTRAK only; the local toast shows `D0`). A kept note past the loop end that the span does not reach refuses the paste (`NOTE PAST LOOP END`), and an over-long local result shows `MELODY FULL`; nothing is written in either case. On SEQTRAK the paste is previewed: the footer shows `OLD n NEW m` (n rows the write removes, m rows it adds) and `S`/`D`, with `ENTER WRITE` on the right. A cut is one Gate edit (in neither count, but in `S`). `Enter` writes in the order deletes (footer `DEL i/n`), then cut edits (`CUT i/g`), then adds (`ADD j/m`), each verified before it is sent. The summary is `PASTE OK i/t Sx Dy`, where t counts the cut edits too. `Esc` stops after the current write: every kept note stays, cut ones included, and the summary reads `MELODY PARTIAL` (so the melody may be partly replaced). A cable cut reports `CHECK DEVICE`. More than 127 notes are refused before anything is written.

Inside NOTE ENTRY, pitch keys retain their note-input meaning. A repeated/held pitch may continue into the next step as a `TI` continuation rather than a new attack.

NOTE ENTRY rows: `A..L` is the lower octave, `Q..P` the one above; `-`/`=` move them through octaves 1-2 .. 5-6 (default 3-4). A step holds C1..C7 (24..96): `S`/`X` and `A`/`Z` stop at C7. MIDI out sends the note as written (C#5 = 73: `=` once, then `W`; E5 = 76: `=` once, then `T`); the internal synth plays notes above B4 one or more octaves lower, same pitch class.

### Pattern and Melody source

A Pattern address is:

```text
PAGE x BANK x SLOT
```

for example `2B7`.

`Alt+R` switches a Synth slot between STEPS and MELODY source. If no accepted Melody exists yet, the conversion path creates one from the Pattern steps first. A Song row later resolves the slot's saved material descriptor; it does not need a second Pattern/Melody type flag in the row itself.

### Melody note TIME and LENGTH (Alt+E)

`Alt+E` on a focused Melody note opens `NOTE SETTINGS`. Two rows move the note in time:

- `TIME` shows the 1-based step and the signed offset from it, for example `5 +3`. `Left/Right` moves the note 2 ticks, `Ctrl+Left/Right` 1 tick, `Alt+Left/Right` one 1/16 cell (24 ticks). The offset is in ticks (a 1/16 step is 24 ticks).
- `LENGTH` changes the duration by the same steps (2, 1 or 24 ticks); the value shows whole cells and the rest in ticks.

The window is see-through (a frame with its text on small black labels, so the grid shows through) and sits clear of the focused note where the space allows. On the SEQTRAK melody the note is drawn at its draft place while the window is open, with its original place as a dim outline; the keys (`ENT WRITE  ESC CANCEL`) are on the status line at the bottom of the roll. In the SEQTRAK List the window is opaque. The local melody (Alt+E) does not use a floating window: its settings are a strip under the note plane, in the place of the two info lines. The strip has a title (`B1 C#4`, or `BAR 1 x12` for a bar) and six fields in two rows (`VEL PROB SLIDE` / `CHANCE TIME LENGTH`); the selected field is filled. It does not follow the note, so the plane is never covered. Its keys (`UP/DN` field, `L/R` value, `ENT`/`ESC` close) are on the shell info line, and the local List view shows the strip on an opaque panel.

The note stays the target after it moves, passes another note or crosses a cell or bar line. A note of another pitch may share its tick (a chord); a note of the same pitch may not overlap. A move that would pass tick 0, the melody end or an overlap is refused with a toast and nothing changes; on a chord the toast says `CHORD NOTE ONLY`. With a bar selected (`Ctrl+A`) TIME and LENGTH are refused (`SELECT ONE NOTE`). `Backspace` on `TIME` snaps the note to the nearest 1/16 line; on `LENGTH` it sets one cell. `Ctrl+Backspace` resets only VEL, PROB, SLIDE and CHANCE. While the window is open `[` and `]` do nothing.

Each key press is one edit. `Ctrl+Z` takes back the last press only; a second `Ctrl+Z` redoes it. The off-grid start is saved and loaded exactly.

### Working material: ACCEPT / DISCARD / NEXT

- `D`: prepare the current local REVOICE development action where the Synth page owns it;
- `Enter` with NEXT ready: request GO; during PLAY activation waits for the next bar;
- `Esc`: cancel NEXT, or disarm a queued GO while keeping NEXT;
- `Alt+Enter` / `Ctrl+Enter`: ACCEPT working material;
- `Alt+Backspace`: DISCARD working edits to the accepted version;
- `Ctrl+Z`: bounded retained Undo where supported.

Current hard-global ownership means:

- `Alt+V` is **not** a reachable Synth CONNECT shortcut because the display owns it as the global GENRE navigation chord before the page sees the event;
- `Alt+X` is **not** a reachable Synth DISCARD shortcut because it is hard-global LiveMix.

The CONNECT operation may exist internally, but the current front-panel reference must not invent a key that cannot reach it.

### STEP SETTINGS (SYNTH)

`Alt+E` on STEPS opens a small window for the cursor step (all selected steps when an area is selected). `Up/Down` picks the field, `Left/Right` or `-`/`=` changes it:

- `PROB` 0..100 in steps of 5;
- `TIMING` -23..23 ticks (minus is earlier, plus is later);
- `VEL` 1..127 in steps of 5;
- `CHANCE` 100% or 80%: at 80% the note sounds with 80% probability, multiplied by `PROB` (the final chance is CHANCE x PROB). With `PROB` below 100 a line such as `80% =64%` shows the result: `PROB` 80 and `CHANCE` 80% give `80% =64%`. It is not a quiet note (this was called GHOST before).

`Backspace` resets the selected field to its default; `Ctrl+Backspace` resets all fields of the step (or of the selection). `Enter` or `Esc` closes; `Opt` is ignored while the window is open. The window hint reads `UP/DN FIELD  L/R VALUE  ENT/ESC CLOSE`; the footer shows `UP/DN:FIELD L/R:VALUE` and `ENT/ESC:CLOSE`. Every key press is one Undo step, and `Ctrl+Z` takes back only the last press. A step with a non-default TIMING shows a small square in the top corner of its cell: left corner for early, right corner for late. A note cell with a 2x2 dot is a step whose `PROB`, `VEL` or `CHANCE` differs from the default. Clearing: `Ctrl+Backspace` on STEPS clears the whole pattern as one Undo step (toast `PATTERN CLEARED  CTRL+Z UNDO`); with a selection only the selection is erased (toast `SELECTION CLEARED`). `Alt+O` cycles the synth output mode (toast `SYNTH A OUT:`).

### KNOBS / MORE

These tabs own Synth TYPE, engine parameters and supported FX/sound editing. They are not separate workflow pages.

### Controllers on SYNTH A / SYNTH B

Select the SEQTRAK profile, enable USB OUT and stop both transports. On Cardputer, press **Alt+T** from SYNTH A or B to open [SEQTRAK MELODY](keys_sheet.md). The MIDI controller list also has this entry at the bottom. A starts on S1 and B on S2. Use 1/2/3 for S1/S2/DX. Each synth remembers its last part and each part’s cursor during the session. Esc returns to the previous tab.

V switches views. Use F and Alt+Left/Right to edit gate, pitch, velocity or onset. Enter adds a note on an empty step. `Aa` sets the length of the next new note (1/32 to 1 BAR; the Roll shows it on an empty step). `Alt+E` on an empty step opens `NEW NOTE` with `PITCH`, `GATE` and `VEL`: `Enter` inserts it, `Esc` cancels. In that window GATE steps 10 (Left/Right), 1 (Ctrl) or 120 (Alt). Left/Right wrap at the ends of the loop. In `NOTE SETTINGS` (`Alt+E` on a note) `GATE` and `TIME` move in ticks: Left/Right 10, Ctrl+Left/Right 1, Alt+Left/Right 120 (one 1/16 cell); `TIME` keeps the length and shows the cell and offset, e.g. `5 +3`. Outside that window `G` cycles the Alt+Left/Right gate step 120, 10, 1. On an occupied step `Alt+Enter` opens `NEW NOTE` prefilled from the note under the cursor (the same window as `Alt+E` on an empty step): `Enter` inserts the changed note, `Esc` cancels, and a same pitch is refused with `SAME NOTE OVERLAP` while the window stays open. Nothing is sent until `Enter`. Plain `Enter` on an occupied step only shows `ALT+ENTER ADD CHORD`. D duplicates and Backspace deletes. Use Up/Down in Roll or Left/Right in List for pitch. R reads the pattern again. Notifications show CHANGED and leave the cursor in place. After STALE or TIMEOUT the last available pattern stays visible for reference. If the SEQTRAK transport is playing, the screen says `STOP SEQTRAK` instead of `STALE` (the Roll and List header tag reads `STOP SEQ`, the status line in full): stop the SEQTRAK. While that notice shows, GroovePuter asks the SEQTRAK for its transport status about once a second and reads the pattern again by itself when it has stopped; `R` reads at once. The status is only polled on this screen, never while a write, paste or window is open. If the SEQTRAK does not answer, the screen falls back to `STALE` and the polling slows down. Enter applies the displayed edit. Duplicate and delete show the target inline first. Keep the project and pattern unchanged until VERIFIED. I previews a local copy. The standalone SDL simulator uses synthetic data.

The MIDI page of each synth edits one controller at a time, chosen from a list: `CUTOFF`, `REVERB`, `DELAY`, `RESO`, `VOLUME`, `ATTACK`, `RELEASE`, `PAN` and `EXPR` (EXPRESSION, CC11). `EQ HI` and `EQ LO` (CC20 and CC21) appear and are sent only with the SEQTRAK device profile. `Ctrl+A` on the controller row sets the selected controller to its own neutral: 64 for the offset controls, 0 for the sends, 127 for EXPRESSION. A controller is sent only after you set it, except for the layers from TILT and CC LINK, which start from the neutral when nothing was set.

## 5. DRUMS

On Cardputer with the SEQTRAK profile, USB OUT enabled and both transports stopped, press **Alt+T** on any DRUMS tab to open a SEQTRAK drum pattern. From SEQTRAK MELODY press **4** or **Alt+T**. Choose a track with 1–7 or Up/Down. Move with Left/Right or jump 16 steps with Ctrl+Left/Right. The orange bars show velocity. R refreshes the track and Esc returns to the previous editor. If the SEQTRAK is playing, the lane line says `KICK STOP SEQTRAK` (with the lane name, and `CACHE` when it shows the cached copy); stop the SEQTRAK and the selected lane is read again by itself, as R would read it. On Cardputer, Enter adds or deletes a hit when both transports are stopped, and each change is read back from the instrument. A track converted to SYNTH cannot be read as drums.

`Tab` cycles the DRUMS sub-pages: GRID / SOUND / AUTO. SOUND (formerly "GLOBAL SETTINGS", now titled "DRUM SOUND"; SOUND means the timbre) is where the drum engine and drum effects are changed. (A SAMPLES sub-page exists only in the SDL emulator, not on the Cardputer.)

The main generation controls are intentionally distinct:

```text
G             generation: strong regeneration, RHYTHM + FEEL in one Undo step
Ctrl+G        randomize focused drum voice
Alt+G         full-pattern CHAOS (in the RHYTHM BROWSER: previous group)
P             shared request level (P1 / P2 / P3)
Alt+O         cycle DRUMS output mode (toast DRUMS OUT:)
```

The grid uses `Q..I` for patterns, `B` for bank, arrows for the cursor, `Enter` for the selected hit and `A` for accent on an existing hit.

Clearing: `Backspace` erases the cell, or the selection when there is one. `Ctrl+Backspace` clears the WHOLE pattern of the slot as one Undo step and drops the selection, also when something is selected (toast `DRUMS CLEARED  CTRL+Z UNDO`; `DRUMS ALREADY CLEAR` when it is empty already; `DRUMS CLEAR FAILED` on failure). `Alt+Backspace` does not touch the pattern; it only shows `CTRL+BKSP CLEARS PATTERN`.

A note cell with a 2x2 dot is a step whose `PROB`, `VEL` or `FLAM/ROLL` differs from the default. TIMING has its own mark in the top corner.

### RHYTHM BROWSER

`Alt+R`, `Opt` or `Aa` on the grid opens the browser; `Opt`, `Aa` or `Esc` closes it. `Aa` opens it only where `Opt` does (the DRUMS grid tab); on the synth pages `Aa` still steps the Melody grid. The position (rhythm, group, variant) is remembered between openings. `Up/Down` picks the rhythm, `Left/Right` the variant, `G` the next group and `Alt+G` the previous group (both wrap around; the current rhythm is kept if it is in the group; an empty group shows `EMPTY`). The bottom hint reads `UP/DN RHYTHM L/R VAR G/Alt+G GRP`. The info line shows `VAR n/m  N BPM`; before the audition it adds `TAB HEAR  G GROUP`, during it `1-0 MUTE  M SOLO`. There is no ATLAS/PRESET/VOCAB label in the browser. `Tab` or `Space` starts and stops the audition, which plays exactly the rhythm that APPLY would write. `1..0` mutes a voice and `M` solos one, both only while auditioning. The footer shows `ENTER APPLY` and `ESC CLOSE`. `Enter` is APPLY: it replaces all 8 voices of the pattern in the current slot (toast `ALL 8 VOICES -> A1 CTRL+Z`); `Ctrl+Z` takes it back.

On the SEQTRAK drum grid, `Alt+E` on a hit opens `HIT TIMING` for that hit. It shows the lane, the step and the micro timing in ticks from the centre: 120 ticks per 1/16, minus is earlier, range -60 to +59. `Left/Right` change it by 10 ticks (`Ctrl+Left/Right` by 1; key repeat works) and `Backspace` sets the centre. Nothing is sent while you adjust. `Enter` writes once if the value changed; with no change it only closes. `Esc` closes without writing. The write sends the micro timing of that one hit, then the device is read back: the grid shows what the device reports, not what was asked. The toast says `TIMING +n WRITTEN`, `TIMING NOT ACCEPTED` (the hit is there but the timing did not change) or `CHECK DEVICE / R` (the state is unknown, and the lane is read again). `NO HIT` is shown on an empty step, `STOP FIRST` during PLAY, `WAIT FOR SYNC` during a write or scan, and `STEP LOCKED` on a locked step. A hit with a timing other than the centre shows a small mark in its cell: left corner early, right corner late. While the window is open the hit shows its draft timing: an orange outline on the cell, with the draft as an orange tick inside it (the original is a dim tick), so `Left/Right` moves the tick. The window is a see-through frame placed clear of that hit, and its title is `HIT TIMING  <LANE> S<step>`; the `120 TICKS PER 1/16` reminder is on the shell info line. A timing write is not an Undo step. The micro timing write is not yet confirmed on real SEQTRAK hardware: try it first on a copy of the project.

In the SEQTRAK drum view, `Ctrl+C` copies the cursor's bar of all 7 lanes: for each step its hit, note, velocity, gate and micro timing. `Ctrl+V` opens the preview `PASTE BAR X -> BAR Y` on the bar under the cursor. The preview counts ADD, REPLACE (the old hit is removed, then the copied one is added), DELETE, KNOWN LOCKED (a target step that is locked is left alone) and SKIPPED LANES (a lane that is not ready, is dirty or has no step in that bar), and says `LOCKS ARE NOT COPIED`: a parameter or condition lock on a copied hit is not copied, the hit is. A lane not in the copy is never touched, and a shorter copy leaves the steps after it as they are. `T` toggles TIMING (micro timing of the copied hits). It starts ON; `T` turns it OFF for the next paste, and the choice is kept. The timing write is not yet confirmed on hardware, so the first use should be a small copy. With T ON and an off-centre hit in the copy, the first line says `TIMING: FIRST USE, TRY A COPY`. `Enter` writes (the transport must be stopped), one verified step at a time. `Esc` stops after the current verified step, and never leaves a REPLACE half done. While writing, the screen shows `OP n/m` and the counts `WRITTEN` and `LOCKED`. `Enter` rebuilds the plan from the current cells first: if a planned step changed since the preview was drawn, the preview stays open with the new counts and says `PLAN UPDATED`. While a rescan runs, `Enter` says `WAIT FOR SYNC`. The summary ends `PASTE COMPLETE` or `PASTE STOPPED`; a USB loss before a write gives `USB LOST: REPLUG`. The writes change the SEQTRAK itself: a paste is not an Undo step, and `Ctrl+Z` does not take it back. To reverse a paste, edit the steps again. The summary gives the counts and one reason: `TIMING NOT ACCEPTED` (the device refused the timing write; the paste stops at its first hit, so set T OFF and paste again), `CHECK DEVICE`, `LANE CHANGED` or `LOCK READ FAILED`. `OLD HIT REMOVED, LANE, STEP` means a removed hit was not put back. The lanes involved are read again after the stop. The copy stays after the paste closes; a project or USB change refuses the paste. A copied melody bar can be pasted between the local Melody screen and the SEQTRAK melody screen in both directions; on SEQTRAK the target bar must be empty.

`Fn+1..0` mutes the internal tracks on every SEQTRAK screen (HUB, MELODY, DRUMS and this browser): `1`/`2` SYN-A/SYN-B, `3..0` the drum voices (SP12 swaps 9 and 0). Outside a hearing it is the normal global mute; the toast reads e.g. `KICK MUTED` / `KICK ON`. Key repeat is ignored; a draft, a modal or a running device write is not touched and nothing is sent to the SEQTRAK. Plain digits keep their meaning (part, lane, sampler pad).

The SEQTRAK drum view (`Alt+T`, DRUMS) has the same browser: `Alt+R`, `Opt` or `Aa` opens and closes it, with the same refusals (`STOP FIRST`, `WAIT FOR SYNC`, `CHECK DEVICE`); in the preview, writing and summary screens `Aa` and `Opt` do nothing. It follows the same rules for entering a group, resetting the variant and remembering the position. `Space` or `Tab` hears the selected rhythm on the SEQTRAK drum tracks, solo; the pattern stored in the SEQTRAK does not start and nothing is written to it (GroovePuter sends no MIDI Start, Stop or Clock for it, and the local drum sound is silent). `Up/Down`, `Left/Right` and `G` restage the heard rhythm at the next bar, `M` switches SOLO / WITH SONG, the state line shows `PENDING NEXT BAR`, `SOLO` or `WITH SONG`. While hearing in this browser, `1..0` (or `Fn+1..0`) mutes SYN-A/SYN-B and the drum voices for listening only: a muted voice sends no drum note to the SEQTRAK, the mute survives a change of rhythm, variant or group, and everything returns as it was when the hearing ends (the scene is not marked changed). Without hearing the toast says `SPACE HEAR, THEN 1-0 MUTE`; the footer shows `1-0 MUTE  M SOLO` while hearing. `Enter` stops the hearing first and shows the preview; writes start only when the transport has stopped. `Esc`, `Aa`, `Opt`, `Alt+T`, `[`/`]`, a lost USB link, a stop elsewhere and an external clock end the hearing.

### STEP SETTINGS (DRUMS)

`Alt+E` on the grid opens the window for the cursor cell (all selected cells with an area; the first cell of the area gives the value, and `MIXED` shows when the values in the area differ). Fields: `PROB` 0..100 in steps of 5; `TIMING` -23..23 ticks (minus earlier, plus later); `VEL` 1..127 in steps of 5; `FLAM/ROLL` OFF -> FLAM (a second hit 2 ticks later) -> ROLL (4 hits inside the step). A RETRIG, REVERSE or PITCH step effect is shown by name and is replaced by FLAM or ROLL. `Backspace` resets the selected field; `Ctrl+Backspace` resets all fields of the step (or of the selection). The window hint `L/R:SET  ENT/ESC:CLOSE` is unchanged. `Enter` or `Esc` closes; `Opt` is ignored while it is open. Each key press is one Undo step; `Ctrl+Z` takes back only the last press. A cell with TIMING other than 0 shows a small square in its top corner (left = earlier, right = later), visible only on a step that sounds.

### GENRE TAKE grid

Stop playback. On GENRE press `Tab` for GEN, set TARGET to TAKE and press `G`. The four-bar draft uses four consecutive free slots on the current page. SONG stays untouched. `Space` starts or stops the draft loop. The frame marks the cursor. The inverted bar heading and underline mark playback. Digits mute tracks.

Move with the arrows. `Enter` toggles KEEP (`#`) and OPEN (`.`). ALL selects a lane, a bar or the whole grid. `O` switches a bar OFF (`-`) or back on. Leave at least one bar on. `G` rerolls OPEN cells in ON bars. It draws new rhythms and melodic shapes from the recipe while preserving the harmony. A manual rhythm stays pinned. `DRUMS FIXED BY RECIPE` means the kit stayed the same. OPEN bass and lead still reroll. During playback `G` stops and restarts at the first ON bar.

`Ctrl+C` copies a cell or a BAR header. Move horizontally along the marked row. `Ctrl+V` copies the notes exactly and marks the destination KEEP, even across different chords. `Esc` cancels the copy.

`Tab` on a bar header or cell opens GENRE for that bar. Check the `TAKE BAR n` heading. Use Up/Down to choose RECIPE, RHYTHM, STYLE (P1/P2/P3) or LIVELY and Left/Right to change it. Enter on RECIPE opens the list. `=` follows the common setting. A recipe must belong to the same genre and preserve the TAKE harmony. An incompatible choice shows a warning and resets RECIPE to `=`. Press `G` to reroll only this bar's OPEN cells. The overrides last for this draft only.

`Tab` on the ALL column opens `TAKE ALL`. Edit GENRE, KEY, MODE and HARMONY here. On KEY use Left/Right for root, Enter to pick a scale, `M` for the next scale and `H` for harmony. Root and scale changes immediately transpose KEEP and OPEN bass and lead in every ON bar by scale degree. Drums stay unchanged. OFF bars catch up when switched on. Chromatic notes keep their offset from the nearest scale degree. Ties use the lower degree. A shorter scale uses its last degree for higher degrees. `CANNOT TRANSPOSE` leaves the previous key and notes intact if a root shift goes outside MIDI range. Use `G` only to reroll OPEN cells. While a TAKE draft is open, a key change keeps PLAY running: it does not stop playback or send MIDI Start or Stop.

In either scope, `Tab` or `Esc` returns to the same grid cell. The new key stays in effect for the next roll. `Ctrl+Z` in the draft discards the entire draft and restores the previous key.

`Esc` in the grid or keeping the last cell opens the summary. OPEN cells become rests and OFF bars are omitted. `X` discards, `Esc` goes back and `Enter` opens SONG placement. Choose a row with Up/Down or jump eight with Left/Right. `Enter` places the draft. If any row is occupied, `OVERWRITE ROWS n-m?` asks for confirmation. `Enter` replaces the row references, including Voice and STEPS overrides. The old patterns remain in their slots. `Esc` cancels and returns to the row cursor. Later rows stay put. The song extends as needed up to row 128. `Esc` at the cursor returns to the draft. Leaving the workflow discards the draft. `Ctrl+Z` in SONG undoes placement in one step.

## 6. SONG

Song rows refer to pattern/material slots. For Synth A/B, the saved slot descriptor decides whether playback uses Pattern or Melody.

Important controls include:

- `Up/Down`: Song row;
- `Left/Right`: move across Synth A -> Synth B -> Drums;
- `Q..I`: assign an existing slot;
- `G`: generate safe material and assign the selected cell;
- double `G`: materialize Synth A + Synth B + Drums for the current row;
- `Opt` on a Synth A/B cell: toggle that voice's source STEPS <-> MELODY;
- `Backspace`: clear the current/selected Song cell;
- `Ctrl+N` / `Ctrl+M`: insert / remove row;
- `Alt+J` while stopped opens GENRE with TARGET set to TAKE. Press `G` to draft. `Enter` in the summary goes straight to the original SONG row and asks `OVERWRITE ROWS n-m? ENT YES  ESC NO` before overwriting occupied rows. During playback the shortcut shows `STOP FIRST`.
- `F`: open FORM;
- `Alt+X`: global LiveMix, not a Song-local discard command.

A working Melody can keep sounding while being edited. ACCEPT/DISCARD belongs to the material/Synth ownership path; do not rely on the obsolete `Alt+X = DISCARD` wording from older documentation.

### FORM

FORM builds ordinary Song rows from existing material using an energy curve. Press `F` on SONG to open it.

- `Left/Right`: choose section;
- `Up/Down`: energy, in the order `SILENCE`, `DR`, `DR+A`, `DR+B`, `A+B`, `+B SPACE`, `FULL`;
- `Enter`: section length `4/8` bars;
- `N`: add a section;
- `Backspace`: delete a section;
- `1/2/3`: BUILD / DROP / WAVE curve. Opening FORM loads the form of the current genre (`FORM: <GENRE>`) when the genre changed since the last visit; your edits in the same genre are kept;
- `G`: insert generated form rows after the source block (selection, otherwise the TAKE at the cursor);
- `F` / `Esc`: back to the normal Song grid.

Energy is structural rather than a timbre macro: `SILENCE` is silence, `DR` drums, `DR+A` drums+bass, `DR+B` drums+lead without bass, `A+B` bass+lead without drums, `+B SPACE` adds the lead with a recurring rest, and `FULL` uses the full available arrangement including Voice. The inserted rows remain normal editable Song rows; one `Ctrl+Z` undoes the FORM insertion.

## 7. MATERIAL — the first-session composition page

MATERIAL exposes the generated-Phrase product workflow through:

```text
LENGTH
STYLE
TO
LAST ACCEPTED
```

The beginner model is:

```text
G  -> NEW TAKE
D  -> DEVELOP eligible fresh TAKE
R  -> MAKE ROOM when slots are exhausted
```

### First bounded development cycle

1. `Fn+M` -> MATERIAL.
2. Set `LENGTH 4B`.
3. Set `STYLE P3`.
4. Leave `TO APPEND` for the simplest workflow.
5. Press `G` for a fresh TAKE.
6. While that TAKE remains unedited and in the same source context, press `D`.
7. Listen through the resulting `DEVELOP + BREAK` or `BREAK ONLY` section.
8. `Ctrl+Z` removes the retained added cycle if you do not want it.

The current implementation intentionally supports a bounded first slice. It is better for the UI to say “make a fresh 4B P3 TAKE first” than to expose semantic/depth implementation vocabulary.

House Original and Club Groove support this cycle. The break clears the hats until a pickup into the returning riff. For Acid use SONG → F (FORM). Edited-source growth, repeated multi-cycle development and persistent development history also remain outside this slice unless a later version explicitly closes them.

### Make room

When `G` or `D` says `NO ROOM`, press plain `R`.

The automatic offer is limited to generated takes from the current session that:

- are no longer used by Song;
- have not been hand-edited;
- are not CURRENT/working/NEXT/Undo-protected material.

`Enter` allows those slots to be reused later; `Esc` cancels; `S` opens the expert slot-by-slot chooser. Granting permission does not erase material immediately.

## 8. MATERIAL BANK

MATERIAL BANK is the older capture/derive/write workspace and remains a separate expert page.

```text
1..4              Phrase A/B/C/D
Up/Down           1/2/4/8-bar length
Left/Right        preview saved Phrase bar
Ctrl+Left/Right   TO +/-1
Ctrl+Up/Down      TO +/-8
Enter             capture current Song region
D                 derive parent into selected slot
G                 generate connected material at TO
W                 INSERT before TO
Alt+W             REPLACE at TO
```

Clearing the whole Song is `Ctrl+Backspace`; `Alt+Backspace` on SONG only shows the hint `CTRL+BKSP CLEARS SONG`.

Fresh multi-row Phrase generation is STOP-only. Here `D` means derive, not the MATERIAL DEVELOP action.

## 9. PERFORM and external keyboard

PERFORM is a standalone live instrument: Cardputer keys work without a connected MIDI keyboard. `Tab` opens its tools; `Tab` and `Backspace` move between KEY / CHORD / ARP / RHYTHM / INPUT / LOOP. The selected row is edited with arrows and activated with `Enter` where the row offers an action.

KEY sets the live note range, scale, velocity and target. CHORD configures voicing and chord memory. ARP configures its pitch source (held notes, chord memory, current harmony or role), order, octave range, latch and behavior when harmony changes. RHYTHM configures the shared clock, gate, ratchet, Euclidean rhythm and chord strum. A row marked `N/A` is not active in the current configuration; the hint line explains the requirement.

LOOP holds the whole looper, nine rows (six visible, a scroll bar on the right): `LOOPER`, `REC`, `LOOP BARS`, `LOOP CH`, `NOTE LENGTH`, `HOLD LAYER`, `LAYER`, `MUTE LAYER`, `TO MELODY` (the last row). INPUT is one scrollable list (a scroll bar appears on the right when it is longer than the screen) with three groups, from top to bottom; the headings are not selectable:

- `--- MIDI IN ---`: `MIDI IN`, `LISTEN CH`, `SEND TO`, `PLAY AS`, `LEAD STYLE`. RAW plays incoming pitches unchanged; BASS, LEAD and CHORD interpret new notes using the current performance context. These choices transform newly played live notes; they do not rewrite a Pattern or an already-playing Song. `PLAY AS` and `LEAD STYLE` act only while `SEND TO` is PERFORM: with SYN A, SYN B or DRUMS they read `N/A` and the hint says `N/A: SET SEND TO TO PERFORM`. Without a published harmony, BASS and LEAD (SCALE, CHORD, VOICE) pull notes to the KEY scale (ROOT and SCALE set in KEY) and the hint reads `NO HARMONY: USING KEY SCALE`; a published harmony always takes priority.
- `--- HELPER ---`: `HELPER`, `REPLY BARS`, `REPLY CH`, `FREEZE RIFF`, `VARIATION`, `NEW RIFF IF`.
- `--- TILT ---`: motion control, see TILT below.

### LOOPER

`REC` chooses KEYS (pressed notes before Smart Play) or SOUND (live generated notes, including chords and arp). Select it before arming: it is locked during ARM, REC and DUB. Both modes store note starts and ends on a grid of 1/6 of a sixteenth (a 1/96 note, about 20 ms at 120 BPM); a recorded note lasts at least one such tick. SOUND therefore keeps arp rates 1/16T, 1/32 and 1/8T and the arp gate as played, and KEYS keeps the timing of the hands instead of pulling it to 1/16. Swing or strum offsets finer than one tick are not preserved, and two attacks of one pitch inside one tick are one note. `TO MELODY` still rounds every note to the 1/16 grid of the Melody (length at least one step), so a triplet or 1/32 line loses its rhythm there. The 192-event pool is shared by both layers and undo; an eight-bar 1/16 arp leaves room for 64 further events, after which new notes are dropped with a FULL notice. An eight-bar 1/16T arp is exactly 192 notes and fills the pool; a 1/32 arp fills it in six bars.
Playback can schedule up to 32 simultaneous notes per plan; denser same-step chords may lose notes. TO MELODY refuses exports with more than 128 events.

A MIDI looper on the live surface: `Z` records and dubs, `C` plays and stops, `V` undoes the last pass, `B` holds the active layer, `M` switches between layer 1 and 2, `Del` clears the active layer, `X` is panic (the loop stops, its notes are kept). `Ctrl+Z` goes to the looper while it has something to undo. `LOOP CH` is `DX ROUTE` by default (the loop plays on the channel and target of PERFORM DX; hint `DX ROUTE: SAME CH AS PERFORM DX`) or `CH1..CH16`; `REPLY CH` has the same `DX ROUTE` value. The counter `N/192` is brighter when `V` has something to undo, and an empty loop in IDLE shows `Z REC`. Looper toasts start with `LOOP:`: `LOOP: EMPTY, Z TO REC`, `LOOP: NO ROOM TO REPEAT`, `LOOP: FULL, NOTES DROPPED`, `LOOP: STOPPED, HELPER ON`, `LOOP: HELPER OFF FIRST`. The loop sounds only over MIDI, there is no internal sound; the first `Z` on the internal output shows a one-time toast `LOOP: DX ROUTE, NO INTERNAL SOUND`. When the keyboard target is DRUMS, `Z` refuses with `LOOP: N/A FOR DRUMS`.

`HOLD` (`B` or the `HOLD LAYER` row) keeps the active layer as it is: REC, UNDO and CLEAR are refused with `LOOP: HOLD, B TO RELEASE`. The chip `HOLD` is shown, the toast reads `LOOP: L1 HOLD ON/OFF` and the footer `[B]HOLD OFF`. It is not the same as ARP HOLD or CHORD HOLD.

### HELPER

The HELPER group replies over MIDI to what you play (`HELPER` OFF/ANSWER/DUET/RIFF; it was called PARTNER). The helper and the loop share one player and never play together: while `HELPER` is not OFF the LOOPER does not work, the `LOOPER` row shows `HELPER ON`, and `Z`/`C` show `LOOP: HELPER OFF FIRST`. Turn it off at INPUT > HELPER > OFF.

### TO MELODY

The last row of the LOOPER group. `Left/Right` picks synth A or B (default: GEN TARGET). The first `Enter` asks `REPLACE MELODY A WITH LOOP? ENTER`; a second `Enter` within 4 seconds replaces the Working Melody with the unmuted layers. Changing the synth, the number of bars or the MUTE mask cancels the confirmation. If that synth has an unsaved Working Melody the toast is `SAVE OR DISCARD A FIRST` and nothing is exported. On success: `MELODY A <- LOOP  CTRL+Z ON SYNTH A`; undo with `Ctrl+Z` on the synth page (NOTES tab). A third `Enter` does not open the synth page. Nothing is saved automatically; save with `Alt+Enter` on the synth page.

With MIDI input enabled and routed to PERFORM, CC80 controls ARP and CC81 controls LATCH: values 64–127 mean ON and 0–63 mean OFF. These are absolute commands, so a repeated ON value stays ON. LATCH ON is ignored while ARP is OFF. Other CCs remain unbound unless another explicit mapping is configured.

The PROJECT MIDI setup chooses the USB boot role (`COMPUTER`, `KEYBOARD`, or `OFF`), applied across the explicit reboot boundary. A connected keyboard adds physical keys and its supported velocity/controls; it is not required for the Cardputer performance workflow. KEY, CHORD, ARP and RHYTHM configuration is saved after a short quiet period and restored at startup. LOOPER and HELPER settings (and the recorded loop) are not saved between sessions; they last for the session only.

### MACRO

PERFORM > MACRO has four temporary macros and two rows: `CC LINK` and `RESET ALL`.
`TENSION`, `ENERGY`, `SPACE` and `MUTATION` each run from -100% to +100%; arrows move by 5%, `Enter` resets the one under the cursor. They change the notes that play (velocity, gate length, chance, pitch within the scale) and are not saved in the project or in MIDI export.

- `ENERGY` raises velocity (up to 80% of the room left below 127); negative lowers it and ghost-note chance.
- `SPACE` shortens gates at positive values and lengthens them (legato) at negative values; beats 2 to 4 may drop out; the bar start is kept.
- `TENSION` accents notes that lead into a close next note; negative removes the accent.
- `MUTATION` steps some notes to a neighbour in the scale; negative steps the other way.

`CC LINK` (`OFF` / `A` / `B` / `ALL`, arrows or `Enter`) sends a bounded part of the macros to the synths as CC, off by default: `TENSION` moves CUTOFF (and RESO when positive), `SPACE` moves REVERB and DELAY (SYNTH B in full, SYNTH A half on ALL), negative `ENERGY` lowers EXPRESSION toward 84. `RESET ALL` resets the four macros only, not the link.

### TILT (PERFORM > INPUT)

TILT turns the motion of the device into MIDI CC. `'` (apostrophe) switches it on and off from any page that does not use the key itself; the pose at switch-on is zero. It is always off after a restart. The offsets go to the synths on the wires chosen by `MIDI OUT`, over the value each controller already has, and the value returns when TILT is switched off.

The `--- TILT ---` group, below the HELPER group:
- `TILT TARGET`: which synth the offsets reach (A, B or ALL).
- `TILT SENS`: degrees of tilt for full scale (60 / 45 / 30 / 20 / 12; default 30).
- `TILT X`, `TILT Y`, `TILT Z`: the controller each axis drives (none, CUTOFF, REVERB, DELAY, ATTACK, RELEASE, VOLUME, PAN; default X = CUTOFF, Y and Z = none). Z is the yaw of the device from the gyroscope.
- `TILT ZERO`: makes the current pose the zero of X, Y and Z.

Target, zero and TILT on/off are per session. `SENS` and the axis choices are kept in `/grooveputer/grooveputer_tilt.txt` on the SD card and shared by all projects.

### Words on the screen

- `FEEL`: timing and strength of the hit (the FEEL page 3/3, and part G on DRUMS).
- `SOUND`: the timbre (the DRUMS tab "DRUM SOUND", SOUND on the synths).
- `HOLD`: holding a looper layer (`B`); not the same as ARP HOLD or CHORD HOLD.
- `HELPER`: the partner (reply, duet, RIFF; the old LOOP mode is now called RIFF).
- `DX ROUTE`: the loop plays on the channel and target of PERFORM DX.
- `P1`/`P2`/`P3`: the levels of the generation style.

## 10. MIDI Player and HUB MIDI

Open MIDI Player with `Alt+P`.

On MIDI Player, `Fn+1..9` mute tracks and `Fn+0` does nothing, so use `Alt+digit` to jump away: `Alt+0` opens PROJECT, `Alt+7` opens the TEMPO overlay over the player, and `Alt+8` stays on the player.

Core controls include:

- `Space`: MIDI transport;
- `1..9`: physical-track mute;
- `U`: physical mute mixer;
- `I`: channel inspector;
- `S`: structural inspector / mark loop A in loop context;
- `E`: mark loop B;
- `D`: performance/throughput panel;
- `H`: Player <-> HUB MIDI;
- `M`: RAW / SEQTRAK routing mode;
- `C`: clock source;
- `T`: tempo mode;
- `L`: loop `OFF -> SONG -> A-B -> OFF`;
- `R`: restart file;
- `X`: SMF-owned note cleanup/panic.

A-B loop marks are bar-based. Without explicit marks, A-B starts as a four-bar loop from the playhead. A new file clears the marks.

### HUB MIDI

With a loaded MIDI session:

- `Up/Down`: select projected physical layer;
- plain `Left/Right`: change route immediately (`AUTO`, `CH1..CH10`), including during PLAY;
- `Fn+Left/Right`: physical-track level;
- `Enter` or `1..9`: mute/unmute;
- `S`: solo;
- `L`: cycle the player loop mode; `A` marks its start and `E` marks its end;
- `0`: all MIDI tracks on;
- `O`: show which tracks occupy the SEQTRAK outputs;
- `Y`, then `Y`: GRAB the selected layer into a Working Melody while paused;
- `H`: return to Player.

GRAB uses the player's A-B loop when present; otherwise it takes the current GEN LENGTH window from the current bar. The GEN TARGET chooses Melody A or B. The first `Y` previews what will be taken and where; the second performs the grab. On the destination Synth page, `Ctrl+Z` undoes it.

Route changes invalidate stale queued events from the previous destination and perform scoped cleanup rather than forcing a global panic.

### MIDI OUT: USB, DIN or both

PROJECT > MIDI > `MIDI OUT` chooses which wires carry GroovePuter's outgoing MIDI: `USB`, `DIN` or `USB+DIN`. `Right` and `Enter` step forward USB -> DIN -> USB+DIN -> USB; `Left` steps back. The default is `USB+DIN`, for a new project, after Clear Project and for older project files that do not have the setting. The choice is part of the project: Save or Save As keeps it, and loading a project applies it.

The Grove port (DIN) carries the same stream as USB: notes on the active Device Profile's channels (for example CH8/CH9 on `SEQTRAK`, CH1/CH2 on `GM`/`FM-1`/`CIRCUIT`, CH3 on `S-1`, CH4 on `P-6`), plus clock and Start/Stop (and Continue/SPP where the active profile allows them). The choice affects only outgoing MIDI; MIDI input and clock follow over USB or DIN work in every mode. When a wire is switched off, it receives Stop and then All Notes Off (CC123) on all 16 channels, so a synced device stops and no note is left sounding. A wire switched on during playback gets notes at once, but no clock or Continue until GroovePuter's next Start: a synced device on it starts in time with the next Start instead of running from an unknown position. In `DIN` mode a missing USB host is not a wait state: the MIDI Player keeps playing to DIN.

To play an FM-1, Roland S-1, Roland P-6, Circuit Tracks, or another synth with a DIN or TRS MIDI input, plug an M5Stack Unit MIDI (or a similar Grove UART-to-MIDI adapter) into the Grove port and connect its MIDI OUT to the synth with a DIN cable or the TRS adapter that the synth expects.

### Device Profiles: what they cover (and what is SEQTRAK-only)

| Profile (`PROJECT → MIDI`) | Preferred Wire | Synth A / B / DX | Drums | Transport TX | GENRE Sound Presets | Hardware Status |
| --- | --- | --- | --- | --- | --- | --- |
| `SEQTRAK` | USB | CH8 / CH9 / CH10 | CH1–CH7 (note 60) | Clock, Start, Stop (+ RX follow) | Yes | `TESTED` (baseline MIDI) |
| `GM` | USB / DIN | CH1 / CH2 / CH3 | CH10 GM notes | Clock, Start, Stop, Continue, SPP | Yes | Unverified |
| `GENERIC` | USB / DIN | CH1 / CH2 / CH3 | Off | Clock, Start, Stop | No | Unverified |
| `REAPER` | USB | CH2 / CH4 / CH3 | CH1 GM notes | Clock, Start, Stop, Continue, SPP | Yes | `LIKELY` (not tested) |
| `FM-1` | DIN | CH1 / CH2 / CH3 | Off | Clock, Start, Stop | Yes | `BRIDGE REQUIRED` (not tested) |
| `S-1` | DIN | CH3 / CH4 / CH3 | Off | Clock, Start, Stop | Yes | `BRIDGE REQUIRED` (not tested) |
| `P-6` | DIN | CH4 / CH3 / CH4 | CH11 (notes 48–55) | Clock, Start, Stop | No | `BRIDGE REQUIRED` (not tested) |
| `CIRCUIT` | DIN | CH1 / CH2 / CH3 | CH10 (notes 60/62/64/65) | Clock, Start, Stop | No | `BRIDGE REQUIRED` (not tested) |

What a non-SEQTRAK profile **does** today:

- Routes GroovePuter's own patterns (`SYNTH A`, `SYNTH B`, `DRUMS`, `PERFORM`) to the target's default MIDI channels and drum notes without requiring manual per-voice channel setup.
- Suppresses Yamaha-specific SysEx, Yamaha receiver-mode `CC26`, and `EQ HI/LO` (`CC20/21`), and gates `Continue`/`SPP`/`GENRE` presets safely to match the device's transport/CC profile.

What does **not** carry over from SEQTRAK to other devices:

- **SEQTRAK Studio screens (`HUB`, `MELODY` Roll/List, `DRUMS` 7-lane hardware pattern editor on `Alt+T`) work ONLY with `SEQTRAK`.** They depend on Yamaha SEQTRAK SysEx and are hidden on all other profiles. For `FM-1`, `S-1`, `P-6`, `CIRCUIT`, `REAPER`, `GM`, and `GENERIC`, GroovePuter acts as the sequencer/controller using its standard `SYNTH A/B`, `DRUMS`, `PERFORM`, `SYNTH A/B MIDI`, `GENRE`, and `MIDI PLAYER` pages.
- **`SYNTH A/B MIDI` uses the shared 9 standard CCs** (`CUTOFF`, `REVERB`, `DELAY`, `RESO`, `VOLUME`, `ATTACK`, `RELEASE`, `PAN`, `EXPR`) on every profile; per-synth custom CC tables (for example Roland P-6 granular CCs or Circuit Tracks macro/filter CCs) are not wired into that page yet.
- **`MIDI PLAYER` UI still offers only `SEQTRAK` / `RAW` routing modes** in `H` / `M`; per-profile SMF routing maps exist in the routing layer (`src/midi/smf_routing.h`) for future Player integration.
- **Physical verification:** non-SEQTRAK profiles (`REAPER`, `FM-1`, `S-1`, `P-6`, `CIRCUIT`) were built from vendor manuals and community references and have not yet been accepted on Cardputer hardware.

## 11. Save and Undo

Project Save/Load lives on PROJECT. It is distinct from Synth `Alt+Enter`, which ACCEPTs working material.

PROJECT > New opens the NEW PROJECT dialog with a random name. Type a name and press `Enter` to create the blank project; `Esc` creates nothing. A name that already exists is refused (the dialog stays open), so New never overwrites a saved project.

`Ctrl+Z` is the public global Undo chord for the current bounded retained edit. GroovePuter intentionally does not pretend to provide an unlimited DAW-style history. Undo is single-level: it takes back only the last press (for example one STEP SETTINGS change), not the whole series of presses.

After a meaningful first session, save and reload once to confirm that the project, material descriptors and Song references return together.

## 12. Export MIDI

Open **PROJECT → SCENES**, select **Export MIDI**, and press `Enter`. Stop playback
before exporting. GroovePuter writes the selected committed Song and saved project
tempo to a uniquely named Standard MIDI File in the SD card's `/grooveputer/midi` folder.

The file contains separate conductor, Synth A, Synth B and Drums tracks. It uses the
currently applied MIDI profile's Pattern role routes; changes marked for the next
boot are not used. Temporary Performance macros are not committed by export.
Conditional/probability notes are exported as always-on notes with a track marker.
Voice audio, drum effects and internal drum automation are reported as omissions;
they are not rendered into audio or represented as ordinary pitched MIDI events.

If export fails, no final-name MIDI file is reported as successful. Keep the project
file for editing; SMF is an interchange copy of the committed Song.

## 13. Help strategy

Use documentation in this order:

1. on-screen footer;
2. `Alt+H` page-aware help;
3. [`docs/user/QUICKSTART.md`](docs/user/QUICKSTART.md);
4. [`src/ui/docs/keys.md`](src/ui/docs/keys.md) for the complete key map;
5. [`docs/user/MIDI_SETUP.md`](docs/user/MIDI_SETUP.md) for output profiles and export boundaries;
6. [`docs/user/TROUBLESHOOTING.md`](docs/user/TROUBLESHOOTING.md) for common failures;
7. this manual for workflow detail;
8. research/architecture documents only when investigating implementation or design history.

The goal is that a musician reaches a first useful result before needing levels 4-6. The GEN, FORM and GRAB controls stay optional until the musician asks for more control over target, form or captured MIDI material.

### Recovery screen after a freeze

The device resets by itself only when the UI loop is blocked or starved for about 12 seconds. After such a reset, the next start shows a recovery screen before the normal one. Its headline is `RECOVERED FROM A FREEZE` (`A CRASH` after a firmware panic, `BROWNOUT` after a power dip). The screen also lists the last stage the program reached (for example `Stage: scene load: apply`), its sub-step, the time since boot at that stage, the free and largest heap blocks, and, during an audio wait, one `AUDIO` line: how many audio blocks ran during the wait, and whether a pause was requested (P) and taken (A).

Press any key to continue. Without a key press the screen continues by itself after 60 seconds.

Boot-loop guard: after two failed starts in a row, the next start does not restart itself if it stops before the recovery screen can appear. If the device then stays blank or frozen, switch it off and on.

Two cases do not show this screen:

- A full power loss (battery removed, power cut with no reset in between) shows no report.
- Keys that stop responding while the screen keeps changing is a different problem: the UI loop is running, so the watchdog does not reset. Report it with what you were doing.

If the screen shows `COREDUMP SAVED: <task> PC 0x...`, a crash dump of this firmware is kept on the device for the developer, with the task and address where it faulted. You do not need to do anything with it. Send a photo of the screen with what you were doing and the firmware version. Release builds have no serial log, so the photo is the only record of where it stopped.

## 14. Build / install boundary

The released image is the one attached to the GitHub Release `v0.9.38`. Its files, install
steps and known limits are in the [release notes](docs/releases/0_9_38_RELEASE.md). Do not treat an arbitrary
development build as a released image.

The product build enables TILT (`-DGROOVEPUTER_TILT=1`) and the selectable USB role
(`CDCOnBoot=default`); `.github/workflows/release.yml` holds the exact settings.

## 15. Product boundary

The first-user facade is an onboarding layer, not permission to reopen the musical architecture.

Do not add speculative lineage, genre or generation subsystems merely to improve onboarding. If first-user observation proves a specific musical or runtime gap, open the smallest evidence-backed follow-up.
