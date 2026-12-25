#!/usr/bin/env python3
"""Decode RAW 1809 (MUL1 v2/v3), using the corrected v1.2 model."""

import argparse
import json
from pathlib import Path
import struct

if __package__:
    from .check_semantics import LOG, FIELDS
    from .generate_cop1_multiply_vectors import DEPENDENCIES, OPS, V2_VECTORS, vectors
    from .scope_mailbox import decode as mailbox_decode
    from .raw_text import unwrap
else:
    from check_semantics import LOG, FIELDS
    from generate_cop1_multiply_vectors import DEPENDENCIES, OPS, V2_VECTORS, vectors
    from scope_mailbox import decode as mailbox_decode
    from raw_text import unwrap

HEADER = struct.Struct(">8I")
SAMPLE = struct.Struct(">2Q2I")
SHAPES = ("nop-separated", "adjacent", "branch-target")


def decode(raw):
    raw = unwrap(raw, 1809)
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = mailbox_decode(raw)
        if mailbox["id"] != 1809 or mailbox["parameter"] or mailbox["status"]:
            raise ValueError("MUL1 mailbox selection or transport status differs")
    if len(raw) < HEADER.size + LOG.size:
        raise ValueError("Truncated MUL1 header")
    magic, version, prid, count, stride, vector_count, shapes, corrupt = HEADER.unpack_from(raw)
    cases = list(vectors())
    if version == 2:
        cases = cases[:V2_VECTORS]
    if version not in (2, 3) or (magic, stride, vector_count, shapes) != (0x4d554c31, SAMPLE.size, len(cases), 3):
        raise ValueError("Unsupported MUL1 layout or vector set; use tools from the tested ROM revision")
    if count != vector_count * shapes or len(raw) != HEADER.size + LOG.size + count * stride:
        raise ValueError("Incomplete MUL1 samples")
    log = dict(zip(FIELDS, LOG.unpack_from(raw, HEADER.size), strict=True))
    if log["id"] != 1809 or log["checks"] < 5 * count or log["failures"] > log["checks"]:
        raise ValueError("Invalid MUL1 semantic log")
    if mailbox is not None and mailbox["result"] != [2 if log["failures"] else 1, log["failures"], 0, 0]:
        raise ValueError("ROM verdict differs from MUL1 diagnostics")
    rows = []
    for arm, (lo, hi, fcsr, traps) in enumerate(SAMPLE.iter_unpack(raw[HEADER.size + LOG.size:])):
        case, shape = divmod(arm, shapes)
        v = cases[case]
        expected = v.early() if prid == 0xb10 and shape else v.normal()
        rows.append(dict(arm=arm, vector=case, shape=SHAPES[shape],
                         producer=OPS[v.fmt], producer_operands=[v.a, v.b], repeat=v.repeat,
                         dependency=DEPENDENCIES[v.dependency] if v.repeat == 2 else None,
                         follower=OPS[v.op], follower_operands=[v.x, v.y],
                         lo=lo, hi=hi, fcsr=fcsr, traps=traps,
                         expected_lo=expected[0], expected_hi=expected[1],
                         normal_lo=v.normal()[0], normal_hi=v.normal()[1]))
    return dict(version=version, model="1.2", prid=prid, count=count, vectors=vector_count,
                corrupt=corrupt, log=log, rows=rows)


def check(packet):
    issues = []
    if packet["log"]["failures"]:
        issues.append(f"ROM recorded {packet['log']['failures']} failed checks")
    differing = 0
    for row in packet["rows"]:
        if row["traps"] or (row["lo"], row["hi"]) != (row["expected_lo"], row["expected_hi"]):
            issues.append(f"Arm {row['arm']}: {row['producer']} -> {row['follower']} {row['shape']} mismatch")
        differing += (row["lo"], row["hi"]) != (row["normal_lo"], row["normal_hi"])
    if differing != packet["corrupt"]:
        issues.append("MUL1 diagnostic differing-product count is inconsistent")
    return issues


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--check", action="store_true")
    p.add_argument("--summary", action="store_true")
    args = p.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        issues = check(packet)
    except (OSError, ValueError) as error:
        p.exit(1, f"{error}\n")
    result = dict(packet, issues=issues)
    if args.summary:
        result.pop("rows")
    print(json.dumps(result, indent=2))
    return int(args.check and bool(issues))


if __name__ == "__main__":
    raise SystemExit(main())
