#!/usr/bin/env python3
"""Decode #1457 SLE1 no-store IMEM loop apertures around the fitted refresh edge."""

import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_ifetch_sp_fetch_isolation import interaction_slot
from check_ifetch_sp_local_strobe import (GROUP, HEADER, LOOP_EDGE_SLOT, MARK, MARKERS, VISIT, delta,
                                        fit_group, loop_edge_grade, read_group, triplets)
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

PROFILES = (0x6C, 0x70)
DWELLS = 10
REPEATS = 10
SWEEP = 4 * DWELLS * REPEATS
VISITS = SWEEP + 6
PERIOD = (4096 * 963 + 500) // 1000
TARGETS = (4658, 4677, 4678, 4679, 4680, 4681)


def plan(index):
    phase = 3 * (index % 2)
    quiet = index >= SWEEP
    if quiet:
        length = (16, 31, 32)[(index - SWEEP) // 2]
        return phase, length, 384 if length == 16 else 144, quiet
    return phase, 31 + index // 2 % 2, 372 + 3 * (index // 4 % DWELLS), quiet


def project(row, index, group, clock, line, check, version=1):
    phase, length, age, quiet = plan(index)
    total, opening_half, closing_half = triplets(row["opening"] + row["closing"])
    opening = row["opening"][2]
    realized = 2 * (delta(opening, group["origin"]) % 3) + opening_half
    if (row["length"], row["phase"], row["lead"], row["arm"], row["pc"], row["source"], row["clocks"], row["line"]) != (
            length, phase, phase, 0, 0xA4001800, 0xA4000200, total, line) or realized != phase:
        raise ValueError(f"SLE1 visit {row['index']} departed from the fixed launch plan")
    q = 4 * (delta(opening, group["fit_base"]) - line * group["period"]) + 2 * opening_half
    edge = tuple(x - q for x in clock.at(line))
    if check and not row["guest_edge"][0] <= edge[0] <= edge[1] <= row["guest_edge"][1]:
        raise ValueError(f"SLE1 visit {row['index']} falls outside its guest fit")
    if check and quiet and (edge[0] <= 2 * total or total != 632 + 210 * length):
        raise ValueError(f"SLE1 visit {row['index']} failed its quiet timing control")

    intervals = (delta(row["entry"], opening), delta(row["terminal"], row["entry"]),
                 delta(row["padding"], row["terminal"]), delta(row["closing"][0], row["padding"]))
    grade = loop_edge_grade(edge, phase, length, row["arm"], row["pc"], group["horizontal"], total, intervals)
    if check and version >= 2 and grade is False:
        raise ValueError(f"SLE1 visit {row['index']} missed the slot {LOOP_EDGE_SLOT} timing")
    expected = (44 if phase == 0 else 45, 120 + 105 * length, 150, 2 if phase == 0 else 1)
    return dict(**row, quiet=quiet, programmed_bank_age=age, opening_half=opening_half, closing_half=closing_half,
                entry_body_padding_return_count=intervals,
                entry_body_padding_return_residual=[x - y for x, y in zip(intervals, expected, strict=True)],
                excess_cpu=total - (632 + 210 * length),
                strobe_interval_half_cpu=[str(x) for x in edge], edge_cpu=[float(x / 2) for x in edge],
                rcpslot=interaction_slot(*edge), candidate_slots=list(range(edge[0] // 3, edge[1] // 3 + 1)),
                slot_4678_grade=grade)


def decode(data, check):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1457, "SLE1"):
            raise ValueError("Expected #1457 SLE1 mailbox")
    if len(data) != HEADER.size + GROUP.size + VISIT.size * VISITS + MARK.size * MARKERS:
        raise ValueError("Unexpected SLE1 packet length")
    _, version, profile, flags, elapsed, groups, *state = HEADER.unpack_from(data)
    if data[:4] != b"SLE1" or version not in (1, 2) or profile not in PROFILES or groups > 1 or (
            mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid SLE1 packet header")
    packet = dict(version=version, profile=profile, flags=flags, elapsed=elapsed, state=state, mailbox=mailbox)
    if check and (groups != 1 or flags or state[4:6] != state[6:8] or state[8:] != [0, 0x03FF0000]
                  or mailbox and not passing_result(mailbox["result"])):
        raise ValueError(f"SLE1 selector {profile:#x} failed with {flags:#x}")
    if not groups:
        return packet

    group = read_group(data[HEADER.size:], VISITS)
    packet["group"] = group
    if check and (group["horizontal"] != 4095 or group["period"] != PERIOD or group["flags"] or
                  any(r["flags"] for r in group["visits"])):
        raise ValueError("SLE1 group failed its setup or measurement checks")
    for row in group["visits"]:
        off = HEADER.size + GROUP.size + VISIT.size * row["index"]
        words = VISIT.unpack_from(data, off)
        row.update(primer=words[18], guard_ledger=words[19], vi=words[23], done=words[24])
        if check and (row["primer"] != 0x9B6239D5 or row["guard_ledger"] != 0xBE5819F3
                      or not row["done"] or row["vi"]):
            raise ValueError(f"SLE1 visit {row['index']} lost its setup witness")
    try:
        clock, lines = fit_group(group, VISITS)
        group["fitted"] = [project(row, VISITS - 1 - i if profile == PROFILES[1] else i, group, clock, line, check, version)
                           for i, (row, line) in enumerate(zip(group["visits"], lines, strict=True))]
        group["clock"] = clock.report()
    except ValueError as exc:
        if check:
            raise
        group["fit_error"] = str(exc)
    return packet


def selected_slots(packets):
    resolved = defaultdict(list)
    unresolved = []
    for p in packets:
        for r in p.get("group", {}).get("fitted", []):
            if r["quiet"] or not any(k in TARGETS for k in r["candidate_slots"]):
                continue
            fields = ("index", "phase", "length", "edge_cpu", "strobe_interval_half_cpu",
                      "candidate_slots", "excess_cpu", "entry_body_padding_return_residual")
            item = dict(profile=p["profile"], **{key: r[key] for key in fields})
            if r["rcpslot"] is None:
                unresolved.append(item)
            else:
                resolved[r["length"], r["phase"], r["rcpslot"]].append(item)
    return dict(targets=TARGETS,
                resolved=[dict(length=n, phase=phase, slot=slot, visits=rows)
                          for (n, phase, slot), rows in sorted(resolved.items())],
                straddles=unresolved)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(path.read_bytes(), args.check) for path in args.packets]
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(dict(packets=packets, target_slots=selected_slots(packets)), indent=2))


if __name__ == "__main__":
    main()
