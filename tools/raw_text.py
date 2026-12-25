#!/usr/bin/env python3
"""Recover a lossless RAW capture from an ordinary Accu64 terminal log."""

import argparse
from dataclasses import dataclass
from pathlib import Path
import re
import zlib

PREFIX = b"ACCU64/1 RAW_"
BOUNDARY = re.compile(rb"ACCU64/1 RAW_(BEGIN|END) ([0-9]+) ([0-9]+) ([0-9a-f]{8})")
DATA = re.compile(rb"ACCU64/1 RAW_DATA ([0-9]+) ([0-9a-f]{2,192})")


@dataclass(frozen=True)
class Capture:
    id: int
    data: bytes
    crc32: int


def captures(transcript):
    """Validate all frames, ignoring unrelated lines. Never discard a bad frame
    in favor of a later good one. CRLF from terminal logging is accepted."""
    result, active = [], None
    payload = bytearray()
    for number, line in enumerate(transcript.splitlines(), 1):
        if PREFIX not in line:
            continue
        boundary = BOUNDARY.fullmatch(line)
        data = DATA.fullmatch(line)
        error = None
        if boundary:
            kind, test_id, size, checksum = boundary.groups()
            header = (int(test_id), int(size), int(checksum, 16))
            if not 0 < header[0] <= 65535 or not 0 <= header[1] <= 0xffffffff:
                error = "ID or size out of range"
            elif kind == b"BEGIN":
                if active is not None:
                    error = "new BEGIN before END"
                else:
                    active = header
                    payload = bytearray()
            elif active != header:
                error = "END does not match BEGIN"
            elif len(payload) != header[1] or zlib.crc32(payload) != header[2]:
                error = "payload size or CRC mismatch"
            else:
                result.append(Capture(header[0], bytes(payload), header[2]))
                active = None
        elif data:
            offset, encoded = data.groups()
            if active is None:
                error = "DATA without BEGIN"
            elif int(offset) != len(payload) or len(encoded) % 2:
                error = "noncontiguous offset or invalid hex"
            else:
                payload.extend(bytes.fromhex(encoded.decode("ascii")))
                if len(payload) > active[1]:
                    error = "payload exceeds declared size"
        else:
            error = "malformed RAW record"
        if error:
            raise ValueError(f"RAW text line {number}: {error}")
    if active is not None:
        raise ValueError("Truncated RAW text: missing END")
    if not result:
        raise ValueError("No RAW text capture found")
    return result


def extract(transcript, test_id=None):
    """Select the latest validated frame (optionally for one ID)."""
    found = captures(transcript)
    selected = [c for c in found if test_id is None or c.id == test_id]
    if not selected:
        raise ValueError(f"No RAW text capture for ID {test_id}")
    return selected[-1].data


def unwrap(data, test_id=None):
    """Accept both legacy packet files and terminal logs from current ROMs."""
    # Check the beginning of a line so arbitrary packet bytes remain opaque.
    if any(line.startswith(PREFIX) for line in data.splitlines()):
        return extract(data, test_id)
    return data


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("transcript", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("--id", type=int, help="select the latest capture for this test ID")
    args = p.parse_args()
    try:
        if args.transcript.resolve() == args.output.resolve():
            raise ValueError("output must differ from the input transcript")
        data = extract(args.transcript.read_bytes(), args.id)
        args.output.write_bytes(data)
        print(f"Recovered {len(data)} bytes; CRC32 {zlib.crc32(data):08x}")
    except (OSError, ValueError) as error:
        p.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
