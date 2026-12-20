#!/usr/bin/env python3
"""Decode PWI1 and report matched posted-store and cache-refill contrasts."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">20I")
ROW = struct.Struct(">47I")
FIELDS = (
    "magic version count complete flags stride elapsed stores jal landing close stack demand victim sink "
    "control hstart vstart devices_before devices_after"
).split()


def delta(later, earlier):
    return (later - earlier) & 0xFFFFFFFF


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (2466, 0, 0, "PWI1"):
            raise ValueError("Expected the #2466 PWI1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PWI1 header")
    packet = dict(zip(FIELDS, HEADER.unpack_from(raw)))
    if (packet["magic"], packet["version"], packet["count"], packet["stride"]) != (0x50574931, 1, 72, ROW.size):
        raise ValueError("Unexpected PWI1 packet layout")
    if packet["complete"] > packet["count"] or len(raw) != HEADER.size + packet["complete"] * ROW.size:
        raise ValueError("Invalid PWI1 packet size")
    visits = []
    for index, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, cell = divmod(index, 36)
        if visit:
            cell = 35 - cell
        words, rem = divmod(cell, 12)
        half, rem = divmod(rem, 6)
        data, next_line = divmod(rem, 2)
        if values[:5] != (visit, 2 * words, data, next_line, half):
            raise ValueError(f"Invalid PWI1 visit {index}")
        row = dict(zip("visit words data next half flags cycles ri_before ri_after".split(), values[:9]))
        row.update(sink=values[9:13], settled_data=values[13], settled_victim=values[14], stamps=values[15:21],
                   slot=values[21], link=values[22], stack=values[23:25], pre_tags=values[25:32],
                   post_tags=values[32:39], saved_tag=values[39:41], edge=values[41:43], anchored=values[43],
                   done=values[44], old_data=values[45], old_victim=values[46])
        start, close = row["stamps"][2:4]
        row.update(pre=delta(row["slot"], start), post=delta(close, row["slot"]), count=delta(close, start),
                   age=(delta(start, row["edge"][1]), delta(start, row["edge"][0])))
        visits.append(row)
    packet["rows"] = visits
    return packet


def matched(*rows):
    return (all(row["anchored"] and row["half"] == rows[0]["half"] for row in rows)
            and max(row["age"][0] for row in rows) <= min(row["age"][1] for row in rows))


def contrasts(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        groups[row["visit"], row["half"], row["data"]][row["words"], row["next"]] = row
    results = []
    for (visit, half, data), arms in groups.items():
        for words in (0, 2, 4):
            keys = ((0, 0), (0, 1), (words, 0), (words, 1))
            if any(key not in arms for key in keys):
                continue
            empty_hot, empty_cold, hot, cold = (arms[key] for key in keys)
            result = dict(visit=visit, half=half, data=data, words=words,
                          age_overlap=matched(empty_hot, empty_cold, hot, cold))
            for metric in ("pre", "post", "count", "cycles"):
                refill = cold[metric] - hot[metric]
                result[metric] = dict(refill=refill, hot_posted=hot[metric] - empty_hot[metric],
                                      cold_posted=cold[metric] - empty_cold[metric],
                                      interaction=refill - (empty_cold[metric] - empty_hot[metric]))
            results.append(result)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packets:
        packet = decode(path.read_bytes())
        signed = contrasts(packet)
        if args.json:
            print(json.dumps(dict(path=str(path), packet=packet, contrasts=signed)))
            continue
        print(f"{path}: {packet['complete']}/{packet['count']} visits, flags 0x{packet['flags']:x}")
        for data in range(3):
            for words in (0, 2, 4):
                arms = [p for p in signed if p["data"] == data and p["words"] == words]
                if arms:
                    print(f"  data {data}, {words} stores, matched {sum(p['age_overlap'] for p in arms)}/{len(arms)}")
                    for metric in ("pre", "post", "count", "cycles"):
                        bands = {name: (min(p[metric][name] for p in arms), max(p[metric][name] for p in arms))
                                 for name in arms[0][metric]}
                        print(f"    {metric}: {bands}")


if __name__ == "__main__":
    main()
