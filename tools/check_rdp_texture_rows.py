#!/usr/bin/env python3
"""Decode the paced RDP texture-source row history scope."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">17I")
ROW = struct.Struct(">63I")
ARMS = 8
TRIALS = 32
GATES = (1536, 8192, 16384, 24576)
EVENTS = ("prefix_from_first", "fetched_from_first", "irq_from_first",
          "fetched_from_suffix_offer", "irq_from_suffix_offer",
          "fetched_from_prefix_cursor", "irq_from_prefix_cursor", "irq_from_fetched")


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def overlap(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if raw[:4] != b"TRH1" or len(raw) != HEADER.size + TRIALS * ROW.size:
        raise ValueError("Invalid TRH1 packet")
    (_, stride, trials, complete, failed, base, color, depth, scan, code,
     prefix_groups, short, long, *sources) = HEADER.unpack_from(raw)
    if (stride != ROW.size or trials != TRIALS or complete > trials or
            (prefix_groups, short, long) != (24, 2, 18) or code != 0x801a4000 or
            sources != [0x1ac3c8, 0x1acbc8, 0x1ad3c8, 0x1adbc8]):
        raise ValueError("Invalid TRH1 layout")

    rows = []
    for i in range(complete):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        visit, rotated, long_suffix, visible, flags = w[:5]
        epoch, edge_lo, beam_before, beam, h_start, v_start, control = w[5:12]
        ordinal = i % ARMS if not visit & 1 else ARMS - 1 - i % ARMS
        if (visit, rotated, long_suffix, visible) != (i // ARMS, ordinal & 1, ordinal >> 1 & 1, ordinal >> 2):
            raise ValueError(f"Unexpected TRH1 visit order at row {i}")
        plan = list(w[14:18])
        offers = [list(w[j:j + 2]) for j in range(18, 26, 2)]
        pre = dict(count=list(w[26:28]), end=w[28], current=w[29], status=w[30], mi=w[31], beam=w[32])
        prefix, fetched, irq = [list(w[j:j + 2]) for j in range(33, 39, 2)]
        terminal = dict(start=w[41], end=w[42], current=w[43], status=w[44], mi=w[45], ack=w[46],
                        first_current=w[39], first_dp_mi=w[40])
        command_hash, canonical_hash, suffix_hash, changes, source_errors = w[47:52]
        color_hash, depth_hash, guards = w[52:55]
        if not flags:
            mode = (0x006c02ec, 0x002501ff, 0x13016) if visible else (0, 0x03ff0000, 0)
            groups = prefix_groups + (long if long_suffix else short)
            expected_ends = [base + 40 + g * 744 for g in (0, prefix_groups // 2, prefix_groups, groups)]
            expected_ends[-1] += 8
            schedule_ok = all(gate <= lo <= hi <= gate + 128
                              for gate, (lo, hi) in zip(GATES, offers, strict=True))
            if (not schedule_ok or (beam_before & 0x3fe, beam & 0x3fe) != (190, 192) or
                    (h_start, v_start, control) != mode or plan != expected_ends or
                    list(w[12:14]) != [base, epoch] or pre["end"] != plan[2] or
                    not base <= pre["current"] <= pre["end"] or pre["mi"] & 0x21 or
                    terminal["start"] != base or terminal["end"] != plan[-1] or
                    terminal["current"] != terminal["first_current"] or terminal["current"] != plan[-1] or
                    not terminal["first_dp_mi"] & 0x20 or not terminal["mi"] & 0x20 or
                    terminal["ack"] & 0x21 or guards or source_errors or changes != 16 * rotated):
                raise ValueError(f"Invalid TRH1 witness at row {i}")
        row = dict(visit=visit, rotated=rotated, long_suffix=long_suffix, visible=visible, flags=flags,
                   beam_edge=[edge_lo, epoch], beam_before=beam_before, beam=beam,
                   h_start=h_start, v_start=v_start, control=control, ends=plan, offers=offers,
                   before_suffix=pre, prefix=prefix, fetched=fetched, irq=irq, terminal=terminal,
                   command_hash=command_hash, canonical_hash=canonical_hash, suffix_hash=suffix_hash,
                   changed_words=changes, source_errors=source_errors, guards=guards,
                   color_hash=color_hash, depth_hash=depth_hash, pixels=list(w[55:59]), depths=list(w[59:63]))
        if not flags:
            edge_width = delta(epoch, edge_lo)
            row["offer_ages"] = [[lo, hi + edge_width] for lo, hi in offers]
            row["cut_age"] = [pre["count"][0], pre["count"][1] + edge_width]
            row["unread_before_suffix"] = pre["end"] - pre["current"]
            row.update(prefix_from_first=difference(prefix, offers[0]),
                       fetched_from_first=difference(fetched, offers[0]), irq_from_first=difference(irq, offers[0]),
                       fetched_from_suffix_offer=difference(fetched, offers[-1]),
                       irq_from_suffix_offer=difference(irq, offers[-1]),
                       fetched_from_prefix_cursor=difference(fetched, prefix),
                       irq_from_prefix_cursor=difference(irq, prefix), irq_from_fetched=difference(irq, fetched))
        rows.append(row)
    return dict(magic="TRH1", sha256=sha256(raw).hexdigest(), trials=trials, complete=complete, failed=failed,
                base=base, color=color, depth=depth, scan=scan, code=code,
                prefix_groups=prefix_groups, suffix_groups=[short, long], sources=sources, rows=rows)


def pairs(capture):
    grouped = {}
    for row in capture["rows"]:
        if not row["flags"]:
            key = tuple(row[k] for k in ("visit", "visible", "long_suffix"))
            grouped.setdefault(key, {})[row["rotated"]] = row
    comparisons = []
    for key, pair in grouped.items():
        if len(pair) != 2:
            continue
        repeat, rotate = pair[0], pair[1]
        hashes = [field for field in ("canonical_hash", "suffix_hash", "color_hash", "depth_hash")
                  if repeat[field] != rotate[field]]
        if hashes or repeat["command_hash"] == rotate["command_hash"]:
            raise ValueError(f"Unpaired TRH1 command or frame hashes at {key}: {hashes}")
        offers = [overlap(a, b) for a, b in zip(repeat["offer_ages"], rotate["offer_ages"], strict=True)]
        cut = overlap(repeat["cut_age"], rotate["cut_age"])
        same_beam = repeat["before_suffix"]["beam"] == rotate["before_suffix"]["beam"]
        comparisons.append(dict(pair=key, phase_match=all(offers) and cut is not None and same_beam,
                                offer_intersections=offers, cut_intersection=cut, same_cut_beam=same_beam,
                                signed={event: difference(rotate[event], repeat[event]) for event in EVENTS},
                                unread_bytes=rotate["unread_before_suffix"] - repeat["unread_before_suffix"]))
    return comparisons


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require all guest visits and guards")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    result["pairs"] = pairs(result)
    print(json.dumps(result, indent=2))
    return int(args.check and (result["failed"] != 0 or result["complete"] != result["trials"]))


if __name__ == "__main__":
    raise SystemExit(main())
