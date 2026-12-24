"""Decode DSC1 and compare demand and sequential I-cache fills in CPU cycles."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct

from check_icache_victim_prime import phase, relative, span


HEADER = struct.Struct(">59I")
ROW = struct.Struct(">32I")
PHASE_ROW = struct.Struct(">33I")
ENTRIES = (0, 24, 28)
WINDOWS = ("empty", "passing")
DEMANDS = ("hit", "invalid", "conflict")
FOLLOWERS = ("warm", "cold")
COMPACT_PHASES = (0, 2, 5)
VIDEO_NAMES = ("control", "origin", "width", "h_start", "v_start", "h_sync", "v_sync",
               "leap", "x_scale", "y_scale", "busy")


def visit_order(full, version):
    cells = []
    for window, entry, prime in product(range(2), range(3), range(2)):
        if version >= 5:
            phases = range(6 if full else 3)
        else:
            phases = range(6) if full or (version >= 2 and window == prime == 0) else COMPACT_PHASES
        for gap, opening, demand, follower in product(range(2 if version == 3 and full else 1),
                                                       phases, range(3), range(2)):
            cell = (window, entry, prime, opening, demand, follower)
            cells.append((*cell, gap) if version == 3 else cell)
    for visit in range(2):
        for cell in reversed(cells) if visit else cells:
            if version >= 5 and not full and visit:
                cell = (*cell[:3], cell[3] + 3, *cell[4:])
            yield visit, *cell


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DSC1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, flags, elapsed = h[:6]
    runner, offer, close, target, conflict, disjoint, *windows, full = h[6:15]
    layout = PHASE_ROW if version == 3 else ROW
    header_size = HEADER.size + (4 if version >= 3 else 0)
    if (magic, stride) != (0x44534331, layout.size) or version not in (1, 2, 3, 4, 5) or full not in (0, 1):
        raise ValueError("Unknown DSC1 packet layout")
    expected = list(visit_order(full, version))
    if complete > len(expected) or header_size + layout.size * complete != len(raw):
        raise ValueError("Invalid DSC1 packet length")
    origin = struct.unpack_from(">I", raw, HEADER.size)[0] if header_size > HEADER.size else 0
    rows = []
    for index, words in enumerate(layout.iter_unpack(raw[header_size:])):
        visit, window, entry, prime, requested, demand, follower, cycles, row_flags = words[:9]
        cell = (visit, window, entry, prime, requested, demand, follower)
        gap = words[-1] if version == 3 else 0
        if ((*cell, gap) if version == 3 else cell) != expected[index]:
            raise ValueError(f"Unexpected DSC1 visit at row {index}")
        s = words[9:]
        stamp, edge = s[6:12], s[14:16]
        opening = phase(stamp)
        if (version >= 5 or full and version >= 3) and opening is not None:
            opening = 2 * (relative(stamp[2], origin) % 3) + opening % 2
        rows.append(dict(visit=visit, window=window, entry=ENTRIES[entry], prime=prime,
                         phase=requested, demand=demand, follower=follower, cycles=cycles, gap=gap,
                         flags=row_flags, prime_addr=s[0], prime_stamp=s[1:4],
                         prime_return=s[4], prime_data=s[5], stamp=stamp, beam=s[12:14],
                         edge=edge, ri=s[16:18], tags=s[18:20], marker=s[20],
                         follower_tags=s[21:23], demand_phase=opening,
                         age=(relative(stamp[2], edge[1]), relative(stamp[2], edge[0])),
                         prime_count=relative(s[4], s[3])))
    return dict(complete=complete, expected=len(expected), flags=flags, elapsed_count=elapsed,
                runner=runner, offer=offer, close=close, target=target, conflict=conflict,
                disjoint=disjoint, windows=windows, full=full, version=version, rows=rows, phase_origin=origin,
                video=[dict(zip(VIDEO_NAMES, h[i:i+11])) for i in range(15, 59, 11)])


def matched_quartets(rows):
    """Require a common actual phase and edge-relative opening on all four visits."""
    keys = ("visit", "window", "entry", "prime", "gap", "demand_phase")
    cohorts = defaultdict(lambda: defaultdict(list))
    for r in rows:
        if not r["flags"] and r["demand_phase"] is not None:
            cohorts[tuple(r[k] for k in keys)][r["demand"], r["follower"]].append(r)
    for key, states in cohorts.items():
        for demand in (1, 2):
            for ww, cw, wc, cc in product(states[0, 0], states[demand, 0],
                                           states[0, 1], states[demand, 1]):
                arms = (ww, cw, wc, cc)
                opening = max(r["age"][0] for r in arms), min(r["age"][1] for r in arms)
                if opening[0] > opening[1]:
                    continue
                baseline, first, second, both = (r["cycles"] for r in arms)
                yield dict(zip(keys, key)) | dict(
                    demand=demand, opening=opening, requested=[r["phase"] for r in arms],
                    lines=[r["beam"][0] for r in arms], baseline=baseline,
                    demand_cost=first-baseline, follower_cost=second-baseline,
                    pair_cost=both-baseline, follower_after_demand=both-first,
                    interaction=both-first-second+baseline)


def summary(data, quartets):
    print(f"{data['complete']}/{data['expected']} visits, flags {data['flags']:#x}, "
          f"{data['elapsed_count']} Count")
    print("V window   entry  prime    demand I-cache state   warm follower   cold follower")
    indexed = defaultdict(list)
    for r in data["rows"]:
        indexed[tuple(r[k] for k in ("window", "entry", "prime", "demand", "follower"))].append(r)
    for w, e, p, d in product(range(2), ENTRIES, range(2), range(3)):
        states = [indexed[w, e, p, d, f] for f in range(2)]
        if any(states):
            costs = [span([r["cycles"] for r in arm]) if arm else "-" for arm in states]
            print(f"{WINDOWS[w]:9} {e:>5}  {p:>5}    {DEMANDS[d]:20} {costs[0]:>13}   {costs[1]:>13}")
    print(f"{len(quartets)} same-phase intersecting quartets")
    for w, e, p in product(range(2), ENTRIES, range(2)):
        group = [q for q in quartets if (q["window"], q["entry"], q["prime"]) == (w, e, p)]
        if group:
            bands = [span([q[k] for q in group]) for k in
                     ("demand_cost", "follower_cost", "pair_cost", "follower_after_demand", "interaction")]
            print(f"{WINDOWS[w]:9} {e:>5}  {p:>5}    "
                  f"demand {bands[0]}, follower {bands[1]}, pair {bands[2]}, "
                  f"follower after demand {bands[3]}, interaction {bands[4]} ({len(group)})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packet:
        data = decode(path.read_bytes())
        quartets = list(matched_quartets(data["rows"]))
        if args.json:
            print(json.dumps(dict(path=str(path), **data, quartets=quartets)))
        else:
            print(path)
            summary(data, quartets)


if __name__ == "__main__":
    main()
