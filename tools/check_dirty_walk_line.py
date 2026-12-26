#!/usr/bin/env python3
"""Decode DLC1 and report per-mode wait around the measured line edge."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_interleaved_dirty_walk import MODES, decode_row, exact_clocks, udelta
from scope_mailbox import decode as decode_mailbox

ID, MAGIC = 2449, 0x444C4331
HEADER = struct.Struct(">48I")
ROW = struct.Struct(">99I")
CELLS = tuple(range(13))
DEFAULT_CELLS = (0, 5, 12)
GUARDED_AGES = (768, 2652, 2700, 2712, 2724, 2768)
COMPARE_CUT = 4
COMPARE_AGES = (*GUARDED_AGES[:COMPARE_CUT], 2734, 2775)
DEFAULT_GUARDED = (0, 1, len(GUARDED_AGES) - 1)
ORIGIN_SHIFT = 97
FIELDS = "magic version stride count done flags elapsed full code body close a b resident_b walk0 walk1 spill hit prime origin".split()
WINDOWS = ("passing", "empty")


def schedule(profile, version):
    if version >= 3:
        cells = range(len(GUARDED_AGES)) if profile else DEFAULT_GUARDED
        phases = range(6)
    else:
        cells = CELLS if profile else DEFAULT_CELLS
        phases = range(2)
    modes, windows = tuple(range(len(MODES))), tuple(range(2 if profile else 1))
    for visit in range(2 if profile else 1):
        for window, mode, cell, phase in product(windows[::1 if not visit else -1],
                                                 modes[::1 if not visit else -1], cells, phases):
            yield visit, window, mode, cell, phase


def signed_delta(stamp, origin):
    return ((stamp - origin + (1 << 31)) & 0xffffffff) - (1 << 31)


def edge_age(r, stamp):
    if r["target_edge"][0]:
        _, lo, hi = r["target_edge"]
        return [signed_delta(stamp, hi), signed_delta(stamp, lo)]
    lo, hi = r["edge"]
    _, next_lo, next_hi = r["next_edge"]
    return [(signed_delta(stamp, hi) + signed_delta(stamp, next_hi)) // 2 - 1,
            (signed_delta(stamp, lo) + signed_delta(stamp, next_lo) + 1) // 2 + 1]


def common(rows, field="target_opening"):
    if len({r["beam"][1] for r in rows}) != 1:
        return None
    lo = max(r[field][0] for r in rows)
    hi = min(r[field][1] for r in rows)
    return [lo, hi] if lo <= hi else None


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["raw_magic"]) != (ID, "DLC1"):
            raise ValueError("expected the #2449 DLC1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated DLC1 header")
    words = HEADER.unpack_from(raw)
    packet = dict(zip(FIELDS, words[:20], strict=True))
    version, profile = packet["version"], packet["full"]
    profiles = {1: (1,), 2: (0,), 3: (0, 2, 3), 4: (0, 2, 3)}
    if profile not in profiles.get(version, ()) or (mailbox and profile != mailbox["parameter"]):
        raise ValueError("incorrect DLC1 profile")
    visits = list(schedule(profile, version))
    if (packet["magic"], packet["stride"], packet["count"]) != (MAGIC, ROW.size, len(visits)):
        raise ValueError("incorrect DLC1 identity")
    if packet["done"] > packet["count"] or len(raw) != HEADER.size + packet["done"] * ROW.size:
        raise ValueError("incorrect DLC1 packet length")
    packet.update(mailbox=mailbox, profile=profile, video=(words[20:34], words[34:48]), rows=[])
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = decode_row(w[2:90])
        window, cell = w[:2]
        if (r["pass_index"], window, r["mode"], cell, r["phase"]) != visits[i]:
            raise ValueError(f"incorrect DLC1 schedule at row {i}")
        ages = COMPARE_AGES if version == 4 else GUARDED_AGES
        age = ages[cell] if version >= 3 else 2604 + 12 * (cell - 1) if cell else 768
        if version == 4 and cell == DEFAULT_GUARDED[-1] and window:
            age = 2783
        if version == 2 and not profile and cell == CELLS[-1]:
            age = 2768
        r.update(sequence=i, window=WINDOWS[window], cell=cell, after=w[90:93],
                 target_edge=w[93:96], next_edge=w[96:99],
                 programmed_age=age)
        if not r["flags"]:
            r["target_opening"] = edge_age(r, r["stamps"][2])
            r["target_closing"] = edge_age(r, r["stamps"][3])
        if version >= 3:
            r.update(gate_phase=w[22], guard_origin=packet["origin"], rcp_residue=r["phase"] % 3,
                     count_half=r["phase"] & 1)
        packet["rows"].append(r)
    return packet


def check(packet):
    if packet["flags"] or packet["done"] != packet["count"] or (packet["mailbox"] and packet["mailbox"]["status"]):
        failed = [(r["sequence"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"DLC1 flags {packet['flags']:#x}, {packet['done']} visits, failed {failed[:20]}")
    if packet["mailbox"]:
        kind, value, lower, upper = packet["mailbox"]["result"]
        if kind == 8:
            value, lower, upper = (signed_delta(v, 0) for v in (value, lower, upper))
        if kind not in (1, 8) or not lower <= value <= upper:
            raise ValueError(f"DLC1 console verdict {kind}, expected {lower}…{upper}, got {value}")
    for r in packet["rows"]:
        s = r["stamps"]
        half = udelta(s[1], s[0]) - 1
        phase = 2 * (udelta(s[2], packet["origin"]) % 3) + half
        if packet["version"] >= 3:
            shift = ORIGIN_SHIFT if packet["profile"] == 3 else 0
            if (udelta(r["origin"], packet["origin"]) != shift or
                    2 * (udelta(s[2], r["origin"]) % 3) + half != r["gate_phase"]):
                raise ValueError(f"incorrect DLC1 origin shift at row {r['sequence']}")
            anchor = 192 if packet["profile"] else 80 + 12 * (6 * DEFAULT_GUARDED.index(r["cell"]) + r["phase"])
            if packet["version"] == 4 and r["cell"] >= COMPARE_CUT and udelta(r["edge"][1], r["edge"][0]) > 8:
                raise ValueError(f"wide DLC1 VI compare at row {r['sequence']}")
        else:
            anchor = 192 if packet["full"] else 80 + 12 * (2 * r["cell"] + r["phase"])
        if (r["flags"] or exact_clocks(s) != r["clocks"] or phase != r["phase"] or r["iterations"] != 3
                or r["beam"][1] != anchor or r["next_edge"][0] != anchor + 4):
            raise ValueError(f"incorrect DLC1 sample at row {r['sequence']}")


def contrasts(packet):
    rows = {(r["pass_index"], r["phase"], r["cell"], r["window"], r["mode"]): r
            for r in packet["rows"] if not r["flags"]}
    for visit, phase, cell in sorted({key[:3] for key in rows}):
        windows = {}
        for window in WINDOWS:
            arms = [rows.get((visit, phase, cell, window, i)) for i in range(len(MODES))]
            controls = [rows.get((visit, phase, 0, window, i)) for i in range(len(MODES))]
            if any(r is None for r in arms + controls):
                continue
            extra = [r["clocks"] - c["clocks"] for r, c in zip(arms, controls, strict=True)]
            openings = common(arms)
            control_openings = common(controls)
            result = dict(pass_index=visit, phase=phase, cell=cell, window=window,
                          programmed_age=arms[0]["programmed_age"], opening=openings,
                          control_opening=control_openings,
                          clocks=dict(zip(MODES, [r["clocks"] for r in arms], strict=True)),
                          extra=dict(zip(MODES, extra, strict=True)),
                          interaction=extra[3] - extra[2] - extra[1] + extra[0],
                          sequences=[r["sequence"] for r in arms], controls=[r["sequence"] for r in controls],
                          confirmed_cross=[r["target_opening"][1] < 0 < r["target_closing"][0] for r in arms])
            yield result
            if openings is not None and control_openings is not None:
                windows[window] = (arms, controls, extra)
        if len(windows) == len(WINDOWS):
            passing, passing_control, a = windows["passing"]
            empty, empty_control, b = windows["empty"]
            yield dict(pass_index=visit, phase=phase, cell=cell, window="passing_minus_empty",
                       opening=common(passing + empty), control_opening=common(passing_control + empty_control),
                       extra=dict(zip(MODES, [x - y for x, y in zip(a, b, strict=True)], strict=True)),
                       sequences=[r["sequence"] for r in passing + empty],
                       controls=[r["sequence"] for r in passing_control + empty_control])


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
        p["contrasts"] = list(contrasts(p))
        if not args.rows:
            del p["rows"]
        result[str(path)] = p
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
