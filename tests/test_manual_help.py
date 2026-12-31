"""Cardputer help for the standalone build must match commands available at OFF."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
source = (root / "src/ui/global_help_content.h").read_text()
pages = dict(re.findall(r'constexpr const char\* k(\w+)Lines\[\] = \{(.*?)\n\};',source,re.S))

def require(page, *labels):
    for label in labels:
        assert label in pages[page], (page,label)

require("Global", "Ctrl+Z", "Ctrl+Y", "Fn+Ctrl+Z", "4 edits", "GENERATE [OFF]", "Next help section")
assert "shift" not in source.casefold(), "Use the on-device name for keys and bar variations"
for file in [*(root / "src/ui").rglob("*"), root / "src/phrase/melody_bar_vary.h"]:
    if file.suffix in {".cpp", ".h", ".inc"}:
        for text in re.findall(r'"(?:[^"\\\n]|\\.)*"', file.read_text()):
            assert not re.search(r'\bshift\b', text, re.I), (file, text)
for name in ("SynthA","SynthB"):
    require(name, "Alt+F", "ANSWER", "RESOLVE", "CONTINUE", "RETURN", "HEARD",
            "NUDGE +/-1", "NUDGE +/-2", "64 notes")
assert "Alt+F" not in pages["Dx"]
require("Drum", "RHYTHMS", "Tab/Space", "PENDING", "Replace ALL 7 lanes now", "Muted lanes")
require("Seqtrak", "Ctrl+Z", "Fn+Ctrl+Z", "Ctrl+Y", "Redo preview")
require("Hub", "Fn+7")
for name in ("SynthA","SynthB","Dx"):
    require(name, "Ctrl+B", "Ctrl+C/X", "Ctrl+V", "Alt+J", "PAIR", "Esc", "Ctrl+A")
require("Genre","INPUT 2/3","GRAB LENGTH","ATLAS 4","KEY","FEEL")
require("Perform","COUNT IN","CLICK","TO MELODY","TO DRUMS","TARGET","QUANTIZE","Alt+O")
require("Song","Capture loop","Ctrl+U","Ctrl+D","Ctrl+Y","Fn+Ctrl+Z","Z","K","FORM")
require("Drum","Next group","Ctrl+Arrows")
require("Project","Generation","ATLAS 4")
for retired in ("Generate phrase", "Genre/recipe/STYLE gen", "Generate melody", "Generate steps",
                "Generate/materialize", "Cycle generator", "Generate current row","Legacy selected synth",
                "New TAKE","DEVELOP fresh TAKE", "JAM 4 bars", "Randomize voice", "Chaos randomize",
                "GENRE TAKE", "MIDI only (DX ROUTE)", "no Ctrl+D/U", "Generate shown target",
                "Shift+J     Local Roll"):
    assert retired not in source, retired
assert "Generate new song" not in (root / "src/ui/help_dialog_frames.h").read_text()
print("Standalone help, editing, recording, SONG and generation OFF: OK")
