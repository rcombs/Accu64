#!/usr/bin/env python3
"""Decode the RI BANK and vertical-total comparison (#2418)."""

import argparse
from itertools import pairwise, product
import json
from pathlib import Path
import struct


REGS = ("control", "v_total", "h_total", "leap", "h_start", "v_start", "intr")
HEADER = struct.Struct(">28I")
ARM = struct.Struct(">25I")
EDGE = struct.Struct(">3I")
EDGES = 17
CASES = tuple(product((1023, 3093), (0, 525)))
BANK = 0x10000
ENABLE = 0x20000


def delta(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def decode(raw):
    expected_size = HEADER.size + 2 * len(CASES) * (ARM.size + EDGES * EDGE.size)
    if len(raw) != expected_size or raw[:4] != b"RVZ1":
        raise ValueError("Invalid RVZ1 packet magic or size")
    (_, version, flags, complete, tv, boot_stamp, boot_vertical, busy_before, busy_after,
     initial_ri, final_ri, no_edge, timeout, pending, *video) = HEADER.unpack_from(raw)
    saved = dict(zip(REGS, video[:7], strict=True))
    restored = dict(zip(REGS, video[7:], strict=True))
    if version not in (1, 2) or pending or complete > 2 * len(CASES):
        raise ValueError("Invalid RVZ1 completion state")
    if not flags and (saved != restored or tv != 1 or boot_stamp != 0x41434254 or
                      busy_before or busy_after or not initial_ri & ENABLE or
                      (initial_ri ^ final_ri) & ~BANK):
        raise ValueError("Passing RVZ1 packet has inconsistent device or boot state")

    arms = []
    for index, (h, v) in enumerate(CASES + CASES[::-1]):
        offset = HEADER.size + index * (ARM.size + EDGES * EDGE.size)
        (horizontal, vertical, failed, *words) = ARM.unpack_from(raw, offset)
        before = dict(zip(REGS, words[:7], strict=True))
        after = dict(zip(REGS, words[7:14], strict=True))
        start, elapsed, count, stop, initial, last, low, high = words[14:]
        if count > EDGES or stop > 2:
            raise ValueError("Invalid RVZ1 edge count or stop reason")
        edges = [EDGE.unpack_from(raw, offset + ARM.size + i * EDGE.size) for i in range(count)]
        gaps = [delta(new[:2], old[:2]) for old, new in pairwise(edges)]
        shortest = [min(column) for column in zip(*gaps)] if gaps else None
        if count and shortest is not None and not failed and shortest != [low, high]:
            raise ValueError("RVZ1 shortest gap differs from its raw edge brackets")
        if not flags and ((horizontal, vertical) != (h, v) or count != EDGES or stop or failed or
                          before != after or before != dict(zip(
                              REGS, (0, v, h, h << 16 | h, 0, 0x03ff0000, 1023), strict=True)) or
                          (initial ^ initial_ri) & ~BANK or edges[-1][2] != last or
                          any(lo >= hi or hi > elapsed for lo, hi, _ in edges) or
                          any(((a[2] ^ b[2]) != BANK or a[1] > b[0]) for a, b in pairwise(edges)) or
                          (initial ^ edges[0][2]) != BANK):
            raise ValueError("Passing RVZ1 arm has inconsistent VI echo or BANK trace")
        expected = 986 if h == 1023 else 2979
        arms.append(dict(visit=index // len(CASES) + 1, requested=[h, v], flags=failed,
                         before=before, after=after, start=start, elapsed=elapsed, count=count, stop=stop,
                         initial=initial, last=last, edges=edges, gaps=gaps,
                         shortest=shortest, band=[expected - 16, expected + 16],
                         timing_match=shortest is not None and
                         max(shortest[0], expected - 16) <= min(shortest[1], expected + 16)))

    pairs = []
    for visit in (1, 2):
        for h in (1023, 3093):
            zero, normal = sorted((a for a in arms if a["visit"] == visit and a["requested"][0] == h),
                                  key=lambda a: a["requested"][1])
            pair = delta(zero["shortest"], normal["shortest"]) if zero["shortest"] and normal["shortest"] else None
            pairs.append(dict(visit=visit, horizontal=h, zero_minus_normal=pair))
    return dict(version=version, flags=flags, complete=complete, tv=tv, boot_stamp=boot_stamp,
                boot_vertical=boot_vertical,
                busy_before=busy_before, busy_after=busy_after, saved=saved, restored=restored,
                initial_ri=initial_ri, final_ri=final_ri,
                no_edge=dict(fast=no_edge, normal=version * no_edge), timeout=timeout, arms=arms, pairs=pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(f"Inherited V_TOTAL {data['boot_vertical']}, test entry {data['saved']['v_total']}, "
          f"{data['complete']}/8 visits, functional flags {data['flags']:#x}")
    for a in data["arms"]:
        print(f"Visit {a['visit']} H_TOTAL {a['requested'][0]} V_TOTAL {a['requested'][1]} "
              f"edges {a['count']}/{EDGES}, stop {a['stop']}, shortest Count bracket {a['shortest']}")
    for pair in data["pairs"]:
        print(f"Visit {pair['visit']} H_TOTAL {pair['horizontal']} "
              f"zero-minus-normal shortest Count bracket {pair['zero_minus_normal']}")
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    return bool(args.check and (data["flags"] or data["complete"] != 8 or
                                not all(a["timing_match"] for a in data["arms"])))


if __name__ == "__main__":
    raise SystemExit(main())
