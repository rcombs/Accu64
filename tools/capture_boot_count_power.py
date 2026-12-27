#!/usr/bin/env python3
"""Capture two identical BCD1 boots and their intervening power cycle.

Run under the shared console lease with the validation capture tools and
console fixture on PYTHONPATH. One lease owns both boots of a pair.
"""

import argparse
from contextlib import contextmanager
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import re
import select
import subprocess
import time

from capture_scope import BOOT, PACKET, RECEIVER, Session, cold_scope
from console_fixture import console, handle_termination
from sc64_link import deployer_args, require_lease, upload, upload_debug_args, wait_for_debug, write_bytes
from scope_mailbox import selection

HEARTBEAT = re.compile(rb"(?:Total memory:|stage2 |Hello from RDRAM|Boot flags:|ACCU64/1 STARTUP)[^\n]*\n")


def stamp():
    return dict(monotonic_ns=time.monotonic_ns(), unix_ns=time.time_ns())


class TimedSession(Session):
    def __init__(self, *args):
        super().__init__(*args)
        self.heartbeat = None

    def record(self, data):
        arrived = stamp()
        super().record(data)
        if self.heartbeat is None and (match := HEARTBEAT.search(self.text)):
            self.heartbeat = dict(arrived, line=match[0].decode("ascii").strip())


def power(board, serial, enabled):
    # This firmware has no separate PW reply. The ordered receiver query
    # acknowledges processing after the preceding pin command.
    before = stamp()
    write_bytes(board, b"PW:1\nJY:?\n" if enabled else b"PW:0\nJY:?\n")
    sent = stamp()
    serial.expect(RECEIVER[2], 4)
    return dict(before=before, sent=sent, ack=stamp(), reply=RECEIVER[2])


def live_count(session, output):
    start = len(session.text)
    before = stamp()
    session.send("C")
    match = session.expect(PACKET, 6, start)
    reply = stamp()
    source = output.parent.parent / match[2].decode("ascii")
    data = source.read_bytes()
    if int(match[1]) != 4 or len(data) != 4:
        raise ValueError("expected a four-byte live Count reply")
    source.rename(output)
    return dict(before=before, reply=reply, count=int.from_bytes(data, "big"))


@contextmanager
def debugger(args):
    command = upload_debug_args(args.rom, save=args.eeprom)
    if command is None:
        upload(args.rom, save_type="eeprom4k", save=args.eeprom)
        command = deployer_args("debug", "--no-writeback")
    with subprocess.Popen(command, cwd=args.output, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as process:
        try:
            (args.output / "deployer-start.txt").write_bytes(wait_for_debug(process))
            yield process
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


def settle_off(process, until, output):
    # Retain any trailing transport bytes without attributing them to the
    # following boot. The debugger connection and ROM stay in place.
    with output.open("wb") as log:
        while (left := until - time.monotonic()) > 0:
            if select.select([process.stdout], [], [], left)[0]:
                data = os.read(process.stdout.fileno(), 65536)
                if not data:
                    raise EOFError("debugger exited while the console was off")
                log.write(data)


def capture_boot(args, selected, process, board, serial, name, idle):
    output = args.output / name
    output.mkdir()
    with ((output / "deployer-output.txt").open("wb", buffering=0) as raw,
          (output / "transcript.txt").open("wb", buffering=0) as log,
          (output / "controller.txt").open("wb", buffering=0) as controller):
        session = TimedSession(process, board, raw, log, controller)
        on = power(board, serial, True)
        packet = cold_scope(argparse.Namespace(output=output, timeout=args.timeout), session, selected)
        captured = stamp()
        flags = BOOT.search(session.text)
        if (flags is None or int(flags[1], 16) != 0x800000 or int(flags[3], 16) & 0xffff00 != 0x10000
                or session.heartbeat is None or packet["mailbox"]["status"]):
            raise ValueError("expected a cold NTSC Expansion Pak scope and a guest heartbeat")
        first = live_count(session, output / "first-live-count.bin")
        time.sleep(idle)
        final = live_count(session, output / "final-live-count.bin")
        off = power(board, serial, False)
    result = dict(packet, on=on, first_heartbeat=session.heartbeat, captured=captured,
                  first_live_count=first, final_live_count=final, off=off, requested_idle_seconds=idle,
                  boot_flags=[v.decode("ascii") for v in flags.groups()])
    (output / "receipt.json").write_text(json.dumps(result, indent=2) + "\n")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--eeprom", type=Path, required=True)
    parser.add_argument("--request", type=Path, required=True)
    parser.add_argument("--request-sha256", required=True)
    parser.add_argument("--idle", type=float, required=True, help="Departing boot dwell in seconds")
    parser.add_argument("--off", type=float, required=True, help="Requested power-off dwell in seconds")
    parser.add_argument("--timeout", type=float, default=50)
    args = parser.parse_args()
    if not all(math.isfinite(v) and v > 0 for v in (args.idle, args.off, args.timeout)):
        parser.error("dwell and timeout must be finite and positive")
    try:
        require_lease()
        handle_termination()
        args.output = args.output.resolve()
        rom, seed = args.rom.read_bytes(), args.eeprom.read_bytes()
        selected = selection(rom)
        if selected not in ((1355, 5), (1355, 6)) or len(seed) != 512:
            raise ValueError("choose a BCD1 selector ROM and 4 Kbit EEPROM seed")
        if sha256(args.request.read_bytes()).hexdigest() != args.request_sha256:
            raise ValueError("handoff revision changed while queued")
        args.output.mkdir()
        with ((args.output / "receiver.txt").open("w", buffering=1) as receiver,
              console(15, log=receiver) as (board, serial, initial_off), debugger(args) as process):
            for command, reply in zip((b"JF:V\n", b"JY:V\n", b"JY:?\n"), RECEIVER, strict=True):
                write_bytes(board, command)
                serial.expect(reply, 4)
            settle_off(process, initial_off + 5.02, args.output / "initial-off-debug.bin")
            departing = capture_boot(args, selected, process, board, serial, "departing", args.idle)
            settle_off(process, departing["off"]["ack"]["monotonic_ns"] / 1e9 + args.off,
                       args.output / "between-boots-debug.bin")
            arriving = capture_boot(args, selected, process, board, serial, "arriving", 2.25)
        result = dict(lease=os.environ["N64_CONSOLE_LEASE"], one_debugger=True,
                      boot="SummerCart64 ROM-direct NTSC Expansion Pak", receiver=RECEIVER,
                      rom=sha256(rom).hexdigest(), seed=sha256(seed).hexdigest(),
                      addressed_sha256=args.request_sha256, requested_off_seconds=args.off,
                      departing=departing, arriving=arriving)
        (args.output / "receipt.json").write_text(json.dumps(result, indent=2) + "\n")
    except (OSError, ValueError, RuntimeError, EOFError, KeyError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
