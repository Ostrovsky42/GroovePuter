# GroovePuter Manual — v0.9.78-dx.15p.2

**Instrument Polish · M5Stack Cardputer ADV**

**[DX MIDI track](#dx-midi-track)** · Press `Fn+3` to add an external part, then `Fn+6` to assign it in SONG. You can edit, save and [export](#12-export-midi) with `NO ROUTE`. Use Save As before experimenting. Older firmware can discard DX edits when saving. [DX hardware checks](docs/testing/DX_MIDI_11.ru.md).

Make a beat with the built-in instruments, arrange it in SONG and save it to microSD. You can also edit a Yamaha SEQTRAK over USB or record live MIDI in REAPER. Start with a writable card and a backup of any projects you want to keep.

This build still needs [hardware checks](docs/releases/INSTRUMENT_POLISH.md#one-hour-physical-acceptance). For SEQTRAK, use a copy of the Yamaha project. Individual edits can write directly to the instrument.

[First five minutes](docs/user/QUICKSTART.md) · [Быстрый старт](docs/user/QUICKSTART.ru.md) · [All shortcuts](src/ui/docs/keys.md) · [Install and update](#14-install-and-update)

| I want to… | Go to |
| --- | --- |
| Generate a groove and shape it | [GENRE, GEN and FEEL](#3-genre-gen-and-feel) · [MATERIAL](#7-material--the-first-session-composition-page) |
| Edit notes or drums | [Synth](#4-synth-a--synth-b) · [DX](#dx-midi-track) · [Drum grid](#5-drums) · [Rhythms](#rhythm-browser) |
| Arrange a song and try a variation | [Song and JAM](#6-song) · [Song controls](docs/SONG_PAGE_QUICKSTART.md) |
| Connect another instrument | [MIDI Health](#midi-health) · [MIDI setup](docs/user/MIDI_SETUP.md) · [SEQTRAK melody](#linked-seqtrak-melody) · [SEQTRAK drums](#seqtrak-drum-edits) · [Studio keys](keys_sheet.md) |
| Save or move to a DAW | [Save and Undo](#11-save-and-undo) · [Record in REAPER](#record-live-midi-in-reaper) · [MIDI export](#12-export-midi) · [Troubleshooting](docs/user/TROUBLESHOOTING.md) |

## Play your first four bars

1. Insert the card before switching on. Wait for the splash screen to clear. GroovePuter can reopen the previous page. Press `Alt+0` for PROJECT and use `Tab` to find DEVICE. Start with **Main Volume** low and raise it as you listen.
2. In PROJECT → SCENES, [save any work you want to keep](#11-save-and-undo). Select **New**, press `Enter`, choose a name and press `Enter` again. Leave external MIDI equipment disconnected for this first pass. Open TEMPO with `Alt+Y`, select CLOCK with `Down` and choose INTERNAL with `Left`. Close with `Esc`.
3. Follow [Develop a four-bar take](#develop-a-four-bar-take) through step 3. In a blank Song, `G` on MATERIAL fills rows 1–4. Press `Space` to listen and again to stop.
4. For a variation, press `D` on MATERIAL before editing those bars. Open SONG with `Alt+6` to see the result. If only one pattern repeats, check [Song mode](#6-song).
5. Stop, choose **PROJECT → SCENES → Save** and press `Enter`. Reopen the project with **Load Scene** to check the arrangement. Choose **Export MIDI** to make a separate file for a DAW.

## 1. Workflow map

```text
PERFORM:  MIDI KEYBOARD -> MIDI PLAYER
GENERATE: GENRE -> FEEL
HUB:      OVERVIEW -> SYNTH A -> SYNTH B -> DX -> DRUMS
SONG:     SONG -> MATERIAL -> MATERIAL BANK
PROJECT:  save/load -> MIDI setup -> Export MIDI
SETTINGS: PROJECT / SETUP
```

### Navigation

- `Fn+M`: workspace launcher;
- `Fn+Tab`: next workflow;
- `[` / `]` usually move between pages in a workflow. To reach MATERIAL from SONG, use `Fn+M → SONG → MATERIAL`.
- `Fn+[` / `Fn+]`: previous / next workflow;
- `Alt+H`: page-aware on-device help;
- `Alt+V`: GENRE;
- `Alt+P`: MIDI Player;
- `Alt+X`: LiveMix;
- `Alt+U` opens LIVE CONTROL on project pages. `Ctrl+1..0` toggles temporary mutes. Hold `1..0` for solo or `Q/W/E/R` for a macro punch. Release to restore the preceding mix or macro values. Closing the panel or leaving the page clears temporary overrides. Use `Space` for normal transport and `Alt+Space` for emergency Panic.
- `Fn+digit` controls local mutes inside SEQTRAK Studio. In OVERVIEW, `Alt+T` takes the selected channel to HUB. In SONG, `Alt+T` stores marker 4.
- Hold `Alt` or `Fn` and press a digit to jump to a page. Use `1` for SYNTH A, `2` for SYNTH B, `3` for DX, `4` for DRUMS, `5` for HUB OVERVIEW, `6` for SONG, `7` for PERFORM, `8` for MIDI PLAYER, `9` for GENRE and `0` for PROJECT.
- **Project mutes.** In HUB OVERVIEW (`Fn+5`), press a plain key to mute or restore a track. `1` and `2` control A and B, `3` controls DX and `4` through `0` control the seven drum lanes. An underline marks a mute. The key may still flash when a step plays. If A or B goes silent, look under `1` or `2` before changing a MIDI setting.
- **Local controls.** LIVE CONTROL, rhythm audition and Studio’s `Fn+digit` follow the same order across all kits. In HUB, `-` / `=` adjust level, `Ctrl` with either key changes BPM by 1 and `Alt` by 5. DX has no separate level control. In NOTE ENTRY and PERFORM, `-` still lowers the octave.
- `Alt+Y` opens TEMPO. A page shortcut closes the panel and opens the selected page. On MIDI PLAYER, plain `1..9` mute tracks outside the file browser.
- `Alt+M` switches between playing the arrangement (`Song: ON`) and repeating the selected patterns (`Song: OFF`).
- `Alt+\`: switch between the `CLEAN` and `CYBER` themes.

`Alt+V` opens GENRE directly. In `Fn+M`, use up/down to choose a workspace, left/right to choose its page and `Enter` to open it. Find GENRE under GENERATE. Find MATERIAL and MATERIAL BANK under SONG.

### Screens and themes

Press `Alt+\` or choose **PROJECT → DEVICE → Theme**. CLEAN highlights the selection in orange. CYBER uses cyan for A, pink for B, purple for DX and yellow for drums. These emulator captures predate the DX column. In SONG, look for DX between B and DR in ALL view.

| SONG in CLEAN | The same arrangement in CYBER |
| --- | --- |
| ![SONG in CLEAN](docs/screenshots/0.9.78-dev/clean-song.png) | ![The same arrangement in CYBER](docs/screenshots/0.9.78-dev/song.png) |

The English and Russian A5 manuals in the release package include a page index and a walkthrough from a blank project to MIDI export. The screenshots here use the same 240 × 135 interface. Yamaha and MIDI Player examples use simulated input. REAPER examples use a virtual MIDI port.

### Compatibility page IDs

Older saved page names open the following screens.

```text
GENERATION -> FEEL
TEXTURE    -> FEEL
Synth A SOUND -> SYNTH A
Synth B SOUND -> SYNTH B
```

There is no active standalone GENERATION, TEXTURE or SOUND workflow page. Every synth has [LOCAL and MIDI controls](#local-and-midi).

## 2. First-session keys

```text
Space     PLAY / STOP
Fn+M      choose GENRE / MATERIAL / other workspace
G         generate the thing on screen
D         DEVELOP on MATERIAL
Ctrl+Z    undo the last retained edit
Alt+H     help for this page
```

These shortcuts depend on the page. With an external MIDI clock, `Space` mutes or restores GroovePuter while the external device controls playback. Use `Alt+Space` for emergency note release.

### `G` — Generate the thing you are looking at

- On GENRE, generate the target shown beside `G`.
- Synth A/B: generate that selected Synth lane when NOTE ENTRY is off;
- DRUMS: generate drums;
- SONG: generate/assign material in the selected Song context;
- MATERIAL: create a TAKE at the displayed destination.

### What D does on each page

`D` develops a fresh take on MATERIAL, derives material on MATERIAL BANK and repeats a linked row in SONG. On a synth it [varies the current part](#develop-a-synth-part-with-d). In MIDI Player it opens [MIDI Health](#midi-health).

## 3. GENRE, GEN and FEEL

Choose a style and recipe in GENRE, decide which part to generate in GEN and shape timing and velocity in FEEL. To change the sound of a synth, press `Tab` from NOTES. On A/B press `Enter` for MORE.

### GENRE 1/3

| Electro Funk at 124 BPM | Choose what G changes |
| --- | --- |
| ![Electro Funk at 124 BPM](docs/screenshots/0.9.78-dev/genre.png) | ![Choose what G changes](docs/screenshots/0.9.78-dev/gen.png) |

Open GENRE with `Alt+V` and read the line beside **G**. It shows what the next press will generate. Use `Tab` to change the target in GEN and `Esc` to return.

| G target | What changes |
|---|---|
| `STEPS 1B` | Replace one bar of drums and both synths. To keep the beat, set DRUMS to KEEP in GEN and check for `KEEP DRUMS` beside G. |
| `MELODY A` or `MELODY B` | Write a phrase to that synth's Melody. Drums and steps stay intact. `SLOT` means the length depends on a saved Melody that has yet to load. |
| `TAKE 4B` | While stopped, preview a four-bar [draft](#genre-take-grid) before choosing what to put in SONG. |

Use `Up/Down` to choose a field and `Left/Right` to change it. `*` marks a genre, recipe, rhythm or harmony choice that differs from the active scene. While editing, `SCENE` identifies the current genre and recipe. A fixed rhythm displays its name in place of `AUTO`. `P` cycles [STYLE](#p1--p2--p3). On KEY, `Left/Right` changes the project root and `M` changes the scale. Both take effect immediately.

**Enter can replace steps even when G shows MELODY or TAKE.** On RECIPE it opens a list and on KEY it opens the scale list. In a list, `Enter` confirms and `Esc` cancels. On the other GENRE rows and anywhere in GEN, `Enter` runs APPLY and sends a [sound preset](#sound-presets-seqtrak-gm-reaper-fm-1-s-1) when available.

On any GENRE row except KEY, `M` cycles APPLY. `+SOUND` marks an available preset sent when Enter applies this choice. `Profile only` keeps existing steps. `New steps` replaces one bar using the STEPS drum setting. Check the APPLY row for `ALL` (drums and both synths) or `KEEP DR` (synths only). The BPM option also sets the displayed tempo. `G` on STEPS generates even in `Profile only` and follows the BPM option. `G` on MELODY or TAKE leaves tempo alone.

`SUGGESTED` gives the genre’s recommended BPM. `!` means the project tempo falls outside the genre’s range. Browsing leaves BPM unchanged. With playback stopped, new steps take effect immediately. During PLAY, `QUEUED` means the new steps will start at the next bar.

Harmony strategy: the `KEY` row ends with `H:LEGACY`, `H:AUTO` or `H:GRAPH`; `H` on `KEY` opens `HARMONY SELECT` with `LEGACY / AUTO / GRAPH`; the choice is applied by `G` or `APPLY`, and leaving GENRE before that drops it with `H:<choice> NOT APPLIED: STILL <current>`. `LEGACY` keeps the genre's own progression source. `GRAPH` builds the harmony for the next generated Take from a graph (below). `AUTO` picks `GRAPH` for each next Take when the current genre and scale support it and `LEGACY` otherwise. If the current genre, scale, or home chord cannot be represented by the bounded materializer, `GRAPH` is not offered in the list. New projects and `PROJECT RESET` start on `AUTO`. A saved project keeps the strategy it was saved with; a project saved before `AUTO` existed opens as `LEGACY`. This setting affects newly generated material. It does not reinterpret notes in a Take that is already playing.

`GRAPH` builds harmony from the selected genre policy, a deterministic song variation, the current harmonic state, and legal neighbors. The generated harmonic events are saved with their exact Synth A/B participant identities so later Song operations can keep the same meaning. `BREAK` may still be conservative for styles such as Acid, Jungle, and DnB. A bounded route that cannot satisfy the request is rejected with its source material preserved.

`GRAPH` is available in every genre. Each genre borrows the harmonic profile that suits it: Acid → Acid, Synthwave → Synthwave, Darksynth → EBM, Electro → Electro, Rave → Jungle, Dub/Reggae → Dub Techno, Trip-Hop → Chillout, Breaks → UK Garage, Chip → Synthwave, House → Deep House, Techno → Dub Techno, Hip-Hop → Hip-Hop, Funk/Soul → Salsa, UK Garage → UK Garage, Drum&Bass → DnB, Lo-Fi → Lo-Fi. Four variants have their own profile: Psytrance (Rave) → Acid, Drum&Bass (Breaks) → DnB, Footwork (Breaks) → Footwork, Lo-Fi House (Lo-Fi) → Deep House; all other variants, `Corpus` included, use their genre's profile. The profile limits the scales. Acid, Electro, Darksynth (EBM), Rave (Jungle), Dub/Reggae and Techno (Dub Techno), Drum&Bass (DnB), Funk/Soul (Salsa) and the variants Psytrance (Acid), Drum&Bass (DnB) and Footwork (Footwork) of Breaks allow MIN, MAJ, DOR, PHR and MIX, so on LYD and LOC these genres have no `GRAPH` and `AUTO` uses `LEGACY`. Pentatonic and chromatic scales have no `GRAPH` in any genre. A project saved with `AUTO` in a genre that had no `GRAPH` before gets `GRAPH` harmony on its next `G`.

### Recipes of each genre

The `RECIPE` row lists the drum recipe of the genre first, then (in six genres) the melody recipe, then `Original` and the other recipes. A genre you select with `Left/Right` starts on its drum recipe; the genre the scene already plays comes back with its own recipe. Saved projects keep the recipe they were saved with.

- A **drum recipe** supplies its own beat. Bass and Synth B start from the genre’s `Original` patterns.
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

Older projects may use the names `Corpus` for a drum recipe and `Corpus+` for a melody recipe.

### House: `Club Groove`

In Original and Club Groove, `G` chooses a piano bass, organ stab or deep offbeat idea. P1 keeps a steady pattern. P2 changes pickups and replies. P3 redistributes the syncopation between the bass and Synth B. LIVELY controls density separately. To hear a longer phrase, [develop a four-bar take](#develop-a-four-bar-take) before editing. For a take you have already edited, use `F` in SONG to open [FORM](#form).

At P3 with NORMAL or LIVELY, one Synth B reply can ring for an extra step.
The two kits reserve room for both kick patterns. KEEP drums uses the retained kick.
Compare the openings and the replies with A locked. CALM skips this extension.

`Club Groove` starts with the same bass and Synth B patterns as `Original`. The two kits can lead to different replies from Synth B, especially at P2 and P3. Listen for these changes in the drums when you press `G` on MATERIAL, GENRE or the TAKE grid.

- the kick plays four on the floor in every bar; a take may add a few extra kicks taken from a corpus of real House tracks;
- the clap (sometimes clap with snare, rarely snare alone) sits on beats 2 and 4, sometimes with a pickup; some phrase ideas end a 4-bar phrase with a short snare roll (never in `CALM`);
- on MATERIAL and GENRE each `G` picks one of six hi-hat patterns (open off-beat, eighths, sixteenths) and the next `G` picks a different one; the TAKE grid also reaches all six on P2 and P3 at NORMAL. Exception: P1 at NORMAL liveliness plays the plain pattern (four kicks, open hat on the off-beats, no extra kicks or pickups); CALM never adds kicks.

The kick comes from measurements of real tracks; the clap and hi-hat patterns are written from genre knowledge. On those three paths the Rhythm row does not change these drums. `G` on the DRUMS page still builds the usual House drums for any Variant. Keys are the same as for every Variant.

### Choosing a second take

Start with P1 for the original figure. Set LIVELY to NORMAL and compare P2 and P3 with the same recipe and key. In the [TAKE grid](#genre-take-grid), use `Enter` to lock the parts you want to keep, then `G` to reroll the rest. BASS is Synth A and LEAD is Synth B. A fully locked grid stays unchanged.

| Genre | Keep | Listen for |
|---|---|---|
| House | A | In Original and Club Groove, a B reply can ring one step longer at P3. CALM skips the extension. |
| Techno | Drums | In Original and Warehouse, a secondary bass attack can move and the stab can arrive later at P3. The opening figure returns in bar three. |
| UK Garage | Drums | Compare the last bass pickup and answering stab in Original and 2-Step. Skippy Stabs also varies the answer at P3. Set swing in FEEL. |
| Acid | Drums and B | P2 accents an interior attack. At P3, adjacent notes of different pitches can glide within a chord. Chicago Jack favours the sixteenth before the beat and Rolling Acid the one after it. |
| Dub/Reggae | A | A quiet offbeat can answer a short stab. P3 can leave a rest in a busy skank. A silent B stays silent. |
| Drum & Bass | Drums | The kick guides sub-bass lengths and pickups. Atmos favours long notes and a soft second attack, Funk shuffled pickups and Neuro shorter gates. |
| Breaks | Drums | P2 can extend a bass attack by a sixteenth. P3 can delay a secondary attack into a gap before the kick. The opening and existing pickup stay put. |
| Hip-Hop | A | Listen for a clipped ending or a quieter B reply. P3 can repeat a two-note fragment if the chord and space allow. Sample Loop keeps single-note echoes. |
| Funk/Soul | Drums | Original favours a bass attack before the kick and Pocket an answer after it. The second bar reverses the preference. |
| Synthwave | A | At P3 the end of a held B note can become a soft second attack in bar two. Neon Lead keeps the long line. |
| Darksynth | Drums and B | Compare a connected bass pulse at P2 with a short rest at P3. Night Drive favours a response just after the kick. |
| Electro | Drums and B | P3 can move an interior bass attack by one step within the chord, even on a single GENRE loop. In a dense four-bar phrase, bar two can leave a rest and bar four can answer differently. The opening attack stays put. |
| Rave | Drums and A | A longer B stab at P2 can become a softer repeat at P3. Compare Psytrance after the beat with Break Rave before the kick. |

Lock A to keep the bass steady. A reroll can try up to 20 alternatives for an open cell.

### Hearing changes on repeated G

Choose GENRE, Original, NORMAL, and P2 or P3. Solo **B** and press `G` several times on **STEPS** without changing the key. Bring back A and drums to check where the reply lands. Start with P1 to hear the starting pattern.

| Listen on STEPS | What can change in B |
|---|---|
| Techno | A single stab can turn into a pedal, a pickup or an answer across the half-bar. Warehouse shares this vocabulary. |
| Dub/Reggae | At P2 a fuller offbeat pattern answers on the root or fifth. At P3 listen for dry gaps, a third or seventh and a softer delayed repeat. |
| Trip-Hop | One cut stays strong while a quieter slice moves toward its start or end. Smoke keeps its own motif. |
| Acid, Breaks | Acid glides between notes or holds a stroke. Breaks pushes a chord stab ahead of the beat. |
| Hip-Hop, Funk/Soul, Drum & Bass | Listen for a clipped sample tail, a muted upstroke or a stab that makes space for the snare, respectively. |
| Synthwave, Darksynth | Follow the rise into a sustained note, or compare a low counter-riff against a fixed pedal. |
| Rave, Chip, Lo-Fi | Check the chord tone in a repeated stab, the order of a fast arpeggio or the moment a held note releases. |

**TAKE** works differently. In House and Electro, listen across bars 1–2 and 3–4, then let bar 4 loop into bar 1. The reply can move an octave to meet its neighbours. In UK Garage the pickup in bars 1 and 3 can move instead. A locked bar supplies a reference and stays in place. A pause can carry the transition into the next sounding bar. The internal synth folds very high notes into its range, so the contour can differ over external MIDI.

Techno also develops the opening of an open TAKE. Synthwave, Darksynth, Rave, Chip and Lo-Fi can develop new takes and selected open cells. Compare a fresh take with another press inside the existing one. The new cuts for Dub/Reggae, Trip-Hop, Acid, Breaks, Hip-Hop, Funk/Soul and Drum & Bass apply to STEPS. Individual recipes can retain their own phrases.

In House and Electro, compare two- and four-bar takes with `G` on MATERIAL. For a longer House section, [develop a fresh four-bar take](#develop-a-four-bar-take).

### Techno: `Warehouse`

`Warehouse` starts with the same bass and Synth B patterns as `Original`. The ostinato can answer the bass with different notes or timing at P2 and P3. Listen for these changes in the drums when you press `G` on MATERIAL, GENRE or the TAKE grid.

- the kick plays four on the floor in every bar; a take sometimes adds a pickup on one of the last two sixteenths (steps 15 or 16) or a double kick on the third beat;
- the clap is not always there: a take plays it on 2 and 4, on 4 only, on 2 and 4 with a pickup, or leaves it out; mostly clap, sometimes clap with snare or snare alone; no fills;
- five hi-hat patterns (sixteenths around an open off-beat, straight sixteenths, open off-beat only, eighths, dense sixteenths); on MATERIAL and GENRE the next `G` picks a different one; the TAKE grid uses all five, picked at random;
- percussion on the rim track in most takes (three patterns, or none); LIVELY always plays it.

Exception: P1 at NORMAL liveliness plays the plain pattern (four kicks, clap on 2 and 4, open hat on the off-beats, no percussion); CALM plays four kicks and the backbeat on 2 and 4, without percussion.

All `Warehouse` drums are written from genre knowledge: the kick of real Techno tracks could not be measured reliably. On those three paths the Rhythm row does not change the drums; `G` on the DRUMS page still builds the usual Techno drums. Keys are the same as for every Variant.

### Drum recipes of the other genres

The drum recipes below use the same starting bass and Synth B patterns as `Original`. The kick and recipe can shape the response at P2 and P3 as described [above](#choosing-a-second-take). Five hi-hat patterns per genre: on MATERIAL and GENRE the next `G` picks a different one; the TAKE grid uses all five. Percussion goes on the rim track (or is left out); LIVELY always plays it. P1 at NORMAL liveliness plays the plain pattern of the genre; the end-of-phrase roll, fill or pickup still plays there, except in Electro, Breaks and Trip-Hop (Acid has none). CALM plays the plain kick and backbeat without percussion and without fills. LAID BACK and PUSH/PULL do not move these drums.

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
- LENGTH sets 1, 2, 4 or 8 bars for MATERIAL and an empty one-bar Melody. On MELODY the field shows the `REQUEST`. Check the line beside `G` for the actual length. A Melody with notes or more than one bar keeps its own length. STEPS stays at one bar and a GENRE TAKE draft stays at four.
- LIVELY controls density independently of STYLE. Choose `CALM`, `NORMAL` or `LIVELY`.
- NOTES sets generated Melody note lengths to short, mixed or long.

### GENRE TAKE grid

Stop playback. On GENRE press `Tab` for GEN, set TARGET to TAKE and press `G`. The four-bar draft uses four consecutive free slots on the current page. SONG stays untouched. `Space` starts or stops the draft loop. The highlighted bar number follows playback. A thin line shows the step across DRUM, BASS and LEAD. The outline marks the cell being edited. Digits mute tracks.

From SONG, press `J` while stopped to start JAM at the selected row. `J` in the grid reviews all enabled bars for placement. An exclamation mark next to a destination row warns that it is in use. In JAM, KEEP protects parts from rerolling. All enabled parts go to SONG.

`Alt+W` switches between the local audio trace and the selection label. The trace follows the internal mix after volume control. MIDI sent to external devices supplies no return audio. Cardputer saves the setting after playback stops.

Move with the arrows. `Enter` toggles KEEP (padlock) and OPEN (no padlock). Choose a lane in the ALL column, a bar in the header or the top-left cell for the whole grid. `O` switches a bar OFF or back on. Leave at least one bar on. `G` rerolls OPEN cells in ON bars. It draws new rhythms and melodic shapes from the recipe while preserving the harmony. A manual rhythm stays pinned. `DRUMS FIXED BY RECIPE` means the kit stayed the same. OPEN bass and lead still reroll. During playback `G` stops and restarts at the first ON bar.

`Ctrl+C` copies a cell or a BAR header. Move horizontally along the marked row. `Ctrl+V` copies the notes exactly and marks the destination KEEP, even across different chords. `Esc` cancels the copy.

`Tab` on a bar header or cell opens GENRE for that bar. Check the `TAKE BAR n` heading. Use Up/Down to choose RECIPE, RHYTHM, STYLE (P1/P2/P3) or LIVELY and Left/Right to change it. Enter on RECIPE opens the list. `=` follows the common setting. A recipe must belong to the same genre and preserve the TAKE harmony. An incompatible choice shows a warning and resets RECIPE to `=`. Press `G` to reroll only this bar's OPEN cells. The overrides last for this draft only.

`Tab` on the ALL column opens `TAKE ALL`. Change the genre, project key and harmony here. On KEY use Left/Right for root, Enter to pick a scale, `M` for the next scale and `H` for harmony. Root and scale changes immediately transpose KEEP and OPEN bass and lead in every ON bar by scale degree. Drums stay unchanged. OFF bars catch up when switched on. Chromatic notes keep their offset from the nearest scale degree. Ties use the lower degree. A shorter scale uses its last degree for higher degrees. `CANNOT TRANSPOSE` leaves the previous key and notes intact if a root shift goes outside MIDI range. Use `G` only to reroll OPEN cells. Changing the key during a TAKE keeps playback running without sending MIDI Start or Stop.

In either scope, `Tab` or `Esc` returns to the same grid cell. The new key stays in effect for the next roll. `Ctrl+Z` in the draft discards the entire draft and restores the previous key.

`Esc` in the grid or keeping the last cell opens the summary. In a regular TAKE, `OPEN = EMPTY` means OPEN cells become rests. JAM shows `ALL ON PARTS` and includes every part of each enabled bar. Both modes omit OFF bars. `X` discards, `Esc` goes back and `Enter` opens SONG placement. Choose a row with Up/Down or jump eight with Left/Right. `Enter` places the draft. If any row is occupied, `OVERWRITE ROWS n-m?` asks for confirmation. `Enter` replaces the row references, including Voice and STEPS overrides. The old patterns remain in their slots. `Esc` cancels and returns to the row cursor. Later rows stay put. The song extends as needed up to row 128. `Esc` at the cursor returns to the draft. Leaving the workflow discards the draft. `Ctrl+Z` in SONG undoes placement in one step.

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
- `P3`: rework; transforms the material more freely. It is the default and the only level at which `D` can develop a take on MATERIAL. If the phrase is on `P2` and `D` is pressed, the toast reads `P: SET P3, THEN G`.

For STEPS and TAKE at P3 with NORMAL or LIVELY, the STYLE hint suggests what to listen for. In House with Original or Club Groove, compare the length of the Synth B reply (`Stab length`). In Electro with Original or Electro Funk, compare the placement of bass attacks (`Bass timing`). Each take can differ.

## 4. SYNTH A / SYNTH B

Choose `TB303`, `SID`, `AY`, `SH101`, `SN76489`, `WAVEMORPH` or `DUAL OSC`. From NOTES, press `Tab` and then `Enter` to open MORE. On TYPE, use up/down to choose an engine and `Enter` to apply it.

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
- `Ctrl+Fn+C` copies a whole Melody of 1, 2, 4 or 8 bars. Other lengths are refused.

**Local whole-Melody paste.** `Ctrl+V` starts at the cursor step and replaces as many whole bars as the copy needs, starting with the cursor's bar and wrapping at the loop end. The destination keeps its length. Notes starting in the covered bars are removed. A note held into the region, even across the loop end, is cut at the region boundary. Other bars stay intact. Covering the whole loop replaces every note. One `Ctrl+Z` undoes the paste.

`S` counts shortened notes once each, including cuts at loop or region boundaries and trims to a later note of the same pitch. `D` counts repeated onsets dropped after wrapping on SEQTRAK. Local paste shows `D0`. If an untouched note extends past the loop, `NOTE PAST LOOP END` blocks the paste. `MELODY FULL` means the result exceeds local capacity. Neither warning changes the destination. See [device paste limits](#edit-a-device-pattern) before copying to SEQTRAK.

Inside NOTE ENTRY, pitch keys retain their note-input meaning. A repeated/held pitch may continue into the next step as a `TI` continuation rather than a new attack.

NOTE ENTRY rows: `A..L` is the lower octave, `Q..P` the one above; `-`/`=` move them through octaves 1-2 .. 5-6 (default 3-4). A step holds C1..C7 (24..96): `S`/`X` and `A`/`Z` stop at C7. MIDI out sends the note as written (C#5 = 73: `=` once, then `W`; E5 = 76: `=` once, then `T`); the internal synth plays notes above B4 one or more octaves lower, same pitch class.

### Pattern and Melody source

A Pattern address is:

```text
PAGE x BANK x SLOT
```

for example `2B7`.

`Alt+R` switches a Synth slot between STEPS and MELODY source. If no accepted Melody exists yet, the conversion path creates one from the Pattern steps first. In Song mode, switching temporarily to STEPS lasts until the next Song selection. Use `Opt` on the synth cell in SONG to store a STEPS override for that row.

**Slot selection in 0.9.76-dev.** In local Pattern mode, leave NOTE ENTRY and select another slot with `Q..I` or bank with `B`. A slot with steps only opens STEPS. Press `Alt+N` to start an empty Melody or `Alt+R` to copy its steps. Returning to a saved Melody loads its notes. If you switched to STEPS with an unsaved Melody, both Alt+N and MAKE MELODY leave that draft intact. Press `Alt+R` to return to it. If you see `SAVE STEPS FIRST`, review your changes before accepting or discarding them. In 0.9.78-dev a steps-only destination opens an empty draft immediately. Press `Alt+Backspace` to leave that draft without replacing the steps.

### Melody note TIME and LENGTH (Alt+E)

`Alt+E` on a focused Melody note opens `NOTE SETTINGS`. Two rows move the note in time:

- `TIME` shows the 1-based step and the signed offset from it, for example `5 +3`. `Left/Right` moves the note 2 ticks, `Ctrl+Left/Right` 1 tick, `Alt+Left/Right` one 1/16 cell (24 ticks). The offset is in ticks (a 1/16 step is 24 ticks).
- `LENGTH` changes the duration by the same steps (2, 1 or 24 ticks); the value shows whole cells and the rest in ticks.

The window is see-through (a frame with its text on small black labels, so the grid shows through) and sits clear of the focused note where the space allows. On the SEQTRAK melody the note is drawn at its draft place while the window is open, with its original place as a dim outline; the keys (`ENT WRITE  ESC CANCEL`) are on the status line at the bottom of the roll. In the SEQTRAK List the window is opaque. The local melody (Alt+E) does not use a floating window: its settings are a strip under the note plane, in the place of the two info lines. The strip has a title (`B1 C#4`, or `BAR 1 x12` for a bar) and six fields in two rows (`VEL PROB SLIDE` / `CHANCE TIME LENGTH`); the selected field is filled. It does not follow the note, so the plane is never covered. Its keys (`UP/DN` field, `L/R` value, `ENT`/`ESC` close) are on the shell info line, and the local List view shows the strip on an opaque panel.

The note stays the target after it moves, passes another note or crosses a cell or bar line. A note of another pitch may share its tick (a chord); a note of the same pitch may not overlap. A move that would pass tick 0, the melody end or an overlap is refused with a toast and nothing changes; on a chord the toast says `CHORD NOTE ONLY`. With a bar selected (`Ctrl+A`) TIME and LENGTH are refused (`SELECT ONE NOTE`). `Backspace` on `TIME` snaps the note to the nearest 1/16 line; on `LENGTH` it sets one cell. `Ctrl+Backspace` resets only VEL, PROB, SLIDE and CHANCE. While the window is open `[` and `]` do nothing.

Each key press is one edit. `Ctrl+Z` takes back the last press only; a second `Ctrl+Z` redoes it. The off-grid start is saved and loaded exactly.

### Develop a synth part with D

On **STEPS**, turn NOTE ENTRY off. Press `D` to prepare an answer in NEXT. Press again to try SHIFT -1, +1, -2 and +2 in turn. Each press starts from the current pattern. You keep hearing the current part until you press `Enter`. While playing, GO takes effect at the next bar. Use `Esc` to cancel. In pair view, select the desired slot as the main pattern first. If the slot holds a retained Melody, `Alt+R` returns to it.

On **MELODY**, focus a bar and press `D`. Each version plays in place. The cycle runs through ANSWER, SEQUENCE, SYNCOPATE, CONTOUR, OCTAVE, SHIFT -1, SHIFT +1, SHIFT -2, SHIFT +2, REVERSE, STACCATO and LEGATO, then returns to ORIGINAL. Each variation starts from the same original bar. `Ctrl+Z` undoes the last change.

- **SHIFT** moves each attack one or two sixteenths earlier or later, keeping its pitch and duration. Chords move as a unit. An attack stays put if it would cross a bar line or run into a held note. Funk/Soul keeps a note on beat one in place.
- **REVERSE** plays the pitches in reverse order on the original rhythm. Paired chords must have the same number of notes.
- **STACCATO** halves each note up to a maximum of a thirty-second note. **LEGATO** sustains each note until the next attack or the end of the bar. Both leave notes tied into the next bar alone.

Unavailable moves are skipped. STEPS also offers whole-octave changes when the synth can play them distinctly. On MATERIAL, `D` still develops a fresh TAKE in the Song.

### Working material: ACCEPT / DISCARD / NEXT

| Hear Saved while viewing Working | Discard restores the saved notes |
| --- | --- |
| ![Hear Saved while viewing Working](docs/screenshots/0.9.78-dev/audition.png) | ![Discard restores the saved notes](docs/screenshots/0.9.78-dev/reverted.png) |

The current part keeps playing while you prepare NEXT. On STEPS, `D` prepares a variation and `Alt+D` prepares CONNECT. Press `Enter` to activate it immediately while stopped or at the next bar during playback. `GO: QUEUED` means the current part is still playing. Press `Esc` once to disarm a queued GO and keep NEXT, then again to discard NEXT.

- `Alt+Enter` / `Ctrl+Enter`: ACCEPT replaces the selected slot's saved material with Working. Then [save the project](#11-save-and-undo).
- `Alt+Backspace` discards Working and restores the accepted material in the slot.
- `Ctrl+Z` undoes the last supported edit.

`Alt+V` is **not** a reachable Synth CONNECT shortcut. It opens GENRE. `Alt+X` is **not** a reachable Synth DISCARD shortcut. It toggles LiveMix.

#### Compare Working and Saved

1. In local SYNTH A or B → NOTES → MELODY, start with a Melody you have accepted. Edit it and look for the Working asterisk (`*`). Press `Space` to listen, then stop.
2. Use internal clock and Pattern mode. If you see `COMPARE: ALT+M FOR PATTERN`, press `Alt+M` for `Song: OFF`. Finish any open draft and clear NEXT or GO on that synth.
3. Press `Alt+I`. At `SAVED  SPACE LISTEN` press `Space` to hear the saved notes, timing and length. The editor still shows Working. A second `Alt+I` before playback cancels the comparison.
4. Stop to return to Working. Press `Space` to hear your edits again. You can repeat this without using an Undo step. Editing or leaving the page ends the comparison.

Only this synth's Melody switches. The other synth, drums and routing stay in use. To keep both versions, [copy the variant to a separate slot](docs/local-melody-compare.md#keep-both-in-separate-slots) before accepting it.

### STEP SETTINGS (SYNTH)

`Alt+E` on STEPS opens a small window for the cursor step (all selected steps when an area is selected). `Up/Down` picks the field, `Left/Right` or `-`/`=` changes it:

- `PROB` 0..100 in steps of 5;
- `TIMING` -23..23 ticks (minus is earlier, plus is later);
- `VEL` 1..127 in steps of 5;
- `CHANCE` 100% or 80%: at 80% the note sounds with 80% probability, multiplied by `PROB` (the final chance is CHANCE x PROB). With `PROB` below 100 a line such as `80% =64%` shows the result: `PROB` 80 and `CHANCE` 80% give `80% =64%`. It is not a quiet note (this was called GHOST before).

`Backspace` resets the selected field to its default; `Ctrl+Backspace` resets all fields of the step (or of the selection). `Enter` or `Esc` closes; `Opt` is ignored while the window is open. The window hint reads `UP/DN FIELD  L/R VALUE  ENT/ESC CLOSE`; the footer shows `UP/DN:FIELD L/R:VALUE` and `ENT/ESC:CLOSE`. Every key press is one Undo step, and `Ctrl+Z` takes back only the last press. A step with a non-default TIMING shows a small square in the top corner of its cell: left corner for early, right corner for late. A note cell with a 2x2 dot is a step whose `PROB`, `VEL` or `CHANCE` differs from the default. Clearing: `Ctrl+Backspace` on STEPS clears the whole pattern as one Undo step (toast `PATTERN CLEARED  CTRL+Z UNDO`); with a selection only the selection is erased (toast `SELECTION CLEARED`). `Alt+O` cycles the synth output mode (toast `SYNTH A OUT:`).

### LOCAL and MIDI

On A, B and DX, press `Tab` from NOTES to edit the sound on Cardputer. Press `Alt+Tab` from NOTES or LOCAL to edit the external instrument. In MIDI, either shortcut returns to LOCAL. Press `Tab` again for NOTES. A direct track jump remembers the last tab during the session. `Esc` closes a detail view or returns from LOCAL or MIDI to NOTES.

Use left/right to move the highlight and up/down to change its value. Hold `Ctrl` for fine steps. In CYBER the highlight and ruler show the voice colour. The other three values stay visible. `Ctrl+R` resets the focused continuous parameter or MIDI controller.

- **LOCAL** edits the four sound parameters. The shortcuts `A/Z`, `S/X`, `D/C` and `F/V` still work. On A/B press `Enter` for MORE. For TYPE and PRESET, up/down previews a name in place. `Enter` applies it and `Esc` cancels it. Press `S` in MORE for the sound bank. DX has a fixed TB-303 and `Alt+O` switches its local audio on or off.
- **MIDI** starts with CUTOFF (74), RESO (71), REVERB (91) and DELAY (94). Keep moving right for the other controllers available in the profile. Moving the cursor sends nothing. A dash pair means there is no known value. The first up/down edit starts from the controller’s neutral value. Values show local commands without device readback. A/B use their PERFORM routes and DX uses its pattern route. `MIDI OFF` or `NO ROUTE` blocks edits. Press `O` on DX to inspect the ports, or `R` on A/B for REMOTE when offered.
- **SWEEP** opens with `Enter` on a MIDI control. Set a starting value first. Use the same arrows for SHAPE, TARGET and TIME. `Enter` starts or stops the movement during playback. `Esc` returns to the controls.

### Linked SEQTRAK melody

[Configure USB and the SEQTRAK profile](docs/user/MIDI_SETUP.md#first-seqtrak-read). Stop both devices. Open SYNTH A or B and press `Alt+T`. The active pattern route determines the destination, normally CH08 SYNTH 1 or CH09 SYNTH 2. Check the `SQ` part and pattern at the top. The active slot on Yamaha may differ from the local slot.

`Alt+T` returns to the local cursor when no operation is pending. It never copies the notes. `Esc` closes the current window or returns one level. From MELODY, `4` opens DRUMS and `Esc` returns to MELODY. For `NO ROUTE`, select a channel with `Fn+M → SEQTRAK → HUB`. Use `1`, `2` and `3` inside MELODY for SYNTH 1, SYNTH 2 and DX.

#### Find a note

- `V` switches Roll and List. `C` cycles notes at the cursor. Select the desired chord member before editing. When the local pitch is missing at that time, the linked cursor can land on an empty cell.
- The local Roll shows 12 pitch rows (one octave) with transport and numbered mutes. In `C2 L0.7 V112 ACC CUT`, C2 has a set length of 0.7 sixteenth notes and a velocity of 112. ACC marks an accent. SLD means slide and A+S means both accent and slide. CUT means the next note stops it early. The linked SEQTRAK Roll uses 17 rows. Direct Studio entry and STEPS use the compact view with transport. `Alt+E` brings up the editing fields. `Esc` cancels a draft and restores the previous view.
- In the local Roll, `J` joins notes and `Shift+J` zooms. In the SQ Roll, `J` cycles one, two and four bars. Move by one step with left/right or one bar with Ctrl+left/right. The cursor wraps at the ends.

| SEQTRAK piano roll | The same notes in List view |
| --- | --- |
| ![SEQTRAK piano roll](docs/screenshots/0.9.78-dev/melody-roll.png) | ![The same notes in List view](docs/screenshots/0.9.78-dev/melody-list.png) |

#### Edit a device pattern

**Use a copy of the Yamaha project.** Stop both transports and read the destination with `R`. Local Undo cannot restore an edit written to SEQTRAK. Keep the project and pattern unchanged until verification finishes.

| Action | Keys and result |
| --- | --- |
| Adjust an existing note | `Alt+E` opens PITCH, GATE, VEL and TIME. Up/down selects a field. Left/right changes GATE or TIME by 10 Yamaha ticks, Ctrl by 1, Alt by 120. `5 +3` means three ticks after step 5. |
| Adjust gate in the grid | `G` cycles 120, 10 and 1 tick. `Alt+Left/Right` changes the draft by that amount. A sixteenth is 120 ticks on SEQTRAK and 24 in local Melody. |
| Add on an empty step | `Alt+E` opens NEW NOTE and lets you check the values. `Enter` on the empty grid step inserts immediately. `Aa` selects the next note length from 1/32 to 1 BAR. |
| Add to a chord | `Alt+Enter` on an occupied step opens NEW NOTE with the focused values. Change pitch before confirming. `SAME NOTE OVERLAP` keeps the window open. |
| Duplicate or delete | `D` or `Backspace` shows the affected note. Review it, then press `Enter` to apply or `Esc` to cancel. |
| Copy a bar | `Ctrl+C` copies a bar. Move to an empty destination bar and press `Ctrl+V` to preview it. `Esc` cancels. |
| Copy a whole Melody | `Ctrl+Fn+C` copies 1, 2, 4 or 8 bars. `Ctrl+V` previews from the cursor. Check the plan below before pressing `Enter`. |
| Import into GroovePuter | `I` previews a copy in a free local slot. Check the synth and destination, then confirm with `Enter`. Grid alignment is required. |

**Read the whole-Melody preview.** `OLD n NEW m` counts removals and additions. Shortening an existing note is a separate edit. A held note from the preceding bar can therefore block a paste even at `OLD 0`. If any existing note would be removed or shortened, the entire plan is `READ ONLY`. Press `Esc` and choose empty bars clear of held notes. Results over 127 notes are refused.

For an additions-only plan, `Enter` writes one note at a time with readback. `Esc` stops a running transfer. **Earlier writes remain on the Yamaha.** After a disconnect or `CHECK DEVICE`, inspect the actual notes, reconnect and press `R` before preparing another paste. Repeating the old plan blindly can add unwanted notes.

`VERIFY` means readback is in progress. `VERIFIED` means the expected change matched. `CHANGED` indicates a notification. `STALE` and `TIMEOUT` can leave the last pattern visible for reference. Press `R` for a fresh read. After `STOP SEQTRAK` the editor reads again when the instrument stops. See [Studio commands](keys_sheet.md).

### Controllers on SYNTH A / SYNTH B

The MIDI page of each synth edits one controller at a time, chosen from a list: `CUTOFF`, `REVERB`, `DELAY`, `RESO`, `VOLUME`, `ATTACK`, `RELEASE`, `PAN` and `EXPR` (EXPRESSION, CC11). `EQ HI` and `EQ LO` (CC20 and CC21) appear and are sent only with the SEQTRAK device profile. `Ctrl+A` on the controller row sets the selected controller to its own neutral: 64 for the offset controls, 0 for the sends, 127 for EXPRESSION. A controller is sent only after you set it, except for the layers from TILT and CC LINK, which start from the neutral when nothing was set.

### DX MIDI track

Open **DX** with `Fn+3` or `Alt+3`. DX has 16 slots shared across all pattern pages. Each slot can play STEPS or MELODY. For an external instrument, enable **INT + MIDI** with SEQTRAK (CH10) or REAPER (CH3). On DX, press `Alt+O` to turn the local TB-303 on or off. This sequencer voice plays the highest note of each chord, while MIDI carries the full chord. The local voice starts off after reboot. PERFORM DX stays external. You can write and export a part while disconnected.

1. In STEPS, use `B` to choose bank A (01–08) or B (09–16), then `Q` through `I` to choose a slot. `Ctrl+1` and `Ctrl+2` select the banks directly. The arrows move through two rows of eight steps. `Enter` toggles a note. Outside NOTE ENTRY, `P` cycles generation styles and `G` fills an empty slot with one bar in the project’s genre and key.
2. Press `N` for NOTE ENTRY. Play a pitch with `A..L` or `Q..P` and press `Enter` to advance. `-` and `=` change octave. Press `N` again to return to editing. `A/Z` change pitch by a semitone and `S/X` by an octave.
3. Press `Alt+E` for velocity (1–127) and gate (1–24 ticks). Use up/down to choose a field and left/right to change it. `Backspace` resets the field. `Enter` or `Esc` closes the window. To edit several steps together, select them first with `Ctrl` and the arrows. `Ctrl+C` copies the selection and `Ctrl+V` pastes it. `Ctrl+Z` toggles the last edit.
4. For chords or longer notes, use `Opt` or `Alt+R` to switch to MELODY. `Alt+N` starts a fresh Melody. On an empty grid in A, B or DX, use left/right to choose a step and up/down to choose a pitch. The outline shows where the first note will go. Use `Enter` to insert a note, `Alt+E` to edit its settings, `Alt+Left/Right` to change length and `G` to generate a Melody. `V` switches between the roll and list.
5. Press `Fn+6` for SONG. Press `V` until ALL is visible, move right to **DX** and choose a row. Use `B` and `Q..I` to assign the slot. For example, bank B and `I` give you 16. `Backspace` unlinks the cell and leaves the slot intact. `Enter` opens the linked slot, or the current slot if the cell is blank.

Use `Alt+M` to switch between the selected pattern and the Song. Press `3` to mute or restore DX. Hold `Fn` first and press `3` to open the editor. From NOTES, press `Tab` for LOCAL or `Alt+Tab` for [MIDI controls](#local-and-midi).

On LOCAL, use `A/Z`, `S/X`, `D/C` and `F/V` for cutoff, resonance, envelope amount and decay. You can also select a knob with left/right and turn it with up/down. Hold `Ctrl` for fine changes or press `Ctrl+R` to reset the selected knob. Save the project to keep the settings. These knobs affect only the local DX voice. They leave MIDI CC and the local on/off switch alone.

In HUB (`Fn+5`), select the DX row. Choose a slot with `Q W E R T Y U I` and switch banks with `B`. During PATTERN playback the new slot starts at the next bar.

On MIDI, press `O` to check the [route and ports](docs/user/MIDI_SETUP.md#dx-output-status) or press `M` to inspect memory. Press `D` for audio and interface timing, `P` for the audio breakdown, `C` for core usage, `J` for DUAL timings or `T` for outgoing MIDI Clock counts. Stop keeps the readings until the next run.

On `C`, press `Enter` while stopped to choose the next run. Cardputer starts in DUAL when the second task is ready, otherwise in SERIAL. DUAL runs drums and their bus effects on core 0 alongside the synths on core 1. DETAIL enables individual drum timings on `K` with one audio core. The choice lasts until you change it or restart the device. LAST RUN identifies the measurements even after you change NEXT PLAY. If the worker is unavailable, DUAL is skipped. See [DX output status](docs/user/MIDI_SETUP.md#dx-output-status) for the counters.

## 5. DRUMS

After [USB setup](docs/user/MIDI_SETUP.md#first-seqtrak-read), with both transports stopped, press **Alt+T** on GRID to open the corresponding drum row and step. SOUND opens HUB and SAMPLES selects SAMPLER there. From SEQTRAK MELODY press **4**. Choose a track with 1–7 or Up/Down. Move with Left/Right or jump 16 steps with Ctrl+Left/Right. Hit brightness shows velocity when the device supplies it. `R` refreshes all seven lanes, `Ctrl+R` refreshes the selected lane and Esc returns to the previous editor.

If SEQTRAK reports playback during a scan, the grid shows `STOP SEQTRAK` and pauses the remaining reads. `CACHE` marks the last known pattern. The scan resumes automatically when SEQTRAK stops. If the status check times out, use `R` to refresh. Enter adds or deletes a hit when both transports are stopped. GroovePuter reads each change back from the instrument. A track converted to SYNTH cannot be read as drums.

`Tab` cycles the DRUMS sub-pages: GRID / SOUND. SOUND (formerly "GLOBAL SETTINGS", now titled "DRUM SOUND"; SOUND means the timbre) is where the drum engine and drum effects are changed. SOUND also holds the groove of the current drum pattern on one compact line, `SWING AUTO   HUMAN 20%`: SWING (AUTO, or 0-66%) and HUMAN (AUTO, or 0-100%). Up/Down moves between the two fields, Left/Right changes the highlighted one, and Enter sets it to AUTO. Right from AUTO goes to 0%, Left below 0% returns to AUTO. The former DRUMS AUTO sub-page is removed: drum effect automation already stored in an old project still plays and is still saved, but it has no editor now. (A SAMPLES sub-page exists only in the SDL emulator, not on the Cardputer.)

`SWING AUTO` follows FEEL and its lane selection. A manual 0–66% applies to all drum lanes. Try a repeating hi-hat on steps 1–4. At 25% the second and fourth hits move six ticks later (96 ticks per quarter). At 0% they play straight. Per-hit timing still applies. `HUMAN` adds repeatable timing variation up to six ticks either way at 100%. AUTO and 0% add none. Song MIDI export includes these offsets.

The main generation controls are intentionally distinct:

```text
G             generation: strong regeneration, RHYTHM + FEEL in one Undo step
Ctrl+G        randomize focused drum voice
Alt+G         full-pattern CHAOS (in the RHYTHM BROWSER: previous group)
P             shared request level (P1 / P2 / P3)
Alt+O         cycle DRUMS output mode (toast DRUMS OUT:)
```

### Percussion step sounds

The first character on a row is its mute key. All kits use `4` Kick, `5` Snare, `6` Clap, `7` Hat 1, `8` Hat 2, `9` Perc 1 and `0` Perc 2.

On the DRUMS grid, select a Perc step and press `V` to change its sound. Perc 1 switches between Mid Tom and Rim, Perc 2 between High Tom and Cymbal. You can choose the sound before placing a hit with `Enter`. An underline below a hit marks the alternate sound. Open `Alt+E` and move up from PROB to TONE to see or change it. On a single row, select several steps with `Ctrl+Left/Right` and press `V` to apply the opposite of the first step’s tone. `Ctrl+Z` undoes the change.

**Existing projects.** A split Perc 1 cell contains both Mid Tom and Rim. `V` selects layer 1 or 2 for editing. Both hits keep their own timing, velocity, probability and effects. A range change skips split hits. `M` on the grid mutes the selected voice across the pattern. `9` mutes the pair and pressing it again restores the previous combination. If both were already muted when you opened the project, `9` turns both on. Copying a split step to a single-voice row is blocked.

**Kit and MIDI limits.** The 606 uses a cymbal in the old Rim slot and its Clap is MIDI only. KPR-77 has no local Rim, so existing Rim steps remain accessible for MIDI. Perc 2 keeps its assigned MIDI note for both sounds. In the SEQTRAK profile, Perc 1 uses channel 6 and Perc 2 channel 7. Changing the local sound does not select a new patch on the external instrument. Keep an original copy before editing. Older firmware ignores new tone choices and can drop them on save.

The grid uses `Q..I` for patterns, `B` for bank, arrows for the cursor, `Enter` for the selected hit and `A` for accent on an existing hit.

Clearing: `Backspace` erases the cell, or the selection when there is one. `Ctrl+Backspace` clears the WHOLE pattern of the slot as one Undo step and drops the selection, also when something is selected (toast `DRUMS CLEARED  CTRL+Z UNDO`; `DRUMS ALREADY CLEAR` when it is empty already; `DRUMS CLEAR FAILED` on failure). `Alt+Backspace` does not touch the pattern; it only shows `CTRL+BKSP CLEARS PATTERN`.

A note cell with a 2x2 dot is a step whose `PROB`, `VEL` or `FLAM/ROLL` differs from the default. TIMING has its own mark in the top corner.

### RHYTHM BROWSER

| Preview a rhythm | A local swing setting of 25% |
| --- | --- |
| ![Preview a rhythm](docs/screenshots/0.9.78-dev/rhythms.png) | ![A local swing setting of 25%](docs/screenshots/0.9.78-dev/swing.png) |

On the local DRUMS grid, `Alt+R`, `Opt` or `Aa` opens the browser. `Esc` closes it. On the synth pages `Aa` still changes the Melody grid. The browser remembers your rhythm, group and variant.

1. Choose a rhythm with up/down and a variant with left/right. `G` and `Alt+G` cycle groups. The browser keeps the current rhythm if the next group contains it.
2. Press `Tab` or `Space` to listen. `1…0` mutes voices and `M` solos during audition.
3. Check the slot before pressing `Enter`. **APPLY replaces all seven lanes, including both Perc 1 layers.** The toast shows the affected slot, for example `ALL 7 LANES -> A1 CTRL+Z`. Use `Ctrl+Z` to undo.

### SEQTRAK drum edits

**Use a spare Yamaha project.** `Enter` on the device grid can immediately insert or delete a hit. At `CUSTOM/LOCK ENT=DEL`, `Enter` deletes the protected hit and `Esc` cancels. Reconnecting, starting playback or refreshing the lane cancels that confirmation. Check the target again. Device writes have no local Undo. The seven lanes can have different lengths. Read all lanes with `R` or just the current one with `Ctrl+R`.

#### Hit timing

A corner mark identifies an early or late hit. `Alt+E` reports `HIT TIMING READ ONLY`. The release does not write microtiming. Manual single-hit insertion and deletion remain active.

#### Copy one drum bar

| KICK on the first step | Deletion blocked at preview |
| --- | --- |
| ![KICK on the first step](docs/screenshots/0.9.78-dev/drums-kick.png) | ![Deletion blocked at preview](docs/screenshots/0.9.78-dev/drum-protected.png) |

1. `Ctrl+C` copies all seven lanes in the current bar, including note, velocity, gate and microtiming. Move by one bar with `Ctrl+Left/Right`. `Ctrl+V` previews the paste.
2. Check `PASTE BAR X -> BAR Y` and the ADD, REPLACE and DELETE counts. Target locks are skipped. Source locks stay behind. A short source leaves later steps alone. Unavailable or dirty lanes can be skipped.
3. Any REPLACE or DELETE makes the entire preview `READ ONLY`. Press `Esc` and choose an empty bar. New hits are centered. `T` cannot enable timing writes.
4. With both transports stopped, press `Enter` for additions only. Review the counts again after `PLAN UPDATED`. Each step is verified. `Esc` stops after the current step. Earlier additions remain.
5. Check the WRITTEN and LOCKED counts. WRITTEN counts acknowledged hits. The last hit may have reached the device before the cable came loose.

#### Check an interrupted drum paste

| Transfer stopped | New read | Next preview |
| --- | --- | --- |
| ![Only one hit was acknowledged](docs/screenshots/0.9.78-dev/drum-interrupted.png) | ![Two hits present, one missing on lane 7](docs/screenshots/0.9.78-dev/drum-readback.png) | ![The preview proposes only one addition](docs/screenshots/0.9.78-dev/drum-retry.png) |

Stop both transports. Reconnect the same SEQTRAK, restore the original project and patterns, then press **R** at `PASTE STOPPED` or in the drum grid. GroovePuter reads the affected lane first if its write is uncertain, then compares the destination bar across the lanes that were readable before the paste. It never resumes a write on its own.

- `READ +2/3  1 MISSING` means two of three expected additions are present. `L7 STEP 22` points to the first missing hit, counting from the start of lane 7. Press `Esc` to inspect it. Use `Ctrl+V` for a fresh preview and check the counts before confirming. If you left the page, copy the source bar again first.
- `CHANGED / CHECK HITS` means something else differs. Inspect the indicated hit and compare the original bar. `R` reads again. `Esc` leaves the report.
- `CHECK PATTERN` or `READ INCOMPLETE` means the count cannot be established. Check the active patterns and lengths, then press `R`. A custom retrigger may require manual comparison. Backspace on either report discards only the comparison. It cannot undo a write or clear an outstanding device check.

The comparison survives leaving the grid while GroovePuter is running. It does not survive a restart or prove the identity of a reconnected Yamaha. Check parameter locks on the instrument itself. This report covers drum bar paste, not rhythm import.

#### Audition and send a rhythm

In SEQTRAK DRUMS, use `Alt+R`, `Opt` or `Aa` for the browser. `Tab` or `Space` plays the proposed rhythm on the device's drum tracks without starting its stored pattern or sending a pattern write. Choose rhythm, variant and group as in the local browser. Changes take effect at the next bar. `M` switches SOLO and WITH SONG.

`Fn+1…0` controls internal tracks across Studio. Keys 1, 2 and 3 control A, B and DX. Keys 4 through 0 control the seven drum lanes, including on SP12. During audition these keys and plain digits mute voices temporarily. The previous mutes return when audition ends. Outside audition, plain digits select parts, lanes or pads. `M` in HUB requests a device mute.

Press `Enter` once for the import preview. Check the project and seven pattern numbers. `P211111-` means KICK uses pattern 2, tracks 2–6 use pattern 1 and the last lane is skipped. Check omissions and locks. `Esc` cancels. Any REMOVE makes the entire preview read-only. Choose an empty destination. With playback stopped and `REMOVE 0`, press `Enter` again to confirm additions. Review the counts again after `PLAN UPDATED`.

See [Studio keys](keys_sheet.md) and [recovery instructions](docs/user/TROUBLESHOOTING.md#midi-profile-and-routing).

### STEP SETTINGS (DRUMS)

`Alt+E` on the grid opens the window for the cursor cell (all selected cells with an area; the first cell of the area gives the value, and `MIXED` shows when the values in the area differ). Fields: `PROB` 0..100 in steps of 5; `TIMING` -23..23 ticks (minus earlier, plus later); `VEL` 1..127 in steps of 5; `FLAM/ROLL` OFF -> FLAM (a second hit 2 ticks later) -> ROLL (4 hits inside the step). A RETRIG, REVERSE or PITCH step effect is shown by name and is replaced by FLAM or ROLL. `Backspace` resets the selected field; `Ctrl+Backspace` resets all fields of the step (or of the selection). The window hint `L/R:SET  ENT/ESC:CLOSE` is unchanged. `Enter` or `Esc` closes; `Opt` is ignored while it is open. Each key press is one Undo step; `Ctrl+Z` takes back only the last press. A cell with TIMING other than 0 shows a small square in its top corner (left = earlier, right = later), visible only on a step that sounds.

## 6. SONG

`Alt+6` opens the arrangement. `Alt+M` changes what plays. With `Song: ON`, playback follows the sequence of rows. With `Song: OFF`, playback repeats the selected patterns. If you hear one bar over and over, check the mode and any active loop before regenerating. [Walk through a row variation and JAM](docs/SONG_PAGE_QUICKSTART.md).

Song rows point to slots. Synth A and B use the slot’s saved Pattern or Melody unless the cell has a STEPS override. Press `Opt` on the A or B cell to change the source for that row. The DX column uses [project-wide slots](#dx-midi-track) 01–16.

### Jam, loop and check a transition

In SONG, stop playback and press `J` at the destination row. JAM starts a four-bar TAKE in four consecutive free slots. `Enter` protects cells from `G` rerolls. `O` excludes a bar, digits audition mutes, and `Tab` opens the existing TAKE settings. `J` opens the summary. `Enter` moves to placement. Check the row range and confirm any overwrite. All enabled cells are placed, including unprotected cells. The project keeps its original mutes and bars per row. Changes to the common key apply to the project. In the summary, `Esc` goes back and `X` discards. Ordinary `Alt+J` still opens GENRE first and places only kept cells.

In Song mode, `L` loops rows 1–4, 5–8 and so on at the cursor. The last block ends at the last row of the song. With `FEEL CYCLE` set to `2 BARS`, four rows play for eight bars. Select rows with Ctrl+arrows first for an exact range. Clearing the selection leaves the loop running. Repeat `L` on that range to turn it off. `Ctrl+L` without a selection also turns looping off.

The bracket marks the loop in the playing song. You can move the editing cursor to the other song without moving the bracket. The small strip above the grid tracks progress through the loop, with up to 16 ticks.

At STOP, select the playing song in Song mode and put the cursor on the row you want to hear the transition into. Press `K` to repeat the pair. At row 3 you hear 2 → 3 in forward playback or 4 → 3 in reverse. JOIN shows the rows from left to right in playback order. The highlighted row and moving line follow playback. A Melody cell shows its slot address. `K`, `Space` or `Esc` restores the original transport position and loop. Both rows must be on the loaded page. JAM and transition preview require local transport.

**Hardware check.** Run the [SONG and JAM checks on Cardputer ADV](docs/tests/SONG_JAM_CARDPUTER_ADV.md) on a copy of your project. Listen to a long note and a delay or reverb tail across the transition, then save and reopen the arrangement.

### Repeat a bar or make a variation

Place the cursor on a row and press `D` to repeat it immediately after the original. Both rows use the same patterns. Edits to a shared pattern affect all its references. `LINK xN` counts references across both songs and phrases. `Ctrl+C` and `Ctrl+V` also keep links and the per-cell STEPS choice.

For a drum fill on the fourth repeat, stop playback, move to the fourth DR cell, press `Ctrl+U`, then `Enter` to edit. Only that cell gets a new slot. To vary the entire bar, press `Ctrl+D` on the source row instead. It inserts a row with independent copies of A, B and drums, including timing and automation. Later rows move down. A loop containing the source in the playback song expands by one bar. The two synth patches, drum kit, mixer, global effects, tempo and project feel stay shared. Drum swing and humanize overrides are local to the pattern.

Use one row at a time. Finish any working synth edits and load the source page first. Each copied track needs an unused slot on this page. A full song (128 rows) still allows in-place separation. Use `D` for a linked repeat of a row containing VOICE or DX. `Ctrl+D` is unavailable on a row with a DX assignment. Use `Ctrl+U` on an A, B or drum cell to vary just that part. `Ctrl+Z` in SONG toggles Undo/Redo. Undo frees the new slots and retains the Melody files on SD for Redo and saved projects. Save the project to keep the arrangement.

Important controls include:

- `Up/Down`: Song row;
- `Left/Right` moves across Synth A → Synth B → DX → Drums in the ALL view.
- `Q..I`: assign an existing slot;
- `G`: generate safe material and assign the selected cell;
- double `G`: materialize Synth A + Synth B + Drums for the current row;
- `Opt` on a Synth A/B cell: toggle that voice's source STEPS <-> MELODY;
- `Backspace`: clear the current/selected Song cell;
- `Ctrl+N` / `Ctrl+M`: insert / remove row;
- `Alt+J` while stopped opens GENRE with TARGET set to TAKE. Press `G` to draft. `Enter` in the summary goes straight to the original SONG row and asks `OVERWRITE ROWS n-m? ENT YES  ESC NO` before overwriting occupied rows. During playback the shortcut shows `STOP FIRST`.
- `F`: open FORM;
- `Alt+X`: global LiveMix, not a Song-local discard command.

A Working Melody can keep sounding while you edit. Return to its local synth page to accept it with `Alt+Enter` or discard it with `Alt+Backspace`.

### FORM

| Preview before inserting | Queue a row during playback |
| --- | --- |
| ![Preview before inserting](docs/screenshots/0.9.78-dev/form.png) | ![Queue a row during playback](docs/screenshots/0.9.78-dev/launch.png) |

FORM builds ordinary Song rows from existing material using an energy curve. Press `F` on SONG to open it. The lanes below the curve preview the parts in each new row. Read the source range and total added bars at the top, the selected section's length below the lanes and the insertion row at the bottom. At two bars per row, inserting 32 rows adds 64 bars.

- `Left/Right`: choose section;
- `Up/Down`: energy, in the order `SILENCE`, `DR`, `DR+A`, `DR+B`, `A+B`, `+B SPACE`, `FULL`;
- Press `Enter` to switch between 4 and 8 Song rows per section.
- `N`: add a section;
- `Backspace`: delete a section;
- `1/2/3`: BUILD / DROP / WAVE curve. Opening FORM loads the form of the current genre (`FORM: <GENRE>`) when the genre changed since the last visit; your edits in the same genre are kept;
- `G`: insert generated form rows after the source block (selection, otherwise the TAKE at the cursor);
- `F` / `Esc`: back to the normal Song grid.

Energy is structural rather than a timbre macro: `SILENCE` is silence, `DR` drums, `DR+A` drums+bass, `DR+B` drums+lead without bass, `A+B` bass+lead without drums, `+B SPACE` adds the lead with a recurring rest, and `FULL` uses the full available arrangement including Voice. The inserted rows remain normal editable Song rows; one `Ctrl+Z` undoes the FORM insertion.

## 7. MATERIAL — the first-session composition page

In `Fn+M`, select SONG with up/down, then MATERIAL with left/right. Press `Enter`. The upper rows show the next destination. `LAST` identifies what was already added.

| SONG in the launcher | MATERIAL before the first take |
| --- | --- |
| ![SONG in the launcher](docs/screenshots/0.9.78-dev/launcher.png) | ![MATERIAL before the first take](docs/screenshots/0.9.78-dev/material.png) |

### Develop a four-bar take

1. Use `Alt+Y` to set INTERNAL clock and 124 BPM. In GENRE (`Alt+V`) choose Electro, Electro Funk, RHYTHM AUTO and P3. Set APPLY to `PROFILE ONLY`, then press `Enter` on the APPLY row. Save your first `G` for MATERIAL so all available slots stay free.
2. Open MATERIAL. Set `LENGTH 4B`, `STYLE P3` and `TO APPEND`. On `TO`, `Enter` restores APPEND after a manual change.
3. Check that the destination says `FREE`. Press `G` once. While stopped, GroovePuter switches to Song mode and cues the first bar of the new take. On a blank project this is row 1. `LAST` shows the rows just added. `TO` moves to the next destination.
4. Press `D` before editing the take or changing its musical context. While stopped, this cues the added section. To hear the join, open SONG, select the first new row and use `K`. `Ctrl+Z` on MATERIAL can undo the added cycle.

In the [Electro Funk walkthrough](docs/user/QUICKSTART.md#4-develop-the-take), the first four bars grow into twelve. Depending on the take, the result can be `DEVELOP + BREAK`, `DEVELOP ONLY` or `BREAK ONLY`. During playback, the change takes effect at a bar boundary. A take can only be developed once. Selecting P3 after generation does not convert an existing take.

If you see `HOUSE 8B: SET 4B P3, G THEN D`, keep House and start with a four-bar take at P3. A direct eight-bar House take is unavailable. With enough room, the added cycle gives 8 or 12 bars in total. Listen for the hats dropping out during the break and the pickup into the returning riff.

The rhythm and recipe matter. For another example try House with Original or Club Groove, RHYTHM AUTO and P3. If you see `ACID CAN'T GROW: SONG F FORM` or the same message for another genre, open SONG with `Alt+6` and press `F` to use the genre’s form. If you see `TRY ANOTHER TAKE: G`, press `G` for a fresh take at the displayed destination.

### Make room

| All slots used by SONG | Confirm reuse of eligible slots |
| --- | --- |
| ![All slots used by SONG](docs/screenshots/0.9.78-dev/room.png) | ![Confirm reuse of eligible slots](docs/screenshots/0.9.78-dev/reuse.png) |

Check `FREE n/16` on MATERIAL before pressing `G`. A four-bar TAKE needs four consecutive slots on the current pattern page. `NO ROOM IN SONG` is a different limit. Move `TO` to a suitable Song position.

If you see `SONG USES 16: ALT+] NEXT PAGE`, press `Alt+]` and try `G` on a free page. `Alt+[` goes back. This keeps the Song intact. `D` needs the original TAKE on its page. Changing pages lets you start a new TAKE.

Press plain `R` for MAKE ROOM. `REUSE n UNUSED SLOTS?` offers unedited takes generated this session, outside the Song and clear of current, Working, NEXT and Undo protection. `Enter` allows later reuse. `Esc` cancels. `R` then `S` opens the slot chooser. If the slots are split, use the next page.

Permission alone erases nothing. Generation tries empty space first. **After replacement, Undo restores the Song rows but cannot recover the old slot contents.** Removing a Song row alone leaves its patterns in place.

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

**PERFORM → INPUT → MIDI IN** — Left/Right enables input. Enter opens [MIDI Learn](docs/user/LIVE_MIDI_075.md). Use Up/Down for K1–K4, Left/Right for a destination, B for the bank, Tab for SYN A/B and P for CUSTOM/GROOVEFM. Press Enter and turn a knob. Confirm Master or conflicts with Enter. X clears one row. Esc cancels or closes. Cross the displayed value for pickup.

**Live shortcuts** — B on PROJECT → MIDI → MIDI Input toggles BLE. Enter on LISTEN CH opens MULTI. In Learn, R/D arms all rows or one row, L sets length, V toggles play, U undoes and F opens FX. On A/B, Tab → Enter → S opens sounds from NOTES. TB303 LOCAL uses L and J/K for glide. SONG → Z opens LIVE. Alt+Space triggers Panic.

- `--- MIDI IN ---`: `MIDI IN`, `LISTEN CH`, `SEND TO`, `PLAY AS`, `LEAD STYLE`. RAW plays incoming pitches unchanged; BASS, LEAD and CHORD interpret new notes using the current performance context. These choices transform newly played live notes; they do not rewrite a Pattern or an already-playing Song. `PLAY AS` and `LEAD STYLE` act only while `SEND TO` is PERFORM: with SYN A, SYN B or DRUMS they read `N/A` and the hint says `N/A: SET SEND TO TO PERFORM`. Without a published harmony, BASS and LEAD (SCALE, CHORD, VOICE) pull notes to the KEY scale (ROOT and SCALE set in KEY) and the hint reads `NO HARMONY: USING KEY SCALE`; a published harmony always takes priority.
- `--- HELPER ---`: `HELPER`, `REPLY BARS`, `REPLY CH`, `FREEZE RIFF`, `VARIATION`, `NEW RIFF IF`.
- `--- TILT ---`: motion control, see TILT below.

### LOOPER

| PERFORM keyboard | Recording and layers |
| --- | --- |
| ![PERFORM keyboard](docs/screenshots/0.9.78-dev/perform.png) | ![Recording and layers](docs/screenshots/0.9.78-dev/loop.png) |

Press `Z` **before** playing the phrase you want to keep. The looper records only after you arm it. To keep a take across restarts, use [TO MELODY](#to-melody), accept the result on the synth page and save the project.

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

`CC LINK` (`OFF` / `A` / `B` / `ALL`, arrows or `Enter`) sends a bounded part of the macros to A and B as CC, off by default: `TENSION` moves CUTOFF (and RESO when positive), `SPACE` moves REVERB and DELAY (SYNTH B in full, SYNTH A half on ALL), negative `ENERGY` lowers EXPRESSION toward 84. `RESET ALL` resets the four macros only, not the link.

### TILT (PERFORM > INPUT)

TILT sends motion as external MIDI CC through the ports selected in `MIDI OUT`. Local sound stays unchanged. Press `'` (apostrophe) to toggle it on pages where the key is free. The pose at switch-on becomes zero. TILT starts off after a restart.

Under **PERFORM → INPUT → TILT TARGET**, use Left/Right to cycle through **A → B → DX → ALL**. The default `ALL` applies the same offset to all three synths. Each keeps its own base value. Changing target or switching TILT off removes the offset from the synths you leave. Manual edits and running sweeps remain in effect.

A and B use their PERFORM routes. DX follows the sequenced DX track (SEQTRAK CH10, REAPER CH03). With no DX route, `ALL` still controls A and B. For one synth the axis row shows the angle and last CC value accepted by the MIDI output, or `--` if unknown. For `ALL` it shows the common angle.

The `--- TILT ---` group, below the HELPER group:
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

Open MIDI Player with `Fn+8` or `Alt+P`. Press `B` to browse files in `/grooveputer/midi/`. Select a file and press `Enter`: it loads and plays. During `LOADING` or `STARTING`, another press of `Enter` or `Space` keeps playback requested. Once playback starts, `Space` pauses and resumes. The player drives external instruments over USB or DIN. GroovePuter's own synths do not play the file.

The list shows folders, then `.mid` and `.midi` files, by name. `Left/Right` moves a page. `LONG FILE NAMES HIDDEN` means the folder has a MIDI file whose name is longer than 63 characters. Rename it on a computer.

If you hear nothing, read the line above `1-9 MUTE`:

| Line | What to do |
| --- | --- |
| `NO MIDI OUT: EXTERNAL MIDI OFF` | In **PROJECT → MIDI → External MIDI**, select `INT + MIDI`, press `Enter` to save and restart. |
| `NO MIDI OUT: CONNECT USB OR DIN` | No selected output is open. Connect a USB host, or choose DIN in **PROJECT → MIDI → MIDI OUT**. |
| `NO USB. SOUND ONLY ON DIN` | USB is not connected. Notes leave through DIN only, and DIN cannot detect a cable. |
| `3 OF 6 TRACKS: NO OUTPUT` | SEQTRAK routing has no output for the source channels of these tracks. Press `H` to choose one, or `M` for RAW to send every channel unchanged. |
| `SOME CHANNELS: NO OUTPUT` | The same, for part of a track that uses several channels. |
| `NO TRACK ROUTES - LOAD AGAIN` | The file did not start. Load it again. |

The route check counts channels that contain notes. A Program Change on another channel only supplies the instrument label. Each numbered tile is a track and its mute key. A filled tile sounds, an outlined one is muted and a crossed-out one has no output.

With PROJECT tempo (`T`) and the internal clock, the file follows GroovePuter. If the project is stopped, `Enter` only loads the file. Press `G` to start the project, then `Space`.

On MIDI Player, plain `1..9` mute audible MIDI tracks outside the file browser. Plain `0` has no mute action. `Fn+digit` and `Alt+digit` jump between pages. For example, `Fn+1` opens SYNTH A, `Fn+0` opens PROJECT, `Fn+7` opens PERFORM and `Fn+8` stays on the player.

In the file browser, digits never mute tracks. When renaming a file in PLAYER or PROJECT → IMPORT MIDI, plain digits, letters and spaces go into the name. `Fn+digit` and `Alt+digit` keep you in the editor without changing the name.

Core controls include:

- `Enter`: play the selected file; on the player screen, play a stopped or paused one;
- `Space`: play / pause. Pressed while a file loads, it starts the file when it is ready;
- `1..9`: physical-track mute;
- `U`: MIDI TRACKS, the mutes with the output of each track;
- `I`: channel inspector;
- `S` opens the structural inspector.
- `A` marks the first bar and `E` marks the last bar of the loop.
- `D` opens [MIDI Health](#midi-health), even before you load a file.
- `H`: Player <-> HUB MIDI;
- `M`: RAW / SEQTRAK routing mode;
- `C` cycles INTERNAL → USB → DIN, keeping the current FOLLOW setting.
- `T`: tempo mode;
- `L`: loop `OFF -> SONG -> A-B -> OFF`;
- `R`: restart file;
- `X` releases notes held by the MIDI file player. `Alt+Space` is the global Panic shortcut.

A-B loop marks are bar-based. Without explicit marks, A-B starts as a four-bar loop from the playhead. A new file clears the marks.

### MIDI Health

If a cable came loose, reconnect it, select the intended **PROJECT → MIDI → MIDI OUT** and press `Alt+Space` for Panic. Ordinary Stop controls playback. DIN cannot confirm delivery. Check the receiver itself.


| Open D HEALTH with no card | REAPER profile and internal clock |
| --- | --- |
| ![Open D HEALTH with no card](docs/screenshots/0.9.78-dev/files.png) | ![REAPER profile and internal clock](docs/screenshots/0.9.78-dev/reaper-health.png) |

Use `Alt+Y` → Down to select the [clock input](docs/user/MIDI_SETUP.md#clock-input). Older external settings default to USB. If a DIN device used to drive playback, select DIN once. Changing the source resets synchronization. Wait for the newly selected device to start.

Press `Alt+P`, then `D`. You can do this from an empty file browser, even without a card. Press `D` again to return to the browser or player. The bottom right shows the **active profile** and clock source. A pending profile change may still need a restart.

| Display | How to read it |
| --- | --- |
| `CLK INT`, `CLK USB` or `CLK DIN` | INTERNAL uses the project tempo. With external sync, `LOCKED` means the clock is following. At `HOLD` or `LOST`, check the sender and cable. Open `Alt+Y` to choose INTERNAL if you want to continue on your own. |
| `USB` and `M` | `M1` means USB is mounted. `WAIT` means the output is waiting for USB. `SLEEP` means suspended, `BLOCKED` means stalled and `OFF` means the output is disabled. `READY` alone cannot confirm recording at the other end. |
| `DIN OPEN`, `WAIT` or `OFF` | OPEN means the local port is open. GroovePuter cannot detect a DIN cable or a listening receiver. WAIT means the port is selected but unavailable. OFF means it is deselected. |
| `OTHER PORT` | Count of Clock, Start, Continue and Stop messages ignored on the other input while an external source was selected. The count accumulates until reboot. |
| `USB TX` / `RX` | USB sends accepted locally and packets received. Compare the counts before and after playing a few notes. Check the receiving device or DAW too. |
| `REJECT`, `BUSY`, `STALL` | If these counts keep rising, stop playback and check the USB route, host and cable before retrying. |
| `Q` and `QMIN` | The number of queued MIDI file events and the lowest observed queue depth. `--` means no minimum has been measured yet. |

### Record live MIDI in REAPER

1. Save the project. Connect the Cardputer to the computer with a USB data cable. In **PROJECT → MIDI** select USB Role `COMPUTER`, Device Profile `REAPER`, External MIDI `INT + MIDI` and MIDI OUT `USB`. Save each setting, save the project for MIDI OUT and restart when prompted.
2. Check for `REAPER` and `USB READY` in [MIDI Health](#midi-health). For a first test, use INTERNAL clock and set both project tempos alike. This test uses separate starts.
3. Enable the Cardputer MIDI input in REAPER. Arm three tracks with that input, one channel each. Use **CH1 for drums**, **CH2 for Synth A** and **CH4 for Synth B**. DX uses **CH3** when routed. Leave MIDI output back to the Cardputer disabled to avoid echo.
4. Start recording in REAPER. Return to SONG with `Alt+6`, check Song mode and press `Space`. After a few bars stop both transports. Check the recorded notes and their ends in REAPER.

See [MIDI setup](docs/user/MIDI_SETUP.md#record-live-midi-in-reaper) for input settings. Record audio separately to capture the built-in sounds and effects. For a file of the arrangement without a live take, use [Export MIDI](#12-export-midi).

### HUB MIDI

| Select a part and bars | Inspect the notes before saving |
| --- | --- |
| ![Select a part and bars](docs/screenshots/0.9.78-dev/hub-midi.png) | ![Inspect the notes before saving](docs/screenshots/0.9.78-dev/hub-grab.png) |

With a loaded MIDI session:

- `Up/Down`: select projected physical layer;
- plain `Left/Right`: change route immediately (`AUTO`, `CH1..CH10`), including during PLAY;
- `Fn+Left/Right`: physical-track level;
- `Enter` or `1..9`: mute/unmute;
- `S`: solo;
- `L`: cycle the player loop mode; `A` marks its start and `E` marks its end;
- `0`: all MIDI tracks on;
- `O`: show which tracks occupy the SEQTRAK outputs;
- `Y` opens GRAB when the MIDI file is paused or stopped.
- `H`: return to Player.

Solo a layer with `S`. While listening, press `A` on the first bar and `E` on the last bar you want to keep. Pause with `Space` and press `Y` to see the notes. Without an active A-B loop, GRAB starts at the current bar and takes up to GEN LENGTH bars, stopping at the end of the file.

Check the phrase and the proposed free slot on the current page. `Tab` switches between SYNTH A and B for this capture only. The initial choice follows GEN TARGET. An unsaved edit protects that synth, so you can switch to the other one. `Esc` cancels without writing. Press `Y` again to save and open the new melody in the piano roll. You can leave the preview open as long as you need.

Melodies occupy 1, 2, 4 or 8 bars. A `+` marks an extra empty bar. A `*` by the note count means some notes crossed the selection boundary. GRAB takes notes starting inside the range and trims any that extend beyond its end.

Changing a layer’s route drops queued events for its old destination and releases notes on the affected route.

### MIDI OUT: USB, DIN or both

**PROJECT → MIDI → MIDI OUT** selects `USB`, `DIN` through the Grove port, or `USB+DIN`. `Right` or `Enter` moves forward and `Left` moves back. New and cleared projects default to `USB+DIN`, as do older files without this setting. Save the project to keep the choice. MIDI input and incoming clock have separate controls.

In `USB+DIN`, both ports carry the same notes on the same channels. Open DX with `Fn+3` and press `Alt+Tab` then `O` for [port status](docs/user/MIDI_SETUP.md#dx-output-status). `USB OFFLINE` means USB output is unavailable. `DIN OPEN` confirms only that the local port is open. `NEXT` shows a requested change until it takes effect.

Enabled outputs carry notes and Pitch Bend on the routed channels, plus clock and transport messages supported by the profile. When you switch a port off, GroovePuter requests Stop and All Notes Off (CC123) on all 16 channels. A disconnected receiver can miss both. Reconnect, select the correct output and use `Alt+Space` if notes are still sounding. If needed, release the notes on the receiver.

An output enabled during playback can receive notes immediately. Stop and start again to send clock to that port. In DIN-only mode the player can continue without a USB host.

To play an FM-1, Roland S-1, Roland P-6, Circuit Tracks, or another synth with a DIN or TRS MIDI input, plug an M5Stack Unit MIDI (or a similar Grove UART-to-MIDI adapter) into the Grove port and connect its MIDI OUT to the synth with a DIN cable or the TRS adapter that the synth expects.

### Device Profiles: what they cover (and what is SEQTRAK-only)

The eight profiles set the default channels and drum notes shown below. Only basic SEQTRAK MIDI routing has prior hardware confirmation. The combined build, including Studio writes and recording in REAPER, still needs testing on the devices.

| Profile (`PROJECT → MIDI`) | Preferred Wire | Synth A / B / PERFORM DX | Drums | Transport TX | GENRE Sound Presets | Hardware Status |
| --- | --- | --- | --- | --- | --- | --- |
| `SEQTRAK` | USB | CH8 / CH9 / CH10 | CH1–CH7 (note 60) | Clock, Start, Stop (+ RX follow) | Yes | `TESTED` (baseline MIDI) |
| `GM` | USB / DIN | CH1 / CH2 / CH3 | CH10 GM notes | Clock, Start, Stop, Continue, SPP | Yes | Unverified |
| `GENERIC` | USB / DIN | CH1 / CH2 / CH3 | Off | Clock, Start, Stop | No | Unverified |
| `REAPER` | USB | CH2 / CH4 / CH3 | CH1 GM notes | Clock, Start, Stop, Continue, SPP | Yes | Unverified |
| `FM-1` | DIN | CH1 / CH2 / CH3 | Off | Clock, Start, Stop | Yes | `BRIDGE REQUIRED` (not tested) |
| `S-1` | DIN | CH3 / CH4 / CH3 | Off | Clock, Start, Stop | Yes | `BRIDGE REQUIRED` (not tested) |
| `P-6` | DIN | CH4 / CH3 / CH4 | CH11 (notes 48–55) | Clock, Start, Stop | No | `BRIDGE REQUIRED` (not tested) |
| `CIRCUIT` | DIN | CH1 / CH2 / CH3 | CH10 (notes 60/62/64/65) | Clock, Start, Stop | No | `BRIDGE REQUIRED` (not tested) |

The DX column above applies to the PERFORM keyboard. DX patterns in PATTERN and SONG use only SEQTRAK CH10 or REAPER CH3. Use **External MIDI → INT + MIDI** to send notes. Changing the profile leaves that switch alone. [MIDI files](#12-export-midi) use the project’s own channels.

- The Yamaha profile enables SEQTRAK Studio, including HUB, MELODY and the seven-lane DRUMS editor. The other profiles omit Yamaha SysEx, receiver-mode CC26 and EQ CC20/21. They use the regular sequencer, performance and MIDI pages.
- **SYNTH A/B MIDI** shares nine controls across profiles. They are CUTOFF, REVERB, DELAY, RESO, VOLUME, ATTACK, RELEASE, PAN and EXPR. Check how the receiving instrument interprets each CC. Individual synth control templates are unavailable.
- **MIDI Player** has its own routing choice. `M` switches between RAW and SEQTRAK. `H` opens HUB MIDI to inspect and adjust layers. Changing the project profile does not add another Player routing mode.

For the actions that write immediately, the meaning of `CUT`, and how to read back a partial paste, see [SEQTRAK write safety](docs/testing/SEQTRAK_WRITE_SAFETY.md).

### Import a MIDI file

Use Save As to make a working copy. A successful import saves the project. Open **PROJECT → Import MIDI**, choose a file and use `T` to assign each row to A, B, DRUMS or SKIP. Mark the first and last source bars with `S` and `E`.

Press `Tab` for the advanced settings. With Length set to AUTO, the range ends at the last compatible note on a selected route. On Method, press `F` or `Enter` to find a contiguous block free on all selected tracks. Even a percussion step with a selected sound and no hit can occupy a slot. If the search fails, change Target or repeat the search before using Execute.

Check Target and Length and press `Enter` on Execute. If the chosen block contains data, review the replacement warning. Press `R` on Execute only to replace those slots deliberately. Press `Esc` to cancel. Changing the settings cancels the pending confirmation. APPEND controls how rows are added to SONG. It does not protect an occupied destination from an explicit replacement.

## 11. Save and Undo

| Save the current project | Export the committed Song |
| --- | --- |
| ![Save the current project](docs/screenshots/0.9.78-dev/save.png) | ![Export the committed Song](docs/screenshots/0.9.78-dev/export.png) |

**Accept the part, then save the project.** A local synth’s Working version is what you are editing. Its saved slot holds the last accepted version. A project save includes the accepted material, Song rows and project settings. It can succeed while Working edits are still outstanding.

1. Stop playback. On each edited local synth, review Working. For a Melody, [compare it with Saved](#compare-working-and-saved) before deciding.
2. Press `Alt+Enter` to keep the edit in the slot, or `Alt+Backspace` to restore the previous version. In SEQTRAK Studio, `Alt+Enter` on an occupied step opens a new-note draft. Return to the **local** synth first.
3. Press `Alt+0` and use `Tab` to reach **PROJECT → SCENES**. Select **Save**, press `Enter` and wait for `Project and songs saved`. If you see `PROJECT SAVED; WORKING UNSAVED`, return to the synth, accept any edits you want and save the project again before loading another project or switching off.

| On the SCENES page | Result |
| --- | --- |
| **Save** + `Enter` | Saves under the current name. An unnamed project asks for a name. |
| **Save** + `A` | Opens Save As. Enter a different, unused name to keep a separate copy. After success, you continue in the copy. |
| **Load Scene** + `Enter` | Opens the project list. Choose the name and press `Enter`. Check the Song rows and assigned slots. Loading clears NEXT. |
| **New** + `Enter` | Proposes a name for a blank project. Confirm with `Enter` or cancel with `Esc`. Existing project, backup and pattern files reserve their names. |
| **Clear Project** | Clears the current project after confirmation. Use New for a fresh session. |

**Read the Save row.** `NEW` means there is no saved project yet. `UNSAVED` refers to changes in the project. `SAVED | WORKING A+B*` means the project is on the card and both synth edits are still temporary. After accepting A and saving again, only `WORKING B*` remains. A Melody hidden behind STEPS counts too. Use `Alt+R` on the local synth to return to it.

| Both synths have temporary edits | New starts with CANCEL selected |
| --- | --- |
| ![SAVED and WORKING A+B](docs/screenshots/0.9.78-dev/working.png) | ![Cancel a change of project](docs/screenshots/0.9.78-dev/cancel.png) |

New and Load ask before discarding edits. Clear also erases the saved project. `Esc` returns to the project. To continue without keeping the edits, select the left button and press `Enter`. A USB role restart waits for you to accept or discard each temporary edit and save any project changes.

**Keep an original.** Use Save As before experimenting. Replace the proposed name with an unused one. The current name and its spelling variants are refused. An orphaned backup or pattern also reserves a name. If you see `NAME USED: ENTER REPLACES`, another `Enter` overwrites that project. Press `Esc` and choose a new name to keep it.

### Recover after an interrupted save

Look next to **Load Scene**. `RECOVERED ORIGINAL` means the copy was interrupted before the switch. `RECOVERED SAVE AS` means the new project was selected. `PREV SAVE` and `SAVED` identify the earlier and later complete versions. `AUTOSAVE` or `BACKUP` identifies the recovery source. Check the name, tempo and both ends of the Song before deciding which version to keep.

**SD ERROR / RESTART.** If the recovery record or the selected project cannot be read, the startup scene is protected against saving over your work. Power down, make a backup of the card, check it on a computer and restart with a readable copy. Keep the original card intact. If Save As finished writing a copy but the active project name is missing or ambiguous, GroovePuter leaves both projects and the recovery record in place. Keep the entire folder together, including temporary and backup files. Restarting with the same damaged card may show the warning again.

After an edit, GroovePuter waits for about five seconds of inactivity before attempting a recovery save. Playback and an open TAKE draft defer it. Recovery saves pair the project with the current pattern page. They cannot guarantee the last few edits or preserve a live performance. Use Save before switching off.

- After a restart or Load Scene, GroovePuter tries a readable recovery copy first. If you see `Recovered unsaved project` or `RECOVERED; NEXT CLEARED`, inspect the arrangement. Use Save As with a fresh name to keep that version separately.
- At `AUTOSAVE FAILED / CHECK SD` or `SAVE FAILED / CHECK SD AND RETRY`, keep the project open. Check the card and available space, then retry Save. Wait for a success message before restarting or removing the card.

`Ctrl+Z` handles the last supported local edit. In STEP SETTINGS this can be a single key press. In SONG the copy command can be undone or redone. Keep project copies for longer history. Local Undo cannot reverse writes already sent to SEQTRAK.

## 12. Export MIDI

Export works offline with any device profile. It writes the selected Song’s accepted parts, including temporarily muted parts. The four standard tracks are Conductor (tempo), Synth A, Synth B and Drums. If any Song row links to a DX pattern with notes, the file adds one DX track.

1. Stop playback, check the selected Song and open **PROJECT → SCENES → Export MIDI**.
2. On first use, press `Enter` to review **MIDI EXPORT MAP**. The current profile suggests channels and drum notes. Profiles without a drum map get General MIDI drums for the file only.
3. Use up/down to select a part and left/right to change its channel. On a drum row, `Tab` switches between channel and note. Give DX a channel unused by either synth or any drum. `Esc` cancels.
4. Press `Enter` to export. Wait for `MIDI EXPORTED` and the new filename in `/grooveputer/midi/`. Use [Save or Save As](#11-save-and-undo) to keep the accepted map for both Song slots.

Next time, `Enter` on **Export MIDI** writes the file directly. Press left or right there to change the map. Switching profiles or ports leaves a saved map intact. Editing the map leaves live routing unchanged.

Conditional and probability notes become always-on notes with track markers. Temporary performance macros, Voice audio, drum effects and internal drum automation stay out of the file.

If export fails, keep the editable project and check the [export message](docs/user/TROUBLESHOOTING.md#midi-export) before retrying. A MIDI file cannot restore the project’s patches and effects.

## 13. Help and recovery

Use the bottom line for the current action and `Alt+H` for page help. For an unexpected message, check [Troubleshooting](docs/user/TROUBLESHOOTING.md). For a complete list of controls open the [Cardputer key map](src/ui/docs/keys.md).

### Recovery screen after a freeze

The device resets by itself only when the UI loop is blocked or starved for about 12 seconds. After such a reset, the next start shows a recovery screen before the normal one. Its headline is `RECOVERED FROM A FREEZE` (`A CRASH` after a firmware panic, `BROWNOUT` after a power dip). The screen also lists the last stage the program reached (for example `Stage: scene load: apply`), its sub-step, the time since boot at that stage, the free and largest heap blocks, and, during an audio wait, one `AUDIO` line: how many audio blocks ran during the wait, and whether a pause was requested (P) and taken (A).

Press any key to continue. Without a key press the screen continues by itself after 60 seconds.

Boot-loop guard: after two failed starts in a row, the next start does not restart itself if it stops before the recovery screen can appear. If the device then stays blank or frozen, switch it off and on.

Two cases do not show this screen:

- A full power loss (battery removed, power cut with no reset in between) shows no report.
- Keys that stop responding while the screen keeps changing is a different problem: the UI loop is running, so the watchdog does not reset. Report it with what you were doing.

If the screen shows `COREDUMP SAVED: <task> PC 0x...`, a crash dump of this firmware is kept on the device for the developer, with the task and address where it faulted. You do not need to do anything with it. Send a photo of the screen with what you were doing and the firmware version. Release builds have no serial log, so the photo is the only record of where it stopped.

## 14. Install and update

Back up the entire microSD card before updating. Work on a copy until you have reopened a familiar project and checked its Song rows and patterns. If the card still has `scenes`, `patterns`, `projects` and `midi` at its root, follow the [SD migration instructions](docs/releases/0_9_38_RELEASE.md#before-you-update-move-your-files-on-the-sd-card) to move them under `/grooveputer/`.

Use the **application image** for M5Launcher. A full `.merged.bin` image replaces the launcher and the saved USB role. Check the filename and build version before flashing. See the [Instrument Polish build notes](docs/releases/INSTRUMENT_POLISH.md) for the Cardputer ADV configuration and the remaining hardware checks.
