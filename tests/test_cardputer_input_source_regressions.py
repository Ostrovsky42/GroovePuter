#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> None:
    sketch = (ROOT / "GroovePuter.ino").read_text(encoding="utf-8")
    helper = (ROOT / "src/input/cardputer_input_edges.h").read_text(encoding="utf-8")
    ui_input = (ROOT / "src/ui/ui_input.h").read_text(encoding="utf-8")
    normalize = (ROOT / "src/ui/key_normalize.h").read_text(encoding="utf-8")
    perform = (ROOT / "src/ui/pages/perform_page.cpp").read_text(encoding="utf-8")
    smf_wrapper = (
        ROOT / "src/ui/pages/smf_player_page_structural.cpp"
    ).read_text(encoding="utf-8")

    require("Keyboard.isChange()" not in sketch,
            "Cardputer input must not depend on key-count-only isChange()")
    require("Keyboard.isPressed()" not in sketch,
            "input edges must be derived from complete snapshots")
    require("processKeys(lastKeysState)" not in sketch,
            "repeat must never replay a complete stale KeysState")
    require("processKeyEdges" in sketch and "previousKeysState" in sketch,
            "sketch must compare current and previous physical key snapshots")
    require('handleWithFallback(repeatEvent, "REPEAT"' in sketch,
            "repeat must dispatch one stored eligible event")
    dispatch = sketch[sketch.index("auto handleWithFallback ="):sketch.index("handleWithFallback(evt,")]
    require("evt.repeat = repeat;" in dispatch and
            dispatch.index("evt.repeat = repeat;") < dispatch.index("handleEvent(evt)"),
            "physical arrow repeats must reach single-press controls as repeats")
    require("shouldDispatchHid" in sketch and "shouldDispatchWord" in sketch,
            "HID and word paths need explicit edge filtering")
    require("[KEY] press=%u src=%s" in sketch,
            "runtime diagnostics must expose press ID and source")
    require("event.alt || event.ctrl || event.shift || event.meta" in helper,
            "modified shortcuts must be excluded from repeat")
    for arrow in ("GROOVEPUTER_UP", "GROOVEPUTER_DOWN",
                  "GROOVEPUTER_LEFT", "GROOVEPUTER_RIGHT"):
        require(arrow in helper, f"repeat whitelist missing {arrow}")
    require("modifierActivated" in helper and "modifierReleased" in helper,
            "modifier edges must be detected independently of key count")

    for plain, shifted, hid_name, hid_hex, scan in (
        (";", ":", "kCardputerArrowUpHid", "0x33", "GROOVEPUTER_UP"),
        (",", "<", "kCardputerArrowLeftHid", "0x36", "GROOVEPUTER_LEFT"),
        (".", ">", "kCardputerArrowDownHid", "0x37", "GROOVEPUTER_DOWN"),
        ("/", "?", "kCardputerArrowRightHid", "0x38", "GROOVEPUTER_RIGHT"),
    ):
        require(
            f"rawValue == static_cast<WordChar>('{plain}')" in helper
            and f"rawValue == static_cast<WordChar>('{shifted}')" in helper
            and f"shadowArrowHid = {hid_name};" in helper,
            f"Cardputer arrow key must suppress both {plain} and {shifted} word shadows",
        )
        require(
            f"hid == {hid_hex}" in sketch and f"evt.scancode = {scan};" in sketch,
            f"Cardputer arrow HID {hid_hex} must remain canonical navigation",
        )

    require("isCardputerArrowHid" in helper and
            "mayArmRepeatForPhysicalKey" in helper,
            "physical Cardputer HID+word arrows need centralized repeat arming")
    require("state.word.empty() || isCardputerArrowHid(hid)" in helper,
            "arrow HID must stay repeatable when M5Cardputer also reports word text")
    require("GroovePuterInput::mayArmRepeatForPhysicalKey(" in sketch,
            "main input loop must use the centralized physical repeat policy")
    require("ks.hid_keys.size() == 1 && ks.word.empty()" not in sketch,
            "main input loop must not reject Cardputer HID+word arrows")

    require("x1 -> x2 -> x3 -> x4" in ui_input,
            "held numeric acceleration must document the softer bounded curve")
    require("if (streak_ >= 24) return 4;" in ui_input and
            "if (streak_ >= 14) return 3;" in ui_input and
            "if (streak_ >= 6) return 2;" in ui_input,
            "held numeric acceleration must use the release-candidate soft ramp")
    require("if (forcedFast) return 5;" in ui_input,
            "explicit fast-step compatibility must remain available")

    require("kCardputerTabHid = 0x2B" in helper,
            "Cardputer Tab HID code must remain explicit")
    require("containsHid(current, kCardputerTabHid)" in helper,
            "word Tab must be suppressed when HID Tab is already present")
    require("GROOVEPUTER_WORD_TAB_SENTINEL" in helper,
            "word-only Tab must survive the raw control-character filter")
    require("GROOVEPUTER_WORD_TAB_SENTINEL = '\\x1F'" in normalize,
            "Tab sentinel value must remain stable")
    require("if (c == GROOVEPUTER_WORD_TAB_SENTINEL) return '\\t';" in normalize,
            "word-only Tab must normalize back to a real Tab event")
    require("event.key == '\\t' || event.scancode == GROOVEPUTER_TAB" in perform,
            "PERFORM must accept normalized Tab from either representation")

    require("dispatchedDigitMask" in sketch and
            "wordDigitAlreadyDispatched" in sketch,
            "Cardputer digit HID/word copies must be deduplicated")
    require("digitDispatchMask" in helper and
            "wordDigitAlreadyDispatched" in helper,
            "digit deduplication helpers must remain centralized")

    require("K is intentionally not a MIDI mute command" in smf_wrapper,
            "public MIDI Player wrapper must document the K no-op boundary")
    require(
        "if (!browserVisible_ && (event.key == 'k' || event.key == 'K')) return true;"
        in smf_wrapper,
        "MIDI Player must consume K before the legacy mute implementation",
    )

    print("deterministic Cardputer input source regressions: OK")


if __name__ == "__main__":
    main()
