#!/usr/bin/env python3
"""Decode SWB1 single-tap SP DMA visits and matched retirement brackets."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

try:
    from .check_sp_bank_eligibility import HEADER, ROW, count_delta, decode_visit
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_sp_bank_eligibility import HEADER, ROW, count_delta, decode_visit
    from scope_mailbox import decode as decode_mailbox

ID = 2494
SOURCES = (0x1E0000, 0x3E0000)
OFFSETS = (-160, -40, -24, -16, -12, -8, -4, 0, 4, 8, 12, 16, 24, 32, 48, 144)
DEFAULT = (-160, -8, 8)
SLOTS = (4, 16, 24, 60)
OBSERVERS = ("rd-len", "word", "busy")
ARMS = ("trailing", "retired", "dry") + tuple(
    f"{observer}-{slot}" for slot in SLOTS for observer in OBSERVERS
)
SOURCE_WORD = struct.Struct(">I")


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, "SWB1"):
            raise ValueError("expected an SWB1 mailbox")
    (magic, version, profile, count, expected, stride, errors, period,
     source, destination, dram_pc, offer_pc, sample_pc, end_pc, code,
     release_pc, initial_ri, final_ri, *video) = HEADER.unpack_from(raw)
    if (magic != b"SWB1" or version != 1 or profile not in (0, 1, 2)
            or count > expected or stride != ROW.size + SOURCE_WORD.size
            or len(raw) != HEADER.size + count * stride
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("invalid SWB1 header")
    if (period, source, destination, dram_pc, offer_pc, sample_pc, end_pc) != (
            2979, SOURCES[0], 0x380, 0x448, 0x44C, 0x450, 0x55C):
        raise ValueError("unexpected SP worker or refresh period")
    phases = OFFSETS if profile else DEFAULT
    if expected != 4 * len(ARMS) * len(phases):
        raise ValueError("unexpected SWB1 phase count")
    rows = []
    for index in range(count):
        start = HEADER.size + index * stride
        (source,) = SOURCE_WORD.unpack_from(raw, start)
        words = ROW.unpack_from(raw, start + SOURCE_WORD.size)
        cell = expected - index - 1 if profile == 2 else index
        phase, arm = cell // (4 * len(ARMS)), cell // 4 % len(ARMS)
        if (source, *words[:3]) != (
                SOURCES[((cell // 2) ^ arm) & 1], arm, (cell ^ phase ^ arm) & 1, phases[phase]):
            raise ValueError(f"unexpected visit order at row {index}")
        row = decode_visit(words, ARMS[arm])
        edge_lo, edge_hi = row["edge_from_release"]
        release_lo, release_hi = row["release"]
        row["source"] = source
        row["release_from_edge"] = [-edge_hi, count_delta(release_hi, release_lo) - edge_lo]
        if arm >= 3:
            tap = arm - 3
            slot = SLOTS[tap // len(OBSERVERS)]
            row["sample_slot"] = slot
            row["sample_pc"] = sample_pc + 4 * slot
        rows.append(row)
    return dict(mailbox=mailbox, sha256=sha256(raw).hexdigest(), profile=profile,
                count=count, expected=expected, errors=errors, period=period,
                code=code, release_pc=release_pc, dram_pc=dram_pc, offer_pc=offer_pc,
                initial_ri=initial_ri, final_ri=final_ri, vi_before=video[:14], vi_after=video[14:], rows=rows)


def difference(left, right):
    return [left[0] - right[1], left[1] - right[0]]


def intersect(left, right):
    lo, hi = max(left[0], right[0]), min(left[1], right[1])
    return [lo, hi] if lo <= hi else None


def contrasts(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        groups[row["offset"], row["bank"], row["source"]][row["arm"]] = row
    records = {}
    for key, group in groups.items():
        if not all(a in group and not group[a]["errors"] for a in ARMS[:3]):
            continue
        active, dry = [group[arm] for arm in ("retired", "dry")]
        a, d = active["irq_from_release"], dry["irq_from_release"]
        if not a or not d:
            continue
        aperture = intersect(active["release_from_edge"], dry["release_from_edge"])
        record = dict(
            offset=key[0], bank=key[1], source=key[2],
            matched_release_from_edge=aperture, trailing=group["trailing"]["irq_from_edge"],
            excess=difference(a, d) if aperture else None,
            excess_close=a[1] - d[1] if aperture else None,
        )
        records[key] = record
    for (offset, bank, source), record in records.items():
        base = records.get((DEFAULT[0], bank, source))
        other = records.get((offset, bank, SOURCES[0]))
        if base and base["excess"] and record["excess"]:
            record["edge_minus_far"] = difference(record["excess"], base["excess"])
        if (source != SOURCES[0] and other and other["excess"] and record["excess"]
                and intersect(record["matched_release_from_edge"], other["matched_release_from_edge"])):
            record["alternate_minus_primary"] = difference(record["excess"], other["excess"])
    return list(records.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")
    pairs = contrasts(packet)
    print(f"{packet['count']}/{packet['expected']} SWB1 visits, guest flags {packet['errors']:#x}")
    print("offset bank source trailing-vs-BANK active-minus-dry")
    for pair in sorted(pairs, key=lambda p: (p["offset"], p["bank"], p["source"])):
        print(f"{pair['offset']:+4} {pair['bank']} {pair['source']:#08x}",
              pair["trailing"], pair["excess"])
    for row in packet["rows"]:
        if row["errors"]:
            print("First flagged visit", row)
            break
    if args.json:
        args.json.write_text(json.dumps(packet | {"pairs": pairs}, indent=2) + "\n")
    return int(bool(packet["errors"] or packet["count"] != packet["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
