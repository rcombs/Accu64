#!/usr/bin/env python3
"""Export CCE1 exception frames and Cause samples in execution order."""

import argparse
import json
from pathlib import Path
import struct

from raw_text import unwrap
from scope_mailbox import decode

ID = 4083
HEADER = struct.Struct(">4s7I")
LOG = struct.Struct(">4I2Q4IQ2I")
FRAME = ("hits", "cause", "epc", "status", "before_eret")
OBSERVATIONS = (
    "returned", "returned_status", "successor_value", "after_alu", "alu_value",
    "after_cop1", "cop1_value", "after_write", "second_before", "second_out", "marker",
)
GUARDS = (
    "visit", "input_status", "final_status", "fallback_hits", "fallback_cause",
    "fallback_epc", "normal", "restored_cause",
)
ROW = struct.Struct(">30I")
CASES = (
    ("none", "none"), ("break", "syscall"), ("cop1", "none"), ("cop2", "none"),
    ("cop1", "cop2"), ("cop2", "cop1"), ("cop1", "syscall"), ("cop2", "syscall"),
)
SUCCESSORS = ("cause", "integer", "cop1")
LOG_KEYS = (
    "checks", "failures", "failing_visit", "field", "actual", "expected",
    "cause", "epc", "status", "fcsr", "badvaddr", "id", "elapsed",
)


def capture(path):
    data = unwrap(path.read_bytes(), ID)
    mailbox = None
    if not data.startswith(b"CCE1"):
        mailbox, data = decode(data)
        if mailbox["id"] != ID:
            raise ValueError(f"expected a #{ID} mailbox")
    magic, version, stride, count, selector, incoming, write_word, restored = HEADER.unpack_from(data)
    base = HEADER.size + LOG.size
    if (magic != b"CCE1" or version != 1 or stride != ROW.size or
            count > len(CASES) * 12 or len(data) != base + count * ROW.size):
        raise ValueError("invalid CCE1 header or payload size")
    log = dict(zip(LOG_KEYS, LOG.unpack_from(data, HEADER.size), strict=True))
    rows = []
    for index, row in enumerate(ROW.iter_unpack(data[base:])):
        visit = row[22]
        want = len(CASES) * 12 - 1 - index if selector == 2 else index
        if visit != want:
            raise ValueError(f"CCE1 row {index} has unexpected visit {visit}")
        first, second = CASES[visit // 12]
        sample = dict(start=row[0], first_fault=first, second_fault=second,
                      successor=SUCCESSORS[visit // 4 % len(SUCCESSORS)],
                      delay=bool(visit & 2), cause_write=bool(visit & 1),
                      first=dict(zip(FRAME, row[1:6], strict=True)),
                      second=dict(zip(FRAME, row[6:11], strict=True)))
        sample.update(zip(OBSERVATIONS, row[11:22], strict=True))
        sample.update(zip(GUARDS, row[22:], strict=True))
        rows.append(sample)
    return dict(path=str(path), mailbox=mailbox, selector=selector, incoming=incoming,
                write_word=write_word, restored=restored, log=log, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, nargs="+")
    args = parser.parse_args()
    print(json.dumps([capture(path) for path in args.capture], indent=2))


if __name__ == "__main__":
    main()
