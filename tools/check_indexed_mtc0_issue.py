#!/usr/bin/env python3
"""Decode #2846 IMC1 resident MTC0 issue apertures and CP0 witnesses."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_indexed_map_refill import ENTRY, PHASES, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">23I4x")
ROW_HEAD = Struct(">5I4iI")
WORK = Struct(">30I")
PLAN = Struct(">7I4x")
ROW_BYTES = ROW_HEAD.size + ENTRY.size + WORK.size + PLAN.size
KEYS = ("magic version profile expected count flags restored origin runner body close elapsed "
        "ri_before ri_after status_before status_after compare_before compare_after "
        "taglo_before taghi_before taglo_after taghi_after arms").split()
REGS = {0: "Index", 2: "EntryLo0", 3: "EntryLo1", 5: "PageMask", 10: "EntryHi",
        12: "Status", 28: "TagLo"}


def entry(raw, offset):
    return dict(zip(("hi", "lo0", "lo1", "mask", "index"), ENTRY.unpack_from(raw, offset), strict=True))


def plan(raw, offset, status):
    value, *ops = PLAN.unpack_from(raw, offset)
    sources = {0: 0, 8: 0x6000, 9: value ^ 1, 10: value, 17: status}
    result = []
    for op in ops:
        if not op:
            break
        slot, source, target = op >> 16, op >> 8 & 31, op & 31
        if not 6 <= slot <= 18 or target not in REGS or source not in sources:
            raise ValueError("Invalid IMC1 MTC0 descriptor")
        result.append(dict(slot=slot, reg=REGS[target], source=source, value=sources[source]))
    return value, result


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    offset = HEADER.size + 2 * ENTRY.size
    if len(raw) < offset:
        raise ValueError("Truncated IMC1 packet")
    p = dict(zip(KEYS, HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"]) != (0x494d4331, 1) or p["profile"] not in (2, 3) or
            p["expected"] != p["arms"] * PHASES or p["count"] > p["expected"] or
            len(raw) != offset + p["count"] * ROW_BYTES):
        raise ValueError("Invalid IMC1 header")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2846, p["profile"], 0):
        raise ValueError("IMC1 mailbox selection differs from the packet")
    p.update(before=entry(raw, HEADER.size), after=entry(raw, HEADER.size + ENTRY.size), mailbox=mailbox, rows=[])
    for i in range(p["count"]):
        arm, phase, ri_before, flags, status, to_entry, in_body, to_close, entry_slot, planned_tag = (
            ROW_HEAD.unpack_from(raw, offset))
        if (arm, phase) != divmod(p["expected"] - 1 - i if p["profile"] == 3 else i, PHASES):
            raise ValueError(f"Invalid IMC1 visit order at {i}")
        staged = entry(raw, offset + ROW_HEAD.size)
        work = offset + ROW_HEAD.size + ENTRY.size
        (origin, operand, loaded_status, edge_lo, edge_hi, ri_after, prime, ready, taglo, taghi,
         *stamps) = WORK.unpack_from(raw, work)
        value, ops = plan(raw, work + WORK.size, loaded_status)
        if ready and (origin != p["origin"] or operand != value):
            raise ValueError(f"Invalid IMC1 operand or origin at {i}")
        p["rows"].append(dict(arm=arm, phase=phase, flags=flags, status=status, loaded_status=loaded_status,
                              ri=[ri_before, ri_after], edge=[edge_lo, edge_hi], prime=prime, ready=ready,
                              initial_tags=[taglo, taghi], before_tags=stamps[:4], after_tags=stamps[4:8],
                              opening=stamps[8:11], entry=stamps[11:14], leaving=stamps[14:16],
                              closing=stamps[17:20], clocks=[to_entry, in_body, to_close], entry_slot=entry_slot,
                              planned_tag=planned_tag, observed_tag=stamps[16], staged=staged, ops=ops))
        offset += ROW_BYTES
    baseline = {r["phase"]: r["clocks"][1] for r in p["rows"] if r["arm"] == 0 and not r["flags"]}
    for r in p["rows"]:
        control = baseline.get(r["phase"])
        r["extra_clocks"] = r["clocks"][1] - control if control is not None and not r["flags"] else None
    return p


def passed(p):
    if p["flags"] or p["count"] != p["expected"] or not p["restored"] or any(r["flags"] for r in p["rows"]):
        return False
    if p["mailbox"]:
        kind, value, low, high = p["mailbox"]["result"]
        return (kind == 1 and value == low == high) or (kind == 8 and signed(low) <= signed(value) <= signed(high))
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.capture.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    if args.json:
        args.json.write_text(json.dumps(p, separators=(",", ":")) + "\n")
    print(f"IMC1 {p['count']}/{p['expected']} visits, flags {p['flags']:#x}, restored {p['restored']}")
    arms = {}
    for r in p["rows"]:
        arms.setdefault(r["arm"], []).append(r)
    for arm, rows in sorted(arms.items()):
        rows.sort(key=lambda r: r["phase"])
        ops = " ".join(f"{op['reg']}@{op['slot']}={op['value']:#x}" for op in rows[0]["ops"]) or "NOP"
        print(f"{arm:2} {ops}: extra {[r['extra_clocks'] for r in rows]}, flags {[r['flags'] for r in rows]}")
    return int(args.check and not passed(p))


if __name__ == "__main__":
    raise SystemExit(main())
