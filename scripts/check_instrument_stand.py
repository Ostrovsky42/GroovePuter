#!/usr/bin/env python3
"""List visible Linux MIDI endpoints without opening or routing any ports.

Only the ALSA inventory is read. Exit 0 means it was readable, even with no
devices present. Exit 2 means at least one inventory file was unavailable.
"""

import re
from pathlib import Path


def usb_ports(cards, devices, names):
    """Require both a named USB sound card and a RawMIDI device on that card."""
    indices = set()
    for line in cards.splitlines():
        match = re.match(r"\s*(\d+)\s+\[([^]]+)\]:\s+USB-Audio\s+-\s+(.+)", line)
        if match and any(re.search(names, field, re.I) for field in match.groups()[1:]):
            indices.add(match[1])
    raw = re.findall(r"\[\s*(\d+)-\s*(\d+)\]:\s+raw midi\b", devices, re.I)
    return [f"hw:{card},{device}" for card, device in raw if card in indices]


def reaper_ports(clients):
    # Virtual RawMIDI alone is not evidence that the owner is REAPER.
    owner = None
    ports = []
    for line in clients.splitlines():
        if line.startswith("Client "):
            owner = re.match(r'Client\s+(\d+)\s*:\s*"REAPER"\s+\[User\b', line, re.I)
        elif owner:
            port = re.match(r"\s+Port\s+(\d+)\s*:", line)
            if port:
                ports.append(f"{owner[1]}:{port[1]}")
    return ports


def report(cards, devices, clients):
    lines = ["Linux · видимость MIDI-портов"]
    for label, names in (("Cardputer", r"\b(?:Cardputer|GroovePuter|MiniAcid)(?:_\d+)?\b"),
                         ("SEQTRAK", r"\bSEQTRAK(?:_\d+)?\b")):
        state = "нет данных USB MIDI"
        if cards is not None and devices is not None:
            ports = usb_ports(cards, devices, names)
            state = ", ".join(ports) or "порт не виден по USB"
            if len(ports) > 1:
                state += " · несколько портов, проверьте выбор"
        lines.append(f"{label} · {state}")
    state = "нет данных ALSA Sequencer"
    if clients is not None:
        state = ", ".join(reaper_ports(clients)) or "имя не видно в ALSA"
    lines.extend((f"REAPER · {state}",
                  "В REAPER проверьте вход дорожки. Виртуальный порт может иметь другое имя.",
                  "Версия прошивки, кабель DIN и запись нот здесь не проверяются."))
    return "\n".join(lines)


def main():
    snapshot = []
    for name in ("cards", "devices", "seq/clients"):
        try:
            snapshot.append((Path("/proc/asound") / name).read_text(errors="replace"))
        except OSError:
            snapshot.append(None)
    print(report(*snapshot))
    return 2 if None in snapshot else 0


if __name__ == "__main__":
    raise SystemExit(main())
