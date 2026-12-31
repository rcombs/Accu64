#!/usr/bin/env python3
"""Decode RVO1 signed RSP vector-memory offsets, including USB text/mailboxes."""
import argparse
import json
from pathlib import Path
import struct

if __package__:
    from .check_semantics import LOG, FIELDS
    from .raw_text import unwrap
    from .scope_mailbox import decode as mailbox_decode
else:
    from check_semantics import LOG, FIELDS
    from raw_text import unwrap
    from scope_mailbox import decode as mailbox_decode

HEADER = struct.Struct(">8I")
META = struct.Struct(">10I")
WORDS = struct.Struct(">1024I")
STRIDE = META.size + WORDS.size
OFFSETS = (-64, -1, 0, 1, 63)
NAMES = ("BV", "SV", "LV", "DV", "QV", "RV", "PV", "UV", "HV", "FV", "WV", "TV")


def decode(data, test_id=None):
    data = unwrap(data, test_id)
    mailbox = None
    if data[:4] == b"ASMB":
        mailbox, data = mailbox_decode(data)
        if mailbox["status"]:
            raise ValueError("RVO1 mailbox transport failure")
    if len(data) < HEADER.size + LOG.size:
        raise ValueError("Truncated RVO1 header")
    magic, version, ident, store, count, stride, arms, words = HEADER.unpack_from(data)
    if (magic, version, stride, arms, words) != (0x52564f31, 1, STRIDE, 60, 1024) or ident not in (2132, 2133) or store != ident - 2132:
        raise ValueError("Unsupported RVO1 layout or identity")
    if test_id is not None and ident != test_id:
        raise ValueError("RVO1 test ID differs from selection")
    if not 0 < count <= arms or len(data) != HEADER.size + LOG.size + count * stride:
        raise ValueError("Truncated or inconsistent RVO1 samples")
    log = dict(zip(FIELDS, LOG.unpack_from(data, HEADER.size), strict=True))
    if log["id"] != ident or log["checks"] < count * 1025 + 1 or log["failures"] > log["checks"]:
        raise ValueError("Invalid RVO1 semantic log")
    if mailbox is not None:
        kind = mailbox["result"][0]
        if kind == 9:
            kind = 1
        if (mailbox["id"], mailbox["parameter"], kind, *mailbox["result"][1:]) != (
                ident, 0, 2 if log["failures"] else 1, log["failures"], 0, 0):
            raise ValueError("RVO1 ROM verdict or selection differs from diagnostics")
    samples = []
    for arm in range(count):
        at = HEADER.size + LOG.size + arm * stride
        op, base, address, unsigned_address, done, mismatches, first, actual, expected, reserved = META.unpack_from(data, at)
        kind, off = divmod(arm, 5)
        offset = OFFSETS[off]
        scale = 1 << kind if kind <= 3 else 8 if kind in (6, 7) else 16
        want_base, element, vt = (0xdead0fff, 2, 31) if off & 1 else (7, 0, 7)
        want_op = (0xe8000000 if store else 0xc8000000) | (1 << 21) | (vt << 16) | (kind << 11) | (element << 7) | (offset & 127)
        if (op, base, address, unsigned_address, reserved) != (
                want_op, want_base, (base + offset * scale) & 4095,
                (base + (offset & 127) * scale) & 4095, 0):
            raise ValueError(f"RVO1 arm {arm}: address or instruction metadata differs")
        image = list(WORDS.unpack_from(data, at + META.size))
        if done not in (0, 1) or not 0 <= mismatches <= 1024:
            raise ValueError(f"RVO1 arm {arm}: invalid completion or mismatch count")
        if mismatches:
            if first >= 1024 or image[first] != actual or actual == expected:
                raise ValueError(f"RVO1 arm {arm}: first mismatch differs from captured DMEM")
        elif (first, actual, expected) != (0xffffffff, 0, 0):
            raise ValueError(f"RVO1 arm {arm}: unexpected first-mismatch metadata")
        samples.append(dict(arm=arm, operation=("S" if store else "L") + NAMES[kind],
                            instruction=op, base=base, offset=offset, scale=scale,
                            element=element, vt=vt, address=address, unsigned_address=unsigned_address,
                            done=done, mismatches=mismatches, first_word=first,
                            actual=actual, expected=expected, dmem_words=image))
    if log["failures"] < sum(s["mismatches"] + (not s["done"]) for s in samples):
        raise ValueError("RVO1 mismatches did not reach the ROM verdict")
    return dict(id=ident, store=bool(store), count=count, arms=arms, log=log, samples=samples)


def check(packet):
    issues = []
    if packet["log"]["failures"]:
        issues.append(f"ROM recorded {packet['log']['failures']} failed checks")
    if packet["count"] != packet["arms"]:
        issues.append("Incomplete signed-offset matrix")
    for sample in packet["samples"]:
        if not sample["done"] or sample["mismatches"]:
            issues.append(f"Arm {sample['arm']} {sample['operation']} offset {sample['offset']}: completion or DMEM mismatch")
    return issues


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--id", type=int, choices=(2132, 2133), help="select this ID from a complete USB log")
    p.add_argument("--check", action="store_true")
    p.add_argument("--summary", action="store_true")
    args = p.parse_args()
    try:
        packet = decode(args.packet.read_bytes(), args.id)
        issues = check(packet)
    except (OSError, ValueError) as error:
        p.exit(1, f"{error}\n")
    if args.summary:
        packet.pop("samples")
    print(json.dumps(dict(packet, issues=issues), indent=2))
    return int(args.check and bool(issues))


if __name__ == "__main__":
    raise SystemExit(main())
