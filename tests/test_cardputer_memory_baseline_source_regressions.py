#!/usr/bin/env python3
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]

build = (ROOT / "scripts/build_cardputer_memory_baseline.sh").read_text()
instrument = (ROOT / "scripts/instrument_cardputer_memory_runtime.py").read_text()
report = (ROOT / "scripts/report_cardputer_memory_baseline.sh").read_text()
tinyusb_report = (ROOT / "scripts/report_cardputer_tinyusb_class_buffers.sh").read_text()
gate = (ROOT / "scripts/check_cardputer_dram_budget.sh").read_text()
workflow = (ROOT / ".github/workflows/memory.yml").read_text()
baseline_doc = (ROOT / "docs/stages/CARDPUTER_MEMORY_BASELINE.md").read_text()
runtime_doc = (ROOT / "docs/stages/CARDPUTER_MEMORY_RUNTIME_TELEMETRY.md").read_text()
doc = baseline_doc + "\n" + runtime_doc
doc_lower = doc.lower()


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


require('MAX_BYTES="${2:-191488}"' in gate,
        "the mandatory gate must use the provisional pre-122880 value")
require("not a universal hardware" in gate,
        "191488 must not be presented as a hardware safety limit")
require("policy: provisional exception" in gate and "items 5-7" in gate,
        "every gate run must expose the incomplete threshold-rule status")

for needle in (
    'PROVISIONAL_GATE_BYTES="${PROVISIONAL_GATE_BYTES:-191488}"',
    'UNSUPPORTED_GATE_BYTES="${UNSUPPORTED_GATE_BYTES:-122880}"',
    "MEMORY_BASELINE_IMAGE_KIND",
    "OBJDUMP_TOOL",
    '"${OBJDUMP_TOOL}" -t',
    '{".dram0.data", ".dram0.bss"}',
    "Full .dram0.bss symbol inventory",
    "bss_symbol_coverage",
    "bss_section_uncovered",
    "bss_alias_overlap",
    "candidate_bss",
    "candidate_outside",
    "provisional_status=exception_unvalidated",
    "deliberately non-gating",
    "exit 0",
):
    require(needle in report, f"static report contract missing: {needle}")

for script_name, script in (("gate", gate), ("report", report)):
    require("discover_arduino_tool" in script,
            f"{script_name} must use vendor-neutral tool discovery")
    require("ARDUINO_PACKAGES_ROOT" in script and "command -v" in script,
            f"{script_name} must support PATH and arbitrary package vendors")
    require(".arduino15/packages/esp32/tools" not in script,
            f"{script_name} must not assume the Espressif vendor directory")

for needle in (
    "mktemp -d /tmp/grooveputer-memory-baseline",
    "rsync -a --delete",
    "instrument_cardputer_memory_runtime.py",
    '"${SOURCE_ROOT}"',
    "SOURCE_COMMIT",
    "SOURCE_DIRTY",
    "ELF_SHA256",
    "sha256sum",
    'IMAGE_KIND="${1:-}"',
    "product|runtime",
    'if [[ "${IMAGE_KIND}" == "runtime" ]]',
    "Memory baseline image",
    "normal|midi-only",
):
    require(needle in build, f"build identity/isolation contract missing: {needle}")
require("git commit" not in build and "git push" not in build,
        "diagnostic builds must never mutate repository history")

for api in (
    "heap_caps_get_minimum_free_size",
    "heap_caps_get_largest_free_block",
    "heap_caps_check_integrity_all",
    "uxTaskGetStackHighWaterMark",
):
    require(api in instrument, f"runtime instrumentation missing {api}")
for field in (
    "free8",
    "largest8",
    "freeInternal8",
    "largestInternal8",
    "loopStackFreeBytes",
    "audioStackFreeBytes",
    "smfStackFreeBytes",
    "dispatchStackFreeBytes",
    "smfTaskPresent",
    "dispatchTaskPresent",
):
    require(field in instrument, f"runtime telemetry missing {field}")
require("cardputerE0RecordSceneLoad" in instrument,
        "scene-load telemetry must bracket the complete scene load")
require("sceneLoadMaxUs" in instrument and "sceneSaveMaxUs" in instrument,
        "E0-SD telemetry must report Scene read and write operation windows")
require("readStartedAt = micros()" not in instrument,
        "scene loading must not add a timer call for every JSON byte")
require("loopStackWords" not in instrument and "audioStackWords" not in instrument,
        "ESP-IDF stack watermarks must not be labelled as words")
require("xTaskGetHandle" not in instrument,
        "task watermarks must not depend on optional task-name lookup")
require('#include "src/platform/cardputer_usb_midi_transport.h"' not in instrument,
        "runtime probe must not import TinyUSB transport headers into the sketch")
require("player_.memoryBaselineTaskHandle" not in instrument,
        "runtime accessor must go through started(): player_ is an atomic pointer")
for accessor in (
    "cardputerSmfPlayerTaskHandleForMemoryBaseline",
    "cardputerMidiDispatchTaskHandleForMemoryBaseline",
    "memoryBaselineTaskHandle",
):
    require(accessor in instrument,
            f"runtime-only direct task accessor missing: {accessor}")
for source_path in (
    "cardputer_smf_player.h",
    "cardputer_smf_player_registry.h",
    "cardputer_smf_player_registry.cpp",
    "cardputer_usb_midi_transport.h",
    "cardputer_usb_midi_transport.cpp",
):
    require(source_path in instrument,
            f"runtime source patch target missing: {source_path}")

for symbol in ("ncm_epbuf", "_mscd_epbuf", "_dfu_epbuf"):
    require(symbol in tinyusb_report,
            f"TinyUSB provenance report missing {symbol}")
require("CFG_TUD_" in tinyusb_report and "CONFIG_TINYUSB_" in tinyusb_report,
        "TinyUSB report must inspect compile-time class controls")
require("Link-map evidence" in tinyusb_report,
        "TinyUSB report must identify contributing objects through linker maps")
require("observational" in tinyusb_report and "does not disable" in tinyusb_report,
        "PR #70 must not disable USB classes without evidence")
require("find \"${PACKAGE_ROOT}\" -type f -name '*.a'" not in tinyusb_report,
        "TinyUSB reporting must not scan every archive in the package tree")
require("report_cardputer_tinyusb_class_buffers.sh" in build,
        "product builds must emit TinyUSB provenance")
for evidence in (
    "libarduino_tinyusb.a(msc_device.c.obj)",
    "libarduino_tinyusb.a(dfu_device.c.obj)",
    "libarduino_tinyusb.a(ncm_device.c.obj)",
    "CONFIG_TINYUSB_MSC_ENABLED=y",
    "CONFIG_TINYUSB_DFU_ENABLED=y",
    "CONFIG_TINYUSB_NCM_ENABLED=y",
    "14608 B",
):
    require(evidence in runtime_doc,
            f"TinyUSB artifact evidence missing from documentation: {evidence}")

for needle in (
    "profile: [normal, midi-only]",
    "image-kind: [product, runtime]",
    "github.event.pull_request.head.sha || github.sha",
    "test_cardputer_memory_baseline_source_regressions.py",
    "set -o pipefail",
    "2>&1 | tee",
    "docs/stages/CARDPUTER_MEMORY_RUNTIME_TELEMETRY.md",
    "scripts/instrument_cardputer_memory_runtime.py",
    "scripts/report_cardputer_tinyusb_class_buffers.sh",
):
    require(needle in workflow, f"workflow contract missing: {needle}")
require("bash scripts/check_cardputer_dram_budget.sh" not in workflow,
        "baseline workflow must not duplicate the product gate")

for needle in (
    "81689b4",
    "one-line",
    "no new numeric threshold",
    "full `.dram0.bss` attribution",
    "59152",
    "59096",
    "provisional `191488` self-audit",
    "passes **4 of 7**",
    "boundary audit",
):
    require(needle.lower() in doc_lower,
            f"documentation contract missing: {needle}")
require(doc.count("**MISSING**") >= 3,
        "runtime, reserves, and derivation must remain visibly missing")
require("loopStackWords" in runtime_doc and "supersedes" in runtime_doc,
        "telemetry contract must explicitly retire misleading stack names")
require("direct runtime-only accessors" in runtime_doc,
        "telemetry contract must document direct task-handle access")
require("separate product elf remains uninstrumented" in runtime_doc.lower(),
        "telemetry contract must distinguish product and runtime ELF identity")
require("corrected runtime telemetry contract" in baseline_doc.lower(),
        "baseline document must point readers to corrected runtime semantics")
require("59c4ec36d5a1f6b80a0fd5d387b3fb8557cab98f" in runtime_doc,
        "documentation must identify the first completed telemetry build")
require("smfStackFreeBytes" in runtime_doc and "dispatchStackFreeBytes" in runtime_doc,
        "telemetry contract must cover dense-SMF task stacks")

for path in (
    ".github/workflows/cardputer-memory-baseline.yml",
    "docs/stages/CARDPUTER_MEMORY_BASELINE.md",
    "docs/stages/CARDPUTER_MEMORY_RUNTIME_TELEMETRY.md",
    "scripts/build_cardputer_memory_baseline.sh",
    "scripts/check_cardputer_dram_budget.sh",
    "scripts/instrument_cardputer_memory_runtime.py",
    "scripts/report_cardputer_memory_baseline.sh",
    "scripts/report_cardputer_tinyusb_class_buffers.sh",
    "tests/test_cardputer_memory_baseline_source_regressions.py",
):
    require(path in doc, f"boundary audit missing changed path: {path}")

# GF2-M0R: PHRASE-scoped transient memory probe.
#
# The 10 ms poll in loop() cannot observe an internal low point while the
# synchronous GeneratedPhraseSong::generate() call blocks the loop task, so the
# probe must be operation-scoped rather than sample-based.
for api in (
    "heap_caps_monitor_local_minimum_free_size_start",
    "heap_caps_monitor_local_minimum_free_size_stop",
):
    require(api in instrument,
            f"PHRASE-scoped probe missing local-minimum monitor API: {api}")
require(instrument.count("heap_caps_monitor_local_minimum_free_size_start") >= 2,
        "the local-minimum monitor must be pre-warmed once before the runtime "
        "baseline so its first bookkeeping allocation cannot contaminate the "
        "PHRASE measurement window")
require("prewarm" in instrument.lower(),
        "the monitor pre-warm step must be identifiable in the instrumenter")
require("src/ui/pages/phrase_page.cpp" in instrument,
        "PHRASE probe must patch the temporary copy of phrase_page.cpp")
require("GeneratedPhraseSong::generate" in instrument,
        "PHRASE probe must anchor on the synchronous generation call site")
for hook in ("beginPhraseMemoryProbe", "endPhraseMemoryProbe"):
    require(hook in instrument, f"PHRASE probe hook missing: {hook}")
require("[MEM-PHRASE]" in instrument,
        "PHRASE-scoped diagnostic record missing")
for field in (
    "seq=",
    "result=",
    "preFreeInternal8=",
    "localMinFreeInternal8=",
    "postFreeInternal8=",
    "preLargestInternal8=",
    "postLargestInternal8=",
    "preLoopStackFreeBytes=",
    "postLoopStackFreeBytes=",
):
    require(field in instrument, f"[MEM-PHRASE] field missing: {field}")

# ESP-IDF exposes no operation-local monitor for the largest free block, so the
# probe must not name any pre/post largest-block value as an operation peak.
for forbidden in (
    "localMinLargestInternal8",
    "phrasePeakInternal8",
    "phraseAllocatedBytes",
    "phraseOwnedBytes",
):
    require(forbidden not in instrument,
            f"no operation-local largest-block monitor exists: {forbidden}")


# Run the transformer on current product sources, not just its string literals.
# Comparing each body without probes also protects the blank-project filter.
with tempfile.TemporaryDirectory(prefix="cardputer-memory-") as directory:
    staged = Path(directory)
    shutil.copytree(ROOT / "src", staged / "src")
    for source in ("GroovePuter.ino", "scene_storage_cardputer.cpp"):
        shutil.copyfile(ROOT / source, staged / source)
    subprocess.run(
        [sys.executable, str(ROOT / "scripts/instrument_cardputer_memory_runtime.py"), str(staged)],
        check=True,
    )
    original = (ROOT / "scene_storage_cardputer.cpp").read_text()
    measured = (staged / "scene_storage_cardputer.cpp").read_text()
    for method in ("writeScene", "writeSceneAuto"):
        signature = f"bool SceneStorageCardputer::{method}(const SceneManager& manager)"
        before = original.split(signature, 1)[1].split("\n}", 1)[0]
        after = measured.split(signature, 1)[1].split("\n}", 1)[0]
        start = "  const uint32_t saveStartedAt = micros();\n"
        end = "  cardputerE0RecordSceneSave(micros() - saveStartedAt, bytesWritten);\n"
        require(after.count(start) == after.count(end) == 1, f"Missing or duplicate timer in {method}")
        require(after.index(start) < after.index("manager.writeSceneJson(filtered)") <
                after.index("filtered.finish()") < after.index("file.flush()") <
                after.index("bytesWritten = file.size()") < after.index(end) < after.index("file.close()"),
                f"Wrong serialization timing window in {method}")
        restored = after.replace(start, "").replace(end, "").replace("cardputerE0TimedSdOpen(", "SD.open(")
        require(before == restored, f"Runtime instrumentation changed {method} behavior")
    require(measured.count("cardputerE0RecordSceneLoad(") == 4,
            "Both the primary and backup of each scene must be timed")
    original_loop = (ROOT / "GroovePuter.ino").read_text().split("void loop() {", 1)[1]
    measured_loop = (staged / "GroovePuter.ino").read_text().split("void loop() {", 1)[1]
    poll = "  pollCardputerMemoryBaseline();\n"
    require(measured_loop.count("  M5Cardputer.update();\n" + poll) == 1 and
            measured_loop.replace(poll, "") == original_loop,
            "Poll once after input update without changing BLE service or loop logic")

print("Cardputer memory baseline source regressions: PASS")
