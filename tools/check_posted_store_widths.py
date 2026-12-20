#!/usr/bin/env python3
"""Decode PSW1 CPU clocks and compare stores at the same opening phase."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">154I")
ROW = Struct(">70I")
WIDTHS = ("SB", "SH", "SW", "SD")
SINKS = ("RDRAM", "DMEM")
METRICS = ("issue", "sync", "read", "total")
PLANS = (
    [(0, 0, 0, 0, 0)]
    + [(0, width, width, count, 0) for count in (1, 3, 4, 5, 6, 7, 16) for width in range(4)]
    + [(0, width, alternate, count, 0) for count in (5, 7, 16) for width, alternate in ((2, 3), (3, 2))]
    + [(1, 0, 0, 0, 0)]
    + [(1, width, width, count, 0) for count in (1, 4, 5, 7, 16) for width in range(4)]
    + [(sink, width, width, count, 1) for sink in range(2)
       for count, width in ((0, 0), (5, 2), (5, 3), (16, 2), (16, 3))]
)


def delta(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def decode(raw):
    full = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2470, 0, "PSW1"):
            raise ValueError("Expected the #2470 PSW1 mailbox")
        full = mailbox["parameter"]
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PSW1 header")
    h = HEADER.unpack_from(raw)
    packet = dict(zip("magic version stride expected complete flags elapsed full code body issue sync read ram dmem age".split(), h))
    if (h[0] != 0x50535731 or h[1] != 1 or h[2] != ROW.size or h[7] not in (0, 1)
            or (full is not None and full != h[7])):
        raise ValueError("Unexpected PSW1 layout")
    phases = tuple(range(6)) if h[7] else (0, 3)
    visits = len(PLANS) * len(phases)
    if h[3] != visits * 2 or h[4] > h[3] or len(raw) != HEADER.size + h[4] * ROW.size:
        raise ValueError("Invalid PSW1 packet size")
    packet.update(video_saved=h[16:30], video_live=h[30:44], video_restored=h[44:58],
                  device_before=h[58:70], device_after=h[70:82], dmem_saved=h[82:118], dmem_restored=h[118:154])
    packet["rows"] = []
    for index, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, cell = divmod(index, visits)
        if visit:
            cell = visits - cell - 1
        arm, p = divmod(cell, len(phases))
        if r[:2] != (visit, arm) or r[5:11] != (*PLANS[arm], phases[p]):
            raise ValueError(f"Unexpected PSW1 visit {index}")
        row = dict(zip("visit arm flags mi_before mi_after sink width first words nop phase address".split(), r))
        c = r[18:30]
        halves = tuple(delta(c[i + 1], c[i]) - 1 for i in (0, 3, 6, 9))
        clock_valid = (all(bit in (0, 1) for bit in halves)
                       and tuple(delta(c[i + 2], c[i]) for i in (0, 3, 6, 9)) == (4, 3, 3, 3))
        windows = [2 * delta(c[i * 3 + 3], c[i * 3 + 2]) + halves[i + 1] - halves[i]
                   for i in range(3)] if clock_valid else [None] * 3
        row.update(ri=r[12:16], beam=r[16:18], stamp=c, value=r[30], tags=r[31:34], settled=r[34:70],
                   age=(delta(c[2], r[13]), delta(c[2], r[12])) if r[12] or r[13] else None,
                   clock_valid=clock_valid)
        row.update(zip(METRICS, (*windows, sum(windows) + 12 if clock_valid else None)))
        packet["rows"].append(row)
    return packet


def matched(*rows):
    return (all(r["age"] is not None and r["phase"] == rows[0]["phase"] and r["ri"][2] == rows[0]["ri"][2] for r in rows)
            and max(r["age"][0] for r in rows) <= min(r["age"][1] for r in rows))


def contrasts(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        groups[row["visit"], row["phase"]][PLANS[row["arm"]]] = row
    result = []
    for (visit, phase), cells in groups.items():
        for plan, arm in cells.items():
            sink, width, first, words, nop = plan
            kinds = {
                "store_minus_empty": (sink, 0, 0, 0, nop),
                "width_minus_sw": (sink, 2, 2, words, nop),
                "mixed_minus_homogeneous": (sink, width, width, words, nop),
                "nop_minus_sync": (sink, width, first, words, 0),
                "dmem_minus_ram": (0, width, first, words, nop),
                "vs_7_slots": (sink, width, first, 7, nop),
            }
            enabled = (bool(words), bool(words) and width != 2 and width == first,
                       first != width, bool(nop), sink == 1, words == 16 and width == first and not nop)
            for (kind, control), keep in zip(kinds.items(), enabled):
                sham = cells.get(control)
                if keep and sham is not None and arm["clock_valid"] and sham["clock_valid"]:
                    result.append(dict(visit=visit, phase=phase, arm=arm["arm"], control=sham["arm"], kind=kind,
                                       matched=matched(arm, sham), signed={k: arm[k] - sham[k] for k in METRICS}))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packets:
        packet = decode(path.read_bytes())
        paired = contrasts(packet)
        if args.json:
            print(json.dumps(dict(path=str(path), packet=packet, paired=paired)))
            continue
        print(f"{path}: {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        for arm, (sink, width, first, words, nop) in enumerate(PLANS):
            rows = [r for r in packet["rows"] if r["arm"] == arm and r["clock_valid"]]
            pairs = [r for r in paired if r["arm"] == arm and r["kind"] == "store_minus_empty"]
            if rows:
                absolute = [(min(r[k] for r in rows), max(r[k] for r in rows)) for k in METRICS]
                excess = [(min(r["signed"][k] for r in pairs), max(r["signed"][k] for r in pairs))
                          for k in METRICS] if pairs else []
                stores = f"{words} {WIDTHS[width]}" if width == first else f"{WIDTHS[first]} then {words - 1} {WIDTHS[width]}"
                print(f"  {arm:2d} {SINKS[sink]} {stores}, {'NOP' if nop else 'SYNC'}",
                      f"absolute {absolute}, excess {excess}, {sum(r['matched'] for r in pairs)}/{len(pairs)} matched")


if __name__ == "__main__":
    main()
