#!/usr/bin/env python3
"""Decode DHR1 dirty refill, resident spill and alternating replacement timings."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_timing_state import phase_cycles
from scope_mailbox import decode as mailbox

ID = 2413
HEADER = Struct(">4s31I")
ROW = Struct(">52I")
STATES = ("warm", "clean", "dirty")
OPS = ("alu", "lw", "first", "sw", "sw_dep", "sw_lw", "sw_dep_lw", "train_alu", "train_lw")
CASES = ([(op, gap, state) for op in range(2) for gap in range(5) for state in range(3)]
         + [(2, 0, state) for state in range(3)]
         + [(op, gap, state) for gap in (1, 3) for op in range(3, 7) for state in range(2)]
         + [(op, 0, state) for op in (7, 8) for state in (1, 2)])
TRAIN_FIRST, PHASES, INCOMING = 49, 6, 2
TRAIN_WIDTH = PHASES * INCOMING
SHORT_ROWS = 2 * TRAIN_FIRST
VISIT_ROWS = SHORT_ROWS + 4 * TRAIN_WIDTH
HEADER_KEYS = "version stride count complete flags elapsed code body close demand victim hit primer scan sp before after".split()


def elapsed(after, before):
    return (after - before) & 0xffffffff


def decode(data):
    info = None
    if data.startswith(b"ASMB"):
        info, data = mailbox(data)
        if (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (ID, 0, 0, "DHR1"):
            raise ValueError("Expected the #2413 cold mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DHR1 header")
    magic, *words = HEADER.unpack_from(data)
    p = dict(zip(HEADER_KEYS, words[:17], strict=True))
    complete_phase = p["version"] == 4
    visit_rows = VISIT_ROWS if complete_phase else 2 * len(CASES)
    if (magic, p["stride"], p["count"]) != (b"DHR1", ROW.size, 2 * visit_rows) or p["version"] not in (1, 2, 3, 4):
        raise ValueError("Unsupported DHR1 layout")
    header_size = HEADER.size + 4 * ((p["version"] >= 2) + complete_phase)
    if p["complete"] > p["count"] or len(data) != header_size + p["complete"] * ROW.size:
        raise ValueError("Invalid DHR1 packet size")
    p.update(magic="DHR1", sha256=sha256(data).hexdigest(), video=words[17:], mailbox=info, rows=[])
    if p["version"] >= 2:
        p["phase_origin"] = int.from_bytes(data[HEADER.size:HEADER.size+4], "big")
    if complete_phase:
        p["rcp_origin"] = int.from_bytes(data[HEADER.size+4:header_size], "big")
    for i, w in enumerate(ROW.iter_unpack(data[header_size:])):
        visit, cell, line, phase, state, op, gap, flags, clocks, first = w[:10]
        order, index = divmod(i, visit_rows)
        ordinal = visit_rows - 1 - index if order else index
        phased_train = complete_phase and ordinal >= SHORT_ROWS
        if phased_train:
            train, offset = divmod(ordinal - SHORT_ROWS, TRAIN_WIDTH)
            expected_cell, (expected_line, expected_phase) = TRAIN_FIRST + train, divmod(offset, PHASES)
        else:
            expected_cell, expected_phase = divmod(ordinal, 2)
            expected_line = 0 if p["version"] >= 3 else 60 + 4 * (index % 76)
        observed = (visit, cell, line, phase, op, gap, state)
        if observed != (order, expected_cell, expected_line, expected_phase, *CASES[expected_cell]):
            raise ValueError(f"Unexpected DHR1 visit {i}")
        stamp, first_stamp, edge = w[16:22], w[22:25], w[26:28]
        p["rows"].append(dict(i=i, visit=visit, cell=cell, line=line, phase=phase, op=OPS[op], gap=gap,
                              state=STATES[state], flags=flags, clocks=clocks, first=first, ri=w[10:12],
                              backing=w[12:16], stamp=stamp, first_stamp=first_stamp, ordered=w[25], edge=edge,
                              beam=w[28:31], prime=w[31:34], values=w[34:38], d_pre=w[38:40],
                              d_post=w[40:42], i_pre=w[42:47], i_post=w[47:52],
                              opening=[elapsed(stamp[2], e) for e in reversed(edge)],
                              drain_count=elapsed(w[25], stamp[5])))
        if p["version"] >= 3:
            p["rows"][-1]["refresh_samples"] = p["rows"][-1].pop("beam")
        if phased_train:
            p["rows"][-1]["incoming_phase"] = line
    return p


def check(p):
    flagged = [(r["i"], r["flags"]) for r in p["rows"] if r["flags"]]
    if p["flags"] or p["count"] != p["complete"] or flagged:
        raise ValueError(f"Invalid DHR1 run {p['complete']}/{p['count']}, flags {p['flags']:#x}, rows {flagged[:12]}")
    v = p["video"]
    video = (0, 320, 0, 0x03ff0000) if p["version"] >= 3 else (0x13016, 320, 0, 0x002501ff)
    if (v[0], v[2], v[9], v[10]) != video or p["before"] or p["after"]:
        raise ValueError("Invalid closed-H_START setup or unsettled device")
    geometry = tuple(p[k] for k in ("code", "body", "close", "demand", "victim", "hit", "primer"))
    if geometry != (0x801a6000, 0x801a6300, 0x801a6338, 0x801bc200, 0x801be200, 0x801bc210, 0x801bc700):
        raise ValueError("Invalid DHR1 timing or cache placement")
    if not 0x80198000 <= p["sp"] < 0x801a0000 or p["sp"] % 16:
        raise ValueError("DHR1 ran outside the guarded test stack")
    for r in p["rows"]:
        s = r["stamp"]
        wrap = 2 * (s[2] < p.get("phase_origin", 0))
        half = elapsed(s[1], s[0]) - 1
        if "incoming_phase" in r:
            origin = p["rcp_origin"]
            actual = 2 * (elapsed(s[2], origin) % 3) + half
            pre = r["first_stamp"]
            pre_half = elapsed(pre[1], pre[0]) - 1
            if not (pre_half in (0, 1) and elapsed(pre[2], pre[0]) == 4
                    and 2 * (elapsed(pre[2], origin) % 3) + pre_half == r["incoming_phase"]
                    and elapsed(r["edge"][0], pre[2]) <= 117188 + 128):
                raise ValueError(f"Inconsistent preconditioning phase at row {r['i']}")
        else:
            actual = (2 * (s[2] % 3) + half + wrap) % 6
        if (phase_cycles(s) != r["clocks"] or actual != r["phase"]
                or (r["op"] == "first" and phase_cycles((*s[:3], *r["first_stamp"])) != r["first"])):
            raise ValueError(f"Inconsistent Count half or timing at row {r['i']}")
        if p["version"] >= 3:
            before, edge, after = r["refresh_samples"]
            if (before ^ edge != 0x10000 or edge & 0x30000 != 0x30000 or (edge ^ after) & ~0x10000
                    or elapsed(r["edge"][1], r["edge"][0]) > 128 or not 512 <= r["opening"][0] <= 582):
                raise ValueError(f"Invalid refresh aperture at row {r['i']}")


def comparisons(rows):
    index = {(r["visit"], r["phase"], r.get("incoming_phase"), r["op"], r["gap"], r["state"]): r
             for r in rows if not r["flags"]}

    def pair(name, keys, signs, field="clocks", incoming=None, phase=None):
        visit, label = vp
        if phase is not None:
            label = phase
        group = [index.get((visit, label, incoming, *key)) for key in keys]
        if None in group:
            return
        lo, hi = max(r["opening"][0] for r in group), min(r["opening"][1] for r in group)
        result = dict(name=name, visit=visit, phase=label, clocks=sum(k * r[field] for k, r in zip(signs, group, strict=True)),
                    opening=[lo, hi] if lo <= hi else None, same_ri=len({r["ri"] for r in group}) == 1,
                    rows=[r["i"] for r in group])
        if incoming is not None:
            result.update(incoming_phase=incoming, same_refresh_samples=len({r["refresh_samples"] for r in group}) == 1)
        return result

    for vp in ((v, p) for v in range(2) for p in range(2)):
        for gap in range(5):
            for op in ("alu", "lw"):
                yield pair(f"dirty_minus_clean_{op}_{gap}", [(op, gap, "dirty"), (op, gap, "clean")], [1, -1])
            for state in ("clean", "dirty"):
                yield pair(f"{state}_recovery_{gap}",
                           [("lw", gap, state), ("alu", gap, state), ("lw", gap, "warm"), ("alu", gap, "warm")],
                           [1, -1, -1, 1])
            yield pair(f"dirty_minus_clean_recovery_{gap}",
                       [("lw", gap, "dirty"), ("alu", gap, "dirty"), ("lw", gap, "clean"), ("alu", gap, "clean")],
                       [1, -1, -1, 1])
        yield pair("dirty_minus_clean_first", [("first", 0, "dirty"), ("first", 0, "clean")], [1, -1], "first")
        for gap in (1, 3):
            for state in ("warm", "clean"):
                for dep in ("sw", "sw_dep"):
                    yield pair(f"{state}_{dep}_reload_{gap}", [(dep + "_lw", gap, state), (dep, gap, state)], [1, -1])
                for suffix in ("", "_lw"):
                    yield pair(f"{state}_dependent{suffix}_{gap}",
                               [("sw_dep" + suffix, gap, state), ("sw" + suffix, gap, state)], [1, -1])
    complete_phase = any("incoming_phase" in row for row in rows)
    for visit in range(2):
        vp = (visit, 0)
        for incoming in (range(INCOMING) if complete_phase else (None,)):
            for phase in range(PHASES if complete_phase else 2):
                for op in ("train_alu", "train_lw"):
                    yield pair(op + "_dirty_minus_clean", [(op, 0, "dirty"), (op, 0, "clean")], [1, -1],
                               incoming=incoming, phase=phase)
                yield pair("dirty_minus_clean_train_recovery",
                           [("train_lw", 0, "dirty"), ("train_alu", 0, "dirty"),
                            ("train_lw", 0, "clean"), ("train_alu", 0, "clean")], [1, -1, -1, 1],
                           incoming=incoming, phase=phase)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        if args.check:
            check(p)
        p["comparisons"] = [c for c in comparisons(p["rows"]) if c is not None]
        groups = defaultdict(Counter)
        for r in p["rows"]:
            if not r["flags"]:
                groups[f"{r['op']}/{r['gap']}/{r['state']}"][r["first"] if r["op"] == "first" else r["clocks"]] += 1
        p["timing"] = groups
        print(json.dumps(p, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
