#!/usr/bin/env python3
"""Decode the output-victim cuts before and through the next LWC1."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_cop1_pack_scope import CLEAN, OUTPUT_DIRTY, intersection, unpack_trial
from check_icache_index_restart import cycles, launch_phase, relative
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s20I")
ROW = Struct(">42I")
PADS = (0, 3, 6, 9, 12, 18, 27)
CUTS = ("before", "through", "two rows", "original")
COMPLETION = (3, 4, 1, 1)


def schedule(profile):
    cuts = (*product(PADS, range(3)), (0, 3))
    cells = tuple(product(cuts, range(6), range(2), (CLEAN, OUTPUT_DIRTY)))
    for visit in range(2):
        reverse = bool(visit) != (profile == 8)
        for (pad, cut), phase, worker, state in reversed(cells) if reverse else cells:
            yield visit, pad, cut, phase, worker, state


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (796, 0, "CPN1"):
            raise ValueError("Expected the #796 CPN1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated CPN1 header")
    (magic, version, profile, expected, complete, flags, elapsed, origin, target, donor, code,
     body_a, body_b, busy_a, busy_b, ai_a, ai_b, store_a, store_b, load_a, load_b) = HEADER.unpack_from(data)
    plan = tuple(schedule(profile))
    if magic != b"CPN1" or version not in (1, 2) or profile not in (7, 8) or expected != len(plan) or (
            complete > expected or len(data) != HEADER.size + complete * ROW.size or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect CPN1 layout or selection")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        r = unpack_trial(words[:14])
        visit, length, clock_origin, lead, done, lo, hi, before, after, prime, fcsr = words[14:25]
        pad, cut, loaded = words[39:42]
        if (visit, pad, cut, r["phase"], r["schedule"], r["state"]) != plan[i]:
            raise ValueError(f"Unexpected CPN1 visit at row {i}")
        valid = done and not r["bad"]
        if valid and (length != 2 or lead != 192 or clock_origin != origin or fcsr != r["fcsr"] or
                      words[25:31] != tuple(r["stamps"]) or cycles(r["stamps"]) != r["clocks"] or
                      launch_phase(r["stamps"][:3], origin) != r["phase"] or done != COMPLETION[cut]):
            raise ValueError(f"Inconsistent CPN1 clocks or cut at row {i}")
        opening = r["stamps"][2]
        half = r["phase"] & 1
        r.update(index=i, visit=visit, pad=pad, cut=cut, loaded=loaded, done=done, ri=[before, after],
                 bank_edge=[lo, hi], prime=prime, tags_before=words[31:35], tags_after=words[35:39],
                 opening_age=[2 * relative(opening, hi) + half, 2 * relative(opening, lo) + half + 1] if valid else None)
        rows.append(r)
    return dict(magic="CPN1", version=version, profile=profile, expected=expected, complete=complete,
                flags=flags, elapsed=elapsed, origin=origin, target=target, donor=donor, code=code,
                body=[body_a, body_b], store=[store_a, store_b], second=[load_a, load_b], busy=[busy_a, busy_b],
                ai=[ai_a, ai_b], mailbox=mailbox, rows=rows)


def contrasts(packet):
    cells = defaultdict(dict)
    for row in packet["rows"]:
        if row["opening_age"]:
            key = tuple(row[k] for k in ("visit", "pad", "cut", "schedule", "phase"))
            cells[key][row["state"]] = row
    for key, cell in cells.items():
        clean, dirty = cell.get(CLEAN), cell.get(OUTPUT_DIRTY)
        if not (clean and dirty):
            continue
        lo, hi = intersection((clean["opening_age"], dirty["opening_age"]))
        visit, pad, cut, worker, phase = key
        yield dict(visit=visit, pad=pad, cut=cut, schedule=worker, phase=phase, matched=lo <= hi,
                   ages=[lo, hi], clean=clean["clocks"], dirty=dirty["clocks"],
                   delta=dirty["clocks"] - clean["clocks"], rows=[clean["index"], dirty["index"]])


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"]:
        failures = [(r["index"], r["bad"]) for r in packet["rows"] if r["bad"]]
        raise ValueError(f"CPN1 fixture flags {packet['flags']:#x}, rows {failures[:16]}")
    if packet["mailbox"]:
        kind, result, lo, hi = packet["mailbox"]["result"]
        if kind not in (1, 8) or not relative(lo, 0) <= relative(result, 0) <= relative(hi, 0):
            raise ValueError("CPN1 guest verdict failed")
    pairs = list(contrasts(packet))
    if 2 * len(pairs) != packet["expected"] or not all(p["matched"] for p in pairs):
        raise ValueError("Unmatched CPN1 openings")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
        pairs = list(contrasts(packet))
        print(f"CPN1 {packet['profile']} {packet['complete']}/{packet['expected']} visits, "
              f"flags {packet['flags']:#x}, result {packet['mailbox'] and packet['mailbox']['result']}")
        for label in ("body", "store", "second"):
            print(label, ", ".join(hex(pc) for pc in packet[label]))
        groups = defaultdict(list)
        for p in pairs:
            groups[p["schedule"], p["pad"], p["cut"]].append(p)
        for (worker, pad, cut), group in sorted(groups.items()):
            values = [p["clean"] for p in group]
            deltas = [p["delta"] for p in group]
            print("spaced" if worker else "tight", f"pad {pad:2d} {CUTS[cut]:8s}",
                  f"clean {min(values)}–{max(values)}", f"dirty minus clean {min(deltas):+}…{max(deltas):+}",
                  f"matched {sum(p['matched'] for p in group)}/{len(group)}")
        if args.json:
            args.json.write_text(json.dumps(dict(packet=packet, pairs=pairs), indent=2) + "\n")
        if args.check:
            check(packet)
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
