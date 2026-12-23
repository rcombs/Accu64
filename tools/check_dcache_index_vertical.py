#!/usr/bin/env python3
"""Decode #33 IVW1 launch, issue and ordered-read measurements."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">36I")
ROW = Struct(">37I")
LOADS = (0, 4, 10)
PHASES = 6
PACKET_FIELDS = ("magic version stride count expected flags elapsed origin reference "
                 "worker issue_pc read_pc prime ordered target scan line cuts").split()
ROW_FIELDS = "visit mode cut phase dirty flags issue suffix".split()


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def difference(later, earlier):
    return ((later - earlier + (1 << 31)) & 0xffffffff) - (1 << 31)


def launch_window(stamps, edge, following):
    low = edge[0] + delta(following[0], edge[0]) // 2 - 1
    high = edge[1] + (delta(following[1], edge[1]) + 1) // 2 + 1
    return [difference(stamps[2] + 1, high), difference(stamps[2] + 1, low)]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (33, 6, 0):
            raise ValueError("not a #33 parameter 6 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated IVW1 header")
    h = HEADER.unpack_from(raw)
    p = dict(zip(PACKET_FIELDS, h[:18], strict=True))
    cells = p["cuts"] * PHASES * len(LOADS)
    if ((p["magic"], p["version"], p["stride"], p["line"], p["cuts"]) != (0x49565731, 1, ROW.size, 192, 18) or
            p["count"] > p["expected"] or p["expected"] != 4 * cells or
            len(raw) != HEADER.size + ROW.size * p["count"]):
        raise ValueError("invalid IVW1 format or size")
    p.update(ages=h[18:], mailbox=mailbox, rows=[])
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        cohort, step = divmod(i, cells)
        visit, order = divmod(cohort, 2)
        mode = visit ^ order
        index = cells - 1 - step if visit else step
        cut, lane = divmod(index, PHASES * len(LOADS))
        phase, arm = divmod(lane, len(LOADS))
        r = dict(zip(ROW_FIELDS, words[:8], strict=True))
        if (r["visit"], r["mode"], r["cut"], r["phase"], r["dirty"]) != (visit, mode, cut, phase, LOADS[arm]):
            raise ValueError(f"invalid reciprocal ordering at row {i}")
        stamps = words[8:17]
        age, fault = words[17:19]
        first, following = words[19:21], words[21:23]
        ri_first, ri_after = words[26:29], words[29:32]
        pre, post, backing, primer, ordered = words[32:37]
        r.update(stamps=stamps, age=age, fault=fault, edge_first=first, edge_following=following,
                 launch_Count=launch_window(stamps, first, following), vi=words[23:26],
                 ri_first=ri_first, ri_after=ri_after, bank=[(ri_first[1] >> 16) & 1, (ri_after[1] >> 16) & 1],
                 pre=pre, post=post, backing=backing, primer=primer, ordered=ordered)
        p["rows"].append(r)
    return p


def contrasts(packet):
    rows = {(r["visit"], r["mode"], r["cut"], r["phase"], r["dirty"]): r for r in packet["rows"] if not r["flags"]}
    result = []
    for (visit, mode, cut, phase, dirty), active in rows.items():
        if not mode or not dirty:
            continue
        for dirty_visit in (visit, visit ^ 1):
            group = [rows.get((dirty_visit if d else visit, m, cut, phase, d))
                     for m in (0, 1) for d in (0, dirty)]
            if any(r is None for r in group):
                continue
            low = max(r["launch_Count"][0] for r in group)
            high = min(r["launch_Count"][1] for r in group)
            banks = [r["bank"] for r in group]
            values = {}
            for field in ("issue", "suffix", "total"):
                timings = [r["issue"] + r["suffix"] if field == "total" else r[field] for r in group]
                clean_blank, dirty_blank, clean_active, dirty_active = timings
                blank = dirty_blank - clean_blank
                passing = dirty_active - clean_active
                values[field] = dict(blank=blank, active=passing, vertical=passing - blank)
            result.append(dict(visit=visit, dirty_visit=dirty_visit, cut=cut, age=active["age"], phase=phase, dirty=dirty,
                               common_launch_Count=[low, high] if low <= high else None,
                               bank=banks, same_bank_pair=all(pair == banks[0] for pair in banks),
                               same_leading_bank=all(pair[0] == banks[0][0] for pair in banks), **values))
    return result


def passing(packet):
    if (packet["count"] != packet["expected"] or packet["flags"] or not packet["reference"] or
            any(r["flags"] for r in packet["rows"])):
        return False
    if packet["mailbox"]:
        kind, v, lo, hi = packet["mailbox"]["result"]
        return kind in (1, 8) and difference(v, lo) >= 0 and difference(v, hi) <= 0
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    pairs = contrasts(packet)
    print(f"IVW1 {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    for dirty in LOADS[1:]:
        relevant = [r for r in pairs if r["dirty"] == dirty and r["common_launch_Count"] is not None]
        print(f"{dirty:2} dirty lines, {len(relevant)} common-launch quartets, "
              f"{sum(r['same_leading_bank'] for r in relevant)} with equal leading RI BANK polarity")
    if args.json:
        args.json.write_text(json.dumps(dict(packet=packet, comparisons=pairs), separators=(",", ":")) + "\n")
    return int(args.check and not passing(packet))


if __name__ == "__main__":
    raise SystemExit(main())
