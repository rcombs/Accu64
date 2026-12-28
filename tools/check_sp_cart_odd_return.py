#!/usr/bin/env python3
"""Decode SOR1 store-adjacency and integer-consumer PI latency contrasts."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_ifetch_sp_adjacent_cart import ROW, TIMING, check_rows, decode_row, interaction
from check_ifetch_sp_copy import PI_TIMING, aperture
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s54I")
GEOMETRY = (
    (0, "sw-before", 0xA4001800, 4),
    (3, "delay-sw-before", 0xA4001800, 4),
    (4, "sw-after", 0xA4000800, 5),
    (5, "sw-after-gap", 0xA4000800, 5),
    (6, "use-next", 0xA4000800, 2),
    (7, "use-after-gap", 0xA4000800, 2),
)
CELL = ("pc", "geometry", "count", "phase")
LAT_PAIRS = ((0x41, 0x40), (0x43, 0x42), (0x42, 0x40), (0x43, 0x41))


def schedule(profile):
    if profile not in (0, 1, 2, 3):
        raise ValueError("Unknown SOR1 selector")
    compact = profile in (0, 3)
    plan = [(lat, number, name, site ^ (0x1000 if other else 0), count, phase, arm)
            for lat, other in product(range(0x40, 0x44), (False,) if compact else (False, True))
            for number, name, site, arms in GEOMETRY
            for count, phase, arm in product((1,) if compact else (1, 4),
                                             range(1 if compact else 2 if other else 6), range(arms))]
    return plan[::-1] if profile == 2 else plan


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    (magic, version, profile, expected, complete, flags, stride, runner, origin, hsync, ri,
     *words) = HEADER.unpack_from(data)
    plan = schedule(profile)
    if (magic != b"SOR1" or version != 1 or expected != len(plan) or complete > expected
            or stride != ROW.size or runner != 0x801ea000 or words[8] != 512
            or len(data) != HEADER.size + complete * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4055, profile, 0)):
        raise ValueError("Invalid SOR1 header, size, or selector")
    cart, first, page, armed = words[6:10]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        lat, number, name, site, count, phase, arm = plan[i]
        if w[:5] != (site, phase, cart, count, arm) or w[30] != number:
            raise ValueError(f"SOR1 visit {i} differs from its fixed schedule")
        rows.append(dict(decode_row(i, w, name), lat=lat))
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, origin=origin,
                hsync=hsync, ri=ri, status=words[:2], compare=words[2:4], busy=words[4:6],
                cart=cart, cart_first=first, page=page, armed=armed, pi_timing=(words[10:14], words[14:18],
                                                                            words[18:22]),
                identity=words[22:27], cart_scored=words[27], rows=rows,
                observed=[words[i:i+4] for i in range(28, 44, 4)],
                result=mailbox["result"] if mailbox else None)


def check(packet):
    saved, live, restored = packet["pi_timing"]
    ident = packet["identity"]
    cart = packet["cart"]
    if (packet["flags"] or packet["complete"] != packet["expected"] or any(packet["busy"])
            or packet["status"][0] != packet["status"][1] or packet["compare"][0] != packet["compare"][1]
            or not passing_result(packet["result"]) or not packet["armed"] or tuple(live) != PI_TIMING
            or saved != restored or not 0xb0000000 <= cart < 0xc0000000 or cart % packet["page"]
            or packet["cart_first"] >= 128 or packet["hsync"] != 3093 or not packet["ri"] & 0x20000
            or packet["cart_scored"] != ((ident[0], ident[3], ident[4]) == (0x53437632, 0x00020014, 2))
            or any(tuple(row) != (lat, *PI_TIMING[1:]) for lat, row in enumerate(packet["observed"], 0x40))):
        raise ValueError(f"SOR1 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    check_rows(packet)
    for rows in groups(packet["rows"], ("pc", "phase")).values():
        if aperture(rows) is None:
            raise ValueError("SOR1 has no common BANK opening for a site and phase")


def groups(rows, fields):
    cells = {}
    for row in rows:
        cells.setdefault(tuple(row[key] for key in fields), []).append(row)
    return cells


def differences(after, before):
    return {field: after[field] - before[field] for field in TIMING}


def analyze(rows):
    cells, contrasts, adjacency, slopes = [], [], [], []
    for cell, cohort in groups((row for row in rows if row["done"]), CELL).items():
        treatments = {lat: {row["arm"]: row for row in members}
                      for (lat,), members in groups(cohort, ("lat",)).items()}
        for lat, arms in sorted(treatments.items()):
            if not {"alu", "load"} <= arms.keys():
                continue
            if "independent" in arms:
                cells.append(dict(cell=cell, lat=lat, **interaction(arms.values())))
            else:
                cells.append(dict(cell=cell, lat=lat, bank_age=aperture(arms.values()),
                                  load=differences(arms["load"], arms["alu"])))
        for after, before in LAT_PAIRS:
            if after not in treatments or before not in treatments:
                continue
            a, b = treatments[after], treatments[before]
            for arm in sorted(a.keys() & b.keys()):
                contrasts.append(dict(cell=cell, arm=arm, lat=[after, before],
                                      bank_age=aperture((a[arm], b[arm])),
                                      delta=differences(a[arm], b[arm])))
    for (pc, count, phase, lat), cohort in groups(rows, ("pc", "count", "phase", "lat")).items():
        body = {geo: {row["arm"]: row for row in members}
                for (geo,), members in groups(cohort, ("geometry",)).items()}
        for first, gap, arm in (("use-next", "use-after-gap", "load"), ("sw-after", "sw-after-gap", "copy"),
                                ("sw-after", "sw-after-gap", "independent"),
                                ("sw-before", "delay-sw-before", "independent")):
            if not (first in body and gap in body and arm in body[first] and arm in body[gap]
                    and "alu" in body[first] and "alu" in body[gap]):
                continue
            a, b = body[first], body[gap]
            clean = (a[arm], a["alu"], b[arm], b["alu"])
            if not all(row["done"] for row in clean):
                continue
            delta = differences(differences(a[arm], a["alu"]), differences(b[arm], b["alu"]))
            adjacency.append(dict(pc=pc, count=count, phase=phase, lat=lat, body=[first, gap], arm=arm,
                                  bank_age=aperture(clean), delta=delta))
    for key, cuts in groups(contrasts, ("arm",)).items():
        by_cell = {(x["cell"], tuple(x["lat"])): x for x in cuts}
        for (cell, pair), four in by_cell.items():
            pc, geometry, count, phase = cell
            short = ((pc, geometry, 1, phase), pair)
            if count == 4 and short in by_cell:
                delta = differences(four["delta"], by_cell[short]["delta"])
                slopes.append(dict(cell=(pc, geometry, phase), arm=key[0], lat=pair,
                                   clocks_per_trip=delta["outer_clocks"] / 3))
    return dict(cells=cells, latency_contrasts=contrasts, adjacency=adjacency, slope_deltas=slopes)


def compare(a, b):
    fields = (*CELL, "arm", "lat")
    indexed = groups(b["rows"], fields)
    for row in a["rows"]:
        key = tuple(row[k] for k in fields)
        if key in indexed and row["done"] and indexed[key][0]["done"]:
            other = indexed[key][0]
            yield dict(key=key, bank_age=aperture((row, other)), delta=differences(row, other))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--compare", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        check(packet)
    packet["analysis"] = analyze(packet["rows"])
    if args.compare:
        packet["comparison"] = list(compare(packet, decode(args.compare.read_bytes())))
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
