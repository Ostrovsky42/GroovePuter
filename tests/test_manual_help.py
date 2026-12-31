"""Cardputer help for the standalone build must match commands available at OFF."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
source = (root / "src/ui/global_help_content.h").read_text()
pages = dict(re.findall(r'constexpr const char\* k(\w+)Lines\[\] = \{(.*?)\n\};',source,re.S))

def require(page, *labels):
    for label in labels:
        assert label in pages[page], (page,label)

require("Global", "Ctrl+Z", "Ctrl+Y", "4 edits", "GENERATE [OFF]")
require("Hub", "Fn+7")
for name in ("SynthA","SynthB","Dx"):
    require(name, "Ctrl+B", "Ctrl+C/X", "Ctrl+V", "Alt+J", "PAIR", "Esc", "Ctrl+A")
require("Genre","INPUT 2/3","GRAB LENGTH","ATLAS 4","KEY","FEEL")
require("Perform","COUNT IN","CLICK","TO MELODY","TO DRUMS","TARGET","QUANTIZE","Alt+O")
require("Song","Capture loop","Ctrl+U","Ctrl+D","Ctrl+Y","Z","K","FORM")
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
