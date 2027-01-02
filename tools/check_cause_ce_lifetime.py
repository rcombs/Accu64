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
IRQ_HEADER = struct.Struct(">3I")
IRQ_ROW = struct.Struct(">31I")
IRQ_RUNWAY = 0x801a0110
IRQ_WORDS = 24
RUNWAYS = ("integer", "cop1", "integer-first", "cop1-first")
CASES = (
    ("none", "none"), ("break", "syscall"), ("cop1", "none"), ("cop2", "none"),
    ("cop1", "cop2"), ("cop2", "cop1"), ("cop1", "syscall"), ("cop2", "syscall"),
)
SUCCESSORS = ("cause", "integer", "cop1")
LOG_KEYS = (
    "checks", "failures", "failing_visit", "field", "actual", "expected",
    "cause", "epc", "status", "fcsr", "badvaddr", "id", "elapsed",
)


def count_half(taps):
    left = (taps[1] - taps[0]) & 0xffffffff
    span = (taps[2] - taps[0]) & 0xffffffff
    if left in (1, 2) and span == 3:
        return left - 1
    return None


def runway_opcode(runway, slot):
    if slot is None:
        return None
    if slot < 0:
        return "mtc0-status"
    cop1 = runway == "cop1" or (runway.endswith("-first") and slot % 2 == (runway == "integer-first"))
    return "mfc1" if cop1 else "ori"


def interrupt_visits(data, selector):
    count, compare, restored = IRQ_HEADER.unpack_from(data)
    span = 8 if selector in (1, 2) else 3
    if selector not in (0, 1, 2, 3) or count > 8 * span or len(data) != IRQ_HEADER.size + count * IRQ_ROW.size:
        raise ValueError("invalid CCE1 interrupt extension")
    visits = []
    for index, row in enumerate(IRQ_ROW.iter_unpack(data[IRQ_HEADER.size:])):
        visit = 8 * span - 1 - index if selector == 2 else index
        if row[26] != visit:
            raise ValueError(f"CCE1 interrupt row {index} has unexpected visit {row[26]}")
        group, cell = divmod(visit, span)
        arm = cell if span == 8 else (0, 2, 5)[cell]
        runway = RUNWAYS[(group & 1) | ((group & 4) >> 1)]
        irq = dict(zip(FRAME, row[16:21], strict=True))
        slot, displacement = divmod(irq["epc"] - IRQ_RUNWAY, 4)
        slot = slot if irq["hits"] and 0 <= slot < IRQ_WORDS and displacement == 0 else None
        opened, entered = row[10:13], row[13:16]
        before, after = count_half(opened), count_half(entered)
        clocks = None if not irq["hits"] or before is None or after is None else (
            2 * ((entered[0] - opened[0]) & 0xffffffff) + after - before
        )
        visits.append(dict(visit=visit, seed="cop2" if group & 2 else "cop1",
                           runway=runway, masked=arm < 2,
                           arm_count=row[6], compare=row[7], readback=row[8], pending_cause=row[9],
                           opening=opened, vector_count=entered, opening_half=before,
                           vector_clocks=clocks, first=dict(zip(FRAME, row[1:6], strict=True)),
                           irq=irq, epc_slot=slot, epc_opcode=runway_opcode(runway, slot),
                           predecessor_opcode=runway_opcode(runway, slot - 1 if slot is not None else None),
                           pre_entry_marker=row[21], return_cause=row[22],
                           return_status=row[23], final_marker=row[24], ack_cause=row[25],
                           input_status=row[27], fallback_hits=row[28], normal=row[29], final_status=row[30]))
    return dict(compare=compare, restored_compare=restored, visits=visits)


def capture(path):
    data = unwrap(path.read_bytes(), ID)
    mailbox = None
    if not data.startswith(b"CCE1"):
        mailbox, data = decode(data)
        if mailbox["id"] != ID:
            raise ValueError(f"expected a #{ID} mailbox")
    magic, version, stride, count, selector, incoming, write_word, restored = HEADER.unpack_from(data)
    base = HEADER.size + LOG.size
    end = base + count * ROW.size
    if (magic != b"CCE1" or version not in (1, 2) or stride != ROW.size or
            count > len(CASES) * 12 or len(data) < end or (version == 1 and len(data) != end) or
            (version == 2 and count != len(CASES) * 12)):
        raise ValueError("invalid CCE1 header or payload size")
    log = dict(zip(LOG_KEYS, LOG.unpack_from(data, HEADER.size), strict=True))
    rows = []
    for index, row in enumerate(ROW.iter_unpack(data[base:end])):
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
    result = dict(path=str(path), mailbox=mailbox, selector=selector, incoming=incoming,
                  write_word=write_word, restored=restored, log=log, rows=rows)
    if version == 2:
        result["interrupt"] = interrupt_visits(data[end:], selector)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, nargs="+")
    args = parser.parse_args()
    print(json.dumps([capture(path) for path in args.capture], indent=2))


if __name__ == "__main__":
    main()
