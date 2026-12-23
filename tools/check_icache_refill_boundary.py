#!/usr/bin/env python3
"""Decode IBW1 I-cache refill boundary visits from #2452 or #2675."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s15I")
VIDEO_WORDS = struct.Struct(">44I")
ROW = struct.Struct(">6BH25I")
MODES = (
    "sequential-nop", "pre+16", "pre+20", "pre+24", "pre+28", "next+0", "next+4",
    "load-independent", "load-dependent", "probe-independent", "probe-dependent",
    *(f"direct+{offset}-{kind}" for offset in range(0, 24, 4) for kind in ("nop", "probe")),
)


def elapsed(start, close):
    return (close - start) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated IBW1 header")
    (magic, version, stride, count, expected, flags, guest_count, full, code, offer,
     close, target, near, origin, empty_v, active_v) = HEADER.unpack_from(raw)
    if magic != b"IBW1" or version not in (1, 2) or stride != ROW.size or full not in (0, 1):
        raise ValueError("invalid IBW1 header")
    video_at = HEADER.size + (4 if version == 2 else 0)
    rows_at = video_at + VIDEO_WORDS.size
    if len(raw) < rows_at:
        raise ValueError("truncated IBW1 video snapshots")
    rcp_reference = struct.unpack_from(">I", raw, HEADER.size)[0] if version == 2 else None
    if rcp_reference not in (None, 0, 1):
        raise ValueError("invalid phase origin")
    video = VIDEO_WORDS.unpack_from(raw, video_at)
    forward = [(window, mode, prime, phase, cold)
               for window in ((0, 1) if full else (1,))
               for mode in range(len(MODES)) for prime in range(2)
               for phase in (range(6) if full else (3,)) for cold in range(2)]
    schedule = [(0, *args) for args in forward]
    if full:
        schedule += [(1, *args) for args in reversed(forward)]
    if expected != len(schedule) or count > expected or len(raw) != rows_at + count * stride:
        raise ValueError("inconsistent IBW1 packet size")
    rows = []
    for i, fields in enumerate(ROW.iter_unpack(raw[rows_at:])):
        visit, window, mode, prime, phase, cold, bad, cpu_cycles, *sample = fields
        if (visit, window, mode, prime, phase, cold) != schedule[i]:
            raise ValueError(f"unexpected visit at row {i}")
        stamps = sample[6:12]
        edge = sample[14:16]
        probe = sample[23]
        has_probe = mode in (1, 2, 3, 4, 5, 6, 9, 10) or (mode >= 11 and (mode - 11) % 2)
        rows.append(dict(
            visit=visit, window=window, mode=MODES[mode], prime=prime, phase=phase, cold=bool(cold),
            flags=bad, cycles=cpu_cycles, prime_address=sample[0], prime_stamps=sample[1:4],
            prime_return=sample[4], prime_value=sample[5], stamps=stamps, beam=sample[12:14],
            edge=edge, ri=sample[16:18], tags=sample[18:20], marker=sample[20],
            follower_tags=sample[21:23], probe=probe if has_probe else None,
            probe_age=elapsed(stamps[2], probe) if has_probe else None,
            opening=[elapsed(edge[1], stamps[2]), elapsed(edge[0], stamps[2])],
        ))
    return dict(scope=bool(full), expected=expected, count=count, flags=flags, elapsed_count=guest_count,
                rcp_reference=rcp_reference,
                pc=dict(code=code, offer=offer, close=close, target=target, conflict=near),
                origin=origin, windows=[empty_v, active_v], video=[video[n:n+11] for n in range(0, 44, 11)],
                rows=rows)


def pairs(rows):
    for first, second in zip(rows[::2], rows[1::2]):
        hot, cold = (second, first) if first["cold"] else (first, second)
        lo = max(hot["opening"][0], cold["opening"][0])
        hi = min(hot["opening"][1], cold["opening"][1])
        total = cold["cycles"] - hot["cycles"]
        prefix = None if hot["probe_age"] is None else 2 * (cold["probe_age"] - hot["probe_age"])
        yield dict(
            visit=hot["visit"], window=hot["window"], mode=hot["mode"], prime=hot["prime"], phase=hot["phase"],
            valid=not (hot["flags"] or cold["flags"]), opening=[lo, hi], matched=lo <= hi,
            ri_bank_equal=[not ((x ^ y) & 0x10000) for x, y in zip(hot["ri"], cold["ri"])],
            hot=hot["cycles"], cold=cold["cycles"], total=total, prefix=prefix,
            suffix=None if prefix is None else total - prefix,
        )


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("packet", type=Path)
    ap.add_argument("--json", action="store_true", help="emit every raw sample and pair")
    ap.add_argument("--check", action="store_true", help="check complete capture and exact guest guards")
    args = ap.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (ValueError, OSError) as exc:
        ap.error(str(exc))
    comparisons = list(pairs(packet["rows"]))
    if args.json:
        print(json.dumps(dict(packet, pairs=comparisons), indent=2))
    else:
        print(f"IBW1 {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        for r in packet["rows"]:
            if r["flags"]:
                print(f"flags {r['flags']:#x} visit {r['visit']} window {r['window']} {r['mode']} "
                      f"prime {r['prime']} phase {r['phase']} cold {int(r['cold'])}")
        groups = defaultdict(list)
        for pair in comparisons:
            groups[pair["mode"], pair["prime"]].append(pair)
        print(f"{sum(p['matched'] for p in comparisons)}/{len(comparisons)} overlapping openings")
        print("Pair intervals are in CPU clocks. Interior Count differences have ±1 clock resolution.")
        for (mode, prime), rows in groups.items():
            spans = []
            for key in ("hot", "cold", "total", "prefix", "suffix"):
                values = [r[key] for r in rows if r[key] is not None]
                if values:
                    spans.append(f"{key}={min(values)}..{max(values)}")
            print(f"{mode:>17} prime {prime} " + " ".join(spans))
    return int(args.check and (packet["flags"] or packet["count"] != packet["expected"]
                              or any(r["flags"] for r in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
