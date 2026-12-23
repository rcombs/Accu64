#!/usr/bin/env python3
"""Decode #33 IPR1 and compare fixed-slot primer and row witnesses."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_uncached_train_primer import delta
from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">22I")
ROW = Struct(">45I")
GAPS = (0, 1, 2, 4, 8, 12, 16, 256)
CONTROL_GAPS = (0, 16, 256)
PORTS = (0xA01BD028, 0xA01BA428, 0xA0222028)
PLACEMENTS = ("same-bank", "same-row", "other-bank")
ARMS = ("register-control", "witness-A", "witness-B")
SHAPES = ([(0, stores, gap) for gap in GAPS for stores in (1, 4)]
          + [(place, stores, gap) for place in (1, 2) for gap in CONTROL_GAPS for stores in (1, 4)]
          + [(0, 0, gap) for gap in (0, 256)])
SCHEDULE = [(phase, *shape, arm, 384) for phase in range(6) for shape in SHAPES for arm in range(3)]
REFRESH_SCHEDULE = [(phase, 0, stores, 0, arm, lead) for phase in range(6) for lead in (2796, 2810, 2824)
                    for stores in (0, 1) for arm in range(3)]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 33, "IPR1") or mailbox["parameter"] not in (7, 8):
            raise ValueError("Expected a #33 parameter 7 or 8 IPR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated IPR1 header")
    w = HEADER.unpack_from(raw)
    keys = "magic version expected count flags duration stride code primer_pc witness_pc primer reset_local reset_other origin".split()
    packet = dict(zip(keys, w[:len(keys)], strict=True), video=w[14:], mailbox=mailbox)
    version = packet["version"]
    schedule = REFRESH_SCHEDULE if version == 2 else SCHEDULE
    if (packet["magic"] != 0x49505231 or version not in (1, 2) or (mailbox and mailbox["parameter"] != version + 6) or
            (packet["expected"], packet["stride"]) != (2 * len(schedule), ROW.size) or packet["count"] > packet["expected"] or
            len(raw) != HEADER.size + packet["count"] * ROW.size):
        raise ValueError("Unexpected IPR1 layout or packet size")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(index, len(schedule))
        expected = schedule[-1 - slot if visit else slot]
        visit_word, place, stores, gap, arm, phase, flags = w[31:38]
        lead = delta(w[8], w[7])
        if visit_word != visit or (phase, place, stores, gap, arm) != expected[:5] or w[0] != PORTS[place] or (
                not flags and lead != expected[5]):
            raise ValueError(f"Unexpected IPR1 arm at row {index}")
        origin, edge = w[3], w[6:8]
        stamp = w[9:18]
        half = delta(stamp[1], stamp[0]) - 1
        relative = 2 * delta(stamp[2], origin) + half
        # The runway before the first store slot is register-only.
        prefix = 261 - gap - max(1, stores)
        launch = [2 * delta(stamp[2], edge[1]) + half + prefix - 1,
                  2 * delta(stamp[2], edge[0]) + half + prefix] if not flags else None
        witness = w[18:24]
        witness_phase = (2 * delta(witness[2], origin) + delta(witness[1], witness[0]) - 1) % 6
        primer_phase = ((2 * delta(stamp[5], origin) + delta(stamp[4], stamp[3])) % 6
                        if gap >= 9 and not flags else None)
        rows.append(dict(index=index, visit=visit, placement=PLACEMENTS[place], stores=stores, lead=expected[5],
                         gap=gap, arm=ARMS[arm], phase=phase, flags=flags, port=w[0], witness_port=w[1],
                         gate_phase=w[2], origin=origin, ri=w[4:6], edge=edge, gate=w[8], stamps=stamp,
                         opening_phase=relative % 6 if not flags else None, launch=launch,
                         primer_phase=primer_phase, witness_phase=witness_phase if not flags else None,
                         witness_stamps=witness, primer_value=w[24], witness_value=w[25], resets=w[26:28],
                         ri_after=w[28:31], combined=w[38], direct=w[39], witness_clocks=w[40], backing=w[41:45]))
    packet["rows"] = rows
    return packet


def contrasts(rows):
    groups = defaultdict(dict)
    for row in rows:
        if row["flags"] or row["launch"] is None:
            continue
        key = tuple(row[name] for name in ("visit", "phase", "placement", "stores", "gap", "lead"))
        groups[key][row["arm"]] = row
    result = []
    for (visit, phase, placement, stores, gap, lead), group in groups.items():
        if len(group) != 3:
            continue
        sham, a, b = (group[arm] for arm in ARMS)
        launch = (max(row["launch"][0] for row in group.values()), min(row["launch"][1] for row in group.values()))
        if launch[0] > launch[1] or len({row["ri"][1] for row in group.values()}) != 1:
            continue
        result.append(dict(visit=visit, phase=phase, placement=placement, stores=stores, gap=gap, lead=lead,
                           launch=launch, rows=[sham["index"], a["index"], b["index"]],
                           extra_a=a["combined"] - sham["combined"], extra_b=b["combined"] - sham["combined"],
                           witness_a=a["witness_clocks"], witness_b=b["witness_clocks"],
                           sham_witness=sham["witness_clocks"]))
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")
    pairs = contrasts(packet["rows"])
    if args.json:
        args.json.write_text(json.dumps(dict(packet=packet, matched=pairs), indent=2) + "\n")
    print(f"IPR1 {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}, {len(pairs)} matched groups")
    if failures := Counter(r["flags"] for r in packet["rows"] if r["flags"]):
        print("Row error masks", dict(failures))
    for place in PLACEMENTS:
        selected = [p for p in pairs if p["placement"] == place]
        if selected:
            for key in ("extra_a", "witness_a", "witness_b", "sham_witness"):
                values = [p[key] for p in selected]
                print(f"{place} {key} {min(values)}–{max(values)} CPU clocks")
    return int(args.check and (packet["flags"] or packet["count"] != packet["expected"] or 3 * len(pairs) != packet["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
