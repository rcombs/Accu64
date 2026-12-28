#!/usr/bin/env python3
"""Decode VFC1 cache conflicts and VFS1 successor spacing on #4006."""

import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

ID = 4006
HEADER = Struct(">4s14I")
ROW = Struct(">49I")
REUSE_PCS = Struct(">2I")
REUSE_ROW = Struct(">58I")
HEADER_ROW = Struct(">59I")
ARMS = ("clean separate", "dirty separate", "clean conflict", "dirty conflict")
STAGES = ("complete", "through log", "through demand")
CUTS = ("log", "demand", "relog", "sync", "current")
GAPS = (0, 1, 2, 3, 4, 6, 8, 10, 12, 15, 18)
SUCCESSORS = ("same store", "cold store", "resident store", "cold load")
HEADER_GAPS = (0, 1, 2, 4, 8, 10, 12, 14, 16)
DEMAND_GAPS = (0, 1, 2, 3, 4, 6, 8)
DEMANDS = ("alias", "cold", "resident")
HEADER_PLAN = ([(0, g, 0) for g in HEADER_GAPS] + [(0, 0, g) for g in DEMAND_GAPS[1:]]
               + [(1, 0, g) for g in DEMAND_GAPS] + [(2, 0, g) for g in (0, DEMAND_GAPS[-1])])
MASK = 0xffffffff


def decode(blob):
    mailbox = None
    if blob.startswith(b"ASMB"):
        mailbox, blob = decode_mailbox(blob)
    if len(blob) < HEADER.size:
        raise ValueError("truncated VFC1 header")
    (magic, version, stride, selector, count, flags, elapsed, origin,
     code, store, reload, drain, victim, separate, conflict) = HEADER.unpack_from(blob)
    reuse = magic == b"VFS1"
    header_spacing = magic == b"VFH1"
    clean_displaced = selector in (4, 5)
    dirtiness = 1 if clean_displaced else 2
    row_struct = HEADER_ROW if header_spacing else REUSE_ROW if reuse else ROW
    selectors = (6, 7) if header_spacing else (2, 3, 4, 5) if reuse else (0, 1)
    expected = len(HEADER_PLAN) * 24 if header_spacing else len(GAPS) * len(SUCCESSORS) * 6 * dirtiness if reuse else 72
    start = HEADER.size + (REUSE_PCS.size if reuse or header_spacing else 0)
    versions = (1, 2) if magic == b"VFC1" else (1,)
    if (magic not in (b"VFC1", b"VFS1", b"VFH1") or version not in versions or stride != row_struct.size
            or selector not in selectors
            or count > expected or len(blob) != start + count * stride
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, selector, 0)):
        raise ValueError("invalid #4006 header")

    pcs = dict(code=code, store=store, reload=reload, drain=drain)
    if reuse:
        pcs["branch"], pcs["successor"] = REUSE_PCS.unpack_from(blob, HEADER.size)
    if header_spacing:
        pcs["frame_store"], pcs["second_store"] = REUSE_PCS.unpack_from(blob, HEADER.size)
    rows = []
    for index, w in enumerate(row_struct.iter_unpack(blob[start:])):
        arm, stage, phase, row_flags = w[:4]
        visit = expected - 1 - index if selector & 1 else index
        initial_dirty = arm & 1
        if header_spacing:
            dirty, header_gap, demand_gap, kind, demand_phase = w[54:59]
            if (kind, header_gap, demand_gap) != HEADER_PLAN[visit // 24] or dirty != visit // 6 % 4:
                raise ValueError(f"invalid VFH1 spacing visit {index}")
            initial_dirty = dirty == 3
            plan = (2 + initial_dirty, 2, visit % 6)
        elif reuse:
            cell = visit // 6
            span = dirtiness * len(SUCCESSORS)
            gap, kind, successor_phase, final_word = w[54:58]
            if (gap, kind) != (GAPS[cell // span], cell % len(SUCCESSORS)):
                raise ValueError(f"invalid VFS1 spacing visit {index}")
            plan = (2 + cell // len(SUCCESSORS) % dirtiness, 0, visit % 6)
        else:
            if version == 2 and visit in (0, 24):
                visit = 24 if visit == 0 else 0
            plan = (visit // 6 % 4, visit // 24, visit % 6)
        backing, output, live = w[47:49], w[13:18], w[18:]
        if (arm, stage, phase) != plan or live[:6] != ((conflict if arm & 2 else separate),
                                                       origin, phase, stage, initial_dirty, 0x491eac16):
            raise ValueError(f"invalid VFC1 visit {index}")
        opening = live[14:17]
        pairs = list(zip(live[17:27:2], live[18:27:2], strict=True))
        half = ((opening[1] - opening[0]) & MASK) - 1
        actual = (2 * (((opening[2] - origin) & MASK) % 3) + half) % 6
        valid = half in (0, 1) and ((opening[2] - opening[0]) & MASK) == 4 and actual == phase
        previous, clocks = 0, []
        for x, y in pairs[:stage or 5]:
            last_half = ((y - x) & MASK) - 1
            edge = 2 * ((x - opening[2]) & MASK) + last_half - half
            valid &= last_half in (0, 1) and previous < edge <= 512
            clocks.append(edge - previous)
            previous = edge
        valid &= tuple(clocks) == w[8:8 + len(clocks)]
        # Keep execution order. A cold worker can open later than its
        # reciprocal control even at the same CPU/RCP residue.
        open_age = [(opening[2] - stamp) & MASK for stamp in (w[5], w[4])]
        row = dict(arm=arm, stage=stage, phase=phase, flags=row_flags, actual_phase=actual, valid=valid,
                   sequence=index, opening_from_ri_count=open_age,
                   edge=w[4:6], ri=w[6:8], timings=dict(zip(CUTS[:len(clocks)], clocks, strict=True)),
                   backing=backing, output=output, pre=live[6:10], post=live[10:14],
                   opening=opening, cuts=pairs[:len(clocks)], word=live[27], current=None if stage else live[28])
        if reuse:
            stamp, second = pairs[1]
            issue = (2 * (((stamp - origin) & MASK) % 3) + ((second - stamp) & MASK) - 1 + 7 + gap) % 6
            addr, pre, post, value, backing = w[49:54]
            row.update(gap=gap, successor=SUCCESSORS[kind], successor_phase=successor_phase,
                       successor_clocks=clocks[2] - gap - 1, final_word=final_word,
                       next=dict(addr=addr, pre=pre, post=post, value=value, backing=backing),
                       valid=valid and successor_phase == issue and addr == conflict + (0x40 if kind else 16))
        if header_spacing:
            stamp, second = pairs[0]
            issue = (2 * (((stamp - origin) & MASK) % 3) + ((second - stamp) & MASK) - 1 + 7 + demand_gap) % 6
            addr, pre, post, _, next_backing = w[49:54]
            row.update(dirty=dirty, header_gap=header_gap, demand_gap=demand_gap, demand_kind=DEMANDS[kind],
                       demand_phase=demand_phase, demand_clocks=clocks[1] - demand_gap,
                       second_store_pc=pcs["second_store"] + 4 * header_gap,
                       demand_pc=reload + 4 * (header_gap + demand_gap),
                       next=dict(addr=addr, pre=pre, post=post, backing=next_backing),
                       valid=valid and issue == demand_phase and addr == (victim + 0x60 if kind else 0))
        rows.append(row)
    return dict(magic=magic.decode(), version=version, selector=selector, count=count, expected=expected,
                clean_displaced=clean_displaced,
                flags=flags, origin=origin, elapsed=elapsed, mailbox=mailbox, pcs=pcs,
                addresses=dict(victim=victim, separate=separate, conflict=conflict), rows=rows)


def passed(p):
    return (p["count"] == p["expected"] and p["flags"] == 0 and all(r["valid"] and not r["flags"] for r in p["rows"])
            and (not p["mailbox"] or p["mailbox"]["result"][0] == 8
                 and p["mailbox"]["result"][1] == p["mailbox"]["result"][2] == p["mailbox"]["result"][3]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    print(f"{packet['magic']} /{packet['selector']} {packet['count']}/{packet['expected']} flags={packet['flags']:#x}, "
          f"{packet['elapsed'] / 46875:.3f} ms")
    if packet["magic"] == "VFH1":
        for dirty in range(4):
            rows = [r for r in packet["rows"] if r["dirty"] == dirty and r["demand_kind"] == "alias"]
            print(f"dirty mask {dirty}, header spacing", [
                (gap, sorted({r['timings']['log'] - gap for r in rows if r['header_gap'] == gap and not r['demand_gap']}))
                for gap in HEADER_GAPS])
    elif packet["magic"] == "VFS1":
        for name in SUCCESSORS:
            rows = [r for r in packet["rows"] if r["successor"] == name]
            print(name, [(gap, sorted({r["successor_clocks"] for r in rows if r["gap"] == gap})) for gap in GAPS])
    else:
        for arm, label in enumerate(ARMS):
            complete = sorted((r for r in packet["rows"] if r["arm"] == arm and r["stage"] == 0),
                              key=lambda r: r["phase"])
            print(label, [tuple(r["timings"].values()) for r in complete])
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(args.check and not passed(packet))


if __name__ == "__main__":
    raise SystemExit(main())
