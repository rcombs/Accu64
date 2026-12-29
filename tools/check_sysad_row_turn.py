#!/usr/bin/env python3
"""Decode SRT1 row primes, matched store/read excess and reciprocal orders."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

try:
    from .check_pi_read_admission import passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_read_admission import passing_result
    from scope_mailbox import decode as decode_mailbox


MAGIC = 0x53525431
PRIMES = ("same row", "conflict read", "other bank", "conflict write")
PORTS = ("ALU", "MI_VERSION", "SP_STATUS", "RAM follower")
HEADER = struct.Struct(">30I")
ROW = struct.Struct(">6B2x24I")


def elapsed(then, before):
    return (then - before) & 0xffffffff


def half(stamps):
    return elapsed(stamps[1], stamps[0]) - 1


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["raw_magic"], mailbox["status"]) != (4063, "SRT1", 0):
            raise ValueError("Expected a completed SRT1 scope")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SRT1 packet")
    names = ("magic version stride profile expected count flags elapsed origin code store slots "
             "status_before status_after pending_before pending_after").split()
    header = dict(zip(names, HEADER.unpack_from(raw)[:len(names)], strict=True))
    if ((header["magic"], header["version"], header["stride"]) != (MAGIC, 1, ROW.size)
            or header["profile"] not in range(5) or header["count"] > header["expected"]
            or len(raw) != HEADER.size + ROW.size * header["count"]
            or mailbox and mailbox["parameter"] != header["profile"]):
        raise ValueError("Invalid SRT1 packet layout")
    rows = []
    for values in ROW.iter_unpack(raw[HEADER.size:]):
        gap, prime, store, port, phase, flags = values[:6]
        if gap > 32 or prime >= len(PRIMES) or store > 1 or port >= len(PORTS) or phase >= 6:
            raise ValueError(f"Invalid SRT1 arm {values[:6]}")
        bank, stamps = values[6:10], values[10:16]
        clocks = 2 * elapsed(stamps[3], stamps[0]) + half(stamps[3:]) - half(stamps)
        rows.append(dict(gap=gap, prime=PRIMES[prime], store=bool(store), read=PORTS[port], phase=phase,
                         flags=flags, bank=bank, age=(elapsed(stamps[0], bank[1]), elapsed(stamps[0], bank[0])),
                         stamps=stamps, clocks=clocks, value=values[16], primers=values[17:19],
                         tags=values[19:26], settled=values[26:]))
    return dict(header=header, mailbox=mailbox, rows=rows)


def matched(rows):
    return (all(r["bank"][2] == rows[0]["bank"][2] for r in rows)
            and max(r["age"][0] for r in rows) <= min(r["age"][1] for r in rows))


def cells(packet):
    groups = defaultdict(dict)
    for r in packet["rows"]:
        group = groups[r["prime"], r["gap"], r["phase"]]
        arm = (r["store"], r["read"])
        if arm in group:
            raise ValueError(f"Duplicate SRT1 arm {r['prime']} {r['gap']} {r['phase']} {arm}")
        group[arm] = r
    return groups


def interactions(packet):
    rows = cells(packet)
    output = []
    for (prime, gap, phase), arms in sorted(rows.items()):
        for read in PORTS[1:]:
            quartet = [arms[key] for key in ((False, "ALU"), (True, "ALU"), (False, read), (True, read))]
            alu, store, isolated, combined = (r["clocks"] for r in quartet)
            hit = rows.get((PRIMES[0], gap, phase))
            hit_read = hit[False, read] if hit else None
            compare_hit = hit_read is not None and matched([*quartet, hit_read])
            output.append(dict(prime=prime, gap=gap, phase=phase, read=read, matched=matched(quartet),
                               alu=alu, store=store, isolated=isolated, combined=combined,
                               excess=combined - store - isolated + alu,
                               dry_vs_same_row=isolated - hit_read["clocks"] if compare_hit else None,
                               combined_vs_dry_same_row=combined - hit_read["clocks"] if compare_hit else None))
    return output


def recovery(rows):
    curves = defaultdict(dict)
    for r in rows:
        if r["matched"]:
            curves[r["prime"], r["read"], r["phase"]][r["gap"]] = r["excess"]
    results = []
    for (prime, read, phase), points in sorted(curves.items()):
        samples = sorted(points.items())
        first_zero = next((gap for i, (gap, _) in enumerate(samples)
                           if all(value == 0 for _, value in samples[i:])), None)
        reference = curves.get((PRIMES[0], read, phase), {})
        shifts = []
        if prime != PRIMES[0]:
            for shift in range(-32, 33):
                pairs = [(value, reference[gap - shift]) for gap, value in samples if gap - shift in reference]
                active = sum(a != 0 or b != 0 for a, b in pairs)
                if active and all(a == b for a, b in pairs):
                    shifts.append(dict(shift=shift, overlap=len(pairs), active=active))
        results.append(dict(prime=prime, read=read, phase=phase, first_sustained_zero=first_zero, shifts=shifts))
    return results


def compare_order(a, b):
    left, right = cells(a), cells(b)
    if left.keys() != right.keys():
        raise ValueError("Reciprocal packets have different visit keys")
    verified = 0
    for key, group in left.items():
        other = right[key]
        if group.keys() != other.keys():
            raise ValueError(f"Missing reciprocal arms for {key}")
        for arm, sample in group.items():
            partner = other[arm]
            if not matched([sample, partner]) or any(sample[field] != partner[field]
                    for field in ("clocks", "value", "primers", "tags", "settled")):
                raise ValueError(f"Reciprocal mismatch for {key} {arm}")
            verified += 1
    return verified


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        packet = decode(path.read_bytes())
        head, mailbox = packet["header"], packet["mailbox"]
        packet["interactions"] = interactions(packet)
        packet["recovery"] = recovery(packet["interactions"])
        packets.append(packet)
        print(f"{path}: {head['count']}/{head['expected']} visits, flags {head['flags']:#x}, "
              f"result {mailbox['result'] if mailbox else 'raw only'}")
        if args.check and (head["flags"] or head["count"] != head["expected"] or
                           any(r["flags"] for r in packet["rows"]) or
                           any(not arm["matched"] for arm in packet["interactions"]) or
                           mailbox is None or not passing_result(mailbox)):
            return 1
    if args.reciprocal:
        if len(packets) != 2 or tuple(p["header"]["profile"] for p in packets) not in ((1, 2), (3, 4)):
            parser.error("--reciprocal needs a forward/reverse profile pair")
        print(f"{compare_order(*packets)} reciprocal visits matched")
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
