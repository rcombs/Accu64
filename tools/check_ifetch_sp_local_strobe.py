#!/usr/bin/env python3
"""Fit the independent ROS1 clock and decode #1457 SCL1 fetch apertures."""

import argparse
import json
from collections import defaultdict
from pathlib import Path
from struct import Struct

from check_ifetch_sp_strobe import delta
from check_pi_read_admission import passing_result
from ros_slot_fit import Clock, compatible_slots
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">16I")
GROUP = Struct(">8I")
VISIT = Struct(">37I")
MARK = Struct(">53I")
ARMS = ("quiet IMEM", "IMEM ALU", "IMEM holdout", "DMEM ALU", "IMEM SW")
VISITS = 13 * len(ARMS)
MARKERS = 183
GROUP_SIZE = GROUP.size + VISITS * VISIT.size + MARKERS * MARK.size
PROFILE = (0x54, 0x58)
BANK = 0x10000
LOOP_EDGE_SLOT = 4678


def signed(n):
    return n - (1 << 32) if n & (1 << 31) else n


def triplets(stamps):
    a, b, c, d, e, f = stamps
    left, right = delta(b, a) - 1, delta(e, d) - 1
    valid = left in (0, 1) and right in (0, 1) and delta(c, a) == 4 and delta(f, d) == 3
    if not valid:
        raise ValueError("Invalid Count triplet")
    return 2 * delta(d, c) + right - left, left, right


def read_visit(words, index):
    pc, phase, source, length, arm, flags, clocks = words[:7]
    return dict(index=index, pc=pc, phase=phase, source=source, length=length, arm=arm, flags=flags,
                clocks=clocks, opening=words[7:10], closing=words[10:13], bank=words[13:15],
                ri=words[15:17], entry=words[20], terminal=words[25], padding=words[21],
                checksum=words[22], sp=words[26:28], pi=words[28:30], after=words[30:33],
                lead=words[33], line=words[34], guest_edge=(signed(words[35]), signed(words[36])))


def read_marker(words, index):
    return dict(pre=[words[i:i + 3] for i in range(0, 12, 3)], post=[words[i:i + 3] for i in range(12, 21, 3)],
                confirm=[words[i:i + 3] for i in range(21, 27, 3)], stamps=words[27:33], prime=words[33:36],
                value=words[36], tag=words[37:39], forecast=words[39], stage=words[40], origin=words[41],
                phase=words[42], bank=words[44], offset=signed(words[45]), period=words[52], withheld=index % 5 == 4)


def read_group(data, expected_visits=VISITS):
    horizontal, period, origin, fit_base, ri, count, num_markers, flags = GROUP.unpack_from(data)
    if count > expected_visits or num_markers > MARKERS:
        raise ValueError("Invalid SCL1 count")
    visit_start = GROUP.size
    marker_start = visit_start + expected_visits * VISIT.size
    visits = [read_visit(VISIT.unpack_from(data, visit_start + i * VISIT.size), i) for i in range(count)]
    markers = [read_marker(MARK.unpack_from(data, marker_start + i * MARK.size), i) for i in range(num_markers)]
    return dict(horizontal=horizontal, period=period, origin=origin, fit_base=fit_base, ri=ri, count=count,
                flags=flags, visits=visits, markers=markers)


def constraint(marker, line, base, period):
    total, half, _ = triplets(marker["stamps"])
    residue = marker["phase"] % 3
    prior = marker["pre"][-1][1]
    changed = bool((marker["value"] ^ prior) & BANK)
    retained = not (marker["confirm"][0][1] ^ prior) & BANK
    extra = total - 25 - (residue == 1)
    choices = compatible_slots(residue, extra, changed)
    if len(choices) != 1 or retained != (not changed and extra == 3):
        raise ValueError(f"Marker has no qualified ROS1 return slot (extra {extra}, BANK {changed}, retained {retained})")
    lo, hi = choices[0]
    stamp = 4 * (delta(marker["stamps"][0], base) - line * period) + 2 * (half + 9) + (residue == 1) - (residue == 2)
    return line, None if hi is None else stamp - hi, None if lo is None else stamp - lo


def fit_group(group, expected_visits=VISITS):
    visits, markers = group["visits"], group["markers"]
    if len(visits) != expected_visits or len(markers) != MARKERS:
        raise ValueError(f"Incomplete group with {len(visits)} visits and {len(markers)} markers")
    base, period = group["fit_base"], group["period"]
    previous, line = base, 0

    def label(count):
        nonlocal previous, line
        gap = delta(count, previous)
        steps = (gap + period // 2) // period
        if abs(gap - steps * period) > 384:
            raise ValueError(f"Unresolved opportunity ordinal at {count:08x}")
        line += steps
        previous = count
        return line

    training, held, lines = [], [], []
    index = 0
    for i, row in enumerate(visits):
        lines.append(label(row["bank"][1]) + 1)
        label(row["after"][1])
        end = (i + 1) * MARKERS // expected_visits
        for n in range(index, end):
            mark = markers[n]
            if not mark["stage"]:
                raise ValueError(f"Marker {n} incomplete")
            for edge in mark["pre"]:
                label(edge[2])
            target = line + 1
            item = constraint(mark, target, base, period)
            (held if mark["withheld"] else training).append(item)
            for edge in mark["post"]:
                label(edge[2])
        index = end

    clock = Clock(training)
    for n, lo, hi in held:
        a, b = clock.at(n)
        if lo is not None and b < lo or hi is not None and a > hi:
            raise ValueError(f"Withheld marker at {n} outside the clock projection")
    return clock, lines


def loop_edge_grade(edge, phase, length, arm, pc, horizontal, total, intervals):
    """Grade only a fully resolved copy of the physical 32-trip arm."""
    if (horizontal, pc, arm, length) != (4095, 0xA4001800, 0, 32) or phase not in (0, 3):
        return None
    if edge[0] // 3 != LOOP_EDGE_SLOT or edge[1] // 3 != LOOP_EDGE_SLOT:
        return None
    expected = (44, 3481, 149, 2) if phase == 0 else (45, 3480, 150, 1)
    return total == 7352 and intervals == expected


def fit_visit(row, index, horizontal, base, origin, period, line, clock, check, version=1):
    phase, length, arm = row["phase"], row["length"], row["arm"]
    lead, treatment = divmod(index, len(ARMS))
    expected_length = 16 if treatment == 0 else (31 if horizontal == 4095 else 24) + (treatment == 2)
    total, opening_half, closing_half = triplets(row["opening"] + row["closing"])
    opening = row["opening"][2]
    if (total != row["clocks"] or phase != 2 * (delta(opening, origin) % 3) + opening_half
            or phase != 3 * lead % 6 or row["lead"] != 3 * lead or row["line"] != line
            or length != expected_length or arm != (2 if treatment == 4 else 0)
            or row["pc"] != (0xA4000800 if treatment == 3 else 0xA4001800)):
        raise ValueError(f"Visit {row['index']} differs from the fixed plan")
    q = 4 * (delta(opening, base) - line * period) + 2 * opening_half
    edge = tuple(x - q for x in clock.at(line))
    if check and not (row["guest_edge"][0] <= edge[0] <= edge[1] <= row["guest_edge"][1]):
        raise ValueError(f"Visit {row['index']} lies outside its guest clock aperture")
    entry = delta(row["entry"], opening)
    body = delta(row["terminal"], row["entry"])
    pad = delta(row["padding"], row["terminal"])
    tail = delta(row["closing"][0], row["padding"])
    intervals = entry, body, pad, tail
    grade = loop_edge_grade(edge, phase, length, arm, row["pc"], horizontal, total, intervals)
    if check and version >= 2 and grade is False:
        raise ValueError(f"SCL1 visit {row['index']} missed the slot {LOOP_EDGE_SLOT} timing")
    landing_start = 4 * entry - 2 * opening_half
    # The landing has one raw Count tap. Keep both possible CPU halves.
    landing_age = edge[0] - landing_start - 2, edge[1] - landing_start
    slots = range(landing_age[0] // 3, landing_age[1] // 3 + 1)
    modulo_slots = sorted({n % 20 for n in slots})
    start, end = (x % 60 for x in landing_age)
    modulo = [(float(start / 2), float(end / 2))] if start <= end else [
        (float(start / 2), 30), (0, float(end / 2)),
    ]
    store = 3 * length if arm == 2 else 0
    high = phase == 0 or phase >= 4
    expected = (44, 46, 45, 45, 45, 45)[phase], 120 + 105 * length + ((store + high) >> 1), 150, 1 + (high ^ (store & 1))
    residual = tuple(measured - nominal for measured, nominal in zip((entry, body, pad, tail), expected, strict=True))
    return dict(**row, treatment=ARMS[treatment], opening_half=opening_half, closing_half=closing_half,
                edge_cpu=[float(x / 2) for x in edge], strobe_interval_half_cpu=[str(x) for x in edge],
                landing_age_cpu=[float(x / 2) for x in landing_age], fitted_fetch_slots=modulo_slots,
                landing_age_mod30_cpu=modulo,
                edge_width_cpu=float((edge[1] - edge[0]) / 2),
                entry_body_padding_return_count=intervals, slot_4678_grade=grade,
                entry_body_padding_return_residual=residual,
                excess_cpu=total - (632 + 210 * length + store + (0, 2, 1)[phase % 3]))


def decode(data, check):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1457, "SCL1"):
            raise ValueError("Expected #1457 SCL1 mailbox")
    if len(data) != HEADER.size + 2 * GROUP_SIZE:
        raise ValueError("Invalid SCL1 packet length")
    h = HEADER.unpack_from(data)
    _, version, profile, flags, elapsed, count = h[:6]
    if data[:4] != b"SCL1" or version not in (1, 2) or profile not in PROFILE or count > 2 or mailbox and mailbox["parameter"] != profile:
        raise ValueError("Invalid SCL1 packet header")
    if check and (count != 2 or flags or h[10:12] != h[12:14] or h[14:] != (0, 0x03FF0000) or
                  mailbox and not passing_result(mailbox["result"])):
        raise ValueError(f"SCL1 guest verdict has flags {flags:#x}")
    reversed_order = profile == PROFILE[1]
    groups = []
    for g in range(count):
        start = HEADER.size + g * GROUP_SIZE
        group = read_group(data[start:start + GROUP_SIZE])
        if check and (group["horizontal"] != (3093 if g ^ reversed_order else 4095) or group["flags"]
                      or any(r["flags"] for r in group["visits"])):
            raise ValueError("SCL1 group failed its guest checks")
        try:
            clock, lines = fit_group(group)
            group["fitted"] = [fit_visit(row, VISITS - 1 - i if reversed_order else i, group["horizontal"],
                                         group["fit_base"], group["origin"], group["period"], line, clock, check, version)
                               for i, (row, line) in enumerate(zip(group["visits"], lines, strict=True))]
            group["clock"] = {**clock.report(), "training": 147, "withheld": 36,
                              "period_cpu": [float(2 * group["period"] + x / 2) for x in clock.rates]}
        except ValueError as exc:
            if check:
                raise
            group["fit_error"] = str(exc)
        groups.append(group)
    return dict(version=version, profile=profile, flags=flags, elapsed=elapsed, groups=groups, mailbox=mailbox)


def by_slot(packets):
    slots = defaultdict(list)
    for packet in packets:
        for group in packet["groups"]:
            for row in group.get("fitted", []):
                key = (group["horizontal"], row["treatment"], *row["fitted_fetch_slots"])
                slots[key].append(dict(profile=packet["profile"], lead=row["lead"], phase=row["phase"], clocks=row["clocks"],
                                       excess_cpu=row["excess_cpu"], edge_cpu=row["edge_cpu"],
                                       residual_count=row["entry_body_padding_return_residual"]))
    return [dict(horizontal=h, treatment=arm, slots=slot, visits=rows)
            for (h, arm, *slot), rows in sorted(slots.items())]


def reciprocal_overlaps(packets):
    if len(packets) != 2 or {p["profile"] for p in packets} != set(PROFILE):
        return []

    def collect(packet):
        result = defaultdict(list)
        for group in packet["groups"]:
            for row in group.get("fitted", []):
                result[group["horizontal"], row["treatment"], row["phase"]].append(row)
        return result

    a, b = map(collect, packets)
    pairs = []
    for key in sorted(a.keys() & b.keys()):
        for first in a[key]:
            for second in b[key]:
                x, y = first["landing_age_cpu"], second["landing_age_cpu"]
                if max(x[0], y[0]) <= min(x[1], y[1]):
                    pairs.append(dict(horizontal=key[0], treatment=key[1], phase=key[2],
                                      leads=[first["lead"], second["lead"]], apertures=[x, y],
                                      clocks=[first["clocks"], second["clocks"]],
                                      residual=[first["entry_body_padding_return_residual"],
                                                second["entry_body_padding_return_residual"]]))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes(), args.check) for p in args.packets]
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(dict(packets=packets, slots=by_slot(packets), reciprocal_overlaps=reciprocal_overlaps(packets)), indent=2))


if __name__ == "__main__":
    raise SystemExit(main())
