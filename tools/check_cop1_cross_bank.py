#!/usr/bin/env python3
"""Read CLX1 cross-bank load observations and their manual timing residuals."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">36I")
ROW = Struct(">39I")
PATHS = ("lw-lwc1", "lw-lwc1-equal", "lwc1-lw", "lwc1-lw-equal",
         "lw-lw", "lwc1-lwc1", "lw-lwc1-base", "lw-lw-base", "composition")
STATE = ("status", "cause", "mi", "mi_mask", "busy", "ai_status", "vi_control", "vi_current", "ri")
CELLS, VISITS, REPEATS = 43, 2, 512


def difference(close, opening):
    return (close - opening) & 0xffffffff


def timing(stamp):
    a = difference(stamp[1], stamp[0])
    b = difference(stamp[4], stamp[3])
    if a not in (1, 2) or b not in (1, 2) or difference(stamp[2], stamp[0]) != 4 or difference(stamp[5], stamp[3]) != 3:
        raise ValueError(f"invalid half-Count brackets {stamp}")
    duration = difference(stamp[3], stamp[2])
    return duration, 2 * duration + b - a, (a - 1, b - 1)


def metadata(cell):
    if cell < 32:
        return cell // 4, 16 if cell & 2 else 4, REPEATS, 0, cell & 1
    if cell < 40:
        n = cell - 32
        return 2 if n & 4 else 0, 16, 1, n >> 1 & 1, n & 1
    return 8, 16, REPEATS, 0, cell - 38


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] not in (733, 797) or mailbox["parameter"] or mailbox["status"]:
            raise ValueError("expected the cross-bank cold mailbox")
    if len(raw) != HEADER.size + VISITS * CELLS * ROW.size:
        raise ValueError("wrong cross-bank packet size")
    fields = HEADER.unpack_from(raw)
    magic, version, total, flags, stride, visits, cells = fields[:7]
    if (magic, version, stride, visits, cells) != (0x434c5831, 1, ROW.size, VISITS, CELLS):
        raise ValueError("invalid cross-bank header")
    if total != VISITS * CELLS or flags:
        raise ValueError(f"guest completed {total}/{VISITS * CELLS} rows, flags {flags:#x}")
    code, opening, body, close, data, live, vi_h, vi_v, ai_before, ai_after, count = fields[7:18]
    before = dict(zip(STATE, fields[18:27], strict=True))
    after = dict(zip(STATE, fields[27:36], strict=True))
    decoded = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, cell = divmod(i, CELLS)
        path, pitch, repeats, cold, schedule, faults, clocks = row[:7]
        if (path, pitch, repeats, cold, schedule) != metadata(cell) or faults:
            raise ValueError(f"wrong metadata or guest guard at visit {visit}, cell {cell}")
        stamp = row[17:23]
        elapsed, reconstructed, halves = timing(stamp)
        if clocks != reconstructed:
            raise ValueError("guest and host disagree on reconstructed timing")
        expected = None
        if not cold:
            extra = 4 + (schedule != 4) if path == 8 else int(path in (6, 7) and schedule == 0)
            expected = 2 + repeats * (9 + extra)
        decoded.append(dict(visit=visit, cell=cell, path=PATHS[path], pitch=pitch, repeats=repeats,
                            cold=bool(cold), schedule=schedule, stamps=stamp, halves=halves,
                            count=elapsed, cpu_clocks=clocks, predicted_clocks=expected,
                            measured_minus_manual=None if expected is None else clocks - expected,
                            post_sync=row[23], opcodes=row[7:13], backing=row[13:17], gpr=row[24:26],
                            fpr=row[26:29], additions=row[29], fcsr=row[30],
                            tags_before=row[31:35], tags_after=row[35:39]))
    return dict(axes=dict(code=code, open=opening, body=body, close=close, data=data, live=live),
                vi_h=vi_h, vi_v=vi_v, ai=[ai_before, ai_after], elapsed=count,
                before=before, after=after, rows=decoded)


def contrast(high, low):
    return dict(signed_count=high["count"] - low["count"],
                signed_cpu_clocks=high["cpu_clocks"] - low["cpu_clocks"])


def comparisons(report):
    signed = []
    for visit in range(VISITS):
        rows = report["rows"][visit * CELLS:(visit + 1) * CELLS]
        for i in range(0, 40, 2):
            first = rows[i]
            adjacent, spaced = first["opcodes"], rows[i + 1]["opcodes"]
            if adjacent[2:] != (0, 0, 0, 0) or spaced != (adjacent[0], 0, adjacent[1], 0, 0, 0):
                raise ValueError(f"pair spacing changed the memory operations at visit {visit}, cell {i}")
            item = dict(visit=visit, path=first["path"], pitch=first["pitch"],
                        repeats=first["repeats"], cold=first["cold"],
                        adjacent_minus_spaced=contrast(first, rows[i + 1]))
            if first["cold"]:
                costs = [contrast(rows[j], rows[j - 2]) for j in (i, i + 1)]
                item["cold_minus_warm"] = costs
                item["residency_interaction_cpu_clocks"] = costs[0]["signed_cpu_clocks"] - costs[1]["signed_cpu_clocks"]
            signed.append(item)
        for i in range(0, 32, 4):
            for schedule in (0, 1):
                same, split = rows[i + schedule], rows[i + schedule + 2]
                signed.append(dict(visit=visit, path=same["path"], schedule=schedule,
                                   split_minus_same=contrast(split, same)))
        operations = []
        for i in range(40, 43):
            ops = rows[i]["opcodes"]
            slot = rows[i]["schedule"]
            if ops[slot] != 0x24420001:
                raise ValueError(f"wrong ADDIU slot at visit {visit}, cell {i}")
            operations.append(ops[:slot] + ops[slot + 1:])
        if operations[0] != operations[1] or operations[0] != operations[2]:
            raise ValueError(f"composition changed operations at visit {visit}")
        for a, b in ((3, 2), (4, 2), (4, 3)):
            signed.append(dict(visit=visit, path="composition", additions_after=[a, b],
                               **contrast(rows[a + 38], rows[b + 38])))
    return signed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    report["comparisons"] = comparisons(report)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
