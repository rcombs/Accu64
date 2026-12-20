"""Decode VCP1 and compare VI service by actual CPU phase and beam aperture."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct

from check_icache_victim_prime import phase, relative, span


HEADER = struct.Struct(">44I")
ROW = struct.Struct(">36I")
GAPS = (0, 1, 4)
SHAPES = ("NOP", "CURRENT/NOP", "CONTROL/NOP", "WIDTH/NOP", "NOP/CURRENT",
          "NOP/CONTROL", "NOP/WIDTH", "CURRENT/CONTROL", "CONTROL/CURRENT",
          "CURRENT/CURRENT", "CONTROL/CONTROL")
FORMS = ("aligned", "shifted warm", "shifted cold", "store burst")
COMPACT_PHASES = (0, 3)
PAIR_SINGLES = {7: (1, 5), 8: (2, 4), 9: (1, 4), 10: (2, 5)}


def ordered(full):
    phases = range(6) if full else COMPACT_PHASES
    aligned = [(gap, shape, 0) for gap, shape in product(GAPS, range(len(SHAPES)))]
    extra = [(0, shape, form) for form, shape in product(range(1, 4), (0, 7))]
    schedule = list(product(range(2), aligned + extra, phases))
    for v in range(2):
        for mode, (gap, shape, form), requested in (reversed(schedule) if v else schedule):
            yield v, mode, gap, shape, form, requested


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VCP1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, full = h[:8]
    if (magic, version, stride) != (0x56435031, 1, ROW.size) or full not in (0, 1):
        raise ValueError("Unknown VCP1 packet layout")
    schedule = list(ordered(full))
    if expected != len(schedule) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid VCP1 packet length")

    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, mode, gap, shape, form, requested, cycles, row_flags = w[:8]
        if (visit, mode, gap, shape, form, requested) != schedule[index]:
            raise ValueError(f"Unexpected VCP1 visit at row {index}")
        s = w[15:]
        stamp, edge = s[5:11], s[13:15]
        rows.append(dict(visit=visit, mode=mode, gap=gap, shape=shape, form=form, requested=requested,
                         cycles=cycles, flags=row_flags, ri=w[8:10], store_errors=w[10], stored=w[11:15],
                         close_pc=s[0], pre_burst=s[4], stamp=stamp, values=s[11:13], edge=edge,
                         beam=s[15:17], tags=s[17:19], actual_phase=phase(stamp),
                         age=(relative(stamp[2], edge[1]), relative(stamp[2], edge[0])),
                         count=relative(stamp[3], stamp[2]), prefix=relative(stamp[2], s[4]),
                         total=relative(stamp[3], s[4])))
    keys = ("code", "body", "sink", "origin", "width", "control", "horizontal", "vertical")
    return dict(zip(keys, h[8:16])) | dict(rows=rows, complete=complete, expected=expected, flags=flags,
                elapsed_count=elapsed, full=full, video=(h[16:30], h[30:44]))


def intersection(samples):
    lo = max(r["age"][0] for r in samples)
    hi = min(r["age"][1] for r in samples)
    return (lo, hi) if lo <= hi else None


def compare(rows):
    by_opening = defaultdict(lambda: defaultdict(list))
    axis = ("visit", "mode", "gap", "actual_phase")
    for r in rows:
        if not r["flags"] and r["actual_phase"] is not None:
            by_opening[tuple(r[k] for k in axis)][r["form"], r["shape"]].append(r)
    interactions, differences = [], []
    for key, arms in by_opening.items():
        for both, (first, second) in PAIR_SINGLES.items():
            for empty, a, b, pair in product(arms[0, 0], arms[0, first], arms[0, second], arms[0, both]):
                aperture = intersection((empty, a, b, pair))
                if aperture is None:
                    continue
                e, x, y, p = (r["cycles"] for r in (empty, a, b, pair))
                interactions.append(dict(zip(axis, key)) | dict(
                    shape=both, opening=aperture, phases=[r["requested"] for r in (empty, a, b, pair)],
                    base=e, first=x-e, second=y-e, pair=p-e, interaction=p-x-y+e))
        for kind, before, after in (("cold minus warm", 1, 2), ("store burst minus sham", 0, 3)):
            for shape in (0, 7):
                for x, y in product(arms[before, shape], arms[after, shape]):
                    aperture = intersection((x, y))
                    if aperture is not None:
                        differences.append(dict(zip(axis, key)) | dict(
                            shape=shape, contrast=kind, opening=aperture, cycles=y["cycles"]-x["cycles"],
                            prefix=y["prefix"]-x["prefix"], total=y["total"]-x["total"]))
    return dict(interactions=interactions, differences=differences)


def summarize(path, data, compared):
    print(f"{path}: {data['complete']}/{data['expected']} visits, flags {data['flags']:#x}, "
          f"{data['elapsed_count'] / 46875:.3f} ms")
    index = defaultdict(list)
    for row in data["rows"]:
        index[tuple(row[k] for k in ("mode", "gap", "shape", "form"))].append(row)
    for w, g, s, f in sorted(index):
        samples = index[w, g, s, f]
        flags = "flags " + ",".join(hex(x) for x in sorted({r["flags"] for r in samples}))
        print(f"  VI {w}, gap {g}, {FORMS[f]:12} {SHAPES[s]:16} "
              f"{span([r['cycles'] for r in samples]):>7} clocks, "
              f"{span([r['count'] for r in samples]):>6} Count, {flags}")
    for kind in ("interactions", "differences"):
        print(f"{len(compared[kind])} phase- and aperture-matched {kind}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packet:
        data = decode(path.read_bytes())
        compared = compare(data["rows"])
        if args.json:
            print(json.dumps(dict(path=str(path), **data, **compared)))
        else:
            summarize(path, data, compared)


if __name__ == "__main__":
    main()
