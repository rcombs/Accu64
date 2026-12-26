#!/usr/bin/env python3
"""Decode reciprocal neutral PIF word turns and match measured phase cells."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s30I")
ROW = Struct(">55I")
PHASES = (0, 1, 24, 25, 48, 49, 72, 73)
DELAYS = {
    1: (64, 144, 480, 960, 1056, 1152, 1248, 4096),
    2: (64, 144, 480, 864, 960, 1056, 1152, 1248, 1792, 1920, 2048, 2112, 4096),
}
AGES = (8256, 288)
SERIAL = 96
PAIRS = ((0, 1), (2, 3), (0, 2), (1, 3), (0, 3), (1, 2), (4, 5), (6, 7))


def delta(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def half(stamp):
    return delta(stamp[1], stamp[0]) - 1


def cpu_age(point, reference):
    return 2 * delta(point[0], reference[0]) + half(point) - half(reference)


def opening_phase(stamp, origin):
    return (2 * ((stamp[0] - origin) & 0xffffffff) + half(stamp) + 7) % 6


def serial_slots(lo, hi, uncertainty=3):
    """Whole serial periods that intersect the translated bracket."""
    first = (lo - uncertainty + SERIAL - 1) // SERIAL
    last = (hi + uncertainty) // SERIAL
    return list(range(first, last + 1))


def bucket_span(lo, hi):
    return [lo // SERIAL, hi // SERIAL]


def response_bounds(row, base):
    def lower(stamp):
        return 2 * delta(stamp, row["offer"][0]) - base

    span = [7, lower(row["idle"][2]) + 1]
    if row["last_busy"][1] & 3:
        span[0] = max(span[0], lower(row["last_busy"][0]))
    if row["read"]:
        if row["post"][1] & 3:
            span[0] = max(span[0], lower(row["post"][0]))
        else:
            span[1] = min(span[1], lower(row["post"][2]) + 1)
    irq = [7, lower(row["irq"][2]) + 1]
    if row["last_no_irq"][0]:
        irq[0] = max(irq[0], lower(row["last_no_irq"][0]))
    if row["read"]:
        if row["post"][3] & 2:
            irq[1] = min(irq[1], lower(row["post"][4]) + 1)
        else:
            irq[0] = max(irq[0], lower(row["post"][2]))
    return span, irq


def decode(blob):
    mailbox = None
    if blob[:4] == b"ASMB":
        mailbox, blob = decode_mailbox(blob)
    hdr = HEADER.unpack_from(blob)
    magic, version, stride, count, expected, flags, elapsed, profile, origin = hdr[:9]
    cases = [(arm, gap) for arm in range(4) for gap in DELAYS.get(version, ())]
    cases.extend(((4, 0), (5, 0), (6, 4096), (7, 4096)))
    plan = [(history, phase, arm, gap) for history in range(len(AGES)) for arm, gap in cases for phase in PHASES]
    if (magic != b"SNW1" or version not in DELAYS or stride != ROW.size or profile not in (0x15c, 0x160)
            or expected != len(plan) or count > expected or len(blob) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (559, profile, 0)):
        raise ValueError("invalid SNW1 header")
    if profile == 0x160:
        plan.reverse()
    rows = []
    for i, w in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        if w[:4] != plan[i]:
            raise ValueError(f"invalid SNW1 visit {i}")
        history, wanted, arm, gap, bad = w[:5]
        t = w[7:]
        ref, offer, store_close, opened, closed = (t[j:j + 3] for j in range(5, 20, 3))
        row = dict(index=i, history=history, phase=wanted, arm=arm, gap=gap, flags=bad, ri=w[5:7],
                   write=t[0], read=t[1], posted=bool(t[4]), reference=ref, offer=offer, store_close=store_close,
                   read_open=opened, read_close=closed, reference_value=t[20], read_value=t[21],
                   pre=t[22:24], post=t[24:29], first_status=t[29:32], last_busy=t[32:34],
                   idle=t[34:37], irq=t[37:40], last_no_irq=t[40:42], done=t[42:44],
                   ack=t[44:46], words=t[46:48])
        if not bad:
            age = cpu_age(offer, ref)
            if age != 2 * AGES[history] + wanted:
                raise ValueError(f"unmatched SNW1 serial phase in row {i}")
            row["offer_cpu"] = age
            row["issue_phase"] = opening_phase(offer, origin)
            if row["read"]:
                row["read_phase"] = opening_phase(opened, origin)
                row["read_cpu"] = cpu_age(closed, opened) - 7
                end = cpu_age(closed, ref)
                row["return_slots"] = [slot - AGES[history] // 48 for slot in serial_slots(end, end)]
            if row["posted"]:
                row["release_cpu"], row["irq_cpu"] = response_bounds(row, half(offer))
                for name in ("release", "irq"):
                    lo, hi = row[f"{name}_cpu"]
                    row[f"{name}_periods"] = [slot - AGES[history] // 48 for slot in bucket_span(lo + age, hi + age)]
        rows.append(row)
    return dict(profile=profile, count=count, expected=expected, flags=flags, elapsed=elapsed, origin=origin,
                code=hdr[9], store_pc=hdr[10], read_pc=hdr[11], initial_status=hdr[12], initial_mi=hdr[13],
                restored=bool(hdr[14]), saved=hdr[15:31], mailbox=mailbox, rows=rows)


def cell(row):
    return row["history"], row["phase"], row["gap"], row["arm"]


def compare(pairs):
    matched, unmatched = [], []
    for left, right in pairs:
        history, phase, gap, arm = cell(left)
        info = dict(history=history, phase=phase, gap=gap, arms=[arm, right["arm"]],
                    rows=[left["index"], right["index"]])
        info["issue_phases"] = [left["issue_phase"], right["issue_phase"]]
        info["read_phases"] = [left.get("read_phase"), right.get("read_phase")]
        if left["issue_phase"] != right["issue_phase"] or left.get("read_phase") != right.get("read_phase"):
            unmatched.append(info)
            continue
        info["data_changed"] = left["read_value"] != right["read_value"]
        if left["read"]:
            info["read_cpu_delta"] = right["read_cpu"] - left["read_cpu"]
            info["serial_deltas"] = sorted({y - x for x in left["return_slots"] for y in right["return_slots"]})
        if left["posted"]:
            for name in ("release_cpu", "release_periods", "irq_cpu", "irq_periods"):
                lo, hi = left[name]
                start, end = right[name]
                info[f"{name}_delta"] = [start - hi, end - lo]
        matched.append(info)
    return dict(matched=matched, unmatched=unmatched)


def summary(packet, reference=None):
    rows = {cell(row): row for row in packet["rows"] if not row["flags"]}
    if reference is not None:
        previous = {cell(row): row for row in reference["rows"] if not row["flags"]}
        return compare((previous[key], rows[key]) for key in sorted(previous.keys() & rows.keys()))
    groups = defaultdict(dict)
    for (history, phase, gap, arm), row in rows.items():
        groups[history, phase, gap][arm] = row
    return compare((cohort[a], cohort[b]) for cohort in groups.values() for a, b in PAIRS
                   if a in cohort and b in cohort)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.input.read_bytes())
    p["summary"] = summary(p)
    if args.reference:
        p["reciprocal"] = summary(p, decode(args.reference.read_bytes()))
    if args.json:
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    print(f'SNW1 /{p["profile"]:x}: {p["count"]}/{p["expected"]}, flags {p["flags"]:#x}')
    print("row flags", dict(Counter(r["flags"] for r in p["rows"])))
    print("matched phase cells", len(p["summary"]["matched"]), "unmatched", len(p["summary"]["unmatched"]))
    if args.check and (p["count"] != p["expected"] or p["flags"] or not p["restored"] or
                       any(r["flags"] for r in p["rows"]) or not passing_result(p["mailbox"])):
        parser.exit(1, "SNW1 scope failed\n")


if __name__ == "__main__":
    main()
