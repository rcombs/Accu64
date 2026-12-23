#!/usr/bin/env python3
"""Decode a SEM1 instruction-coverage packet or its cold-scope mailbox."""
import argparse
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as mailbox_decode
except ImportError:
    from scope_mailbox import decode as mailbox_decode

HEADER = struct.Struct(">4I")
LOG = struct.Struct(">4I2Q4IQ2I")
MAGIC = 0x53454d31
FIELDS = ("checks", "failures", "arm", "field", "actual", "expected", "cause",
          "epc", "status", "fcsr", "badvaddr", "id", "elapsed")


def decode(data):
    mailbox = None
    if data[:4] == b"ASMB":
        mailbox, data = mailbox_decode(data)
        if mailbox["status"]:
            raise ValueError(f"mailbox transport status {mailbox['status']}")
    if len(data) != HEADER.size + LOG.size:
        raise ValueError("SEM1 packet must contain exactly 80 bytes")
    magic, version, test_id, size = HEADER.unpack_from(data)
    if (magic, version, size) != (MAGIC, 1, len(data)):
        raise ValueError("unsupported semantic packet header")
    log = dict(zip(FIELDS, LOG.unpack_from(data, HEADER.size)))
    if log["id"] != test_id:
        raise ValueError("semantic packet ID differs")
    if not log["checks"] or log["failures"] > log["checks"]:
        raise ValueError("incomplete semantic checks or invalid failure count")
    if log["failures"] and log["actual"] == log["expected"]:
        raise ValueError("first failure has equal actual and expected values")
    if mailbox is not None:
        kind, value, lower, upper = mailbox["result"]
        if kind == 9:  # Exact match with an internally handled synchronous exception.
            kind = 1
        if (mailbox["id"], mailbox["parameter"], kind, value, lower, upper) != (
                test_id, 0, 2 if log["failures"] else 1, log["failures"], 0, 0):
            raise ValueError("ROM result differs from semantic diagnostics")
    return log


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    try:
        log = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        p.exit(1, f"{error}\n")
    print(json.dumps(log, indent=2))
    return int(args.check and bool(log["failures"]))


if __name__ == "__main__":
    raise SystemExit(main())
