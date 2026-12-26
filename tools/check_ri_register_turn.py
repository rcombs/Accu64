#!/usr/bin/env python3
"""Decode RUT1 quiet uncached-ring and register-return scopes."""

import argparse
import json
from pathlib import Path
from struct import Struct

from raw_text import unwrap
from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">40I")
ROW = Struct(">37I")
FIELDS = ("magic version parameter flags count expected stride elapsed code port_pc resident "
          "ring origin ri_before select_before ri_after select_after busy_before busy_after").split()
PLACEMENTS = ("stock", "post3", "pre1", "pre2", "pre3", "split0", "split1", "split2")
CUTS = ("before", "load", "use", "one", "two", "four")
PORTS = ("refresh", "select", "resident")
LEADS = (160, 288)
PHASES = range(6)
MASK = (1 << 32) - 1


def schedule(parameter, leads=LEADS):
    if parameter == 0:
        return [("stock", cut, phase, lead, "refresh", bank)
                for cut in CUTS for phase in PHASES for lead in leads for bank in range(2)]
    cells = [(placement, cut, phase, lead, port, bank ^ (parameter == 2))
             for placement in PLACEMENTS for cut in CUTS for phase in PHASES
             for bank, lead in enumerate(leads) for port in PORTS]
    return list(reversed(cells)) if parameter == 2 else cells


def read(words):
    return dict(lo=words[0], hi=words[1], word=words[2])


def edge(words):
    return dict(previous=read(words[:3]), next=read(words[3:6]))


def half(stamps):
    return ((stamps[1] - stamps[0]) & MASK) - 1


def decode(payload):
    payload = unwrap(payload)
    mailbox = None
    if payload.startswith(b"ASMB"):
        mailbox, payload = mailbox_decode(payload)
    if len(payload) < HEADER.size:
        raise ValueError("short RUT1 header")
    h = HEADER.unpack_from(payload)
    header = dict(zip(FIELDS, h))
    plan = schedule(header["parameter"], (128, 288) if header["version"] == 1 else LEADS)
    if (header["magic"] != 0x52555431 or header["version"] not in (1, 2) or
            header["parameter"] not in (0, 1, 2) or header["stride"] != ROW.size or
            header["expected"] != len(plan) or header["count"] > len(plan) or
            len(payload) != HEADER.size + header["count"] * ROW.size):
        raise ValueError("unsupported RUT1 capture")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4002, header["parameter"], 0):
        raise ValueError("RUT1 mailbox selection mismatch")
    header.update(magic="RUT1", saved=h[19:26], active=h[26:33], restored=h[33:40])
    rows = []
    for cell, w in zip(plan, ROW.iter_unpack(payload[HEADER.size:])):
        placement, cut, phase, lead, port, bank = cell
        stage, opening, closing = w[0], w[1:4], w[4:7]
        row = dict(index=len(rows), placement=placement, cut=cut, phase=phase, lead=lead, port=port,
                   bank=bank, stage=stage, opening=opening, closing=closing, pointer=w[7],
                   value=w[8], used=w[9], changes=w[10], left=w[11], tags=w[12:14],
                   pre=[edge(w[14:20]), edge(w[20:26])], initial=read(w[26:29]),
                   post=edge(w[29:35]), flags=w[35], clocks=w[36])
        if stage == 2:
            anchor = row["pre"][-1]
            row.update(open_half=half(opening), close_half=half(closing),
                       actual_phase=2 * (((opening[2] - header["origin"]) & MASK) % 3) + half(opening),
                       open_age=[(opening[2] - stamp) & MASK
                                 for stamp in (anchor["next"]["hi"], anchor["previous"]["lo"])],
                       post_age=(row["initial"]["hi"] - anchor["previous"]["lo"]) & MASK)
        rows.append(row)
    return dict(header=header, mailbox=mailbox, rows=rows)


def contrasts(rows):
    keys = ("placement", "cut", "phase", "lead", "port", "bank")
    results = {tuple(r[k] for k in keys): r for r in rows if r["stage"] == 2 and not r["flags"]}
    for key, row in results.items():
        place, cut, phase, lead, port, bank = key
        comparisons = []
        if cut != "before":
            prior = {"load": "before", "use": "load", "one": "use", "two": "one", "four": "two"}[cut]
            comparisons.append((prior, (place, prior, phase, lead, port, bank)))
        if port != "resident":
            comparisons.append(("resident", (place, cut, phase, lead, "resident", bank)))
        if port == "refresh":
            comparisons.append(("select", (place, cut, phase, lead, "select", bank)))
        if place.startswith("pre"):
            comparisons.append(("post3", ("post3", cut, phase, lead, port, bank)))
        if place.startswith("split"):
            adjacent = "post3" if place == "split0" else "pre" + place[-1]
            comparisons.append((adjacent, (adjacent, cut, phase, lead, port, bank)))
        for treatment, control_key in comparisons:
            if control_key in results:
                control = results[control_key]
                overlap = max(row["open_age"][0], control["open_age"][0]) <= min(
                    row["open_age"][1], control["open_age"][1])
                yield dict(row=row["index"], control=control["index"], treatment=treatment,
                           delta=row["clocks"] - control["clocks"], overlap=overlap)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete fixture and a passing guest row")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = list(contrasts(report["rows"]))
        print(json.dumps(report, indent=2))
        if args.check:
            h, mailbox = report["header"], report["mailbox"]
            if h["flags"] or h["count"] != h["expected"] or any(r["flags"] for r in report["rows"]):
                raise ValueError("incomplete or invalid RUT1 fixture")
            if mailbox:
                kind, value, lo, hi = mailbox["result"]
                if kind not in (1, 8) or not lo <= value <= hi:
                    raise ValueError("RUT1 guest row did not pass")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
