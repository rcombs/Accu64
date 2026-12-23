#!/usr/bin/env python3
"""Decode MPT1 issue and ordered-return apertures against read-only controls."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADERS = {1: Struct(">85I"), 2: Struct(">91I"), 3: Struct(">91I"), 4: Struct(">91I")}
ROW = Struct(">66I")
TARGETS = ("VI_WIDTH", "SP_STATUS", "RAM", "DMEM", "MI_INTR_MASK", "DPC_STATUS")
MI, VI = 4, 0
CAUSE_SHAM, CAUSE_SET = 6, 7
CAUSE_DELAYS = (0, 4, 10, 20)
LENGTHS = (4, 5, 6, 8, 16)
ROUTES = ((0, 1), (1, 0), (2, 0), (0, 2))
STATE = "mi mask cause sp dp start end current ai_len ai pi si".split()
PLANS = ([(i, i, 0, 0, i) for i in range(6)]
         + [(i, i, n, n, i) for i in range(6) for n in LENGTHS]
         + [(first, second, n, split, read) for first, second in ROUTES
            for n in (8, 16) for split in (4, 5) for read in (first, second)])
MIV_LENGTHS = (4, 5, 8, 16)
MIV_MASKS = (
    (0, 0xF, 0xC, 0x3, 0xA, 0x5),
    (0, 0x1F, 0x18, 0x3, 0xA, 0x5),
    (0, 0xFF, 0xF0, 0xF, 0xAA, 0x55),
    (0, 0xFFFF, 0xFF00, 0xFF, 0xAAAA, 0x5555),
)
MIV_ROUTES = ("MI", "VI", "MI-then-VI", "VI-then-MI", "alternating-MI", "alternating-VI")
MIV_OFFSET = len(PLANS)
MIV_CAUSE_OFFSET = MIV_OFFSET + 2 + len(MIV_LENGTHS) * len(MIV_ROUTES) * 2
MIV_PLANS = ([(i, i, 0, 0, i) for i in (MI, VI)]
             + [(VI if route == 1 else MI, MI if route == 0 else VI, n, bits, read)
                for n, masks in zip(MIV_LENGTHS, MIV_MASKS)
                for route, bits in enumerate(masks) for read in (MI, VI)]
             + [(MI, VI if bits else MI, n, bits, read + 2 * cut)
                for cut in range(len(CAUSE_DELAYS))
                for n, bits in ((1, 0), (8, 0x0F), (8, 0x78), (8, 0x55))
                for read in (CAUSE_SHAM, CAUSE_SET)])
ALL_PLANS = PLANS + MIV_PLANS
MIV_COMPACT_READS = (MIV_OFFSET, MIV_OFFSET + 1, *range(MIV_OFFSET + 26, MIV_OFFSET + 38))
MIV_COMPACT_CAUSES = {3: tuple(range(MIV_CAUSE_OFFSET, MIV_CAUSE_OFFSET + 4)),
                      4: (MIV_CAUSE_OFFSET + 16, MIV_CAUSE_OFFSET + 17,
                          *range(MIV_CAUSE_OFFSET + 26, MIV_CAUSE_OFFSET + 30))}


def schedule(profile, version):
    phases = tuple(range(6)) if profile else (0, 3)
    families = []
    if profile in (0, 1):
        families.append(tuple(range(MIV_OFFSET)))
    if version >= 3 and profile != 1:
        end = len(ALL_PLANS) if version == 4 else MIV_CAUSE_OFFSET + 8
        families.append(tuple(range(MIV_OFFSET, end)) if profile else MIV_COMPACT_READS + MIV_COMPACT_CAUSES[version])
    for cells in families:
        for visit in range(2):
            reverse = bool(visit) != (profile == 3)
            for cell in reversed(cells) if reverse else cells:
                for phase in reversed(phases) if reverse else phases:
                    yield visit, cell, phase, *ALL_PLANS[cell]


def delta(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2468, 0, "MPT1"):
            raise ValueError("Expected the #2468 MPT1 mailbox")
    if len(raw) < 8 or (header := HEADERS.get(int.from_bytes(raw[4:8], "big"))) is None or len(raw) < header.size:
        raise ValueError("Truncated MPT1 header")
    h = header.unpack_from(raw)
    packet = dict(zip("magic version stride expected complete flags elapsed full entry body issue read age".split(), h))
    if (h[0] != 0x4D505431 or h[2] != ROW.size or h[7] not in range(4 if h[1] >= 3 else 2) or
            h[4] > h[3] or len(raw) != header.size + h[4] * ROW.size or
            (mailbox is not None and mailbox["parameter"] != h[7])):
        raise ValueError("Invalid MPT1 packet layout")
    planned = tuple(schedule(h[7], h[1]))
    if h[3] != len(planned):
        raise ValueError("Unexpected MPT1 visit count")
    packet.update(original_dmem=h[13:16], restored_dmem=h[16:19], video_saved=h[19:33],
                  video_live=h[33:47], video_restored=h[47:61], initial=dict(zip(STATE, h[61:73])),
                  restored=dict(zip(STATE, h[73:85])))
    if h[1] >= 2:
        packet.update(ai_setup=h[85:88], ai_restored=h[88:91])
    rows = []
    for i, r in enumerate(ROW.iter_unpack(raw[header.size:])):
        if r[:8] != planned[i]:
            raise ValueError(f"Unexpected MPT1 visit at row {i}")
        row = dict(zip("visit cell phase first second words split drain flags".split(), r[:9]))
        c = r[45:55]
        clock_valid = (delta(c[2], c[0]) == 4 and delta(c[5], c[3]) == delta(c[8], c[6]) == 3
                       and all(delta(c[i + 1], c[i]) in (1, 2) for i in (0, 3, 6)))
        issue_count, read_count = delta(c[3], c[2]), delta(c[6], c[5])
        issue = 2 * issue_count + delta(c[4], c[3]) - delta(c[1], c[0]) if clock_valid else None
        read = 2 * read_count + delta(c[7], c[6]) - delta(c[4], c[3]) if clock_valid else None
        row.update(before=dict(zip(STATE, r[9:21])), after=dict(zip(STATE, r[21:33])), addresses=r[34:37],
                   values=r[37:39], ri=r[39:43], beam=r[43:45], stamps=c, echo=r[55], done=r[56],
                   tags=r[57:60], ram=r[60:63], dmem=r[63:66], clock_valid=clock_valid,
                   issue_count=issue_count, read_count=read_count, issue_cycles=issue, read_cycles=read,
                   through_read=issue + 6 + read if clock_valid else None, sync_count=delta(c[9], c[8]),
                   age=(delta(c[2], r[40]), delta(c[2], r[39])) if r[39] or r[40] else None)
        if row["cell"] >= MIV_OFFSET:
            row["vi_slots"] = row["split"]
            row["sequence"] = "".join("V" if row["split"] & (1 << j) else "M" for j in range(row["words"]))
            if row["drain"] >= CAUSE_SHAM:
                row["ip2"] = bool(row["echo"] & 0x400)
                row["cause_delay"] = CAUSE_DELAYS[(row["drain"] - CAUSE_SHAM) // 2]
        rows.append(row)
    packet["rows"] = rows
    return packet


def matched(*rows):
    return (all(r["age"] is not None and r["phase"] == rows[0]["phase"] and r["ri"][2] == rows[0]["ri"][2]
                for r in rows)
            and max(r["age"][0] for r in rows) <= min(r["age"][1] for r in rows))


def contrasts(packet):
    windows = ("issue_cycles", "read_cycles", "through_read")
    cells = {(r["visit"], r["phase"], r["cell"]): r for r in packet["rows"]}
    groups = defaultdict(list)
    for (visit, phase, cell), r in cells.items():
        if not r["words"]:
            continue
        if cell < MIV_OFFSET:
            control = r["drain"]
        elif r["drain"] >= CAUSE_SHAM:
            if r["drain"] % 2 == 0:
                continue
            control = cell ^ 1
        else:
            control = MIV_OFFSET + (r["drain"] == VI)
        sham = cells.get((visit, phase, control))
        if sham is None:
            continue
        if not r["clock_valid"] or not sham["clock_valid"]:
            continue
        values = dict(visit=visit, phase=phase, matched=matched(r, sham),
                      signed={k: r[k] - sham[k] for k in windows})
        if cell < MIV_OFFSET and r["first"] != r["second"]:
            index = LENGTHS.index(r["words"])
            a = cells.get((visit, phase, 6 + r["first"] * 5 + index))
            b = cells.get((visit, phase, 6 + r["second"] * 5 + index))
            if a and b and a["clock_valid"] and b["clock_valid"]:
                values.update(homogeneous_match=matched(r, a, b), issue_minus_first=r["issue_cycles"] - a["issue_cycles"],
                              issue_minus_second=r["issue_cycles"] - b["issue_cycles"])
        if r["drain"] >= CAUSE_SHAM:
            values.update(ip2=r["ip2"], sham_ip2=sham["ip2"])
        groups[cell].append(values)
    return groups


def order_contrasts(packet):
    cells = {(r["visit"], r["phase"], r["cell"]): r for r in packet["rows"]}
    result = []
    for (visit, phase, cell), row in cells.items():
        if not MIV_OFFSET + 2 <= cell < MIV_CAUSE_OFFSET:
            continue
        route = (cell - MIV_OFFSET - 2) // 2 % len(MIV_ROUTES)
        if route not in (2, 4):
            continue
        other = cells.get((visit, phase, cell + 2))
        if other and row["clock_valid"] and other["clock_valid"]:
            compatible = matched(row, other)
            result.append(dict(visit=visit, phase=phase, matched=compatible,
                               target=TARGETS[row["drain"]], first=row["sequence"], second=other["sequence"],
                               signed=({k: row[k] - other[k] for k in ("issue_cycles", "read_cycles", "through_read")}
                                       if compatible else None)))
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
            print(json.dumps(dict(path=str(path), packet=packet, paired=paired, orders=order_contrasts(packet))))
            continue
        print(f"{path}: {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        invalid = sum(not row["clock_valid"] for row in packet["rows"])
        if invalid:
            print(f"  {invalid} inconsistent Count sequences retained as raw stamps")
        for cell, rows in sorted(paired.items()):
            a, b, words, split, read = ALL_PLANS[cell]
            common = [r for r in rows if r["matched"]]
            metrics = {k: (min(r["signed"][k] for r in common), max(r["signed"][k] for r in common))
                       for k in rows[0]["signed"]} if common else {}
            name = (TARGETS[a], TARGETS[b], words, split) if cell < MIV_OFFSET else (
                "".join("V" if split & (1 << j) else "M" for j in range(words)),)
            observation = (f"Cause.IP2+{CAUSE_DELAYS[(read - CAUSE_SHAM) // 2]}"
                           if read >= CAUSE_SHAM else TARGETS[read])
            print(*name, "observe", observation, "matches", sum(r["matched"] for r in rows), "/", len(rows),
                  metrics, *([f"IP2 set {sum(r['ip2'] for r in rows)}/{len(rows)}"] if read >= CAUSE_SHAM else []))


if __name__ == "__main__":
    main()
