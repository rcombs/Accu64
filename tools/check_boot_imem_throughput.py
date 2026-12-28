#!/usr/bin/env python3
"""Decode EIT1 early and late IMEM runs and bound body-only slope contrasts."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct
import sys

from check_ifetch_sp_local_strobe import delta, triplets
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">16I")
EPOCH = Struct(">31I")
VISIT = Struct(">36I")
STATE = ("count", "ri_select", "ri_refresh", "vi", "horizontal", "leap",
         "v_start", "sp", "sp_full", "sp_busy", "pi", "pc")
FORMS = ("alu", "local", "multiply")
TRIPS = (8, 128, 192)
VISITS = len(FORMS) * len(TRIPS)
EPOCH_BYTES = EPOCH.size + VISITS * VISIT.size
PROFILES = (0x2F, 0x30)
BANK, AUTO = 1 << 16, 1 << 17
SP_IO_FULL = 1 << 4


def decode_row(words):
    return dict(opening=words[:3], closing=words[3:6], entry=words[6], terminal=words[7],
                drain=words[8], trips=words[9], mismatch=words[10], product=words[11:14],
                done=words[14], form=words[15], requested=words[16], flags=words[17],
                clocks=words[18], half=words[19:21], guard=words[21:25], refresh=words[25:28],
                resume=words[28:30], data=words[30:36])


def decode(data):
    mailbox = None
    if data[:4] != b"EIT1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, epochs, runner, *restore = HEADER.unpack_from(data)
    if (magic, version) != (0x45495431, 1) or profile not in PROFILES or not 1 <= epochs <= 3:
        raise ValueError("Invalid EIT1 header")
    if len(data) != HEADER.size + epochs * EPOCH_BYTES:
        raise ValueError("Invalid EIT1 length")
    groups = []
    for i in range(epochs):
        offset = HEADER.size + i * EPOCH_BYTES
        stamp, selected, first, selector_entry, visits, errors, origin, *states = EPOCH.unpack_from(data, offset)
        if visits > VISITS:
            raise ValueError("Invalid EIT1 visit count")
        rows = [decode_row(VISIT.unpack_from(data, offset + EPOCH.size + j * VISIT.size)) for j in range(visits)]
        kind = ("early", "enabled", "paused")[i if not i or profile == PROFILES[0] else 3 - i]
        groups.append(dict(kind=kind, magic=stamp, profile=selected, first=first, selector_entry=selector_entry,
                           flags=errors, origin=origin, before=dict(zip(STATE, states[:12], strict=True)),
                           after=dict(zip(STATE, states[12:], strict=True)), rows=rows))
    return dict(profile=profile, flags=flags, runner=runner, restore=restore, mailbox=mailbox, groups=groups)


def divider_crossings(row):
    """Enclose late opportunities with the guard bracket and the SPA1 period.

    The exact phase of the pre-training divider is unavailable. This
    calculation applies to the matched 2047/0x07ff07ff late waveform.
    ROS1 and SPA1 put that period near 1972 Count ticks. Round outward
    to whole ticks and allow 16 further ticks at the BANK anchor.
    """
    lower, upper, _, _ = row["guard"]
    width = delta(upper, lower)
    start, end = (delta(row[tap], upper) for tap in ("entry", "terminal"))
    first, last = max(0, (start - 17) // 1973), (end + width + 17) // 1971
    certain = possible = 0
    for n in range(first, last + 1):
        lo = n * 1971 - width - 16
        hi = n * 1973 + 16
        possible += lo <= end + 1 and hi >= start - 1
        certain += lo > start + 1 and hi < end - 1
    return [certain, possible]


def measure(row, group):
    duration = delta(row["terminal"], row["entry"])
    row["body_cpu"] = [2 * duration - 1, 2 * duration + 1]
    row["entry_count"] = delta(row["entry"], row["opening"][2])
    row["drain_count"] = delta(row["drain"], row["terminal"])
    row["body_opportunities"] = None if group["kind"] == "early" else divider_crossings(row)
    if group["kind"] == "early" and group["before"]["horizontal"] & 0xfff == 0x7ff:
        # This upper bound is conditional on the settled 2047 period.
        # The pre-training waveform has no independently fitted epoch.
        row["early_nominal_max_opportunities"] = 1 + (duration + 1) // 1971
    row["half_candidates"] = [[half] if half in (0, 1) else [0, 1] for half in row["half"]]
    if row["clocks"]:
        row["opening_phase"] = (2 * (delta(row["opening"][2], group["origin"]) % 3) + row["half"][0]
                                if group["kind"] != "early" else None)


def validate_row(row, group, order):
    form, requested = order % len(FORMS), TRIPS[order // len(FORMS)]
    product = (0x8B51D2FF, 0x02C03A92, 0x8BD1FAFF) if form == 2 else (0, 0, 0)
    stored = (0x13579BDF, 0x2468ACE1) if form else (0x72BA408C, 0x72BA408C)
    if (row["form"], row["requested"], row["trips"], row["done"], row["flags"], row["mismatch"]) != (
            form, requested, requested, 1, 0, 0) or row["product"] != product:
        raise ValueError(f"{group['kind']} visit {order} has inconsistent trip or product markers")
    if row["data"] != (0xC52C694D, 0x13579BDF, 0x2468ACE1, *stored, 0x3AD396B2):
        raise ValueError(f"{group['kind']} visit {order} has inconsistent operands or guards")
    base = row["opening"][2]
    age = [delta(stamp, base) for stamp in (row["entry"], row["terminal"], row["drain"], row["closing"][0])]
    if not 0 < age[0] < age[1] < age[2] < age[3]:
        raise ValueError(f"{group['kind']} visit {order} has inconsistent cut order")
    if any(not 0 < delta(y, x) < (1 << 31) for triple in (row["opening"], row["closing"])
           for x, y in zip(triple, triple[1:])):
        raise ValueError(f"{group['kind']} visit {order} has unordered Count triplets")
    if row["clocks"]:
        clocks, left, right = triplets(row["opening"] + row["closing"])
        if (clocks, (left, right)) != (row["clocks"], row["half"]):
            raise ValueError(f"{group['kind']} visit {order} has inconsistent Count halves")

    original = group["before"]["ri_refresh"] & ~BANK
    if group["kind"] == "early":
        if any((value & ~BANK) != original for value in row["refresh"][:2]):
            raise ValueError("Early measurement changed the RI refresh configuration")
        if any(row["guard"]) or any(row["resume"]):
            raise ValueError("Early measurement contains a late pause guard")
        return
    before, end, restored = row["refresh"]
    lower, upper, opened, written = row["guard"]
    expected = original & ~AUTO if group["kind"] == "paused" else original
    if not row["clocks"] or before != (expected | BANK) or end & ~BANK != expected or restored & ~BANK != original:
        raise ValueError("Late measurement did not realize its refresh and Count plan")
    if not 0 < delta(upper, lower) <= delta(opened, lower) < 512 or delta(written, lower) > 600:
        raise ValueError("Invalid late guard bracket")
    if not delta(written, opened) <= delta(row["opening"][2], opened) < delta(row["resume"][0], opened):
        raise ValueError("Late launch is outside the guarded interval")
    if group["kind"] == "paused" and delta(row["resume"][1], opened) > 140625:
        raise ValueError("Late refresh pause exceeded three milliseconds")


def check(packet):
    if packet["flags"] or len(packet["groups"]) != 3 or not passing_result(packet["mailbox"]):
        raise ValueError(f"EIT1 guest did not complete all epochs ({packet['flags']:#x})")
    status0, status1, compare0, compare1, ri0, ri1, h0, h1, leap0, leap1 = packet["restore"]
    if (status0, compare0, ri0 & ~BANK, h0, leap0) != (status1, compare1, ri1 & ~BANK, h1, leap1):
        raise ValueError("EIT1 did not restore guest state")
    reverse = packet["profile"] == PROFILES[1]
    for group in packet["groups"]:
        if (group["flags"] or group["magic"] != 0x45495431 or group["profile"] != packet["profile"] or
                len(group["rows"]) != VISITS):
            raise ValueError(f"Incomplete {group['kind']} epoch")
        a, b = group["before"], group["after"]
        if (a["sp"] ^ b["sp"]) & ~SP_IO_FULL or any(a[key] != b[key] for key in
                ("ri_select", "vi", "horizontal", "leap", "v_start", "pc", "pi")):
            raise ValueError(f"{group['kind']} lost its initial fixture state")
        if (a["ri_refresh"] ^ b["ri_refresh"]) & ~BANK or not a["sp"] & 1 or (
                a["sp_full"] or b["sp_full"] or a["sp_busy"] or b["sp_busy"] or a["pi"] & 3 or a["vi"] & 3):
            raise ValueError(f"{group['kind']} fixture is not idle")
        if group["kind"] == "early":
            if a["ri_select"] or not 0 < group["first"] <= group["selector_entry"] <= a["count"]:
                raise ValueError("Missing pre-training loader entry witness")
        elif (a["vi"], a["horizontal"], a["leap"], a["v_start"]) != (0, 0x7FF, 0x07FF07FF, 0x03FF0000):
            raise ValueError("Invalid late horizontal waveform")
        for i, row in enumerate(group["rows"]):
            validate_row(row, group, VISITS - 1 - i if reverse else i)


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def slopes(group):
    rows = {(r["form"], r["requested"]): r for r in group["rows"]}
    output = {}
    for index, form in enumerate(FORMS):
        for begin, end in ((8, 128), (128, 192), (8, 192)):
            a, b = rows.get((index, begin)), rows.get((index, end))
            if a is None or b is None:
                continue
            change = difference(b["body_cpu"], a["body_cpu"])
            output[form, begin, end] = [Fraction(x, end - begin) for x in change]
    return output


def annotate(packet):
    by_kind = {}
    for group in packet["groups"]:
        for row in group["rows"]:
            if row["done"]:
                measure(row, group)
        if len(group["rows"]) == VISITS and all(r["done"] for r in group["rows"]):
            by_kind[group["kind"]] = slopes(group)
    early = by_kind.get("early", {})
    packet["slopes"] = [
        dict(kind=kind, form=k[0], from_trips=k[1], to_trips=k[2], cpu_per_trip=list(map(str, value)),
             early_minus_late_per_3072_ops=list(map(str, [192 * x for x in difference(early[k], value)]))
             if kind != "early" and k in early else None)
        for kind, values in by_kind.items() for k, value in values.items()
    ]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true", help="require the complete invariant-only guest grade")
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        try:
            packet = decode(path.read_bytes())
            if args.check:
                check(packet)
            annotate(packet)
            packets.append(dict(path=str(path), **packet))
        except (ValueError, OSError) as error:
            parser.error(f"{path}: {error}")
    json.dump({"packets": packets}, sys.stdout, indent=2)
    print()


if __name__ == "__main__":
    main()
