#!/usr/bin/env python3
"""Decode IPD1 and compare the four phase-matched cache treatments."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

ID, MAGIC = 2445, 0x49504431
HEADER = struct.Struct(">34I")
ROW = struct.Struct(">88I")
HEADER_FIELDS = "magic version stride count done flags elapsed code body close a b resident_b walk0 walk1 spill hit prime origin h_after".split()
ROW_FIELDS = "pass_index cut gap delay phase mode flags clocks ri_pre ri_post beam_after".split()
MODES = ("resident", "walk", "dirty", "combined")


def udelta(a, b):
    return (a - b) & 0xffffffff


def exact_clocks(stamp):
    a, b, elapsed, c, d = (udelta(y, x) for x, y in zip(stamp, stamp[1:]))
    if a not in (1, 2) or b not in (2, 3) or a + b != 4 or c not in (1, 2) or d not in (1, 2) or c + d != 3:
        return None
    return 2 * elapsed + c - a


def decode_row(w):
    r = dict(zip(ROW_FIELDS, w[:11], strict=True))
    t = w[17:]
    r.update(final=w[11:17], b=t[0], cold=t[1], iterations=t[2], origin=t[4],
             edge=t[5:7], beam=t[7:9], seed=t[9:11], pre_tags=t[11:15], post_tags=t[15:19],
             walker_pre=(t[19:27], t[27:35]), walker_post=(t[35:43], t[43:51]), stamps=t[51:57],
             values=t[57:64], errors=t[64], ordered=t[65], backing=t[66:68], saved_tag=t[68:70], primer=t[70])
    r["opening"] = [udelta(r["stamps"][2], edge) for edge in reversed(r["edge"])]
    r["load_spacing"] = [r["gap"] + 4, 24 + r["delay"], 5, 28 - r["gap"] - r["delay"]]
    return r


def decode(raw):
    box = None
    if raw.startswith(b"ASMB"):
        box, raw = decode_mailbox(raw)
        if (box["id"], box["parameter"], box["status"], box["raw_magic"]) != (ID, 0, 0, "IPD1"):
            raise ValueError("expected the #2445 IPD1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated IPD1 header")
    words = HEADER.unpack_from(raw)
    p = dict(zip(HEADER_FIELDS, words[:20], strict=True))
    if (p["magic"], p["version"], p["stride"], p["count"]) != (MAGIC, 1, ROW.size, 256):
        raise ValueError("incorrect IPD1 identity")
    if p["done"] > p["count"] or len(raw) != HEADER.size + p["done"] * ROW.size:
        raise ValueError("incorrect IPD1 packet length")
    p.update(mailbox=box, video=words[20:], rows=[])
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = decode_row(w)
        visit, cell = divmod(i, 128)
        cell = 127 - cell if visit else cell
        expected = visit, (cell // 8) % 2, 1 + 2 * (cell // 64), (cell // 16) % 4, (cell // 4) % 2, cell % 4
        if tuple(r[key] for key in ROW_FIELDS[:6]) != expected:
            raise ValueError(f"incorrect IPD1 schedule at row {i}")
        r["sequence"] = i
        p["rows"].append(r)
    return p


def check(p):
    if p["flags"] or p["done"] != p["count"]:
        failures = [(r["sequence"], r["flags"]) for r in p["rows"] if r["flags"]]
        raise ValueError(f"IPD1 flags {p['flags']:#x}, {p['done']} visits, failed {failures[:20]}")
    for r in p["rows"]:
        count = r["stamps"]
        phase = 2 * (udelta(count[2], r["origin"]) % 3) + udelta(count[1], count[0]) - 1
        if r["flags"] or exact_clocks(count) != r["clocks"] or phase != r["phase"]:
            raise ValueError(f"incorrect IPD1 clocks at row {r['sequence']}")


def shared(rows):
    lo = max(r["opening"][0] for r in rows)
    hi = min(r["opening"][1] for r in rows)
    return [lo, hi] if lo <= hi else None


def compare(p):
    groups = defaultdict(dict)
    for r in p["rows"]:
        if not r["flags"]:
            groups[r["pass_index"], r["cut"], r["gap"], r["delay"], r["phase"]][r["mode"]] = r
    for (visit, cut, gap, delay, phase), group in groups.items():
        if len(group) != 4:
            continue
        arms = [group[i] for i in range(4)]
        idle, walk, dirty, both = [r["clocks"] for r in arms]
        yield dict(kind="quartet", pass_index=visit, iterations=arms[0]["iterations"], gap=gap, delay=delay, phase=phase,
                   clocks=dict(zip(MODES, (idle, walk, dirty, both), strict=True)),
                   sequences=[r["sequence"] for r in arms], opening=shared(arms),
                   ri=[[r["ri_pre"], r["ri_post"]] for r in arms],
                   walk_cost=walk - idle, dirty_cost=dirty - idle, combined_cost=both - idle,
                   interaction=both - walk - dirty + idle)
        wider = groups.get((visit, cut, 3, delay, phase)) if gap == 1 else None
        if wider and len(wider) == 4:
            for mode, row in group.items():
                other = wider[mode]
                yield dict(kind="gap_3_minus_1", pass_index=visit, iterations=row["iterations"], delay=delay,
                           phase=phase, mode=MODES[mode], clocks=other["clocks"] - row["clocks"],
                           sequences=[other["sequence"], row["sequence"]], opening=shared([row, other]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    result = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check:
            check(p)
        p["comparisons"] = list(compare(p))
        if not args.rows:
            del p["rows"]
        result[str(path)] = p
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
