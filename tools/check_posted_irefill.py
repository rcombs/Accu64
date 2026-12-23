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
LAYOUTS = {1: (struct.Struct(">47I"), 2), 2: (struct.Struct(">48I"), 6), 3: (struct.Struct(">49I"), 6)}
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
    layout = LAYOUTS.get(packet["version"])
    if packet["magic"] != 0x50574931 or layout is None:
        raise ValueError("Unexpected PWI1 packet layout")
    row_layout, phases = layout
    arms = 18 * phases
    if (packet["count"], packet["stride"]) != (2 * arms, row_layout.size):
        raise ValueError("Unexpected PWI1 packet layout")
    if packet["complete"] > packet["count"] or len(raw) != HEADER.size + packet["complete"] * row_layout.size:
        raise ValueError("Invalid PWI1 packet size")
    visits = []
    for index, values in enumerate(row_layout.iter_unpack(raw[HEADER.size:])):
        visit, cell = divmod(index, arms)
        if visit:
            cell = arms - 1 - cell
        words, rem = divmod(cell, 6 * phases)
        phase, rem = divmod(rem, 6)
        data, next_line = divmod(rem, 2)
        if values[:5] != (visit, 2 * words, data, next_line, phase):
            raise ValueError(f"Invalid PWI1 visit {index}")
        row = dict(zip("visit words data next phase flags cycles ri_before ri_after".split(), values[:9]))
        row.update(sink=values[9:13], settled_data=values[13], settled_victim=values[14], stamps=values[15:21],
                   slot=values[21], link=values[22], stack=values[23:25], pre_tags=values[25:32],
                   post_tags=values[32:39], saved_tag=values[39:41], edge=values[41:43], anchored=values[43],
                   done=values[44], old_data=values[45], old_victim=values[46])
        start, close = row["stamps"][2:4]
        row["half"] = phase & 1
        if packet["version"] >= 2:
            row["origin"] = values[47]
            half = delta(row["stamps"][1], row["stamps"][0]) - 1
            row["measured_phase"] = 2 * (delta(start, row["origin"]) % 3) + half
            if packet["version"] == 3:
                row["slot_next"] = values[48]
                row["prefix_cycles"] = 2 * delta(row["slot"], start) + delta(row["slot_next"], row["slot"]) - half
                row["suffix_cycles"] = row["cycles"] - row["prefix_cycles"]
        row.update(pre=delta(row["slot"], start), post=delta(close, row["slot"]), count=delta(close, start),
                   age=(delta(start, row["edge"][1]), delta(start, row["edge"][0])))
        visits.append(row)
    packet["rows"] = visits
    return packet


def matched(*rows):
    return (all(row["anchored"] and row["phase"] == rows[0]["phase"] for row in rows)
            and max(row["age"][0] for row in rows) <= min(row["age"][1] for row in rows))


def contrasts(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        groups[row["visit"], row["phase"], row["data"]][row["words"], row["next"]] = row
    results = []
    for (visit, phase, data), arms in groups.items():
        for words in (0, 2, 4):
            keys = ((0, 0), (0, 1), (words, 0), (words, 1))
            if any(key not in arms for key in keys):
                continue
            empty_hot, empty_cold, hot, cold = (arms[key] for key in keys)
            result = dict(visit=visit, phase=phase, half=phase & 1, data=data, words=words,
                          age_overlap=matched(empty_hot, empty_cold, hot, cold))
            metrics = ("pre", "post", "count", "cycles")
            if packet["version"] == 3:
                metrics += ("prefix_cycles", "suffix_cycles")
            for metric in metrics:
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
                    for metric in (m for m, v in arms[0].items() if isinstance(v, dict)):
                        bands = {name: (min(p[metric][name] for p in arms), max(p[metric][name] for p in arms))
                                 for name in arms[0][metric]}
                        print(f"    {metric}: {bands}")


if __name__ == "__main__":
    main()
