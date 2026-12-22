#!/usr/bin/env python3
"""Decode HWJ1 and compare phase-matched cold/hot writeback arms."""
import argparse
import json
from pathlib import Path
import struct

import scope_mailbox


HEADER = struct.Struct(">24I")
ROW = struct.Struct(">29I")
KEYS = (
    "magic", "version", "profile", "count", "expected", "stride", "flags", "elapsed",
    "runner", "helper", "return", "target", "remote_data", "shared_data", "code_prime",
    "other_prime", "origin", "initial_ri", "final_ri", "hsync", "leap", "control", "h_start", "v_start",
)
GAPS = (2, 4, 8, 12, 16, 24, 128)
OPS = ("nop", "clean", "dirty")
MASK = (1 << 32) - 1


def elapsed(after, before):
    return (after - before) & MASK


def decode(raw):
    verdict = None
    if raw.startswith(scope_mailbox.MAILBOX_MAGIC):
        mailbox, raw = scope_mailbox.decode(raw)
        if mailbox["id"] != 2533 or mailbox["status"] != 0:
            raise ValueError("invalid HWJ1 mailbox")
        verdict = mailbox["result"]
    if len(raw) < HEADER.size or raw[:4] != b"HWJ1":
        raise ValueError("expected an HWJ1 packet")
    header = dict(zip(KEYS, HEADER.unpack_from(raw)))
    if (header["version"] != 1 or header["profile"] not in (0, 1) or header["stride"] != ROW.size or
            len(raw) != HEADER.size + header["count"] * ROW.size):
        raise ValueError("invalid HWJ1 version, stride or length")
    expected = 2016 if header["profile"] else 336
    if header["expected"] != expected or header["count"] > expected:
        raise ValueError("invalid HWJ1 visit count")
    rows = []
    seen = set()
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        arm, age, phase, visit, flags, cycles = words[:6]
        if (arm >= 168 or visit not in (0, 1) or
                age not in ((384, 1024) if header["profile"] else (384,)) or
                phase not in ((0, 2, 4) if header["profile"] else (0,))):
            raise ValueError("invalid HWJ1 visit")
        key = (arm, age, phase, visit)
        if key in seen:
            raise ValueError("duplicate HWJ1 visit")
        seen.add(key)
        bank, page, slot, op, cold = arm // 84, arm // 42 % 2, arm // 6 % 7, arm // 2 % 3, arm % 2
        stamps, launch = words[6:12], words[12]
        edge, ri = words[13:15], words[15:17]
        rows.append(dict(arm=arm, age=age, phase=phase, visit=visit, flags=flags, cycles=cycles,
                         bank=bank, page=page, gap=GAPS[slot], op=op, cold=cold, stamps=stamps,
                         launch=launch, edge=edge, ri=ri, launch_to_arrival=elapsed(stamps[3], launch),
                         aperture=[elapsed(stamps[2], edge[1]), elapsed(stamps[2], edge[0])],
                         pre=words[17:21], post=words[21:25], old=words[25], primer=words[26],
                         backing=words[27], done=words[28]))
    return dict(header, rows=rows, verdict=verdict)


def span(values):
    return [min(values), max(values)] if values else None


def cohort(rows):
    source = sorted(rows, key=lambda r: (r["op"], r["cold"]))
    if len(source) != 6:
        raise ValueError("expected six operation and target combinations")
    cycles = [r["cycles"] for r in source]
    warm, cold = cycles[::2], cycles[1::2]
    miss = [c - h for h, c in zip(warm, cold)]
    raw = [r["launch_to_arrival"] for r in source]
    return dict(matched=max(r["aperture"][0] for r in source) <= min(r["aperture"][1] for r in source),
                cycles=cycles, warm=warm, cold=cold, miss=miss, jump=raw,
                dirty_clean=miss[2] - miss[1], dirty_nop=miss[2] - miss[0])


def comparison(packet):
    groups = {}
    for row in packet["rows"]:
        key = tuple(row[k] for k in ("bank", "page", "gap", "age", "phase", "visit"))
        groups.setdefault(key, []).append(row)
    return {key: cohort(rows) for key, rows in groups.items() if len(rows) == 6 and all(r["done"] for r in rows)}


def summarize(packet):
    yield (f"profile {packet['profile']} visits {packet['count']}/{packet['expected']} "
           f"flags {packet['flags']:#04x} Count {packet['elapsed']}")
    if packet["verdict"]:
        yield f"ROM verdict {packet['verdict']}"
    groups = comparison(packet)
    for bank, page, gap in sorted({key[:3] for key in groups}):
        samples = [row for key, row in groups.items() if key[:3] == (bank, page, gap)]
        warm = [span([row["warm"][op] for row in samples]) for op in range(3)]
        cold = [span([row["cold"][op] for row in samples]) for op in range(3)]
        jump = [span([row["jump"][2 * op + 1] for row in samples]) for op in range(3)]
        yield (f"bank {bank} page {page} gap {gap:3} warm {warm} cold {cold} "
               f"dirty×cold {span([r['dirty_clean'] for r in samples])} "
               f"tail Count {jump} matched {sum(r['matched'] for r in samples)}/{len(samples)}")
    failed = [r for r in packet["rows"] if r["flags"]]
    if failed:
        yield f"{len(failed)} structural failures. First failed row {failed[0]}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a complete packet and check the ROM verdict when given a mailbox")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        print("\n".join(summarize(packet)))
    if not args.check:
        return 0
    if packet["flags"] or packet["count"] != packet["expected"] or any(r["flags"] for r in packet["rows"]):
        return 1
    if packet["verdict"]:
        kind, observed, lower, upper = packet["verdict"]
        return int(kind != 8 or not lower <= observed <= upper)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
