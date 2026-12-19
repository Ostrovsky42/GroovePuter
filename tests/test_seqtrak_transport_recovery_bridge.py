#!/usr/bin/env python3
"""Bridge forwards both directions while reporting output backpressure."""

import importlib.util
import os
from pathlib import Path
import socket
import select
import threading
import time

path = Path(__file__).resolve().parents[1] / "scripts/seqtrak_midi_bridge.py"
spec = importlib.util.spec_from_file_location("seqtrak_bridge", path)
bridge = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bridge)

card, card_peer = socket.socketpair()
seq, seq_peer = socket.socketpair()
cdc, cdc_writer = os.pipe()
for endpoint in (card, seq):
    endpoint.setblocking(False)
for endpoint in (card_peer, seq_peer):
    endpoint.settimeout(2)
events = []


def log(kind, **payload):
    events.append((kind, payload))


def run_bridge():
    try:
        bridge.relay(card.fileno(), seq.fileno(), cdc, log, stall_seconds=0.05)
    except OSError as error:
        assert str(error) == "CDC disconnected"


# Saturate the Seqtrak output before forwarding a MIDI message.
filler = b"Z" * 4096
filled = 0
while True:
    try:
        filled += os.write(seq.fileno(), filler)
    except BlockingIOError:
        break

worker = threading.Thread(target=run_bridge, daemon=True)
worker.start()
os.write(card_peer.fileno(), bytes.fromhex("f0 43 30 7f 1c 0c 01 10 20 f7"))
deadline = time.monotonic() + 2
while not any(event == "midi_output_blocked" for event, _ in events):
    assert time.monotonic() < deadline
    time.sleep(0.01)

# The reverse direction remains operational even when Seqtrak cannot receive.
os.write(seq_peer.fileno(), bytes.fromhex("f8"))
assert select.select([card_peer], [], [], 2)[0]
assert os.read(card_peer.fileno(), 1) == bytes.fromhex("f8")

received = bytearray()
while len(received) < filled + 10:
    assert select.select([seq_peer], [], [], 2)[0]
    received.extend(os.read(seq_peer.fileno(), 8192))
assert received[:filled] == b"Z" * filled
assert received[filled:] == bytes.fromhex("f0 43 30 7f 1c 0c 01 10 20 f7")
deadline = time.monotonic() + 2
while not any(event == "midi_output_recovered" for event, _ in events):
    assert time.monotonic() < deadline
    time.sleep(0.01)

blocked = [data for kind, data in events if kind == "midi_output_blocked"]
recovered = [data for kind, data in events if kind == "midi_output_recovered"]
assert len(blocked) == len(recovered) == 1
assert blocked[0]["source"] == "cardputer" and blocked[0]["target"] == "seqtrak"
assert blocked[0]["pending_bytes"] == 10
assert recovered[0]["target"] == "seqtrak"
os.close(cdc_writer)
worker.join(2)
assert not worker.is_alive()
for endpoint in (card, card_peer, seq, seq_peer):
    endpoint.close()
os.close(cdc)
print("SEQTRAK bridge backpressure recovery PASS")
