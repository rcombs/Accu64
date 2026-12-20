#!/usr/bin/env python3
"""Decode DWO1 and compare the three VI origins at shared CPU openings."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_dcache_dense_word import MODES, PHASES, decode_sample, elapsed, intersection
from scope_mailbox import decode as decode_mailbox

ID, MAGIC = 2448, 0x44574F31
HEADER = struct.Struct(">33I")
ROW = struct.Struct(">41I")
ORIGINS = (0x418000, 0x518000, 0x618000)
METRICS = ("issue", "through_sync", "through_ordered_read")
DEFAULT_CELLS = {1: (1, 4), 2: (1, 5)}


def schedule(full, version=1):
    groups = list(product(MODES, range(3 if full else 2), range(8) if full else DEFAULT_CELLS[version]))
    result = [(0, mode, origin, cell) for mode, origin, cell in groups]
    if full:
        result.extend((1, mode, origin, cell) for mode, origin, cell in reversed(groups))
    return result


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["raw_magic"]) != (ID, "DWO1"):
            raise ValueError("expected the #2448 DWO1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated DWO1 header")
    (magic, version, complete, expected, flags, stride, full, elapsed_count, target, victim,
     *tail) = HEADER.unpack_from(raw)
    if (magic, stride) != (MAGIC, ROW.size) or version not in DEFAULT_CELLS or full not in (0, 1):
        raise ValueError("incorrect DWO1 header")
    visits = schedule(full, version)
    if expected != len(visits):
        raise ValueError("incorrect DWO1 visit count")
    if mailbox and mailbox["parameter"] != full:
        raise ValueError("DWO1 mailbox profile mismatch")
    if complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("incorrect DWO1 packet length")
    rows = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        origin, spacing, origin_before, origin_after, visit, mode, dense, phase, failed = row[:9]
        horizontal, ri_before, ri_after, mi_before, mi_after = row[9:14]
        evicted_first, evicted_last, eviction_errors, data_errors = row[14:18]
        sample = decode_sample(row[18:])
        expected_visit, expected_mode, expected_origin, cell = visits[i]
        if (visit, mode, origin, spacing, phase, dense) != (
            expected_visit, MODES.index(expected_mode), expected_origin, 24 if cell & 2 else 0, cell & 1, 1
        ):
            raise ValueError(f"incorrect DWO1 schedule at row {i}")
        if not failed and sample["lines"] != (64 if cell < 4 else 512):
            raise ValueError(f"incorrect DWO1 prefix at row {i}")
        rows.append(dict(sequence=i, visit=visit, mode=MODES[mode], region=origin, cell=cell, spacing=spacing,
                         phase=PHASES[phase], origin=[origin_before, origin_after], flags=failed,
                         horizontal=horizontal, ri=[ri_before, ri_after], mi=[mi_before, mi_after],
                         eviction=[evicted_first, evicted_last], eviction_errors=eviction_errors,
                         data_errors=data_errors, drain=elapsed(sample["count"][1], sample["count"][2]), **sample))
    return dict(mailbox=mailbox, complete=complete, expected=expected, flags=flags, full=bool(full),
                elapsed=elapsed_count, target=target, victim=victim, origins=tail[:3], code=tail[3],
                first_pc=tail[4:6], scan_hash=tail[6:9], vi=tail[9:], rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"] or (packet["mailbox"] and packet["mailbox"]["status"]):
        failed = [(r["sequence"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"DWO1 flags {packet['flags']:#x}, {packet['complete']} visits, failed {failed[:20]}")
    if packet["mailbox"]:
        kind, value, lower, upper = packet["mailbox"]["result"]
        if kind == 8:
            value, lower, upper = (v - (1 << 32) if v >= 1 << 31 else v for v in (value, lower, upper))
        if kind not in (1, 8) or not lower <= value <= upper:
            raise ValueError(f"DWO1 console verdict {kind}, expected {lower}…{upper}, got {value}")
    for r in packet["rows"]:
        if r["flags"] or r["origin"] != [ORIGINS[r["region"]]] * 2:
            raise ValueError(f"incorrect DWO1 origin or witness at row {r['sequence']}")


def common(rows):
    return dict(
        common_age=intersection(*(r["opening_age"] for r in rows)) if len({r["edge"][1] for r in rows}) == 1 else None,
        sequences=[r["sequence"] for r in rows], half_lines=[r["edge"][1] for r in rows],
        ri=[r["ri"] for r in rows], matching_ri=len({tuple(r["ri"]) for r in rows}) == 1,
    )


def delta(after, before):
    return {key: after[key] - before[key] for key in METRICS}


def contrasts(packet):
    arms = {(r["visit"], r["cell"], r["mode"], r["region"]): r for r in packet["rows"] if not r["flags"]}
    for visit, cell in sorted({key[:2] for key in arms}):
        for region in range(1, 3 if packet["full"] else 2):
            pairs = []
            for mode in MODES:
                same = arms.get((visit, cell, mode, 0))
                relocated = arms.get((visit, cell, mode, region))
                if same is not None and relocated is not None:
                    pairs.append((same, relocated))
            if not pairs:
                continue
            row = pairs[0][0]
            key = dict(visit=visit, cell=cell, phase=row["phase"], lines=row["lines"],
                       spacing=row["spacing"], origin=ORIGINS[region])
            for same, relocated in pairs:
                yield key | dict(kind=same["mode"], signed=delta(relocated, same), **common([same, relocated]))
            if len(pairs) == 2:
                closed, visible = (delta(relocated, same) for same, relocated in pairs)
                yield key | dict(kind="interaction", signed=delta(visible, closed),
                                 **common([r for pair in pairs for r in pair]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    result = {}
    for path in args.packets:
        packet = decode(path.read_bytes())
        if args.check:
            check(packet)
        packet["contrasts"] = list(contrasts(packet))
        result[str(path)] = packet
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
