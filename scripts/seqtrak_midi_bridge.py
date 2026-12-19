#!/usr/bin/env python3
"""Relay Linux ALSA RawMIDI with a shared MIDI and Cardputer CDC trace.

A device that disappears (unplug, replug, Cardputer power cycle) does not stop
the bridge. Its side is closed and logged, bytes from the other side are
dropped and counted, and the device is looked up again about once a second
until it comes back. A SysEx cut by a disconnect is never forwarded in pieces.
"""

import argparse
from contextlib import ExitStack
import errno
import json
import os
from pathlib import Path
import selectors
import stat
import sys
import time


CHUNK_SIZE = 4096
RETRY_SECONDS = 1.0
SELECT_SECONDS = 0.25
ALIVE_SECONDS = 0.1
PEER = {"cardputer": "seqtrak", "seqtrak": "cardputer"}
NAME = {"cardputer": "Cardputer", "seqtrak": "SEQTRAK", "cdc": "Cardputer CDC"}


def card_midi_nodes(card_name):
    """RawMIDI nodes of every ALSA card whose id matches card_name."""
    nodes = []
    for card in sorted(Path('/proc/asound').glob('card[0-9]*')):
        try:
            if (card / 'id').read_text().strip().casefold() != card_name.casefold():
                continue
        except OSError:
            continue
        nodes.append(Path(f'/dev/snd/midiC{card.name.removeprefix("card")}D0'))
    return nodes


def midi_node(path):
    """Resolved ALSA RawMIDI character device, or None if path is not one."""
    try:
        resolved = Path(path).resolve(strict=True)
        if (resolved.parent != Path("/dev/snd") or not resolved.match("midiC*D*")
                or not stat.S_ISCHR(resolved.stat().st_mode)):
            return None
    except OSError:
        return None
    return resolved


def open_sysex_start(data, in_sysex=False):
    """Index where a SysEx still open at the end of data began, or None.

    in_sysex says whether data continues a SysEx that is already open; then the
    open frame starts at index 0 unless data closes it first.
    """
    start = 0 if in_sysex else None
    for index, byte in enumerate(data):
        if byte == 0xF0:
            start = index
        elif byte == 0xF7 or 0x80 <= byte < 0xF8:
            start = None
    return start


class MidiStream:
    """SysEx framing of one direction, used to keep cut frames out of the output."""

    def __init__(self):
        self.in_sysex = False
        self.orphan = False  # tail of a SysEx whose head was lost; dropped up to F7

    def reset(self):
        self.in_sysex = self.orphan = False

    def abandon(self):
        """Bytes of this stream were dropped; the rest of an open SysEx must not pass."""
        if self.in_sysex:
            self.orphan = True
            self.in_sysex = False

    def filter(self, data):
        out = bytearray()
        for byte in data:
            if self.orphan:
                if byte == 0xF7:
                    self.orphan = False
                    continue
                if byte >= 0xF8:  # real-time bytes may interleave and always pass
                    out.append(byte)
                    continue
                if byte < 0x80:  # data bytes of the lost frame
                    continue
                self.orphan = False  # any other status byte starts a new message
            if byte == 0xF0:
                self.in_sysex = True
            elif byte == 0xF7 or 0x80 <= byte < 0xF8:
                self.in_sysex = False
            out.append(byte)
        return bytes(out)


class FdPort:
    """A descriptor the caller opened. Losing it is fatal, as it always was."""

    recoverable = False

    def __init__(self, label, fd):
        self.label = label
        self.fd = fd

    def fileno(self):
        return self.fd

    def is_open(self):
        return self.fd is not None

    def identity(self):
        return os.fstat(self.fd).st_rdev if self.fd is not None else None

    def try_open(self):
        return False

    def read(self):
        return os.read(self.fd, CHUNK_SIZE)

    def write(self, data):
        return os.write(self.fd, data)

    def close(self):
        self.fd = None


class MidiPort:
    """One ALSA RawMIDI node, found again through locate() after a replug."""

    recoverable = True

    def __init__(self, label, locate):
        self.label = label
        self.locate = locate  # () -> Path | None
        self.fd = None
        self.path = None

    def fileno(self):
        return self.fd

    def is_open(self):
        return self.fd is not None

    def try_open(self):
        found = self.locate()
        node = midi_node(found) if found is not None else None
        if node is None:
            return False
        try:
            fd = os.open(node, os.O_RDWR | os.O_NONBLOCK)
        except OSError:
            return False
        self.fd, self.path = fd, node
        return True

    def identity(self):
        return os.fstat(self.fd).st_rdev if self.fd is not None else None

    def alive(self):
        # The node disappears on unplug even when no byte is pending to notice it.
        return self.path is not None and os.path.exists(self.path)

    def read(self):
        return os.read(self.fd, CHUNK_SIZE)

    def write(self, data):
        return os.write(self.fd, data)

    def close(self):
        if self.fd is not None:
            try:
                os.close(self.fd)
            except OSError:
                pass
            self.fd = None


class SerialPort:
    """Cardputer CDC capture, read only. Its /dev/serial/by-id path is stable across replug."""

    recoverable = True

    def __init__(self, label, path, serial_module):
        self.label = label
        self.path = path
        self.serial = serial_module
        self.connection = None
        self.last_error = None

    def fileno(self):
        return None if self.connection is None else self.connection.fileno()

    def is_open(self):
        return self.connection is not None

    def identity(self):
        return None  # CDC is never the MIDI device, so the distinct-device check skips it

    def try_open(self):
        if not os.path.exists(self.path):
            self.last_error = f"{self.path} not found"
            return False
        connection = self.serial.Serial(port=None, baudrate=115200, exclusive=True)
        try:
            connection.dtr = True
            connection.rts = False
            connection.port = self.path
            connection.open()
        except OSError as error:
            self.last_error = str(error)
            return False
        self.connection = connection
        self.last_error = None
        return True

    def alive(self):
        return os.path.exists(self.path)

    def read(self):
        return os.read(self.connection.fileno(), CHUNK_SIZE)

    def write(self, data):
        raise OSError("CDC capture is read only")

    def close(self):
        if self.connection is not None:
            try:
                self.connection.close()
            except OSError:
                pass
            self.connection = None


class Relay:
    """Forwards MIDI between the two sides and survives losing either of them.

    ports maps "cardputer", "seqtrak" and optionally "cdc" to port objects.
    Recoverable ports are reopened about every retry_seconds; a FdPort failure
    is raised to the caller.
    """

    def __init__(self, ports, log, stall_seconds=1.0, retry_seconds=RETRY_SECONDS,
                 clock=time.monotonic):
        self.ports = ports
        self.log = log
        self.stall_seconds = stall_seconds
        self.retry_seconds = retry_seconds
        self.clock = clock
        self.streams = {side: MidiStream() for side in PEER}
        # pending[side] holds bytes waiting to be written to side.
        self.pending = {side: b"" for side in PEER}
        self.pending_since = {side: None for side in PEER}
        self.reported_stall = {side: False for side in PEER}
        # Counted per destination: bytes that could not reach it during an outage.
        self.dropped = {side: 0 for side in PEER}
        self.discarded = {side: 0 for side in PEER}  # queued partial SysEx, cut at a disconnect
        self.lost_total = {side: 0 for side in PEER}  # dropped in finished outages
        self.discarded_total = {side: 0 for side in PEER}
        self.down_since = {}
        self.next_try = {}
        self.last_alive = 0.0
        self.registered = {}
        self.selector = selectors.PollSelector()
        self.stopped = False

    def stop(self):
        self.stopped = True

    def run(self):
        try:
            while not self.stopped:
                self._retry_missing()
                self._check_alive()
                self._sync_selector()
                for key, mask in self.selector.select(timeout=SELECT_SECONDS):
                    self._dispatch(key.fd, mask)
                self._report_stalls()
        finally:
            self.selector.close()
            for port in self.ports.values():
                if port is not None:
                    port.close()

    def _mask(self, label):
        if label not in PEER:
            return selectors.EVENT_READ
        mask = 0
        # Read from label only while what it would feed the peer has been written out.
        if not self.pending[PEER[label]]:
            mask |= selectors.EVENT_READ
        if self.pending[label]:
            mask |= selectors.EVENT_WRITE
        return mask

    def _sync_selector(self):
        for fd, _ in self.registered.values():
            self.selector.unregister(fd)
        self.registered = {}
        for label, port in self.ports.items():
            if port is None or not port.is_open():
                continue
            mask = self._mask(label)
            if mask:
                self.selector.register(port.fileno(), mask)
                self.registered[label] = (port.fileno(), mask)

    def dropped_totals(self):
        """Bytes dropped per side, including an outage that is still open."""
        return {side: self.lost_total[side] + self.dropped[side] for side in PEER}

    def discarded_totals(self):
        return {side: self.discarded_total[side] + self.discarded[side] for side in PEER}

    def _dispatch(self, fd, mask):
        label = next((name for name, (registered, _) in self.registered.items()
                      if registered == fd), None)
        if label is None:
            return
        port = self.ports[label]
        if not port.is_open() or port.fileno() != fd:
            return
        now = self.clock()
        try:
            # Only a side with queued bytes is written; an empty write is not a device error.
            if label in PEER and self.pending[label] and mask & selectors.EVENT_WRITE:
                self._write(label, port, now)
            if port.is_open() and mask & selectors.EVENT_READ:
                self._read(label, port, now)
        except BlockingIOError:
            return
        except OSError as error:
            self._lost(label, error)

    def _write(self, label, port, now):
        data = self.pending[label]
        size = port.write(data)
        if size <= 0:
            raise OSError(f"{label} returned an empty MIDI write")
        self.log("midi_tx", source=PEER[label], target=label, hex=data[:size].hex(" "))
        self.pending[label] = data[size:]
        if not self.pending[label]:
            if self.reported_stall[label]:
                self.log("midi_output_recovered", target=label,
                         blocked_ms=round((now - self.pending_since[label]) * 1000))
            self.pending_since[label] = None
            self.reported_stall[label] = False

    def _read(self, label, port, now):
        data = port.read()
        if not data:
            raise OSError("CDC disconnected" if label == "cdc" else f"{label} disconnected")
        if label == "cdc":
            self.log("cdc", text=data.decode("utf-8", errors="replace"))
            return
        target = PEER[label]
        out = self.streams[label].filter(data)
        self.log("midi_rx", source=label, target=target, hex=data.hex(" "))
        if self.ports[target].is_open():
            if len(out) != len(data):
                cut = len(data) - len(out)
                self.discarded[target] += cut
                self.log("midi_discarded", source=label, target=target, bytes=cut,
                         reason="sysex_cut")
            if out:
                self.pending[target] = out
                self.pending_since[target] = now
        else:
            self.dropped[target] += len(data)
            self.streams[label].abandon()

    def _lost(self, label, error):
        port = self.ports[label]
        if not port.recoverable:
            raise error
        port.close()
        now = self.clock()
        self.down_since[label] = now
        self.next_try[label] = now + self.retry_seconds
        dropped = discarded = 0
        if label in PEER:
            peer = PEER[label]
            # Bytes queued for the lost side can never arrive.
            dropped = len(self.pending[label])
            self.pending[label] = b""
            self.pending_since[label] = None
            self.reported_stall[label] = False
            self.dropped[label] += dropped
            # Bytes queued for the peer came from the lost side. Complete messages
            # (note-offs included) stay; only an unfinished SysEx tail is cut.
            discarded, kept = self._cut_unfinished(peer)
            self.pending[peer] = kept
            self.pending_since[peer] = now if kept else None
            self.reported_stall[peer] = False
            self.discarded[peer] += discarded
            self.streams[label].reset()
            self.streams[peer].abandon()
        self.log("disconnected", side=label, error=str(error),
                 errno=getattr(error, "errno", None),
                 discarded_bytes=discarded, dropped_bytes=dropped)
        print(f"{NAME[label]} отключён ({error}). Жду переподключения, "
              f"проверка раз в {self.retry_seconds:g} с.", flush=True)

    def _cut_unfinished(self, side):
        """Drop the unfinished SysEx tail queued for side; return (dropped, bytes to keep).

        No F7 is added: a cut frame stays cut, as a truncated write does not
        complete on the device. A following status byte ends an open SysEx there.
        """
        data = self.pending[side]
        start = open_sysex_start(data)
        keep = data if start is None else data[:start]
        return len(data) - len(keep), keep

    def _same_device(self, label):
        """True when a reopened MIDI side is the same device as its peer (fixed paths)."""
        mine = self.ports[label].identity()
        other = self.ports[PEER[label]]
        return other is not None and other.is_open() and mine is not None and mine == other.identity()

    def _check_alive(self):
        # A side whose reads are paused (its peer is backed up) is not read, so
        # its unplug would go unnoticed; the device node tells us directly.
        now = self.clock()
        if now - self.last_alive < ALIVE_SECONDS:
            return
        self.last_alive = now
        for label, port in self.ports.items():
            if port is not None and port.recoverable and port.is_open() and not port.alive():
                self._lost(label, OSError(errno.ENODEV, "No such device"))

    def _retry_missing(self):
        now = self.clock()
        for label, port in self.ports.items():
            # Only a side that went down (or failed to open at start) is retried.
            if (port is None or port.is_open() or not port.recoverable
                    or label not in self.down_since or now < self.next_try.get(label, 0.0)):
                continue
            if not port.try_open():
                self.next_try[label] = self.clock() + self.retry_seconds
                continue
            if label in PEER and self._same_device(label):
                port.close()
                self.next_try[label] = self.clock() + self.retry_seconds
                self.log("reconnect_refused", side=label, reason="same_device",
                         path=str(getattr(port, "path", None) or ""))
                print(f"{NAME[label]}: найден тот же MIDI-порт, что у второй стороны. "
                      "Жду другое устройство.", flush=True)
                continue
            since = self.down_since.pop(label)
            self.next_try.pop(label, None)
            dropped = self.dropped.get(label, 0)
            discarded = self.discarded.get(label, 0)
            if label in PEER:
                self.lost_total[label] += dropped
                self.discarded_total[label] += discarded
                self.dropped[label] = self.discarded[label] = 0
            self.log("reconnected", side=label, path=str(getattr(port, "path", None) or ""),
                     outage_ms=round((now - since) * 1000),
                     dropped_bytes=dropped, discarded_bytes=discarded)
            print(f"{NAME[label]} снова подключён. За разрыв отброшено байт: {dropped}.",
                  flush=True)

    def _report_stalls(self):
        now = self.clock()
        for target, since in self.pending_since.items():
            if (since is not None and not self.reported_stall[target]
                    and now - since >= self.stall_seconds):
                self.log("midi_output_blocked", source=PEER[target], target=target,
                         blocked_ms=round((now - since) * 1000),
                         pending_bytes=len(self.pending[target]))
                self.reported_stall[target] = True


def open_cdc(engine, log):
    """Open the optional CDC capture before relaying. A failure is logged and retried."""
    port = engine.ports.get("cdc")
    if port is None or port.try_open():
        return True
    now = engine.clock()
    engine.down_since["cdc"] = now  # its first success is a reconnect, reported as such
    engine.next_try["cdc"] = now + engine.retry_seconds
    log("cdc_unavailable", path=str(port.path), error=port.last_error)
    print(f"Cardputer CDC недоступен ({port.last_error}). Повтор каждые "
          f"{engine.retry_seconds:g} с.", flush=True)
    return False


def relay(cardputer, seqtrak, cdc, log, stall_seconds=1.0):
    """Relay between fixed descriptors. Any device error propagates to the caller."""
    ports = {"cardputer": FdPort("cardputer", cardputer), "seqtrak": FdPort("seqtrak", seqtrak),
             "cdc": None if cdc is None else FdPort("cdc", cdc)}
    Relay(ports, log, stall_seconds=stall_seconds).run()


def named_card_locator(card_name):
    def locate():
        nodes = card_midi_nodes(card_name)
        return nodes[0] if len(nodes) == 1 else None
    return locate


def fixed_path_locator(path):
    return lambda: Path(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--list", action="store_true", help="list Linux RawMIDI and CDC nodes")
    parser.add_argument("--cardputer", help="Cardputer /dev/snd/midiC*D* path; a reconnect "
                        "is reliable only with --cardputer-card")
    parser.add_argument("--seqtrak", help="SEQTRAK /dev/snd/midiC*D* path; a reconnect "
                        "is reliable only with --seqtrak-card")
    parser.add_argument("--cardputer-card", help="ALSA card id of the Cardputer; found again after replug")
    parser.add_argument("--seqtrak-card", help="ALSA card id of the SEQTRAK; found again after replug")
    parser.add_argument("--serial", help="optional Cardputer CDC serial path")
    parser.add_argument("--log", help="new JSONL trace file, created exclusively")
    args = parser.parse_args()
    if args.list:
        for pattern in ("snd/midiC*D*", "serial/by-id/*", "ttyACM*"):
            for node in sorted(Path("/dev").glob(pattern)):
                print(f"{node} -> {node.resolve()}")
        print("Use amidi -l and /proc/asound/cards to match MIDI nodes to device names.")
        return 0
    if not args.log or not (args.cardputer or args.cardputer_card) or not (args.seqtrak or args.seqtrak_card):
        parser.error("--cardputer (or --cardputer-card), --seqtrak (or --seqtrak-card) and --log are required")
    cdc_module = None
    if args.serial:
        try:
            import serial as cdc_module
        except ImportError:
            print("CDC capture requires pyserial in the current Python environment.", file=sys.stderr)
            return 1
    ports = {
        "cardputer": MidiPort("cardputer", named_card_locator(args.cardputer_card)
                              if args.cardputer_card else fixed_path_locator(args.cardputer)),
        "seqtrak": MidiPort("seqtrak", named_card_locator(args.seqtrak_card)
                            if args.seqtrak_card else fixed_path_locator(args.seqtrak)),
        "cdc": SerialPort("cdc", args.serial, cdc_module) if args.serial else None,
    }
    try:
        for label in ("cardputer", "seqtrak"):
            if not ports[label].try_open():
                print(f"Bridge stopped: {NAME[label]}: MIDI-порт не найден или недоступен.",
                      file=sys.stderr)
                return 1
        if os.fstat(ports["cardputer"].fileno()).st_rdev == os.fstat(ports["seqtrak"].fileno()).st_rdev:
            print("Bridge stopped: select two different MIDI devices", file=sys.stderr)
            return 1
        with ExitStack() as stack:
            trace = stack.enter_context(open(args.log, "x", encoding="utf-8", buffering=1))
            started = time.monotonic_ns()

            def log(event, **details):
                record = dict(elapsed_ns=time.monotonic_ns() - started, event=event, **details)
                trace.write(json.dumps(record, ensure_ascii=False) + "\n")

            log("start", cardputer=str(ports["cardputer"].path), seqtrak=str(ports["seqtrak"].path),
                serial=args.serial)
            print(f"Bridge active. Trace: {args.log}. Ctrl+C to stop.", flush=True)
            engine = Relay(ports, log)
            open_cdc(engine, log)
            try:
                engine.run()
            except KeyboardInterrupt:
                log("stop", dropped_bytes=engine.dropped_totals(),
                    discarded_bytes=engine.discarded_totals())
            except OSError as error:
                log("error", message=str(error))
                raise
    except OSError as error:
        print(f"Bridge stopped: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
