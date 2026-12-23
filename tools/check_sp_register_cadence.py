#!/usr/bin/env python3
"""Decode WRH1 active and parked hot MMIO read prefixes."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_sp_wrapping_prefix import EDGE, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">16I")
ROWS = {1: Struct(">73I"), 2: Struct(">74I"), 3: Struct(">75I")}
PORTS = ("SP_DRAM_ADDR", "SP_MEM_ADDR", "SP_RD_LEN", "SP_WR_LEN", "MI_INTR")
SOURCES = (0x24F0E8, 0x3C0000)
PREFIXES = (1, 4, 8, 12)
MASK = 0xffffffff
EXPECTED = 2 * len(SOURCES) * len(PORTS) * 2 * 2


def elapsed(start, end):
    return (end - start) & MASK


def decode(blob):
    mailbox = None
    if blob.startswith(b"ASMB"):
        mailbox, blob = decode_mailbox(blob)
    if len(blob) < HEADER.size:
        raise ValueError("Truncated WRH1 header")
    (magic, version, stride, profile, complete, expected, flags, clock_origin,
     control, horizontal, dp_end, rows, width, skip, release_pc, load_pc) = HEADER.unpack_from(blob)
    if ((magic, expected) != (0x57524831, EXPECTED) or profile not in (2, 3)
            or version not in ROWS or stride != ROWS[version].size):
        raise ValueError("Invalid WRH1 header")
    if complete > expected or len(blob) != HEADER.size + complete * stride:
        raise ValueError("Invalid WRH1 packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (1037, profile, "WRH1"):
        raise ValueError("Incorrect WRH1 mailbox selection")
    records = []
    seen = set()
    row_format = ROWS[version]
    for row in row_format.iter_unpack(blob[HEADER.size:]):
        (visit, source, port, phase, live, failed, ri_before, ri_after, release_lo, release_hi,
         edge_lo, edge_hi, beam, pre_open, opening, *rest) = row
        key = (visit, source, port, phase, live)
        if (visit > 1 or source not in SOURCES or port >= len(PORTS) or phase > 1 or live > 1 or key in seen):
            raise ValueError("Invalid or duplicate WRH1 visit")
        seen.add(key)
        cuts, data = rest[:4], rest[4:16]
        end_beam = rest[16] if version >= 2 else None
        pre_release = rest[17] if version >= 3 else None
        witness = 15 + version
        after = dict(zip(EDGE, rest[witness:witness + 19], strict=True))
        final = dict(zip(EDGE, rest[witness + 19:witness + 38], strict=True))
        for sample in (after, final):
            sample["first"] = signed(sample["first"])
            sample["last"] = signed(sample["last"])
        pc, wrong, first, last = rest[witness + 38:]
        before = elapsed(pre_open, opening)
        measured = 2 * (elapsed(clock_origin, pre_open) % 3) + before - 1 if before in (1, 2) else None
        records.append(dict(visit=visit, source=source, port=PORTS[port], phase=phase, live=bool(live), flags=failed,
                            ri=[ri_before, ri_after], release=[release_lo, release_hi], pre_release=pre_release,
                            edge=[edge_lo, edge_hi],
                            beam=beam, end_beam=end_beam, stamps=[pre_open, opening, *cuts],
                            measured_phase=measured, values=data,
                            release_aperture=[elapsed(release_hi, opening), elapsed(release_lo, opening)],
                            beam_aperture=[elapsed(edge_hi, opening), elapsed(edge_lo, opening)],
                            spans=[elapsed(opening, cut) for cut in cuts], after=after, final=final,
                            pc=pc, wrong=wrong, payload=[first, last]))
    return dict(sha256=sha256(blob).hexdigest(), mailbox=mailbox, profile=profile, flags=flags, expected=expected,
                clock_origin=clock_origin, vi=[control, horizontal], dp_end=dp_end, geometry=[rows, width, skip],
                pcs=[release_pc, load_pc], prefixes=PREFIXES, rows=records)


def overlap(intervals):
    lo = max(interval[0] for interval in intervals)
    hi = min(interval[1] for interval in intervals)
    return [lo, hi] if lo <= hi else None


def comparisons(report):
    key_names = ("visit", "source", "port", "phase")
    rows = {tuple(row[k] for k in key_names) + (row["live"],): row for row in report["rows"] if not row["flags"]}
    for key, parked in rows.items():
        if key[-1]:
            continue
        active = rows.get((*key[:-1], True))
        if active is None:
            continue
        mi_parked = rows.get((*key[:2], "MI_INTR", key[3], False))
        mi_active = rows.get((*key[:2], "MI_INTR", key[3], True))
        ages = ("release_aperture", "beam_aperture")
        common = {age: overlap([parked[age], active[age]]) for age in ages}
        common_mi = ({age: overlap([arm[age] for arm in (parked, active, mi_parked, mi_active)]) for age in ages}
                     if mi_parked and mi_active else {})
        added = [a - b for a, b in zip(active["spans"], parked["spans"], strict=True)]
        relative = None
        if common_mi and all(common_mi.values()):
            relative = [d - a + b for d, a, b in zip(added, mi_active["spans"], mi_parked["spans"], strict=True)]
        yield dict(zip(key_names, key[:-1], strict=True)) | dict(
            parked=parked["spans"], active=active["spans"], common=common,
            added=added if all(common.values()) else None, relative_to_mi=relative, common_with_mi=common_mi,
            ri_prep=[parked["ri"][0], active["ri"][0]])


def check(report):
    if (report["flags"] or len(report["rows"]) != report["expected"]
            or any(r["flags"] or r["wrong"] or r["phase"] != r["measured_phase"] for r in report["rows"])
            or any(r["added"] is None for r in report["comparisons"])):
        raise ValueError("Incomplete or failing WRH1 sample")
    if report["mailbox"]:
        kind, value, lo, hi = map(signed, report["mailbox"]["result"])
        if kind not in (1, 8) or not lo <= value <= hi:
            raise ValueError("Failing WRH1 guest verdict")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["comparisons"] = list(comparisons(report))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
