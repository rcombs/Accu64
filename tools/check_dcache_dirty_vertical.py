#!/usr/bin/env python3
"""Decode DSV1 and match vertical, edge, and posted-store timing by opening."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">31I")
ROW = struct.Struct(">62I")
SCOUT_ROW = struct.Struct(">56I")
MASK = (1 << 32) - 1
STORE = """visit passing dense phase flags horizontal ri_before ri_after mi_before mi_after
           evicted_first evicted_last eviction_errors data_errors""".split()
SAMPLE = """lines age anchor witness previous beam edge_lo edge_hi open close sync end_lo end_beam
            end_hi ordered word prime pre_errors pre_first pre_last post_errors post_first post_last""".split()
TAIL = ("prefix sink_alias requested open0 open1 post_close first_close next_close last_open last_close "
        "sink0 sink1 sink2 sink3").split()


def decode(data):
    info = None
    if data.startswith(b"ASMB"):
        info, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated DSV1 header")
    h = HEADER.unpack_from(data)
    magic, version, complete, expected, flags, stride, profile, elapsed = h[:8]
    if (magic, version) != (0x44535631, 1) or stride not in (ROW.size, SCOUT_ROW.size) or complete > expected:
        raise ValueError("Invalid DSV1 header")
    if len(data) != HEADER.size + complete * stride:
        raise ValueError("Invalid DSV1 packet size")
    names = "target victim origin sink code first_pc posted_pc successor_pc".split()
    packet = dict(zip(names, h[8:16])) | dict(complete=complete, expected=expected, flags=flags,
        profile=profile, elapsed=elapsed, vi=h[16:30], scan_hash=h[30], mailbox=info, rows=[])
    row_format = ROW if stride == ROW.size else SCOUT_ROW
    for sequence, a in enumerate(row_format.iter_unpack(data[HEADER.size:])):
        packet["rows"].append(decode_row(sequence, a))
    return packet

def decode_row(sequence, a):
    row = dict(sequence=sequence, kind=a[0], arm=a[1], vertical=a[2],
               sink_before=a[3:7], sink_after=a[7:11])
    row.update(zip(STORE + SAMPLE + TAIL, a[11:]))
    start = row["open"]
    half = (row["open1"] - row["open0"]) & MASK
    row["actual_phase"] = (2 * (start % 3) + half - 1) % 6 if half in (1, 2) else None
    row["aperture"] = [(start - row[k]) & MASK for k in ("edge_hi", "edge_lo")]
    row["issue"] = (row["close"] - start) & MASK
    row["posted"] = (row["post_close"] - row["close"]) & MASK
    row["first"] = (row["first_close"] - row["post_close"]) & MASK
    row["tail"] = (row["next_close"] - row["post_close"]) & MASK
    row["drain"] = (row["sync"] - row["next_close"]) & MASK
    if "last_close" in row:
        row["last"] = (row["last_close"] - row["last_open"]) & MASK
    return row


def intersection(rows):
    if any(r["flags"] or r["actual_phase"] is None for r in rows):
        return None
    if len({(r["beam"], r["actual_phase"]) for r in rows}) != 1:
        return None
    lo = max(r["aperture"][0] for r in rows)
    hi = min(r["aperture"][1] for r in rows)
    return [lo, hi] if lo <= hi else None


def differences(rows):
    long_pairs = defaultdict(dict)
    post_triples = defaultdict(dict)
    hit_pairs = defaultdict(dict)
    results = []
    for r in rows:
        if r["kind"] in (0, 1):
            long_pairs[(r["visit"], r["kind"], r["prefix"], r["age"])][r["passing"]] = r
        elif r["kind"] == 2:
            post_triples[r["visit"], r["passing"]][r["arm"]] = r
        else:
            hit_pairs[r["visit"], r["kind"], r["phase"]][r["arm"]] = r
    for (visit, kind, lines, age), arms in long_pairs.items():
        if set(arms) != {0, 1}:
            continue
        aperture = intersection(arms.values())
        if aperture is not None:
            extra = {"last": arms[1]["last"]-arms[0]["last"]} if kind == 1 and "last" in arms[0] else {}
            results.append(dict(contrast="passing minus empty", visit=visit, kind=kind, lines=lines,
                age=age, aperture=aperture, issue=arms[1]["issue"]-arms[0]["issue"],
                first=arms[1]["first"]-arms[0]["first"],
                lines_crossed=[(arms[i]["end_beam"]-arms[i]["beam"])//2 for i in (0, 1)], **extra))
    for (visit, kind, lines, age), arms in long_pairs.items():
        if kind != 0 or lines != 1024 or (visit, kind, 512, age) not in long_pairs:
            continue
        shorter = long_pairs[visit, kind, 512, age]
        if set(arms) != {0, 1} or set(shorter) != {0, 1}:
            continue
        aperture = intersection([*arms.values(), *shorter.values()])
        if aperture is not None:
            empty, passing = (arms[i]["issue"]-shorter[i]["issue"] for i in (0, 1))
            edges = [(arms[i]["end_beam"]-shorter[i]["end_beam"])//2 for i in (0, 1)]
            results.append(dict(contrast="1024 minus 512", visit=visit, age=age, aperture=aperture,
                empty=empty, passing=passing, interaction=passing-empty, additional_edges=edges))
    for (visit, passing), arms in post_triples.items():
        if set(arms) != {0, 1, 2}:
            continue
        aperture = intersection(arms.values())
        if aperture is not None:
            for arm in (1, 2):
                results.append(dict(contrast="posted minus NOP" if arm == 1 else "cached hits minus NOP",
                    visit=visit, passing=passing, age=arms[0]["age"], aperture=aperture,
                    **{k: arms[arm][k]-arms[0][k] for k in ("issue", "posted", "first", "tail", "drain")}))
    for (visit, kind, gap), arms in hit_pairs.items():
        zero = hit_pairs.get((visit, kind, 0))
        if set(arms) != {0, 1} or not zero or set(zero) != {0, 1}:
            continue
        aperture = intersection([*arms.values(), *zero.values()])
        if aperture is not None:
            same, separate = (arms[i]["issue"]-zero[i]["issue"] for i in (0, 1))
            results.append(dict(contrast="leading NOPs minus zero", visit=visit, kind=kind,
                gap=gap, aperture=aperture, same=same, separate=separate, interaction=same-separate))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    opts = parser.parse_args()
    for path in opts.packet:
        packet = decode(path.read_bytes())
        matched = differences(packet["rows"])
        if opts.json:
            print(json.dumps(dict(path=str(path), **packet, differences=matched)))
        else:
            print(f"{path}: {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}, "
                  f"{packet['elapsed']/46875:.3f} ms")
            print(f"  {len(matched)} phase- and aperture-matched contrasts")
            for r in matched:
                print(r)


if __name__ == "__main__":
    main()
