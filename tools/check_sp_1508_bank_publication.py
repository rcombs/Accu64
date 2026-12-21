#!/usr/bin/env python3
"""Decode SBP1 #1508 address-stage, BANK and row-prime observations."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

try:
    from .check_sp_bank_eligibility import HEADER, ROW, count_delta, decode_visit
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_sp_bank_eligibility import HEADER, ROW, count_delta, decode_visit
    from scope_mailbox import decode as decode_mailbox

ID = 2495
PREFIX = struct.Struct(">5I")
CONDITION = struct.Struct(">I")
OFFSETS = (-160, -24, -16, -12, -8, -4, 0, 4, 8, 16, 24, 48, 144)
DEFAULT = (-160, -8, 8)
PRIMES = ("none", "source", "displaced")
SLOTS = (16, 18, 24, 60)
OBSERVERS = ("rd-len", "word", "busy")
ARMS = ("marker",) + tuple(f"{observer}-{slot}" for slot in SLOTS for observer in OBSERVERS)


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, "SBP1"):
            raise ValueError("expected an SBP1 mailbox")
    (magic, version, profile, count, expected, stride, errors, period, source, destination, early_pc,
     offer_pc, sample_pc, end_pc, code, release_pc, initial_ri, final_ri, *video) = HEADER.unpack_from(raw)
    extra = CONDITION.size if version == 3 else 0
    if (magic != b"SBP1" or version not in (1, 2, 3) or profile not in (0, 1, 2)
            or count > expected or stride != ROW.size + PREFIX.size + extra
            or len(raw) != HEADER.size + count * stride
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("invalid SBP1 header")
    if (period, source, destination, early_pc, offer_pc, sample_pc, end_pc) != (
            2979, 0x1E0000, 0x380, 0x14, 0x44C, 0x450, 0x55C):
        raise ValueError("the staged #1508 worker moved")
    phases = OFFSETS if profile else DEFAULT
    compact = not profile and version >= 2
    base_arms = len(ARMS) - len(OBSERVERS) if compact else len(ARMS)
    base = 4 * base_arms * len(phases)
    prime_arms = len(ARMS) if profile else 1 + len(OBSERVERS)
    prime_phases = DEFAULT if profile else DEFAULT[:1]
    if expected != base + 8 * prime_arms * len(prime_phases):
        raise ValueError("unexpected SBP1 phase count")
    rows = []
    for index in range(count):
        start = HEADER.size + index * stride
        spacing, prime, opening, close, value = PREFIX.unpack_from(raw, start)
        words = ROW.unpack_from(raw, start + PREFIX.size + extra)
        cell = expected - index - 1 if profile == 2 else index
        if cell < base:
            group, arm = divmod(cell // 4, base_arms)
            if compact and arm >= 1 + len(OBSERVERS):
                arm += len(OBSERVERS)
            offset, want_prime = phases[group], 0
        else:
            choice, arm = divmod((cell - base) // 4, prime_arms)
            group = len(phases) + choice
            offset, want_prime = prime_phases[choice // 2], 1 + choice % 2
        if (spacing, prime, *words[:3]) != (
                269 if ((cell // 2) ^ arm) & 1 else 0, want_prime,
                arm, (cell ^ group ^ arm) & 1, offset):
            raise ValueError(f"unexpected visit order at row {index}")
        r = decode_visit(words, ARMS[arm])
        edge_lo, edge_hi = r["edge_from_release"]
        release_lo, release_hi = r["release"]
        r.update(
            spacing=spacing, dram_pc=early_pc if spacing else offer_pc - 4, prime=PRIMES[prime],
            prime_bracket=[opening, close], prime_value=value,
            prime_from_release=[count_delta(opening, release_lo), count_delta(close, release_lo)],
            release_from_edge=[-edge_hi, count_delta(release_hi, release_lo) - edge_lo],
        )
        if extra:
            (conditioning,) = CONDITION.unpack_from(raw, start + PREFIX.size)
            r["condition_from_release"] = [-(conditioning >> 16), -(conditioning & 0xffff)]
        if arm:
            slot = SLOTS[(arm - 1) // len(OBSERVERS)]
            r["sample_slot"] = slot
            r["sample_pc"] = sample_pc + 4 * slot
            r["break_check_from_release"] = r.pop("irq_from_release")
            del r["irq_from_edge"]
        rows.append(r)
    return dict(mailbox=mailbox, sha256=sha256(raw).hexdigest(), version=version, profile=profile, count=count,
                expected=expected, errors=errors, period=period, code=code, release_pc=release_pc,
                source=source, displaced=source + 0x800, destination=destination, offer_pc=offer_pc,
                initial_ri=initial_ri, final_ri=final_ri, vi_before=video[:14],
                vi_after=video[14:], rows=rows)


def intersect(left, right):
    lo, hi = max(left[0], right[0]), min(left[1], right[1])
    return [lo, hi] if lo <= hi else None


def cohorts(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        groups[row["offset"], row["bank"], row["spacing"], row["prime"]][row["arm"]] = row
    return groups


def contrasts(packet):
    groups = cohorts(packet)
    pairs = []
    for (offset, bank, spacing, prime), group in groups.items():
        marker = group.get("marker")
        sham = groups.get((offset, bank, spacing, "none"), {})
        for arm, row in group.items():
            if arm == "marker":
                continue
            modeled = None
            if marker and not (row["errors"] or marker["errors"]):
                modeled = intersect(row["release_from_edge"], marker["release_from_edge"])
            control = sham.get(arm) if prime != "none" else None
            prime_overlap = (intersect(row["release_from_edge"], control["release_from_edge"])
                             if control and not (row["errors"] or control["errors"]) else None)
            pairs.append(dict(
                offset=offset, bank=bank, spacing=spacing, prime=prime, arm=arm,
                matched_release_from_edge=modeled,
                trailing_marker=marker["irq_from_edge"] if modeled else None,
                prime_matched_release_from_edge=prime_overlap,
                sample=row["sample"],
                no_prime_sample=control["sample"] if prime_overlap else None,
            ))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"{packet['count']}/{packet['expected']} SBP1 visits, guest flags {packet['errors']:#x}")
    print("offset bank spacing prime    marker age     RD_LEN by slot       DATA by slot         BUSY by slot")
    for (offset, bank, spacing, prime), group in sorted(cohorts(packet).items()):
        marker = group.get("marker", {}).get("irq_from_edge")
        values = [[group.get(f"{obs}-{slot}", {}).get("sample") for slot in SLOTS]
                  for obs in OBSERVERS]
        columns = [" ".join("-" if v is None else f"{v:08x}" for v in items) for items in values]
        print(f"{offset:+4} {bank} {spacing:3} {prime:9} {str(marker):>13}", " | ".join(columns))
    for row in packet["rows"]:
        if row["errors"]:
            print("First flagged visit", row)
            break
    if args.json:
        args.json.write_text(json.dumps(packet | {"pairs": contrasts(packet)}, indent=2) + "\n")
    return int(bool(packet["errors"] or packet["count"] != packet["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
