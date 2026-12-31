#!/usr/bin/env python3
"""LOOPER phases 0-1 (+ BARS 8 / 192 events): source contracts (docs/design/LOOPER_PLAN.md).

- looper*.h: no allocation, no String/vector, no FS, no locks;
- the PARTNER, audio callback and global Undo do not drive the PERFORM looper;
- GroovePuter.ino: the looper and the PARTNER both observe PERFORM input
  (fixed two-way fan-out), the looper borrows the PARTNER player,
  serviceLooper() runs after serviceCallResponseLog();
- the PARTNER stays: its INPUT group (HELPER 5..NEW RIFF IF 10), its
  mode/settings handlers. 0.9.23 T14: the whole LOOPER group left INPUT (it was
  LOOPER 5..13 above HELPER 14..19, 20 rows; then LOOP SETUP 5..7 and HELPER
  8..13) for the [LOOP] tab, PerformLoopRow 0..11 (LOOPER, REC, COUNT IN, CLICK, LOOP BARS,
  LOOP CH, NOTE LENGTH, QUANTIZE, HOLD LAYER, LAYER, MUTE LAYER, TO MELODY), twelve rows
  with a scroll bar; INPUT is MIDI IN 0..4 and HELPER 5..10 (group headings
  are not rows; HELPER shows RIFF for Mode::Loop);
- PERFORM: Ctrl+Z (APP_EVENT_UNDO) is passed on when the looper has nothing to
  undo (the global "UNDO: EMPTY / NOT HERE" toast stays), Del clears only on
  the live surface, X keeps the layer;
- help and keys.md name the looper keys.
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


for name in ("looper.h", "looper_layer.h", "looper_clock.h"):
    code = strip_comments(read(f"src/input/{name}"))
    assert not re.search(r'^\s*#\s*include\s*[<"](?:[^">]*/)?(?:audio|platform_sdl|platform|ui)/',
                         code, re.M), f"src/input/{name}: looper core must stay platform independent"
    for banned in (r"\bnew\b", r"\bmalloc\s*\(", r"std::vector", r"\bString\b", r"\bSD\.",
                   r"\bFile\b", r"mutex", r"portENTER", r"xSemaphore", r"std::string"):
        assert not re.search(banned, code), f"{name}: {banned}"

layer = read("src/input/looper_layer.h")
# BARS 8 / 192 events on the tick grid: 5-byte events (onset and length 10
# bits, 6 ticks to a step, 768 to 8 bars), the open table's 16-bit pool index,
# passes of more than 32 notes played as consecutive plans (LoopPlan, ticks).
assert "kLoopCapacity = 192" in layer
assert "kMaxLoopSteps = 128" in layer
assert "kTicksPerStep = 6" in layer and "kMaxLoopTicks = 768" in layer
assert 'static_assert(sizeof(LoopNote) == 5' in layer
assert "struct LoopPlan" in layer and "uint8_t buildPlan(LoopPlan& plan" in layer
# The looper has its own tick quantization; the HELPER's stays in PhraseCapture.
assert "PhraseCapture::quantizeOnset(" not in strip_comments(layer)
assert "scaledAnswerNoteLength" not in strip_comments(layer)
assert "static_assert(kLoopCapacity <= 255" in layer
assert "kOpenIndexMask = 0x00FFu" in layer
assert "uint8_t* nextStep = nullptr" in layer
looper = read("src/input/looper.h")
assert "sizeof(Looper) <= 1056" in looper
# The pass plays on ticks through the player's grid entry; the HELPER entry
# (start with a ResponsePlan) is not used by the looper.
assert "player_->startGrid(plan.notes, plan.count, passOrigin," in looper
assert "kTicksPerStep, true, fromTick," in looper and "player_->start(" not in looper
helper_headers = list((ROOT / "src/input").glob("call_response_*.h"))
assert helper_headers, "src/input: missing call_response_*.h for looper isolation check"
responder = read("src/input/call_response_responder.h")
assert "bool start(const ResponsePlan& plan, uint32_t originMicros, uint32_t sixteenthMicros," in responder
assert "static_cast<uint64_t>(unit) * sixteenthMicros / unitsPerSixteenth" in responder
assert "bars != 1 && bars != 4 && bars != 8" in looper
assert "bars_ == 1 ? 2 : bars_ == 2 ? 4 : bars_ == 4 ? 8 : 1" in looper
assert "startSegment(now, position)" in looper

# The MIDI looper borrows the HELPER player, never the reverse. Its clock and
# input are serviced on the main loop. Audio, SDL and global Undo may evolve
# independently, including the unrelated tape looper in the DSP engine.
def looper_dependency(source):
    code = strip_comments(source)
    return re.search(r'\blooper(?:_\w+)?\.(?:h|hpp|cpp)\b|'
                     r'\b(?:GroovePuterLooper|Looper|LoopLayer|LoopClock|LoopNote|LoopPlanNote|'
                     r'LoopPlan|serviceLooper|loopToMelody)\b|\blooper\s*\(', code)


# Negative controls exercise both include-only coupling and calls through a
# declaration supplied by another header. Run even from a source archive.
assert looper_dependency('# include "../input/looper_layer.h"')
assert looper_dependency('void render() { GroovePuterLooper::looper().panicStop(); }')
assert looper_dependency('void tick() { serviceLooper(); }')
assert not looper_dependency('// looper()\n/* serviceLooper(); GroovePuterLooper::LoopLayer */')
assert not looper_dependency('#include "tape_looper.h"\nTapeLooper tape; float peakLooper;')
assert not looper_dependency('../src/dsp/tape_looper.cpp')

protected = [*helper_headers, ROOT / "src/ui/undo_ux.h", ROOT / "platform_sdl/Makefile"]
for directory in ("src/audio", "platform_sdl"):
    files = [p for p in (ROOT / directory).rglob("*")
             if p.is_file() and p.suffix in (".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".inl")]
    assert files, f"{directory}: missing sources for looper isolation check"
    protected.extend(p for p in files if p != ROOT / "platform_sdl/sdl_main.cpp")
sdl = strip_comments(read("platform_sdl/sdl_main.cpp"))
callback = sdl[sdl.index("static void audioCallback"):sdl.index("static bool s_hKeyHeld")]
assert not looper_dependency(callback)
assert callback.index("recorder.writeSamples") < callback.index("monitorClick.mix")
assert "loop.service(now, &transport" in sdl and "keyboard.setInputObserver" in sdl
for path in sorted(protected):
    source = path.read_text(encoding="utf-8")
    if path.name == "Makefile":
        source = re.sub(r"#[^\n]*", "", source)
    match = looper_dependency(source)
    assert not match, f"{path.relative_to(ROOT)}: unexpected MIDI looper dependency {match.group()}"

ino = read("GroovePuter.ino")
assert "g_performanceKeyboard.setInputObserver(&g_performanceInputFanout);" in ino
assert re.search(r"g_performanceInputFanout\.set\(&GroovePuterCallResponse::callResponseListener\(\),\s*"
                 r"&GroovePuterLooper::looper\(\)\);", ino)
fanout = strip_comments(read("src/input/performance_input_fanout.h"))
for banned in (r"\bnew\b", r"\bmalloc\s*\(", r"std::vector", r"std::function"):
    assert not re.search(banned, fanout), f"fanout: {banned}"
assert "looper().setPlayer(&GroovePuterCallResponse::callResponseListener().responder())" in ino
firmware = strip_comments(ino)
body = firmware[firmware.index("void loop() {"):]
service_call = r"\bserviceLooper\s*\(\s*\)\s*;"
assert len(re.findall(service_call, firmware)) == 1, "GroovePuter.ino: serviceLooper must run once"
assert re.search(r"\bserviceCallResponseLog\s*\(\s*\)\s*;\s*" + service_call, body), \
    "GroovePuter.ino: serviceLooper() right after serviceCallResponseLog()"
# The PARTNER log body and its live-input cancel are unchanged.
assert "GroovePuterCallResponse::callResponseListener().cancelAnswer();" in ino

page = read("src/ui/pages/perform_page.cpp")
handle = page[page.index("bool PerformPage::handleEvent(UIEvent& event) {"):]
undo = handle.index("GroovePuterUndoUx::isUndoEvent(event)")
keydown = handle.index("if (event.event_type != GROOVEPUTER_KEY_DOWN) return false;")
assert undo < keydown
assert "if (!GroovePuterLooper::looper().canUndo()) return false;" in handle[undo:keydown]
assert "if (toolsLayerVisible_) return false;" in handle  # Del: live surface only
assert "looper().panicStop()" in handle and "PANIC: PARTNER SILENT, LOOP STOPPED" in handle
assert "callResponseListener().silence();" in handle  # X still silences the PARTNER
for key in ("case 'z': case 'Z'", "case 'c': case 'C'", "case 'v': case 'V'", "case 'b': case 'B'",
            "case 'm': case 'M'"):
    assert key in handle, key
assert "case PerformanceToolContext::Input: return kInputRowCount;" in page
assert "case PerformanceToolContext::Loop: return kLoopRowCount;" in page
header = read("src/ui/pages/perform_page.h")
assert "kMaxRowByContext[6] = {5, 5, 5, 5, kInputRowCount - 1, kLoopRowCount - 1}" in header
assert "kLoopSetup" not in header and "LOOP SETUP" not in page
assert "kLoopRowCount = performLoopRow(PerformLoopRow::Count);" in header
enum_body = header[header.index("enum class PerformInputRow"):header.index("Count,", header.index("enum class PerformInputRow"))]
order = re.findall(r"^\s*([A-Z][A-Za-z]+)(?: = 0)?,", enum_body, flags=re.M)
assert order == ["MidiIn", "ListenChannel", "SendTo", "PlayAs", "LeadStyle", "Helper", "ReplyBars",
                 "ReplyChannel", "FreezeRiff", "Variation", "NewRiffIf",
                 "TiltTargetRow", "TiltSensRow", "TiltXRow", "TiltYRow", "TiltZRow",
                 "TiltZeroRow"], order
loop_body = header[header.index("enum class PerformLoopRow"):header.index("Count,", header.index("enum class PerformLoopRow"))]
loop_order = re.findall(r"^\s*([A-Z][A-Za-z]+)(?: = 0)?,", loop_body, flags=re.M)
assert loop_order == ["Looper", "RecordSource", "CountIn", "Click", "LoopBars", "LoopChannel", "NoteLength", "Quantize", "HoldLayer",
                      "Layer", "MuteLayer", "ToMelody"], loop_order
assert 'kToolContextNames[] = {\n    "KEY", "CHORD", "ARP", "RHYTHM", "INPUT", "LOOP", "MACRO",' in page
assert "kPartnerRowFirst = performInputRow(PerformInputRow::Helper);" in header
assert "kPartnerRowLast = performInputRow(PerformInputRow::NewRiffIf);" in header
# PARTNER rows and handlers stay.
for text in ('drawRow(ir(InRow::Helper), "HELPER", helperModeName(partner),\n                    GroovePuterState::legacyGenerationAllowed());',
             'drawRow(ir(InRow::Variation), "VARIATION"', 'drawRow(ir(InRow::NewRiffIf), "NEW RIFF IF"',
             "cyclePartnerSetting(row, direction);", "partner.cycleMode(direction);",
             'partner.mode() == PartnerMode::Loop ? "RIFF" : partner.modeName()',
             '"--- MIDI IN ---"', '"--- HELPER ---"'):
    assert text in page, text
# Gone from INPUT: TARGET/OUT/USB rows and the old labels; the USB role is a hint.
tools_input = page[page.index('drawHeading(0, "--- MIDI IN ---");'):page.index('drawRow(lr(LoopRow::ToMelody)')]
for gone in ('"TARGET"', '"OUT"', '"USB"', '"LIVE MIDI"', '"ROUTE"', '" LP ', '"PARTNER"',
             '"LOCK LAYER"', '"PARTNER ON"', '"PARTNER ACTIVE"'):
    assert gone not in tools_input[:tools_input.index('case PerformanceToolContext::Loop:')], gone
# Words: DX ROUTE (value of REPLY CH 0), HOLD (one word for B), HELPER (never PARTNER, for the player).
assert 'std::snprintf(value, sizeof(value), "DX ROUTE");' in tools_input
assert '"HOLD LAYER"' in tools_input and '"HELPER ON"' in tools_input
assert 'drawRow(lr(LoopRow::Looper), "LOOPER"' in tools_input  # the LOOP tab: six rows, TO MELODY last
assert "LOOP: HOLD, B TO RELEASE" in page and "TARGET OR MIDI CH 1-16" in page and "AS KEYS" not in page and "LOOP: HELPER OFF FIRST" in page
assert "UNLOCK" not in page and "LOCK LAYER" not in page and ", LOCK," not in page
assert "loop.setTarget(keyboard_.target())" in page and "LOOP: N/A FOR DRUMS" not in page
# Counter: no U letter (undo = brighter), Z REC while the loop is empty and idle; one LOOP: prefix.
assert 'loop.canUndo() ? "U" : ""' not in page and 'counterColor = COLOR_TEXT' in page and '"Z REC"' in page
for old in ("LOOP EMPTY:", "BARS: NO ROOM", "LOOP FULL:", "LOOP STOPPED:", "AS KEYS", "--- PARTNER ---", "--- LOOPER ---", "--- LOOP SETUP ---"):
    assert old not in page, old
# TO MELODY: GRAB's guard, an explicit question, Undo hint.
export = page[page.index("void PerformPage::exportLooperToMelody() {"):page.index("bool PerformPage::looperKey")]
assert "SynthSequencerPage::voiceHasUnsavedEdits(miniAcid_, voice)" in export
assert "SAVE OR DISCARD %c FIRST" in export
assert export.index("voiceHasUnsavedEdits") < export.index("loopToMelody(")
assert "REPLACE MELODY %c WITH LOOP? ENTER" in export and "CTRL+Z ON SYNTH %c" in export
# MIDI Learn owns Enter on INPUT. USB role selection stays on PROJECT.
assert re.search(r'case ir\(InRow::MidiIn\): return "[^"]*ENTER MIDI LEARN"', page)
assert 'case MainFocus::UsbRole: label = "USB Role"' in read("src/ui/pages/project_page.cpp")
assert "void onExit() override;" in read("src/ui/pages/perform_page.h")

help_text = read("src/ui/global_help_content.h")
perform = help_text[help_text.index("kPerformLines"):help_text.index("kPlayerLines")]
for line in ("Z           Loop REC/DUB", "C           Loop PLAY/STOP", "V           Loop UNDO pass",
             "B           Loop HOLD layer", "Del         Loop CLEAR (V undo)",
             "M           Loop layer 1/2",
             "X           Panic: HELPER+loop stop"):
    assert line in perform, line
assert "Loop: 1-8 bars, 192 notes" in perform
assert "Loop: 1/96 grid; triplets kept" in perform and "1/16 grid" not in perform
assert "Loop: TO MELODY, Enter x2" in perform and "LP > MELODY" not in perform
assert '"LOOP LENGTH IN BARS"' in page
keys = read("src/ui/docs/keys.md")
assert "`LOOP BARS` 1/2/4/8" in keys and "`N/192`" in keys and "`LAYER`" in keys and "`MUTE LAYER`" in keys
assert "`TO MELODY`" in keys and "LP > MELODY" not in keys and "`LP " not in keys
manual = read("MANUAL.md")
for doc in (keys, manual):
    assert "grid of 1/6 of a sixteenth" in doc and "1/16T, 1/32 and 1/8T" in doc
    assert "QUANTIZE" in doc and "still rounds every note to the 1/16 grid" not in doc
    assert "quantize note starts and ends to" not in doc
assert "OFF/ANSWER/DUET/RIFF" in keys and "`--- HELPER ---`" in keys
assert "LOOP: HELPER OFF FIRST" in keys
# Phase 3: BARS keeps the notes (no LoopNotEmpty), the second layer is written.
assert "LoopNotEmpty" not in looper and "layer_.resize(passSteps(), steps, bars_)" in looper
assert "layer_.noteOn(tag, activeLayer()," in looper
assert "muteMask(), carry, &next" in looper
assert "### LOOPER" in keys and "`Z`" in keys and "LOOP: HOLD, B TO RELEASE" in keys

print("looper source regressions: OK")
