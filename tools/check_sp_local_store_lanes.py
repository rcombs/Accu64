#!/usr/bin/env python3
"""Decode and check exact SLL1 data observations and TLB restoration."""

import argparse
import json
from itertools import product
from pathlib import Path
from struct import Struct
import sys

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">112I")
ROW = Struct(">78I")
NOP, SB, SH, SW, SD, SWL, SWR, SDL, SDR, SDC1 = range(10)
NAMES = ("NOP", "SB", "SH", "SW", "SD", "SWL", "SWR", "SDL", "SDR", "SDC1")
TARGETS = ("DMEM", "IMEM", "RDRAM")
CASES = (
    [(NOP, 0)] + [(SB, i) for i in range(8)] + [(SH, i) for i in range(0, 8, 2)] +
    [(SW, 0), (SW, 4), (SD, 0)] +
    [(op, i) for op, i in product((SWL, SWR, SDL, SDR), range(8))] + [(SDC1, 0)]
)
COMPACT = [(SB, 2), (SH, 2), (SW, 4), (SD, 0)]
PAYLOADS = (0x91D7EC3BAA65F24D, 0x6E2831C4559A0DB2)
INITIAL = (0x1368B5CF, 0x742D81E6, 0x28F39A76, 0xFE6521BC,
           0x4AB7E901, 0xA58E491B, 0x731FCE46, 0xB34D2698)
VIRTUAL = 0x05600000
PAIR, WORDS = 2, 8


def schedule(profile):
    if profile == 0:
        return [(target, 0, 0, *case) for target, case in product(range(3), COMPACT)]
    plan = [(target, route, seed, *case)
            for route, target, seed, case in product(range(2), range(3), range(2), CASES)]
    return plan[::-1] if profile == 2 else plan


def decode(data):
    box, data = decode_mailbox(data) if data.startswith(b"ASMB") else (None, data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SLL1 packet")
    h = HEADER.unpack_from(data)
    magic, version, profile, expected, complete, flags, stride, saved = h[:8]
    if (magic, version) != (0x534C4C31, 1) or profile not in (0, 1, 2):
        raise ValueError("Incorrect SLL1 header")
    if box and (box["id"], box["parameter"], box["raw_magic"]) != (4071, profile, "SLL1"):
        raise ValueError("Incorrect SLL1 mailbox identity")
    order = schedule(profile)
    if expected != len(order) or complete > expected or stride != ROW.size or len(data) != HEADER.size + complete * stride:
        raise ValueError("Incorrect SLL1 cell count or stride")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        target, route, seed, op, offset, address = w[:6]
        if w[:5] != order[i]:
            raise ValueError(f"Unexpected SLL1 visit coordinates at row {i}")
        base = h[8 + target]
        if route:
            base = VIRTUAL | (base & 0xFFF)
        if address != base + 4 * PAIR + offset:
            raise ValueError(f"Unexpected SLL1 store address at row {i}")
        rows.append(dict(index=i, target=target, route=route, seed=seed, op=op, offset=offset,
                         address=address, before=w[6:30], after=w[30:54], settled=w[54:78]))
    entries = [h[i:i+6] for i in range(22, 64, 6)]
    return dict(mailbox=box, profile=profile, expected=expected, complete=complete, flags=flags, saved=saved,
                direct=h[8:11], code=h[11], before=h[12:17], after=h[17:22], caller=entries[0],
                restored_caller=entries[1], slot=entries[2], restored_slot=entries[3], maps=entries[4:],
                original=h[64:88], restored=h[88:112], rows=rows)


def initial(target, seed):
    return [word ^ (0x0F0C0903 * target) ^ (0x4AD28F13 if seed else 0) for word in INITIAL]


def ram_result(words, op, offset, value):
    width = {SB: 1, SH: 2, SW: 4, SWL: 4, SWR: 4}.get(op, 8)
    source = (value & ((1 << (8 * width)) - 1)).to_bytes(width, "big")
    pair = bytearray(words[PAIR].to_bytes(4, "big") + words[PAIR+1].to_bytes(4, "big"))
    aligned = offset & ~(width - 1)
    if op in (SWL, SDL):
        count = aligned + width - offset
        pair[offset:offset+count] = source[:count]
    elif op in (SWR, SDR):
        count = offset - aligned + 1
        pair[aligned:offset+1] = source[-count:]
    else:
        pair[offset:offset+width] = source
    words[PAIR:PAIR+2] = [int.from_bytes(pair[:4], "big"), int.from_bytes(pair[4:], "big")]


def sp_result(words, op, offset, value):
    index, lane = PAIR + offset // 4, offset % 4
    low = value & 0xFFFFFFFF
    if op == SB:
        shifted = low << (8 * (3 - lane))
    elif op == SH:
        shifted = low << (8 * (2 - lane))
    elif op == SW:
        shifted = low
    elif op in (SD, SDC1):
        shifted = value >> 32
    elif op == SWL:
        shifted = value >> (8 * lane)
    elif op == SWR:
        shifted = low << (8 * (3 - lane))
    elif op == SDL:
        transfer = value >> (8 * offset)
        if offset < 4:
            words[PAIR] = transfer >> 32
        if offset:
            words[PAIR+1] = transfer & 0xFFFFFFFF
        return
    else:  # SDR
        transfer = (value << (8 * (7 - offset))) & 0xFFFFFFFFFFFFFFFF
        words[PAIR] = transfer >> 32
        if 4 <= offset < 7:
            words[PAIR+1] = transfer & 0xFFFFFFFF
        return
    words[index] = shifted & 0xFFFFFFFF


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"] or not packet["saved"]:
        raise ValueError(f"SLL1 fixture or data flags {packet['flags']:#x}")
    if packet["mailbox"] and packet["mailbox"]["result"] != [1, 0, 0, 0]:
        raise ValueError(f"SLL1 guest verdict {packet['mailbox']['result']}")
    entries = [((status & 0xD) == 1 and full == busy == 0, irq, pc)
               for status, full, busy, irq, pc in (packet["before"], packet["after"])]
    if not entries[0][0] or entries[0] != entries[1]:
        raise ValueError("SP state changed during SLL1")
    if packet["original"] != packet["restored"]:
        raise ValueError("SLL1 restore did not reproduce all initial words")
    if packet["profile"]:
        slot = packet["slot"]
        expected_slot = (slot[0], slot[1] & ~slot[4], *slot[2:])
        if packet["caller"] != packet["restored_caller"] or packet["restored_slot"] != expected_slot:
            raise ValueError("SLL1 TLB state did not restore")
        for direct, entry in zip(packet["direct"], packet["maps"], strict=True):
            lo = ((direct & 0x1FFFF000) >> 6) | 0x17
            if entry != (0, VIRTUAL, lo, 1, 0, 31):
                raise ValueError("SLL1 alias did not map to the intended uncached physical page")
    for row in packet["rows"]:
        before, after = [], []
        for bank in range(3):
            words = initial(bank, row["seed"])
            before.extend(words)
            if row["target"] == bank and row["op"] != NOP:
                model = ram_result if bank == 2 else sp_result
                model(words, row["op"], row["offset"], PAYLOADS[row["seed"]])
            after.extend(words)
        if row["before"] != tuple(before) or row["after"] != tuple(after) or row["settled"] != tuple(after):
            raise ValueError(f"SLL1 seed or readback differs at row {row['index']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("packets", nargs="+", type=Path)
    args = parser.parse_args()
    results = {}
    try:
        for path in args.packets:
            packet = decode(path.read_bytes())
            if args.check:
                check(packet)
            if not args.rows:
                del packet["rows"]
            results[str(path)] = packet
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(json.dumps(results, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
