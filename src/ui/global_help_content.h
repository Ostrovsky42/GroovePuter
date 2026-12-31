#pragma once

#include <cstring>
#include "src/midi/seqtrak/config.h"
#include "src/platform/cardputer_capabilities.h"

#include "workflow_mode.h"

namespace HelpContent {

constexpr const char* kGlobalLines[] = {
    "=== GLOBAL ===",
    "Alt+H       Toggle this help",
    "Ctrl+Z      Undo last edit",
    "Fn+Ctrl+Z   Redo (up to 4 edits)",
    "Ctrl+Y      Redo",
    "Up/Down     Scroll help",
    "Left/Right  Help top/end",
    "Tab         Next help section",
    "--- NAVIGATION ---",
    "Fn+M        Workspace launcher",
    "GENERATE [OFF] opens DEVICE",
    "Fn+Tab      Next workflow",
    "[ / ]       Prev/next page",
    "Fn+[ / ]    Prev/next workflow",
    "Alt+[ / ]   Prev/next pattern page",
    "Alt/Fn+digit Jump to page:",
    " 1 SYN-A 2 SYN-B 3 DX 4 DRUMS 5 HUB",
    " 6 SONG 7 PERF 8 PLAY 9 GENRE 0 PROJ",
    "--- PLAYBACK ---",
    "Space       Start / stop",
    "Alt+P       MIDI Player",
    "Alt+Y       Tempo / MIDI clock",
    "Ctrl+=/-    BPM +1 / -1",
    "Alt+V       GENRE",
    "Alt+W       Waveform except CORE",
    "Alt+\\       Theme: CLEAN/CYBER",
    "Alt+X       LiveMix ON/OFF",
    "--- LIVE CONTROL ---",
    "Alt+U       Open / close panel",
    "  Ctrl+1..0  Live mute (3 = DX)",
    "  Hold 1..0 solo, QWER punch",
    "  Exit clears temporary overrides",
    "Alt+Space   Emergency Panic",
    "Alt+M       Song mode ON/OFF",
    "--- Track mute fallback ---",
    " 1 A  2 B  3 DX  4..0 DRUMS",
    " Underline = muted, flash = hit",
    "Esc/Bksp/`  Back / previous page",
    "Ctrl+Alt+Bksp x2 Reset project",
};

constexpr const char* kGenreLines[] = {
    "=== GENRE 1/3 ===",
    "Up/Dn field   Left/Right change",
    "Tab         INPUT, then FEEL",
    "KEY         L/R root, M scale",
    "Enter       RECIPE list or KEY scale",
    "Generation OFF: no ATLAS 4 data",
    "Fn+M        GENERATE [OFF] > DEVICE",
    "--- INPUT 2/3 (Tab) ---",
    "TARGET      A/B for MIDI GRAB",
    "GRAB LENGTH 1/2/4/8 bars",
    "No texture or feel changes",
    "Up/Dn row   Left/Right change",
    "Tab         FEEL",
    "Esc         Back to GENRE",
};

constexpr const char* kSynthALines[] = {
    "=== SYNTH A PATTERN ===",
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
    "Alt+T       Linked part (STOP)",
#endif
    "Tab         Local / Notes",
    "Alt+Tab     MIDI / Local",
    "L/R select  U/D value   Ctrl fine",
    "Enter       Local More / MIDI Sweep",
    "MIDI R      Remote if available",
    "More S      Sound bank",
    "Esc         Back to editor",
    "Q..I        Select pattern 1..8",
    "B           Toggle bank A/B",
    "Ctrl+1/2    Bank A/B (direct)",
    "Alt+[ / ]   Pattern page",
    "Arrows      Move cursor",
    "L           Pair view + play N, N+1",
    "--- STEP ENTRY ---",
    "N           NOTE ENTRY on/off",
    "C           Repeat last note in NOTE",
    "-/=         NOTE row octave -/+",
    "            Octaves 1-2 .. 5-6",
    "Ctrl+Arrows Select area",
    "A/Z         Note +/-",
    "S/X         Octave +/-",
    "Alt+Arrows  Rotate/parameter edit",
    "Ctrl+J/K    Rotate STEPS -/+1",
    "Ctrl+A      Select all",
    "Alt+A       Accent",
    "Alt/Ctrl+S  Slide",
    "Alt+E       Step settings",
    "            Bksp field, Ctrl+Bksp all",
    "F           Retrig on/off",
    "Alt+Up/Dn   Retrig count 1..8",
    "Bksp/Del    Clear step (REST)",
    "Ctrl+Bksp   Clear whole pattern",
    "Ctrl+C/V    Copy/Paste",
    "Esc/`       Clear selection",
    "L           PAIR: Ctrl+A, Ctrl+C",
    "Down        Next slot, Ctrl+V paste",
    "--- MELODY (Alt+R / Opt) ---",
    "Ctrl+B      Block, arrows to size",
    "Ctrl+C/X    Preview copy/move",
    "Arrows      Aim, Ctrl+V place",
    "Esc         Cancel preview",
    "Ctrl+A      Select whole bar",
    "Alt+J       Local Roll zoom 1/2/4",
    "--- ANSWER (MELODY) ---",
    "Alt+F       Preview a second bar",
    "One bar, up to 64 notes. Bar 2 empty.",
    "Left/Right  Choose an ending",
    "RESOLVE     Land on the tonic",
    "CONTINUE    Follow the contour",
    "RETURN      Lead back to bar 1",
    "Enter       Keep bar 2 after HEARD",
    "Esc         Cancel without changes",
    "--- EDIT NOTES ---",
    "Up/Dn A/Z   Note along the key",
    "Ctrl+Up/Dn  Semitone",
    "S/X         Octave +/-",
    "--- BAR VARIATIONS ---",
    "D           Vary bar, then original",
    "NUDGE +/-1  Move by one 16th",
    "NUDGE +/-2  Move by two 16ths",
    "STACC/LEG   Short / joined notes",
    "REVERSE     Reverse pitch order",
    "--- NOTES AND CHORDS ---",
    "Alt+A       Accent",
    "Alt+S/Alt+E Slide / note+TIME/LEN",
    "H           Chord / one more tone",
    "C           Next note of chord",
    "Alt+C       Chord -> arpeggio",
    "Aa/Ctrl+G   Grid step",
    "K / M       Key tonic / scale",
    "Q..I / B    Load Melody or STEPS",
    "--- MELODY BARS ---",
    "Ctrl+Left/Right Prev/next bar",
    "L / Alt+L   Bars 1-8 (+ / -)",
    "Alt+N       New empty melody",
    "Enter       Insert note at cursor",
    "Bksp        Delete note",
    "Ctrl+Bksp   Clear whole melody",
    "Alt+Left/Right Note length",
    "Alt+Up/Dn   Scroll pitch window",
    "J           Join with next note",
    "V           Roll / List view",
    "Ctrl+C/V/D  Copy/paste/dup bar",
    "Ctrl+Fn+C   Copy whole melody",
    "Alt+I       Arm Saved while stopped",
};

constexpr const char* kSynthBLines[] = {
    "=== SYNTH B PATTERN ===",
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
    "Alt+T       Linked part (STOP)",
#endif
    "Tab         Local / Notes",
    "Alt+Tab     MIDI / Local",
    "L/R select  U/D value   Ctrl fine",
    "Enter       Local More / MIDI Sweep",
    "MIDI R      Remote if available",
    "More S      Sound bank",
    "Esc         Back to editor",
    "Q..I        Select pattern 1..8",
    "B           Toggle bank A/B",
    "Ctrl+1/2    Bank A/B (direct)",
    "Alt+[ / ]   Pattern page",
    "Arrows      Move cursor",
    "L           Pair view + play N, N+1",
    "--- STEP ENTRY ---",
    "N           NOTE ENTRY on/off",
    "C           Repeat last note in NOTE",
    "-/=         NOTE row octave -/+",
    "            Octaves 1-2 .. 5-6",
    "Ctrl+Arrows Select area",
    "A/Z         Note +/-",
    "S/X         Octave +/-",
    "Alt+Arrows  Rotate/parameter edit",
    "Ctrl+J/K    Rotate STEPS -/+1",
    "Ctrl+A      Select all",
    "Alt+A       Accent",
    "Alt/Ctrl+S  Slide",
    "Alt+E       Step settings",
    "            Bksp field, Ctrl+Bksp all",
    "F           Retrig on/off",
    "Alt+Up/Dn   Retrig count 1..8",
    "Bksp/Del    Clear step (REST)",
    "Ctrl+Bksp   Clear whole pattern",
    "Ctrl+C/V    Copy/Paste",
    "Esc/`       Clear selection",
    "L           PAIR: Ctrl+A, Ctrl+C",
    "Down        Next slot, Ctrl+V paste",
    "--- MELODY (Alt+R / Opt) ---",
    "Ctrl+B      Block, arrows to size",
    "Ctrl+C/X    Preview copy/move",
    "Arrows      Aim, Ctrl+V place",
    "Esc         Cancel preview",
    "Ctrl+A      Select whole bar",
    "Alt+J       Local Roll zoom 1/2/4",
    "--- ANSWER (MELODY) ---",
    "Alt+F       Preview a second bar",
    "One bar, up to 64 notes. Bar 2 empty.",
    "Left/Right  Choose an ending",
    "RESOLVE     Land on the tonic",
    "CONTINUE    Follow the contour",
    "RETURN      Lead back to bar 1",
    "Enter       Keep bar 2 after HEARD",
    "Esc         Cancel without changes",
    "--- EDIT NOTES ---",
    "Up/Dn A/Z   Note along the key",
    "Ctrl+Up/Dn  Semitone",
    "S/X         Octave +/-",
    "--- BAR VARIATIONS ---",
    "D           Vary bar, then original",
    "NUDGE +/-1  Move by one 16th",
    "NUDGE +/-2  Move by two 16ths",
    "STACC/LEG   Short / joined notes",
    "REVERSE     Reverse pitch order",
    "--- NOTES AND CHORDS ---",
    "Alt+A       Accent",
    "Alt+S/Alt+E Slide / note+TIME/LEN",
    "H           Chord / one more tone",
    "C           Next note of chord",
    "Alt+C       Chord -> arpeggio",
    "Aa/Ctrl+G   Grid step",
    "K / M       Key tonic / scale",
    "Q..I / B    Load Melody or STEPS",
    "--- MELODY BARS ---",
    "Ctrl+Left/Right Prev/next bar",
    "L / Alt+L   Bars 1-8 (+ / -)",
    "Alt+N       New empty melody",
    "Enter       Insert note at cursor",
    "Bksp        Delete note",
    "Ctrl+Bksp   Clear whole melody",
    "Alt+Left/Right Note length",
    "Alt+Up/Dn   Scroll pitch window",
    "J           Join with next note",
    "V           Roll / List view",
    "Ctrl+C/V/D  Copy/paste/dup bar",
    "Ctrl+Fn+C   Copy whole melody",
    "Alt+I       Arm Saved while stopped",
};

constexpr const char* kDxLines[] = {
    "=== DX ===",
    "Alt+O       Toggle local TB-303",
    "Tab         Local / Notes",
    "Alt+Tab     MIDI / Local",
    "Knobs       A/Z Cutoff  S/X Reso",
    "            D/C Env     F/V Decay",
    "L/R focus   U/D adjust  Ctrl fine",
    "Ctrl+R      Reset focused knob",
    "MIDI Enter  Sweep    O Ports",
    "M Memory    D Timing  P DSP",
    "C Cores     J Jobs    T Clock",
    "A1..B8      Same slots on every page",
    "Enter       Toggle step",
    "--- STEP ENTRY ---",
    "N           NOTE ENTRY on/off",
    "-/=         NOTE row octave -/+",
    "Q..I        Select pattern 1..8",
    "B           Toggle bank A/B",
    "Arrows      Move cursor",
    "A/Z         Note +/-",
    "S/X         Octave +/-",
    "Alt+E       Velocity / gate",
    "Ctrl+Arrows Select steps",
    "Ctrl+C/V    Copy / paste steps",
    "Bksp        Clear step",
    "3           Mute / unmute DX",
    "L           PAIR: Ctrl+A, Ctrl+C",
    "Down        Next slot, Ctrl+V paste",
    "--- MELODY (Alt+R / Opt) ---",
    "Ctrl+B      Block, arrows to size",
    "Ctrl+C/X    Preview copy/move",
    "Arrows      Aim, Ctrl+V place",
    "Esc         Cancel preview",
    "Ctrl+A      Select whole bar",
    "Alt+J       Local Roll zoom 1/2/4",
    "Alt+N       New empty melody",
    "Enter       Insert note at cursor",
    "L / Alt+L   Longer / shorter melody",
    "Alt+E       Note settings",
    "Alt+Left/Right Note length",
    "V           Roll / List view",
    "Bksp        Delete note",
};

constexpr const char* kSynthASoundLines[] = {
    "=== SYNTH A SOUND ===",
    "Tab         Local / Notes",
    "Alt+Tab     MIDI / Local",
    "Enter       More / MIDI Sweep",
    "Left/Right  Select parameter",
    "Up/Down     Change value",
    "Ctrl  Fine adjustment",
    "Ctrl+1/2    Pattern bank",
    "Q..I        Pattern when NOTE off",
    "A/Z S/X D/C F/V Quick controls",
    "T/G         Oscillator +/-",
    "Y/H         Filter type +/-",
    "N/M         Distortion/Delay",
    "Ctrl+A/X/C/V Reset parameter",
    "Ctrl+R      Reset focused knob",
    "TB303 Ctrl+A: cutoff 800Hz",
};

constexpr const char* kSynthBSoundLines[] = {
    "=== SYNTH B SOUND ===",
    "Tab         Local / Notes",
    "Alt+Tab     MIDI / Local",
    "Enter       More / MIDI Sweep",
    "Left/Right  Select parameter",
    "Up/Down     Change value",
    "Ctrl  Fine adjustment",
    "Ctrl+1/2    Pattern bank",
    "Q..I        Pattern when NOTE off",
    "A/Z S/X D/C F/V Quick controls",
    "T/G         Oscillator +/-",
    "Y/H         Filter type +/-",
    "N/M         Distortion/Delay",
    "Ctrl+A/X/C/V Reset parameter",
    "Ctrl+R      Reset focused knob",
    "TB303 Ctrl+A: cutoff 800Hz",
};

constexpr const char* kDrumLines[] = {
    "=== DRUMS ===",
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    "Alt+T       Linked drum + step",
#endif
#if GROOVEPUTER_ENABLE_SAMPLER
    "Tab         GRID/SOUND/SAMPLES",
#else
    "Tab         GRID / SOUND",
#endif
    "Alt+R       RHYTHMS on the grid",
    "SOUND       SWG HUM: L/R, Ent AUTO",
    "SWING       AUTO uses FEEL, 0% even",
    "Q..I        Select pattern 1..8",
    "B           Toggle bank A/B",
    "Ctrl+1/2    Bank A/B (direct)",
    "Alt+[ / ]   Pattern page",
    "Arrows      Move cursor",
    "Ctrl+Arrows Select area",
    "Enter       Toggle hit",
    "Ctrl+J/K    Rotate drum lane -/+1",
    "A           Toggle accent",
    "Alt+E       prob/time/vel/FLAM/ROLL",
    "Alt+O       Cycle DRUMS output",
    "4..0        Mute by lane label",
    "4 KIK 5 SNR 6 CLP 7 HH1 8 HH2",
    "9 PERC1 (both)   0 PERC2",
    "V           Tone / PERC1 layer",
    "M           Mute focused voice",
    "--- RHYTHMS (LOCAL) ---",
    "Opt/Aa/Alt+R Open on DRUMS grid",
    "Up/Down     Choose a rhythm",
    "Left/Right  Choose a variant",
    "G / Alt+G   Next group / previous",
    "Tab/Space   Preview on / off",
    "Enter       Replace ALL 7 lanes now",
    "Muted lanes are replaced too.",
    "Esc         Exit without changes",
    "PENDING     Wait to hear the choice",
    "M           Solo drums in preview",
    "1..0        Temporary mutes",
    "Ctrl+Z      Undo on the grid",
    "--- DRUM GRID ---",
    "Bksp/Del    Clear cell/selection",
    "Ctrl+Bksp   Clear whole pattern",
    "Ctrl+C/V    Copy/Paste",
#if GROOVEPUTER_ENABLE_SAMPLER
    "--- SAMPLES ---",
    "SAMPLES M   Layer ON/OFF",
    "SAMPLES Bksp Clear pad sample",
    "SAMPLES Enter Preview pad",
    "SAMPLES Q-I Audition pads 1..8",
#endif
    "Space       Transport on every tab",
    "Esc/`       Clear selection",
};

constexpr const char* kSongLines[] = {
    "=== SONG ===",
    "Arrows      Move cursor",
    "Ctrl+Arrows Select area",
    "Enter       Open cell pattern",
    "Q..I        Assign existing pattern",
    "DX slots    A1..A8 = 01..08",
    "            B1..B8 = 09..16",
    "Enter on DX Open slot, B picks bank",
    "Bksp on DX  Remove row assignment",
    "C           Capture loop in PATTERN",
    "Enter       Place after preview",
    "Esc         Cancel placement",
    "--- SONG ROWS ---",
    "Z           LIVE: Tab timing, Enter",
    "B           Pattern bank A/B (assign)",
    "D           Repeat row (linked)",
    "Ctrl+D      Copy row to free slots",
    "Ctrl+U      Separate linked cell",
    "Ctrl+Z      Undo last edit",
    "Fn+Ctrl+Z   Redo (or Ctrl+Y)",
    "Ctrl+N/M    Insert/delete row",
    "Alt+B       Flip bank of stored refs",
    "Ctrl+B      Play A/B (2x cancels)",
    "V           Cycle lanes ALL/AB/DR",
    "X           Split compare",
    "--- JOINS AND LOOPS ---",
    "K           Preview join into row",
    "K Esc Space End join, restore loop",
    "L           Loop 4 rows / selection",
    "Ctrl+L      Loop selection / off",
    "Ctrl+R      Reverse playback",
    "Alt+X       LiveMix ON/OFF",
    "Ctrl+C/V    Copy/paste links",
    "Ctrl+1..8   Jump edit page 1..8",
    "P           Cursor to playhead",
    "Ctrl+W/S    Jump 8 rows",
    "Alt+Q/E/R/T Save markers 1..4",
    "Ctrl+Alt+Q/E/R/T Jump markers",
    "Ctrl+Alt+Up/Dn Song top/end",
    "F           FORM: energy curve",
    "In FORM: Up/Dn 7 levels, Enter 4/8",
    "In FORM: G rows, P style",
    "Opt         Cell source STEP/MEL",
    "Bksp        Clear cell",
    "Ctrl+Bksp   Clear full Song",
};

constexpr const char* kPhraseProductLines[] = {
    "=== MATERIAL ===",
    "Up/Down     Focus field",
    "Left/Right  Adjust focused field",
    "TO          APPEND or EXPLICIT",
    "Enter(TO)   Explicit -> Append",
    "Enter(BAR)  Focus accepted bar",
    "Generation OFF: no ATLAS 4 data",
    "Fn+6        SONG: C captures a loop",
    "R           Make room / reuse",
    "R then S    Inspect unused slots",
    "Alt+]       Next pattern page",
    "LAST        Retrospective only",
    "FREE/OCCUPIED/NO ROOM at TO",
};

constexpr const char* kPhraseLines[] = {
    "=== PHRASE CORE ===",
    "1..4        Select Phrase A/B/C/D",
    "Up/Down     Capture length 1/2/4/8",
    "Left/Right  Preview Phrase bar",
    "Ctrl+L/R    Move TO row +/-1",
    "Ctrl+U/D    Move TO row +/-8",
    "R           Cycle capture role",
    "P           Cycle derive parent",
    "Enter       Capture current Song row",
    "D           Derive parent into slot",
    "W           INSERT before TO row",
    "            Moves following rows",
    "Alt+W       REPLACE at TO row",
    "            Other rows stay put",
    "Bksp/Del    Clear selected Phrase",
    "REF        Mutable pattern references",
};

constexpr const char* kHubLines[] = {
    "=== OVERVIEW / SEQUENCER HUB ===",
    "Up/Down     Select track",
    "Left/Right  Select step",
    "1 A   2 B   3 DX    Mute / unmute",
    "4..0        Mute drum lanes",
    "Fn+3        Open DX",
    "Fn+7        Record in PERFORM",
    "- / =       Track volume down/up",
    "X           Toggle hit/note",
    "A           Toggle accent",
    "Enter       Open track detail",
    "Esc/Bksp    Return to overview",
    "Space       Transport",
    "Q..I        Select local pattern",
    "B           Toggle pattern bank",
    "Ctrl+C/V    Copy/Paste",
    "M           Open HUB MIDI",
    "HUB MIDI",
    "Up/Down     Select a layer",
    "S           Solo / restore mix",
    "A / E       Mark first / last bar",
    "L           Loop off / song / A-B",
    "Space       Play / pause MIDI",
    "Y           Preview while paused",
    "No A-B      GRAB LENGTH from here",
    "Tab         Choose SYNTH A or B",
    "Y           Save to a free slot",
    "Esc         Cancel without saving",
    "+           Added empty bar",
    "* on notes  Notes cross an edge",
    "Enter, 1..9 Mute / unmute layer",
    "0           Restore all tracks",
    "Left/Right  Change output",
    "Fn+L/R      Track level",
    "O           SEQTRAK outputs",
    "H / Esc     Return from HUB MIDI",
};

constexpr const char* kFeelLines[] = {
    "=== FEEL 3/3 ===",
    "Feel = timing/velocity only",
    "Tab/Up/Dn   Select field",
    "Left/Right  Adjust value/preset",
    "Ctrl  Fast adjustment",
    "Enter/Space Apply FEEL preset",
    "Profile     Straight/Swing/Laid/Push",
    "Swing       Runtime offbeat timing",
    "Feel Amount Bounded role offset",
    "Vel Human   Velocity deviation",
    "No notes, roles or sound changes",
};

constexpr const char* kProjectLines[] = {
    "=== PROJECT / SETUP ===",
    "DEVICE      Generation OFF",
    "ATLAS 4     No verified data",
    "Tab         Next section",
    "Up/Down     Select row",
    "Left/Right  Adjust value/focus",
    "Enter       Open or activate",
    "G           Jump to Genre",
    "Esc/Bksp    Close dialog/go up",
    "X           Delete scene (Load list)",
    "A           Save As (Save row)",
    "New         Name it, Enter creates",
    "R           Rename (Load list)",
    "Import: Tab Open MIDI matrix",
    "Method: F   Find free block",
    "R replaces only after warning",
    "Esc cancels replacement",
    "MIDI OUT    USB / DIN / USB+DIN",
    "R/Enter     Next, L goes back",
    "  Wire on in PLAY: clock at Start",
};

constexpr const char* kPerformLines[] = {
    "=== MIDI KEYBOARD / PERFORM ===",
    "INPUT > MIDI IN: L/R enable",
    "Enter       Open MIDI Learn",
    "Up/Dn K1-K4   L/R parameter",
    "Tab synth A/B   P profile",
    "B bank: SOUND GEN MIX FX",
    "        PERF EUCLID",
    "R record all   D one row",
    "L 1/2/4/8 bars  V play",
    "U undo motion   C clear",
    "F FX bank: S store C copy N name",
    "LISTEN CH + Enter: MULTI",
    "Tab USB/BLE   P example",
    "SEND TO + Enter: PLAY/STEP",
    "PROJECT MIDI Input: B BLE",
    "Alt+Space   Global Panic",
    "SONG Z LIVE  Tab timing",
    "A/D window   S/W length",
    "Enter cue    Esc cancel",
    "SYN MORE S: sounds / M mode",
    "TB303 L glide  J/K time",
    "Enter learn   X clear   Esc exit",
    "Master: Enter again to confirm",
    "--- PLAY NOTES ---",
    "QWERTYUIOP  Upper note manual",
    "ASDFGHJKL   Lower note manual",
    "N           NOTE mode ON/OFF",
    "\\           Cycle output target",
    "Scale       KEY tools row + L/R",
    "- / =       Octave down/up",
    "X           Panic: HELPER+loop stop",
    "--- LOOP RECORDING ---",
    "Z           Loop REC/DUB",
    "C           Loop PLAY/STOP",
    "V           Loop UNDO pass",
    "B           Loop HOLD layer",
    "Del         Loop CLEAR (V undo)",
    "Ctrl+Z      Undo loop or synth",
    "'           TILT to CC ON/OFF",
    "M           Loop layer 1/2",
    "KEY TARGET  A / B / DX / drums",
    "Alt+O       Select internal output",
    "LOOP CH     TARGET for local play",
    "--- RECORD OPTIONS ---",
    "COUNT IN    One bar / off",
    "CLICK       Monitor beats only",
    "QUANTIZE    0-100%, 0 restores",
    "REC: KEYS / SOUND (LOOP)",
    "Loop: 1/96 grid; triplets kept",
    "Loop: 1-8 bars, 192 notes",
    "Loop: BARS repeats, V undo",
    "Loop: TO MELODY, Enter x2",
    "TO DRUMS    One bar, Enter twice",
    "DX / drums  Stop before transfer",
    "Tab         PERFORMANCE TOOLS / next",
    "Backspace   Previous context",
    "Up/Down     Select parameter row",
    "Left/Right  Change selected value",
    "Enter       Toggle/secondary action",
    "Esc/`       Close tools layer",
};

constexpr const char* kPlayerLines[] = {
    "=== MIDI PLAYER ===",
    "Enter       Play selected MIDI file",
    "Space       Play / pause",
    "Sound goes  To USB / DIN only",
    "H           HUB MIDI: track outputs",
    "1..9        Mute (not in browser)",
    "  Crossed   Track has no output",
    "U           Tracks: mute and output",
    "I           Channel inspector",
    "S           Structural inspector",
    "D           MIDI health / stats",
    "  DIN OPEN  Port only, cable unknown",
    "B/Bksp      Files or previous panel",
    "Arrows      Select/seek/adjust BPM",
    "Left/Right  Page in the file list",
    "C           Clock INT / USB / DIN",
    "T           Tempo mode",
    "M           RAW (all) / SEQTRAK",
    "G           Groove transport/follow",
    "R           Restart file",
    "V           Velocity boost",
    "X           Panic SMF notes",
};

constexpr const char* kSeqtrakLines[] = {
    "=== SEQTRAK STUDIO ===",
    "Alt+T       Return to local track",
    "[ / ]       HUB / MELODY / DRUMS",
    "Fn+1..0     1/2 A/B  3 DX  4..0 drums",
    "--- HUB ---",
    "Up/Down     Select channel 1..11",
    "L/R or -/=  Channel CC7 volume (+/-5)",
    "Ctrl+L/R    Fine volume (+/-1)",
    "M           Channel CC23 mute toggle",
    "Enter       Open Drum / Synth",
    "CH11 1-7    Audition sampler pads",
    "--- MELODY (S1 / S2 / DX) ---",
    "1..3        Switch S1 / S2 / DX part",
    "4           Switch to SEQTRAK DRUMS",
    "Ctrl+C/V    Copy/paste bar (Loc/SEQ)",
    "Ctrl+Fn+C   Copy whole melody",
    "  Read only if removing or cutting",
    "Ctrl+Z      Undo local bar preview",
    "Fn+Ctrl+Z   Redo preview (or Ctrl+Y)",
    "Esc         Cancel preview",
    "G           Gate step 120/10/1",
    "L / Alt+L   Preview bar length preset",
    "J           Zoom Roll 1/2/4 bars",
    "N           New note draft at step",
    "M           Key lock & Scale-Fold",
    "Alt+E       Note settings / new note",
    "Aa          New note length",
    "Q           Audition focused note",
    "Alt+L/R     Adjust Gate (+/-120)",
    "D           Duplicate focused note",
    "K           Calibrate grid alignment",
    "I           Import to a local slot",
    "V           Toggle Roll / List view",
    "R           Refresh pattern from USB",
    "Hold H      Show Roll key hint bar",
    "--- DRUMS ---",
    "1..7 / U/D  Select drum lane (4 HAT1)",
    "L/R         Step (Ctrl bar)",
    "Enter       Add/delete hit (60/100)",
    "Bksp/Del    Delete hit (lock confirm)",
    "Ctrl+C/V    Add centered hits only",
    "Alt+E       Hit timing read only",
    "Aa/Alt+R    Rhythm at bar (-/= range)",
    "  Tab/Space  Hear on SEQTRAK, no PLAY",
    "  M  Solo   Enter  Preview (stops)",
    "  No removals on import",
    "  1..0 / Fn+1..0  Mute (hearing)",
    "Ctrl+R / R  Refresh lane / all 7",
};

inline const char* const* pageLines(int pageIndex, int& count) {
    pageIndex = WorkflowPages::normalizeLegacyPage(pageIndex);
    switch (pageIndex) {
        case WorkflowPages::kGenre:
            count = sizeof(kGenreLines) / sizeof(kGenreLines[0]); return kGenreLines;
        case WorkflowPages::kSynthA:
            count = sizeof(kSynthALines) / sizeof(kSynthALines[0]); return kSynthALines;
        case WorkflowPages::kSynthB:
            count = sizeof(kSynthBLines) / sizeof(kSynthBLines[0]); return kSynthBLines;
        case WorkflowPages::kDx:
            count = sizeof(kDxLines) / sizeof(kDxLines[0]); return kDxLines;
        case WorkflowPages::kSynthAParameters:
            count = sizeof(kSynthASoundLines) / sizeof(kSynthASoundLines[0]); return kSynthASoundLines;
        case WorkflowPages::kSynthBParameters:
            count = sizeof(kSynthBSoundLines) / sizeof(kSynthBSoundLines[0]); return kSynthBSoundLines;
        case WorkflowPages::kDrums:
            count = sizeof(kDrumLines) / sizeof(kDrumLines[0]); return kDrumLines;
        case WorkflowPages::kArrange:
            count = sizeof(kSongLines) / sizeof(kSongLines[0]); return kSongLines;
        case WorkflowPages::kPhrase:
            count = sizeof(kPhraseProductLines) / sizeof(kPhraseProductLines[0]);
            return kPhraseProductLines;
        case WorkflowPages::kPhraseCore:
            count = sizeof(kPhraseLines) / sizeof(kPhraseLines[0]); return kPhraseLines;
        case WorkflowPages::kPattern:
            count = sizeof(kHubLines) / sizeof(kHubLines[0]); return kHubLines;
        case WorkflowPages::kTexture:
        case WorkflowPages::kGeneration:
        case WorkflowPages::kFeel:
            count = sizeof(kFeelLines) / sizeof(kFeelLines[0]); return kFeelLines;
        case WorkflowPages::kProject:
            count = sizeof(kProjectLines) / sizeof(kProjectLines[0]); return kProjectLines;
        case WorkflowPages::kPerform:
            count = sizeof(kPerformLines) / sizeof(kPerformLines[0]); return kPerformLines;
        case WorkflowPages::kPlayer:
            count = sizeof(kPlayerLines) / sizeof(kPlayerLines[0]); return kPlayerLines;
        default:
            count = 0; return nullptr;
    }
}

inline const char* pageTitle(int pageIndex) {
    return WorkflowPages::pageName(pageIndex);
}

inline int getPageLineCount(int pageIndex) {
    int count = 0;
    (void)pageLines(pageIndex, count);
    return count;
}

inline int getTotalLines(int pageIndex) {
    const int globalCount = sizeof(kGlobalLines) / sizeof(kGlobalLines[0]);
    return getPageLineCount(pageIndex) + globalCount;
}

inline const char* getLine(int pageIndex, int index) {
    if (index < 0) return nullptr;
    int pageCount = 0;
    const char* const* lines = pageLines(pageIndex, pageCount);
    if (lines && index < pageCount) return lines[index];

    const int globalCount = sizeof(kGlobalLines) / sizeof(kGlobalLines[0]);
    const int globalIdx = index - pageCount;
    if (globalIdx < 0 || globalIdx >= globalCount) return nullptr;
    return kGlobalLines[globalIdx];
}

inline int getSeqtrakTotalLines() {
    const int seqCount = sizeof(kSeqtrakLines) / sizeof(kSeqtrakLines[0]);
    const int globalCount = sizeof(kGlobalLines) / sizeof(kGlobalLines[0]);
    return seqCount + globalCount;
}

inline const char* getSeqtrakLine(int index) {
    if (index < 0) return nullptr;
    const int seqCount = sizeof(kSeqtrakLines) / sizeof(kSeqtrakLines[0]);
    if (index < seqCount) return kSeqtrakLines[index];
    const int globalCount = sizeof(kGlobalLines) / sizeof(kGlobalLines[0]);
    const int globalIdx = index - seqCount;
    if (globalIdx < 0 || globalIdx >= globalCount) return nullptr;
    return kGlobalLines[globalIdx];
}

// First line of the page's help starting with `prefix`, or 0.
inline int findLine(int pageIndex, const char* prefix) {
    if (!prefix) return 0;
    const int total = getTotalLines(pageIndex);
    const std::size_t n = std::strlen(prefix);
    for (int i = 0; i < total; ++i) {
        const char* line = getLine(pageIndex, i);
        if (line && std::strncmp(line, prefix, n) == 0) return i;
    }
    return 0;
}

} // namespace HelpContent
