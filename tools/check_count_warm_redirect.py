#!/usr/bin/env python3
"""Decode UWR1 Count publication at a KSEG0/KSEG1 warm redirect."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">42I")
ROW = Struct(">33I")
HEADER_NAMES = """magic version stride expected complete flags profile elapsed
runner source target open_pc close_pc age source_size target_size""".split()
DEVICES = "vi beam horizontal vertical h_sync ai_status ai_len sp_status dp_status pi_status si_status mi refresh".split()
ROW_NAMES = """visit alias arm phase errors cycles entry target
count0 count1 open close count4 count5 inner late opening link delay destination route target_mark
ri_lo ri_hi ri_before ri_after source_before target_before runway_before source_after target_after runway_after done""".split()
ARMS = ("nop", "gap0", "gap1", "gap2", "gap3", "delay-count", "delay-witness")
METRICS = ("outer", "cycles", "entry_age", "inner_age", "inner_to_target")
PHASES = 6
HISTORY_ARMS = 8
HISTORY_REPEATS = 18


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2516, 0, "UWR1"):
            raise ValueError("expected the #2516 UWR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated UWR1 packet")
    vals = HEADER.unpack_from(raw)
    p = dict(zip(HEADER_NAMES, vals[:16], strict=True))
    rows = p["expected"]
    history = p["profile"] in (2, 3)
    expected = 2 * HISTORY_ARMS * HISTORY_REPEATS if history else 4 * PHASES * len(ARMS)
    header_bytes = HEADER.size + (4 if p["version"] == 2 else 0)
    if ((p["magic"], p["stride"], rows) != (0x55575231, ROW.size, expected)
            or p["version"] not in (1, 2) or p["profile"] not in (0, 1, 2, 3)
            or history and p["version"] != 2 or p["complete"] > rows
            or len(raw) != header_bytes + p["complete"] * ROW.size
            or mailbox is not None and mailbox["parameter"] != p["profile"]):
        raise ValueError("incorrect UWR1 layout")
    p.update(mailbox=mailbox, devices=[dict(zip(DEVICES, s, strict=True)) for s in (vals[16:29], vals[29:42])])
    p["rows"] = records = []
    p["origin"] = Struct(">I").unpack_from(raw, HEADER.size)[0] if p["version"] == 2 else None
    for i, words in enumerate(ROW.iter_unpack(raw[header_bytes:])):
        r = dict(zip(ROW_NAMES, words, strict=True))
        visit, step = divmod(i, rows // 2)
        reverse = bool(visit if history else visit ^ p["profile"])
        if history:
            prior = step % HISTORY_ARMS
            prior = HISTORY_ARMS - 1 - prior if visit else prior
            arm, phase, alias = 4, PHASES - 1, 1
            r.update(previous_alias=prior & 1, previous_runway=PHASES - 1 if prior & 2 else 0,
                     reinstall=bool(prior & 4))
        else:
            arm, cell = divmod(rows // 2 - step - 1 if reverse else step, PHASES * 2)
            phase, alias = divmod(cell, 2)
        if (r["visit"], r["arm"], r["phase"], r["alias"], r["entry"], r["target"]) != (
                visit, arm, phase, alias, p["source"] | (alias << 29), p["target"] + 20 - phase * 4):
            raise ValueError(f"incorrect UWR1 row {i}")
        r.update(sequence=i, name=ARMS[arm], reverse=reverse)
        if r["done"]:
            r.update(outer=delta(r["close"], r["open"]), entry_age=delta(r["opening"], r["open"]),
                     inner_age=delta(r["inner"], r["open"]) if arm else None,
                     inner_to_target=delta(r["opening"], r["inner"]) if arm else None,
                     ri_age=[delta(r["open"], r[k]) for k in ("ri_hi", "ri_lo")],
                     half=delta(r["count1"], r["count0"]) - 1)
            if history:
                r["opening_phase"] = (2 * (delta(r["open"], p["origin"]) % 3) + r["half"]) % 6
        records.append(r)
    return p


def contrasts(p):
    if p["profile"] >= 2:
        return
    cohorts = defaultdict(dict)
    for r in p["rows"]:
        if r["done"]:
            cohorts[r["visit"], r["phase"]][r["alias"], r["arm"]] = r
    for cells in cohorts.values():
        for (alias, arm), r in cells.items():
            targets = []
            if alias:
                targets.append(("uncached-minus-cached", 0, arm))
            if arm:
                targets.append(("minus-nop", alias, 0))
            if arm > 1:
                targets.append(("minus-gap0", alias, 1))
            for name, dst, base in targets:
                q = cells.get((dst, base))
                if q is None:
                    continue
                shared_ri = (r["ri_before"] == q["ri_before"] and
                             max(r["ri_age"][0], q["ri_age"][0]) <= min(r["ri_age"][1], q["ri_age"][1]))
                yield dict(kind=name, visit=r["visit"], phase=r["phase"], alias=alias, arm=arm,
                           matched=shared_ri, same_half=r["half"] == q["half"],
                           witnesses=[r["sequence"], q["sequence"]],
                           delta={k: r[k] - q[k] for k in METRICS if r[k] is not None and q[k] is not None})


def check(p):
    if p["complete"] != p["expected"] or p["flags"]:
        faults = [(r["sequence"], r["errors"]) for r in p["rows"] if r["errors"]]
        raise ValueError(f"UWR1 incomplete or failing, header flags {p['flags']:#x}, rows {faults[:24]}")
    for r in p["rows"]:
        if (r["errors"] or r["done"] != 1 or r["late"] != r["inner"] or r["link"] != r["entry"] + 24
                or r["destination"] != r["target"] or r["target_mark"] != 0x614D or r["route"] != 0x4C71
                or r["delay"] != (0x736A if r["name"] == "delay-witness" else 0x4C71)
                or r["ri_before"] != r["ri_after"] or r["entry_age"] > r["outer"]):
            raise ValueError(f"inconsistent UWR1 witnesses in row {r['sequence']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for file in args.packets:
        p = decode(file.read_bytes())
        if args.check:
            check(p)
        p["signed"] = list(contrasts(p))
        if args.json:
            print(json.dumps(p))
            continue
        print(f"{file}: {p['complete']}/{p['expected']} visits, flags={p['flags']:#x}")
        if p["profile"] >= 2:
            groups = defaultdict(Counter)
            for r in p["rows"]:
                if r["done"]:
                    key = (r["previous_alias"], r["previous_runway"], r["reinstall"], r["opening_phase"] % 3)
                    groups[key][r["cycles"]] += 1
            for key, counts in sorted(groups.items()):
                alias, runway, reinstall, residue = key
                print(f"  prior alias {alias} runway {runway}, reinstall {int(reinstall)}, "
                      f"residue {residue}: {dict(sorted(counts.items()))}")
            continue
        groups = defaultdict(list)
        for r in p["rows"]:
            if r["done"]:
                groups[r["alias"], r["name"]].append(r)
        for (alias, arm), rows in sorted(groups.items()):
            bands = {m: (min(values), max(values)) for m in METRICS
                     if (values := [r[m] for r in rows if r[m] is not None])}
            print(f"  {'KSEG1' if alias else 'KSEG0'} {arm} {bands}")


if __name__ == "__main__":
    main()
