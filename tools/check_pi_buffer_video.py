#!/usr/bin/env python3
"""Decode PBV1 and compare PI service at matched launch apertures."""

import argparse
from itertools import combinations, product
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_buffer_drain import decode_row, delta, difference
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_buffer_drain import decode_row, delta, difference
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">46I")
ROW = Struct(">56I")
LENGTHS = (128, 512, 1168, 4096)
MODES = ("stopped", "empty-v", "closed-h", "visible")
AGES = ((512, 2880), (224, 1408))
TAPS = (1136, 1168, 1200, 1232)
AXES = ("visit", "mode", "length", "launch", "probe", "target")


def decode_capture(raw, test_id, magic, profiles, schedule, versions=(1,)):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (test_id, 0, magic):
            raise ValueError(f"Expected the #{test_id} {magic} mailbox")
    if len(raw) < HEADER.size:
        raise ValueError(f"Truncated {magic} header")
    h = HEADER.unpack_from(raw)
    signature, version, stride, complete, expected, flags, elapsed, profile = h[:8]
    if (signature != int.from_bytes(magic.encode(), "big") or version not in versions
            or stride != ROW.size or profile not in profiles):
        raise ValueError(f"Unknown {magic} packet layout")
    if mailbox is not None and mailbox["parameter"] != profile:
        raise ValueError(f"{magic} mailbox profile mismatch")
    order = schedule(profile, version)
    if expected != len(order) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError(f"Invalid {magic} packet length")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = decode_row(w)
        mode, launch, edge_lo, edge_hi = w[47:51]
        if mode >= len(MODES) or launch >= 2:
            raise ValueError(f"Invalid {magic} mode or launch at row {index}")
        row.update(mode=MODES[mode], launch=launch, target=w[7], edge=(edge_lo, edge_hi),
                   anchor="vi" if mode else "ri-rise", beam_before=w[51:53], beam_after=w[53:56])
        if tuple(row[k] for k in AXES) != order[index] or row["prime"]:
            raise ValueError(f"Unexpected {magic} visit at row {index}")
        row["issue_age"] = ((delta(row["issue"][0], edge_hi), delta(row["issue"][1], edge_lo))
                            if edge_lo or edge_hi else None)
        if row["tap"] is not None:
            base = h[9] if row["probe"] == "cart" else h[10]
            row["tap"]["progress"] = delta(row["tap"]["value"], base)
        rows.append(row)
    names = ("asset", "source", "dest", "prime_same", "prime_other", "code", "offer", "poll", "cause_tap", "cursor_tap")
    return dict(zip(names, h[8:18])) | dict(mailbox=mailbox, complete=complete, expected=expected,
        flags=flags, full=bool(profile), profile=profile, version=version, elapsed_count=elapsed,
        domain=h[18:22], initial=h[22:31],
        origin=h[31], line=h[32], screen_hash=h[33], video=dict(zip(MODES, (h[i:i+3] for i in range(34, 46, 3)))),
        rows=rows)


def schedule(profile, _version):
    if profile:
        cells = [(mode, length, launch, "poll", 0)
                 for mode, length, launch in product(MODES, LENGTHS, range(2))]
        cells += [(mode, LENGTHS[-1], 0, probe, target)
                  for mode, probe, target in product(MODES, ("cart", "dram"), TAPS)]
        cells.sort(key=lambda cell: MODES.index(cell[0]))
    else:
        cells = [(mode, LENGTHS[-1], 1, "poll", 0) for mode in MODES]
    return [(visit, *cell) for visit in range(profile + 1) for cell in (reversed(cells) if visit else cells)]


def decode(raw):
    return decode_capture(raw, 2478, "PBV1", (0, 1), schedule)


def opening(a, b):
    if (a["flags"] or b["flags"] or a["anchor"] != b["anchor"] or
            a["issue_phase"] != b["issue_phase"] or a["issue_age"] is None or b["issue_age"] is None):
        return None
    lo = max(a["issue_age"][0], b["issue_age"][0])
    hi = min(a["issue_age"][1], b["issue_age"][1])
    return (lo, hi) if lo <= hi else None


def pair(a, b):
    return dict(visit=b["visit"], length=b["length"], launch=b["launch"], probe=b["probe"],
                target=b["target"], control=a["mode"], treatment=b["mode"], opening=opening(a, b),
                same_ri=a["ri"][0] == b["ri"][0], raw_pi=difference(b["irq_age"], a["irq_age"]),
                progress=b["tap"]["progress"] - a["tap"]["progress"] if b["tap"] else None)


def contrasts(packet):
    groups = {}
    for row in packet["rows"]:
        key = tuple(row[k] for k in AXES if k != "mode")
        groups.setdefault(key, []).append(row)
    return [pair(a, b) for rows in groups.values()
            for a, b in combinations(sorted(rows, key=lambda r: MODES.index(r["mode"])), 2)
            if not (a["flags"] or b["flags"])]


def compare(first, later):
    base = {tuple(r[k] for k in AXES): r for r in first["rows"]}
    return [pair(a, r) for r in later["rows"]
            if (a := base.get(tuple(r[k] for k in AXES))) and opening(a, r) is not None]


def bounds(values):
    return (min(a for a, _ in values), max(b for _, b in values)) if values else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reference = None
    failed = False
    for path in args.packet:
        packet = decode(path.read_bytes())
        pairs = contrasts(packet)
        cross = compare(reference, packet) if reference is not None else []
        reference = packet if reference is None else reference
        failed |= bool(packet["flags"]) or packet["complete"] != packet["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, signed=pairs, minus_first=cross)))
            continue
        matched = sum(p["opening"] is not None for p in pairs)
        print(f"{path}: {packet['complete']}/{packet['expected']} flags {packet['flags']:#x}, "
              f"{matched} matched pairs, {len(cross)} windows matched vs first packet")
        for launch, length in product(range(2), LENGTHS):
            quiet = [r for r in packet["rows"] if (r["launch"], r["length"], r["probe"]) == (launch, length, "poll")]
            if not quiet:
                continue
            absolute = [bounds([r["irq_age"] for r in quiet if r["mode"] == mode]) for mode in MODES]
            signed = [bounds([p["raw_pi"] for p in pairs if p["opening"] is not None and
                              (p["launch"], p["length"], p["control"], p["treatment"], p["probe"]) ==
                              (launch, length, a, b, "poll")]) for a, b in combinations(MODES[1:], 2)]
            print(f"phase {launch} bytes {length:4}  raw PI {absolute}  running deltas {signed}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
