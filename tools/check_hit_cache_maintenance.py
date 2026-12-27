#!/usr/bin/env python3
"""Decode Accu64 #2508 hit-cache maintenance timing and state."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">46I")
ROW = Struct(">71I")
SHAPES = (
    "d-invalid-one", "d-clean-one", "d-mismatch-one", "d-dirty-one",
    "d-invalid-train", "d-clean-train", "d-mismatch-train",
    "d-one-late", "d-adjacent", "d-spaced", "i-invalid", "i-mismatched", "i-matched",
    "d-invalid-short", "d-clean-short", "d-mismatch-short",
)
COMPACT = (0, 2, 3, 8, 9, 11, 12)
HWI_SHAPES = (*range(4), *range(13, 16), *range(4, 10))
HWI_OPS = ("nop", "0x19", "0x15")
LEADS = (384, 1536)
BUS = "control h_start v_start h_sync v_sync leap ri busy".split()


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"]) != (0, 2508) or mailbox["raw_magic"] not in ("HCM1", "HWI1"):
            raise ValueError("Expected a #2508 HCM1 or HWI1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated HCM1 header")
    header = HEADER.unpack_from(raw)
    keys = "magic version profile count expected stride flags elapsed code slot data peer text alt"
    packet = dict(zip(keys.split(), header))
    profile = packet["profile"]
    if profile not in (0, 1, 6, 7) or (mailbox and mailbox["parameter"] != profile):
        raise ValueError("Unexpected HCM1 profile")
    halves = profile in (6, 7)
    shapes = HWI_SHAPES if halves else range(13) if profile else COMPACT
    leads = LEADS if profile else LEADS[:1]
    modes = range(3 if halves else 2)
    visits = [profile - 6] if halves else range(2)
    cohort = [(lead, shape, active) for lead in leads for shape in shapes for active in modes]
    schedule = [(visit, *arm) for visit in visits for arm in (cohort[::-1] if visit else cohort)]
    if ((packet["magic"], packet["version"], packet["expected"], packet["stride"]) !=
            (0x48574931 if halves else 0x48434d31, 1, len(schedule), ROW.size)
            or packet["count"] > packet["expected"]
            or len(raw) != HEADER.size + packet["count"] * ROW.size):
        raise ValueError("Unexpected HCM1 layout or length")
    for i, name in enumerate(("saved", "before", "after", "restored")):
        packet[name] = dict(zip(BUS, header[14 + 8*i:22 + 8*i], strict=True))
    if mailbox:
        packet["result"] = mailbox["result"]
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, lead, shape, active = schedule[index]
        if w[:4] != (visit, lead, shape, active):
            raise ValueError(f"Unexpected HCM1 arm {index}")
        row = dict(visit=visit, lead=lead, shape=SHAPES[shape], active=bool(active),
                   flags=w[4], backing_errors=w[5], edge=w[6:9], pre=w[21:46], post=w[46:71])
        row.update(zip(("prior_ri final_ri gate open issue sync ordered value "
                        "next_lo next_hi next_value next_tag").split(), w[9:21], strict=True))
        row.update(loop=delta(row["issue"], row["open"]), sync_tail=delta(row["sync"], row["issue"]),
                   read_tail=delta(row["ordered"], row["sync"]), whole=delta(row["ordered"], row["open"]))
        if row["edge"][2] & 0x10000:
            row["opening_age"] = (delta(row["open"], row["edge"][1]), delta(row["open"], row["edge"][0]))
        if halves:
            open_prev, ordered_next = row.pop("next_lo"), row.pop("next_hi")
            del row["next_value"], row["next_tag"]
            row.update(opcode=HWI_OPS[active], open_previous=open_prev, ordered_next=ordered_next)
            differences = (delta(row["open"], open_prev), row["sync_tail"], delta(ordered_next, row["ordered"]))
            if all(diff in (1, 2) for diff in differences):
                a, b, c = differences
                phase = {"open": 2 - a, "issue": b - 1, "pre_read": 2 - b, "ordered": c - 1}
                row.update(halves=phase, issue_clocks=2 * row["loop"] + phase["issue"] - phase["open"],
                           read_clocks=2 * row["read_tail"] + phase["ordered"] - phase["pre_read"])
        elif shape >= SHAPES.index("i-invalid"):
            row["successor"] = delta(row["next_hi"], row["next_lo"])
        rows.append(row)
    packet["rows"] = rows
    return packet


def contrast(rows):
    pairs = {}
    for r in rows:
        pairs.setdefault((r["visit"], r["lead"], r["shape"]), {})[r["active"]] = r
    out = []
    for (visit, lead, shape), modes in pairs.items():
        if len(modes) != 2:
            continue
        active, sham = modes[True], modes[False]
        counts = ("loop", "sync_tail", "read_tail", "whole", "successor")
        out.append(dict(visit=visit, lead=lead, shape=shape,
                        delta={key: active[key] - sham[key] for key in counts if key in active}))
    return out


def hwi_contrast(rows):
    keys = ("loop", "read_tail", "whole", "issue_clocks", "read_clocks")
    cohorts = {}
    for row in rows:
        cohorts.setdefault((row["visit"], row["lead"], row["shape"]), {})[row["opcode"]] = row
    for (visit, lead, shape), modes in cohorts.items():
        for reference, opcode in (("nop", "0x19"), ("nop", "0x15"), ("0x19", "0x15")):
            if reference in modes and opcode in modes:
                a, b = modes[reference], modes[opcode]
                yield dict(visit=visit, lead=lead, shape=shape, reference=reference, opcode=opcode,
                           delta={key: b[key] - a[key] for key in keys if key in a and key in b})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing #2508 capture")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    rows = report["rows"]
    report["contrasts"] = list(hwi_contrast(rows)) if report["profile"] in (6, 7) else contrast(rows)
    print(json.dumps(report, indent=2))
    return bool(args.check and (report["flags"] or report["count"] != report["expected"]
                                or any(row["flags"] for row in report["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
