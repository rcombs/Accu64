#!/usr/bin/env python3
"""Decode RVS1 beam, BANK and dependent return observations."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
else:
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER = Struct(">4s23I")
ROW = Struct(">75I")
ARMS = ("sham", "ri", "pair", "ram", "sham-ram", "ri-ram")
SLOTS = (("sham", "sham"), ("ri", "sham"), ("ri", "ri"), ("ram", "sham"),
         ("sham", "ram"), ("ri", "ram"))
MODES = ("empty", "passing")
BANK = 0x10000


def delta(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
    if len(blob) < HEADER.size:
        raise ValueError("truncated RVS1 header")
    (magic, version, stride, profile, count, expected, errors, elapsed, origin,
     initial, final, code, first, second, old_mask, mask, control, h, v, leap,
     h_start, sink, empty, passing) = HEADER.unpack_from(blob)
    if (magic != b"RVS1" or version != 1 or stride != ROW.size or profile > 9
            or count > expected or len(blob) != HEADER.size + count * stride
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4170, profile, 0)):
        raise ValueError("invalid RVS1 header or length")
    rows = []
    for row in ROW.iter_unpack(blob[HEADER.size:]):
        mode, arm, flags = row[68:71]
        target = row[61]
        shots = []
        for i, kind in enumerate(SLOTS[arm]):
            begin = 47 + 7 * i
            stamps = row[begin:begin + 6]
            issue = 2 * delta(stamps[2], target) + delta(stamps[1], stamps[0])
            shots.append(dict(kind=kind, issue=issue, duration=row[71 + i],
                              value=row[begin + 6], phase=row[73 + i], stamps=stamps))
        rows.append(dict(mode=MODES[mode], arm=ARMS[arm], flags=flags, cut=delta(row[63], 0),
                         old_bank=bool(row[39] & BANK), omitted=row[39] == row[45],
                         compare=row[3:5], line=row[62], before=row[0:3], after=row[5:8],
                         bank_train=[row[i:i + 6] for i in (8, 14, 20, 26, 32)],
                         bank_before=row[38:41], bank_after=row[41:44], midpoint=row[44:47],
                         target=target, complete=bool(row[67]), shots=shots))
    geometry = dict(control=control, h_sync=h, v_sync=v, leap=leap, h_start=h_start,
                    sink=sink, windows=(empty, passing))
    return dict(profile=profile, expected=expected, count=count, errors=errors,
                elapsed=elapsed, initial=initial, final=final, origin=origin,
                code=code, pc=(first, second), mask=(old_mask, mask), geometry=geometry, rows=rows)


def stats(rows):
    groups = defaultdict(list)
    for row in rows:
        groups[row["mode"], row["old_bank"], row["arm"]].append(row)
    for (mode, bank, arm), group in sorted(groups.items()):
        complete = [r for r in group if r["complete"]]
        omissions = [r for r in complete if r["omitted"]]
        slowed = [s["issue"] for r in complete for s in r["shots"] if s["kind"] == "ri" and s["duration"] >= 28]
        release = [s["issue"] + s["duration"] for r in complete for s in r["shots"]
                   if s["kind"] == "ram" and 18 <= s["issue"] <= 62 and not r["omitted"]]
        yield dict(mode=mode, old_bank=bank, arm=arm, visits=len(group), omitted=len(omissions),
                   ri_long_issue=(min(slowed), max(slowed)) if slowed else None,
                   ram_release=(min(release), max(release)) if release else None,
                   failures=sum(bool(r["flags"]) for r in group))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true", help="include individual visits")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    result["summary"] = list(stats(result["rows"]))
    if not args.rows:
        del result["rows"]
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
