#!/usr/bin/env python3
"""The SEQTRAK bridge survives device loss: fake ports raise OSError(19) and come back."""

import errno
import os
from pathlib import Path
import select
import selectors
import socket
import sys
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import seqtrak_midi_bridge as bridge  # noqa: E402

SYSEX = bytes.fromhex("f0 43 30 7f 1c 0c 01 10 20 f7")


class FakePort:
    """A device whose bytes travel over a socketpair. present=False behaves like an unplug."""

    recoverable = True

    def __init__(self, label, retry_open=True):
        self.label = label
        self.device, self.peer = socket.socketpair()
        self.device.setblocking(False)
        self.peer.settimeout(2)
        self.present = True
        self.open = False
        self.blocked = False
        self.attempts = 0
        self.ident = label  # same ident on both sides means the same device
        self.writes = 0

    def identity(self):
        return self.ident

    def fileno(self):
        return self.device.fileno() if self.open else None

    def is_open(self):
        return self.open

    def try_open(self):
        self.attempts += 1
        if not self.present:
            return False
        self.open = True
        return True

    def alive(self):
        return self.present

    def read(self):
        if not self.present:
            try:
                self.device.recv(65536)  # the unread bytes die with the device
            except BlockingIOError:
                pass
            raise OSError(errno.ENODEV, "No such device")
        return self.device.recv(4096)

    def write(self, data):
        self.writes += 1
        if not self.present:
            raise OSError(errno.ENODEV, "No such device")
        if self.blocked:
            raise BlockingIOError(errno.EAGAIN, "output full")
        return self.device.send(data)

    def close(self):
        self.open = False


class FakeCdc(FakePort):
    """Cardputer CDC: absent at start is reported with the open error text."""

    def __init__(self):
        super().__init__("cdc")
        self.path = "/dev/serial/by-id/fake-cardputer"
        self.last_error = None

    def try_open(self):
        self.attempts += 1
        if not self.present:
            self.last_error = "no such device"
            return False
        self.open = True
        return True


class InterruptingPort(FakePort):
    def read(self):
        raise KeyboardInterrupt


def start(ports, retry=0.05, stall=0.3, down=()):
    events, errors = [], []
    relay = bridge.Relay(ports, lambda kind, **d: events.append((kind, d)),
                         stall_seconds=stall, retry_seconds=retry)
    for label in down:  # a side that is absent before the relay starts
        relay.down_since[label] = relay.clock()
        relay.next_try[label] = 0.0
    thread = run_relay(relay, errors)
    return relay, events, errors, thread


def run_relay(relay, errors):
    def target():
        try:
            relay.run()
        except Exception as error:  # noqa: BLE001 - reported by finish()
            errors.append(error)

    thread = threading.Thread(target=target, daemon=True)
    thread.start()
    return thread


def finish(relay, thread, errors):
    relay.stop()
    thread.join(2)
    assert not thread.is_alive(), "relay did not stop"
    assert not errors, errors


def event(events, name, **match):
    for kind, data in events:
        if kind == name and all(data.get(key) == value for key, value in match.items()):
            return data
    return None


def wait_for(predicate, timeout=3.0):
    deadline = time.monotonic() + timeout
    while not predicate():
        assert time.monotonic() < deadline, "timed out"
        time.sleep(0.01)


def wait_event(events, name, **match):
    wait_for(lambda: event(events, name, **match) is not None)
    return event(events, name, **match)


def recv_exact(sock, size, timeout=2.0):
    data = b""
    deadline = time.monotonic() + timeout
    while len(data) < size and time.monotonic() < deadline:
        if select.select([sock], [], [], max(0.0, deadline - time.monotonic()))[0]:
            data += sock.recv(4096)
    return data


def expect_bytes(sock, expected):
    got = recv_exact(sock, len(expected))
    assert got == expected, (got.hex(" "), expected.hex(" "))


def expect_silence(sock, seconds=0.3):
    assert not select.select([sock], [], [], seconds)[0], "unexpected bytes forwarded"


def scenario_replug_cardputer():
    card, seq = FakePort("cardputer"), FakePort("seqtrak")
    card.open = seq.open = True
    relay, events, errors, thread = start({"cardputer": card, "seqtrak": seq, "cdc": None})
    card.peer.send(SYSEX)
    expect_bytes(seq.peer, SYSEX)

    card.present = False  # the device node is gone; no traffic is needed to notice
    lost = wait_event(events, "disconnected", side="cardputer")
    assert lost["errno"] == errno.ENODEV, lost
    assert not card.is_open()

    seq.peer.send(b"\xf8")          # real-time byte during the outage
    seq.peer.send(b"\x90\x3c")      # note on during the outage
    seq.peer.send(b"\xf0\x01\x02")  # SysEx that opens and never closes here
    wait_for(lambda: relay.dropped["cardputer"] == 6)

    card.present = True
    back = wait_event(events, "reconnected", side="cardputer")
    assert back["dropped_bytes"] == 6, back
    assert card.is_open()
    # The tail of the cut SysEx (04, F7) must not reach the returned Cardputer.
    seq.peer.send(b"\x04\xf7\xf8\x90\x3c\x7f")
    expect_bytes(card.peer, b"\xf8\x90\x3c\x7f")
    finish(relay, thread, errors)


def scenario_pending_cut_discarded_both_ways():
    card, seq = FakePort("cardputer"), FakePort("seqtrak")
    card.open = seq.open = True
    relay, events, errors, thread = start({"cardputer": card, "seqtrak": seq, "cdc": None})
    seq.blocked = True  # the SEQTRAK cannot take the Cardputer's SysEx yet
    card.peer.send(b"\xf0\x43\x00\x01")
    wait_for(lambda: relay.pending["seqtrak"] == b"\xf0\x43\x00\x01")

    card.present = False  # gated reads: the unplug is seen through the node check
    lost = wait_event(events, "disconnected", side="cardputer")
    assert lost["discarded_bytes"] == 4, lost
    seq.blocked = False
    expect_silence(seq.peer)  # the queued half frame never leaves

    card.present = True
    wait_event(events, "reconnected", side="cardputer")
    card.peer.send(b"\xf8\x90\x3c\x7f")
    expect_bytes(seq.peer, b"\xf8\x90\x3c\x7f")
    finish(relay, thread, errors)


def scenario_seqtrak_loss_cuts_cardputer_sysex():
    card, seq = FakePort("cardputer"), FakePort("seqtrak")
    card.open = seq.open = True
    relay, events, errors, thread = start({"cardputer": card, "seqtrak": seq, "cdc": None})
    seq.peer.send(b"\xf0\x01")
    expect_bytes(card.peer, b"\xf0\x01")

    seq.present = False
    wait_event(events, "disconnected", side="seqtrak")
    # The Cardputer already got F0 01: no F7 is sent to close it. A truncated frame
    # must never look complete, so nothing is written after the cut.
    expect_silence(card.peer)

    card.peer.send(b"\xf0\x55")  # SysEx head from the Cardputer while the SEQTRAK is absent
    wait_for(lambda: relay.dropped["seqtrak"] == 2)
    seq.present = True
    wait_event(events, "reconnected", side="seqtrak")
    card.peer.send(b"\x66\xf7\xf8")  # the cut frame's tail, then a real-time byte
    expect_bytes(seq.peer, b"\xf8")
    finish(relay, thread, errors)


def scenario_reopen_interval_is_about_a_second():
    card, seq = FakePort("cardputer"), FakePort("seqtrak")
    card.present = False
    seq.open = True
    relay, events, errors, thread = start({"cardputer": card, "seqtrak": seq, "cdc": None},
                                          retry=bridge.RETRY_SECONDS, down=("cardputer",))
    time.sleep(2.6)
    assert 2 <= card.attempts <= 4, card.attempts  # attempts at about 0 s, 1 s and 2 s
    card.present = True
    wait_event(events, "reconnected", side="cardputer")
    finish(relay, thread, errors)


def scenario_loss_keeps_complete_messages():
    card, seq = FakePort("cardputer"), FakePort("seqtrak")
    card.open = seq.open = True
    relay, events, errors, thread = start({"cardputer": card, "seqtrak": seq, "cdc": None})
    seq.blocked = True
    # Note-on, note-off (must survive) and a SysEx that is still open at the cut.
    card.peer.send(b"\x90\x3c\x00\x80\x40\x00\xf0\x7d\x01")
    wait_for(lambda: relay.pending["seqtrak"] == b"\x90\x3c\x00\x80\x40\x00\xf0\x7d\x01")
    card.present = False
    lost = wait_event(events, "disconnected", side="cardputer")
    assert lost["discarded_bytes"] == 3, lost  # only F0 7D 01 is cut
    assert relay.pending["seqtrak"] == b"\x90\x3c\x00\x80\x40\x00", relay.pending
    seq.blocked = False
    expect_bytes(seq.peer, b"\x90\x3c\x00\x80\x40\x00")
    expect_silence(seq.peer)
    finish(relay, thread, errors)


def scenario_write_skipped_without_pending():
    class SpyPort(FakePort):
        pass

    card, seq = SpyPort("cardputer"), SpyPort("seqtrak")
    card.open = seq.open = True
    relay = bridge.Relay({"cardputer": card, "seqtrak": seq, "cdc": None}, lambda *a, **d: None)
    relay.registered = {"seqtrak": (seq.fileno(), selectors.EVENT_WRITE)}
    relay._dispatch(seq.fileno(), selectors.EVENT_WRITE)  # nothing queued: no write at all
    assert seq.writes == 0 and seq.is_open() and relay.down_since == {}, relay.down_since
    relay.ports["seqtrak"].close()


def scenario_cdc_unavailable_at_start_then_reconnects():
    card, seq, cdc = FakePort("cardputer"), FakePort("seqtrak"), FakeCdc()
    card.open = seq.open = True
    cdc.present = False
    events = []

    def log(kind, **details):
        events.append((kind, details))

    relay = bridge.Relay({"cardputer": card, "seqtrak": seq, "cdc": cdc}, log, retry_seconds=0.05)
    assert not bridge.open_cdc(relay, log)
    failed = event(events, "cdc_unavailable")
    assert failed and failed["error"] == "no such device" and failed["path"].endswith("fake-cardputer")
    assert event(events, "reconnected") is None  # not reported as a reconnect at start
    errors = []
    thread = run_relay(relay, errors)
    cdc.present = True
    back = wait_event(events, "reconnected", side="cdc")
    assert back["outage_ms"] >= 0 and back["path"].endswith("fake-cardputer"), back
    finish(relay, thread, errors)


def scenario_fixed_path_same_device_is_refused():
    card, seq = FakePort("cardputer"), FakePort("seqtrak")
    card.open = seq.open = True
    card.ident = seq.ident = "midiC1D0"  # a fixed path that now names the SEQTRAK node
    relay, events, errors, thread = start({"cardputer": card, "seqtrak": seq, "cdc": None})
    card.present = False
    wait_event(events, "disconnected", side="cardputer")
    card.present = True
    wait_event(events, "reconnect_refused", side="cardputer", reason="same_device")
    assert not card.is_open()
    card.ident = "midiC2D0"  # the Cardputer's own node is back
    wait_event(events, "reconnected", side="cardputer")
    assert card.is_open()
    finish(relay, thread, errors)


def scenario_stop_totals_include_open_outage():
    card, seq = FakePort("cardputer"), FakePort("seqtrak")
    card.open = seq.open = True
    relay, events, errors, thread = start({"cardputer": card, "seqtrak": seq, "cdc": None})
    card.present = False
    wait_event(events, "disconnected", side="cardputer")
    seq.peer.send(b"\x90\x3c\x7f")
    wait_for(lambda: relay.dropped["cardputer"] == 3)
    assert relay.dropped_totals()["cardputer"] == 3, relay.dropped_totals()
    assert relay.discarded_totals() == {"cardputer": 0, "seqtrak": 0}
    finish(relay, thread, errors)


def scenario_keyboard_interrupt_closes_ports():
    card, seq = InterruptingPort("cardputer"), FakePort("seqtrak")
    card.open = seq.open = True
    card.peer.send(b"x")
    relay = bridge.Relay({"cardputer": card, "seqtrak": seq, "cdc": None}, lambda *a, **d: None)
    try:
        relay.run()
    except KeyboardInterrupt:
        pass
    else:
        raise AssertionError("KeyboardInterrupt must reach main() for the stop event")
    assert not card.is_open() and not seq.is_open()


def scenario_fixed_descriptors_still_fail_fast():
    card, seq = socket.socketpair()
    cdc_read, cdc_write = os.pipe()
    os.close(cdc_write)
    try:
        bridge.relay(card.fileno(), seq.fileno(), cdc_read, lambda *a, **d: None)
    except OSError as error:
        assert str(error) == "CDC disconnected", error
    else:
        raise AssertionError("fixed CDC descriptor must still raise")
    finally:
        os.close(cdc_read)
        card.close()
        seq.close()


def scenario_sysex_filter():
    stream = bridge.MidiStream()
    assert stream.filter(b"\xf0\x01\xf8\x02\xf7") == b"\xf0\x01\xf8\x02\xf7"
    assert stream.filter(b"\xf0\x01") == b"\xf0\x01" and stream.in_sysex
    stream.abandon()
    assert stream.filter(b"\x05\x06") == b"" and stream.orphan
    assert stream.filter(b"\xf8\xf7\x90\x40") == b"\xf8\x90\x40"  # F7 ends the orphan; note passes
    stream = bridge.MidiStream()
    assert stream.filter(b"\xf0\x01\x90\x40") == b"\xf0\x01\x90\x40"  # a status aborts SysEx
    assert not stream.in_sysex


def main():
    scenario_sysex_filter()
    scenario_fixed_descriptors_still_fail_fast()
    scenario_keyboard_interrupt_closes_ports()
    scenario_replug_cardputer()
    scenario_pending_cut_discarded_both_ways()
    scenario_seqtrak_loss_cuts_cardputer_sysex()
    scenario_reopen_interval_is_about_a_second()
    scenario_loss_keeps_complete_messages()
    scenario_write_skipped_without_pending()
    scenario_cdc_unavailable_at_start_then_reconnects()
    scenario_fixed_path_same_device_is_refused()
    scenario_stop_totals_include_open_outage()
    print("SEQTRAK bridge reconnect PASS")


if __name__ == "__main__":
    main()
