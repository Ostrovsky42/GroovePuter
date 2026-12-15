#!/usr/bin/env python3
"""Relay Linux ALSA RawMIDI with a shared MIDI and Cardputer CDC trace."""

import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import selectors
import stat
import sys
import time


CHUNK_SIZE = 4096


def relay(cardputer, seqtrak, cdc, log, stall_seconds=1.0):
    # Keep at most one unforwarded chunk per direction. Backpressure on one
    # output leaves the reverse direction and CDC capture available.
    peer = {cardputer: seqtrak, seqtrak: cardputer}
    label = {cardputer: "cardputer", seqtrak: "seqtrak"}
    pending = {cardputer: b"", seqtrak: b""}
    pending_since = {cardputer: None, seqtrak: None}
    reported_stall = {cardputer: False, seqtrak: False}
    with selectors.PollSelector() as selector:
        if cdc is not None:
            selector.register(cdc, selectors.EVENT_READ)
        while True:
            for fd, source in peer.items():
                mask = 0 if pending[source] else selectors.EVENT_READ
                if pending[fd]:
                    mask |= selectors.EVENT_WRITE
                if fd in selector.get_map():
                    if mask:
                        selector.modify(fd, mask)
                    else:
                        selector.unregister(fd)
                elif mask:
                    selector.register(fd, mask)
            for key, mask in selector.select(timeout=0.25):
                fd = key.fd
                try:
                    if mask & selectors.EVENT_WRITE:
                        size = os.write(fd, pending[fd])
                        if size <= 0:
                            raise OSError(f"{label[fd]} returned an empty MIDI write")
                        log("midi_tx", source=label[peer[fd]], target=label[fd],
                            hex=pending[fd][:size].hex(" "))
                        pending[fd] = pending[fd][size:]
                        if not pending[fd]:
                            if reported_stall[fd]:
                                log("midi_output_recovered", target=label[fd],
                                    blocked_ms=round((time.monotonic() - pending_since[fd]) * 1000))
                            pending_since[fd] = None
                            reported_stall[fd] = False
                    if mask & selectors.EVENT_READ:
                        data = os.read(fd, CHUNK_SIZE)
                        if not data:
                            raise OSError(f"{label.get(fd, 'CDC')} disconnected")
                        if fd == cdc:
                            log("cdc", text=data.decode("utf-8", errors="replace"))
                        else:
                            pending[peer[fd]] = data
                            pending_since[peer[fd]] = time.monotonic()
                            log("midi_rx", source=label[fd], target=label[peer[fd]],
                                hex=data.hex(" "))
                except BlockingIOError:
                    continue
            now = time.monotonic()
            for target, since in pending_since.items():
                if since is not None and not reported_stall[target] and now - since >= stall_seconds:
                    log("midi_output_blocked", source=label[peer[target]], target=label[target],
                        blocked_ms=round((now - since) * 1000),
                        pending_bytes=len(pending[target]))
                    reported_stall[target] = True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--list", action="store_true", help="list Linux RawMIDI and CDC nodes")
    parser.add_argument("--cardputer", help="Cardputer /dev/snd/midiC*D* path")
    parser.add_argument("--seqtrak", help="SEQTRAK /dev/snd/midiC*D* path")
    parser.add_argument("--serial", help="optional Cardputer CDC serial path")
    parser.add_argument("--log", help="new JSONL trace file, created exclusively")
    args = parser.parse_args()
    if args.list:
        for pattern in ("snd/midiC*D*", "serial/by-id/*", "ttyACM*"):
            for node in sorted(Path("/dev").glob(pattern)):
                print(f"{node} -> {node.resolve()}")
        print("Use amidi -l and /proc/asound/cards to match MIDI nodes to device names.")
        return 0
    if not all((args.cardputer, args.seqtrak, args.log)):
        parser.error("--cardputer, --seqtrak and --log are required")
    try:
        devices = [Path(path).resolve(strict=True) for path in (args.cardputer, args.seqtrak)]
        if any(path.parent != Path("/dev/snd") or not path.match("midiC*D*")
               or not stat.S_ISCHR(path.stat().st_mode) for path in devices):
            parser.error("both MIDI paths must resolve to ALSA RawMIDI character devices")
        if devices[0].samefile(devices[1]):
            parser.error("select two different MIDI devices")
        with ExitStack() as stack:
            fds = []
            for device in devices:
                fd = os.open(device, os.O_RDWR | os.O_NONBLOCK)
                stack.callback(os.close, fd)
                fds.append(fd)
            cdc = None
            if args.serial:
                import serial
                connection = serial.Serial(port=None, baudrate=115200, exclusive=True)
                connection.dtr = True
                connection.rts = False
                connection.port = args.serial
                connection.open()
                stack.callback(connection.close)
                cdc = connection.fileno()
            trace = stack.enter_context(open(args.log, "x", encoding="utf-8", buffering=1))
            started = time.monotonic_ns()

            def log(event, **details):
                record = dict(elapsed_ns=time.monotonic_ns() - started, event=event, **details)
                trace.write(json.dumps(record, ensure_ascii=False) + "\n")

            log("start", cardputer=str(devices[0]), seqtrak=str(devices[1]), serial=args.serial)
            print(f"Bridge active. Trace: {args.log}. Ctrl+C to stop.", flush=True)
            try:
                relay(*fds, cdc, log)
            except KeyboardInterrupt:
                log("stop")
            except OSError as error:
                log("error", message=str(error))
                raise
    except ImportError:
        print("CDC capture requires pyserial in the current Python environment.", file=sys.stderr)
        return 1
    except OSError as error:
        print(f"Bridge stopped: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
