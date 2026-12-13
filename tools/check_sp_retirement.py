#!/usr/bin/env python3
"""Decode DSV6 and SBR1 short SP DMA retirement packets."""

import argparse
import hashlib
import itertools
import json
import struct
from collections import Counter, defaultdict
from pathlib import Path

HEADER = struct.Struct(">4s9I")
ROW = struct.Struct(">36I")
FIELDS = (
    "sequence flags visit placement peer observer slot source expected epoch beam_line "
    "beam_lo beam_hi release_lo release_hi start_lo start_hi end_offer_lo end_offer_hi "
    "cpu_tap_lo cpu_tap_hi ri_before ri_after cpu_value first word last sp_status "
    "terminal_addr terminal_len tag_hi tag_lo dp_current dp_status mi ack"
).split()
OBSERVERS = ("around_busy", "after_busy", "around_status", "after_status",
             "word", "dram", "cpu_status")
PROFILES = {(b"DSV6", 1): (944, 0x69784219), (b"SBR1", 1): (432, 0xA2DF90C4),
            (b"SBR1", 2): (456, 0xA2DF90C4)}
SLOTS = (8, *range(12, 28), 60)
CPU_CUTS = (176, 194, 198, 200, 204, 208, 212, 216, 220, 248)


def signed(value):
    return (value + (1 << 31)) % (1 << 32) - (1 << 31)


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("Truncated retirement packet")
    magic, version, count, complete, flags, stride, offer_pc, sample_pc, dest, line = HEADER.unpack_from(data)
    if (magic, version) not in PROFILES or stride != ROW.size:
        raise ValueError("Unknown retirement packet format")
    total, old = PROFILES[magic, version]
    slots = (*SLOTS, 192) if version == 2 else (*SLOTS, 36)
    if count != total or complete > count or len(data) != HEADER.size + total * ROW.size:
        raise ValueError("Incorrect retirement packet size or record count")
    rows = []
    seen = set()
    for sequence, values in enumerate(ROW.iter_unpack(data[HEADER.size:]), 1):
        if sequence > complete:
            break
        row = dict(zip(FIELDS, values, strict=True))
        observer, slot = row["observer"], row["slot"]
        cohort = tuple(row[field] for field in ("visit", "placement", "peer"))
        key = (*cohort, observer, slot)
        allowed = range(7 if magic == b"DSV6" else 6)
        if (row["sequence"] != sequence or observer not in allowed or
                slot not in (CPU_CUTS if observer == 6 else slots) or key in seen or
                any(value not in (0, 1) for value in cohort) or (magic == b"SBR1" and row["peer"])):
            raise ValueError(f"Invalid retirement record {sequence}: {key}")
        seen.add(key)
        row["tap"] = OBSERVERS[observer]
        row["relative"] = {}
        for span in ("beam", "release", "start", "end_offer", "cpu_tap"):
            lo, hi = row[f"{span}_lo"], row[f"{span}_hi"]
            if lo or hi:
                row["relative"][span] = [signed(lo - row["epoch"]), signed(hi - row["epoch"])]
        if observer < 5:
            row["data"] = {old: "old", row["expected"]: "new"}.get(row["word"], "other")
        if observer < 4:
            # Indices name programmed RSP instruction slots, not CPU timestamps.
            before = observer in (0, 2)
            mask = 1 if observer < 2 else 4
            row["busy_first"] = bool(row["first"] & mask)
            row["busy_last"] = bool(row["last"] & mask)
            row["first_slot"] = slot - 1 if before else slot + 1
            row["last_slot"] = slot + 1 if before else slot + 2
            row["new_then_busy"] = row["data"] == "new" and (
                row["busy_last"] or (not before and row["busy_first"])
            )
        elif observer == 5:
            row["cursor_advance"] = signed(row["word"] - row["source"])
        elif observer == 6:
            row["busy_cpu"] = bool(row["cpu_value"] & 4)
        rows.append(row)
    return dict(magic=magic.decode(), version=version, count=count, complete=complete,
                flags=flags, offer_pc=offer_pc, sample_pc=sample_pc, destination=dest,
                line=line, sha256=hashlib.sha256(data).hexdigest(), rows=rows)


def paired(left, right):
    """Compare actual Count apertures relative to the measured launch anchor."""
    for span in ("beam", "release", "start", "end_offer"):
        a = left["relative"].get(span)
        b = right["relative"].get(span)
        if (a is None) != (b is None) or (a and b and max(a[0], b[0]) > min(a[1], b[1])):
            return False
    return left["beam_line"] == right["beam_line"]


def summarize(packet):
    groups = defaultdict(list)
    cuts = defaultdict(list)
    for row in packet["rows"]:
        groups[row["placement"], row["peer"], row["tap"]].append(row)
        if row["observer"] < 5:
            cuts[row["visit"], row["placement"], row["peer"], row["slot"]].append(row)
    contrasts = Counter()
    for rows in cuts.values():
        for a, b in itertools.combinations(sorted(rows, key=lambda r: r["observer"]), 2):
            label = f'{a["tap"]}/{b["tap"]}'
            phase = "overlap" if paired(a, b) else "different"
            result = "same" if a["data"] == b["data"] else "different"
            contrasts[label, phase, result] += 1
    overview = []
    for (placement, peer, tap), rows in sorted(groups.items()):
        cuts_by_result = defaultdict(set)
        for row in rows:
            slot = row["slot"]
            if "data" in row:
                cuts_by_result[row["data"]].add(slot)
            if "new_then_busy" in row:
                if row["new_then_busy"]:
                    cuts_by_result["new_then_busy"].add(slot)
                for sample in ("first", "last"):
                    if row[f"busy_{sample}"]:
                        cuts_by_result["busy_read_slots"].add(row[f"{sample}_slot"])
            if "busy_cpu" in row:
                cuts_by_result["cpu_busy" if row["busy_cpu"] else "cpu_clear"].add(slot)
            if "cursor_advance" in row:
                cuts_by_result[f'cursor_{row["cursor_advance"]:+d}'].add(slot)
        overview.append(dict(placement=placement, peer=peer, tap=tap, visits=len(rows),
                             failures=sum(bool(row["flags"]) for row in rows),
                             new_then_busy=sum(r.get("new_then_busy", False) for r in rows),
                             slots={label: sorted(slots) for label, slots in cuts_by_result.items()}))
    return dict(cohorts=overview, order_controls=[
        dict(pair=pair, aperture=phase, data=result, visits=n)
        for (pair, phase, result), n in sorted(contrasts.items())
    ])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path, help="write decoded records and per-cohort summary")
    parser.add_argument("--check", action="store_true", help="require all guest checks to pass")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    summary = summarize(packet)
    print(f'{packet["magic"]} {packet["complete"]}/{packet["count"]} visits '
          f'flags {packet["flags"]:#x}, later BUSY after new word '
          f'{sum(group["new_then_busy"] for group in summary["cohorts"])}')
    if args.json:
        args.json.write_text(json.dumps({**packet, "summary": summary}, indent=2) + "\n")
    return int(args.check and (packet["flags"] != 0 or packet["complete"] != packet["count"] or
                              any(row["flags"] for row in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
