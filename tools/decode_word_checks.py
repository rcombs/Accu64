#!/usr/bin/env python3
"""Dump WCK1 visits from USB text, a cold mailbox or raw bytes."""
import argparse
from pathlib import Path
import struct

if __package__:
    from .check_semantics import FIELDS, LOG
    from .raw_text import unwrap
    from .scope_mailbox import decode as mailbox
else:
    from check_semantics import FIELDS, LOG
    from raw_text import unwrap
    from scope_mailbox import decode as mailbox


def decode(data, ident=None):
    data = unwrap(data, ident)
    if data.startswith(b"ASMB"):
        info, data = mailbox(data)
        if info["status"] or (ident is not None and info["id"] != ident):
            raise ValueError("Invalid scope selection or transport")
        ident = info["id"]
    if len(data) < 16 + LOG.size:
        raise ValueError("Truncated WCK1")
    magic, version, row, count = struct.unpack_from(">4I", data)
    log = dict(zip(FIELDS, LOG.unpack_from(data, 16), strict=True))
    if (magic != 0x57434b31 or version != 1 or log["id"] != row
            or ident is not None and row != ident
            or not 0 < count <= 16000 or len(data) != 16 + LOG.size + count * 16):
        raise ValueError("Invalid WCK1 layout or row")
    return log, struct.iter_unpack(">4I", data[16 + LOG.size:])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path)
    parser.add_argument("--id", type=int)
    parser.add_argument("--arm", type=int)
    parser.add_argument("--mismatches", action="store_true")
    args = parser.parse_args()
    log, words = decode(args.file.read_bytes(), args.id)
    print(log)
    print("arm field   actual expected     mask")
    for key, actual, expected, mask in words:
        arm, field = divmod(key, 65536)
        if args.arm is not None and arm != args.arm:
            continue
        if args.mismatches and not (actual ^ expected) & mask:
            continue
        print(f"{arm:3} {field:5} {actual:08x} {expected:08x} {mask:08x}")


if __name__ == "__main__":
    main()
