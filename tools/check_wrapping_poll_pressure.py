#!/usr/bin/env python3
"""Decode WPP1 and WPP2 wrapping-DMA scopes captured through the cold mailbox."""

import argparse
import json
import struct
from pathlib import Path

import scope_mailbox


MAGIC = 0x57505031
SPACING_MAGIC = 0x57505032
ARMS = ("sp_status", "resident", "mi_intr")
SPACING_ARMS = ("sp_42", "sp_43", "sp_44", "sp_105", "mi_43", "resident_43")
SPACING_NOPS = (42, 43, 44, 105, 43, 43)
SPACING_GROUP = [(arm, 0) for arm in range(3)] + [
    (arm, phase) for arm in range(3, 9) for phase in range(3)
]
SPACING_COMPACT = (0, 1, 2, 8)
EVENTS = ("first_done", "second_issued", "second_active", "second_drained", "break_irq")
HEADER = struct.Struct(">9I")
ROW = struct.Struct(">82I")
SPACING_ROW = struct.Struct(">90I")
MASK = (1 << 32) - 1


def signed_delta(after, before):
    return [after[0] - before[1], after[1] - before[0]]


def decode_visit(row):
    values = iter(row)

    def fields(names):
        return {name: next(values) for name in names.split()}

    visit = fields("round arm")
    visit["phase"] = phase = fields(
        "ri_lower ri_upper ri_old ri_new release vi_control vi_current vi_end ri_end"
    )
    visit["gaps"] = [fields("enter leave slots") for _ in range(2)]
    visit.update(fields("negative_active_status negative_drain_status"))
    visit["events"] = events = {event: fields("lower upper status") for event in EVENTS}
    visit["samples"] = {
        cut: fields("lower upper status pc dram_before mem dram_after status_after rd_len wr_len mi")
        for cut in ("accepted", "drained", "checkpoint")
    }
    visit.update(fields("release_hi handshake_lo handshake_hi first_mem first_dram"))
    visit.update(fields("final_status final_pc final_mi ack"))
    visit["words"] = [next(values) for _ in range(5)]
    visit["failed"] = next(values)
    if next(values, None) is not None:
        raise ValueError("unconsumed WPP1 row")

    def release_age(edge):
        if not edge["upper"]:
            return None
        return [edge["lower"] - visit["release_hi"], edge["upper"]]

    visit["release_ages"] = {event: release_age(edge) for event, edge in events.items()}
    active = events["second_active"]
    drain = events["second_drained"]
    visit["second_duration"] = (
        signed_delta([drain["lower"], drain["upper"]], [active["lower"], active["upper"]])
        if drain["upper"] and active["upper"] else None
    )
    visit["ri_release_age"] = [
        (phase["release"] - phase["ri_upper"]) & MASK,
        (phase["release"] + visit["release_hi"] - phase["ri_lower"]) & MASK,
    ] if phase["ri_new"] else None
    return visit


def compare_round(visits, groups):
    contrasts = []
    for round_id in range(1, groups + 1):
        group = [v for v in visits if v["round"] == round_id]
        ordinary = next((v for v in group if v["arm"] == "sp_status"), None)
        if ordinary is None or any(v["failed"] for v in group):
            continue
        phase = [max(v["ri_release_age"][0] for v in group), min(v["ri_release_age"][1] for v in group)]
        for other in group:
            if other is ordinary:
                continue
            rows = {name: signed_delta(other["release_ages"][name], ordinary["release_ages"][name])
                    for name in EVENTS}
            rows["second_duration"] = signed_delta(other["second_duration"], ordinary["second_duration"])
            contrast = dict(round=round_id, arm=other["arm"], common_ri_release_age=phase, deltas=rows)
            if "entry_phase" in other:
                contrast["entry_phase"] = other["entry_phase"]
            contrasts.append(contrast)
    return contrasts


def legacy_visits(packet, order, count, groups):
    if count > 1 + groups * len(ARMS) or len(packet) != HEADER.size + count * ROW.size:
        raise ValueError("incorrect WPP1 packet length")
    visits = [decode_visit(row) for row in ROW.iter_unpack(packet[HEADER.size:])]
    for index, visit in enumerate(visits):
        round_id, slot = divmod(index - 1, len(ARMS))
        expected = ARMS.index("resident")
        if index:
            expected = len(ARMS) - 1 - slot if (order == 2) ^ round_id else slot
        if (visit["round"], visit["arm"]) != (round_id + 1, expected):
            raise ValueError("incorrect WPP1 visit order")
        visit["arm"] = ARMS[expected]
    return visits, groups * len(ARMS)


def spacing_visits(packet, order, count, groups):
    cohort = [SPACING_GROUP[i] for i in SPACING_COMPACT] if order == 3 else SPACING_GROUP
    warmups = 1 if order == 3 else 2
    size = HEADER.size + 4
    if count > warmups + groups * len(cohort) or len(packet) != size + count * SPACING_ROW.size:
        raise ValueError("incorrect WPP2 packet length")
    origin, = struct.unpack_from(">I", packet, HEADER.size)
    visits = []
    for index, row in enumerate(SPACING_ROW.iter_unpack(packet[size:])):
        visit = decode_visit(row[:82])
        if index < warmups:
            round_id, arm, phase = (0, 1 if warmups == 2 and index == 0 else 4, 0)
        else:
            group, slot = divmod(index - warmups, len(cohort))
            round_id = group + 1
            reverse = (order == 2) ^ bool(group)
            arm, phase = cohort[-1 - slot if reverse else slot]
        chosen_phase, nops = row[82:84]
        expected_nops = SPACING_NOPS[arm - 3] if arm >= 3 else 0
        if (visit["round"], visit["arm"], chosen_phase, nops) != (round_id, arm, phase, expected_nops):
            raise ValueError("incorrect WPP2 visit order")
        visit["arm"] = (ARMS + SPACING_ARMS)[arm]
        if arm >= 3:
            visit.update(entry_phase=phase, nops=nops)
            for leg, gap in enumerate(visit["gaps"]):
                opened, next_stamp, stopped = row[84 + 3 * leg:87 + 3 * leg]
                half = (next_stamp - opened) & MASK
                duration = (stopped - opened) & MASK
                gap.update(open=opened, open_next=next_stamp, stop=stopped,
                           open_phase=(2 * (((opened - origin) & MASK) % 3) + half - 1)
                           if half in (1, 2) else None,
                           duration_count=duration,
                           count_per_slot=duration / gap["slots"] if gap["slots"] else None)
        visits.append(visit)
    return visits, groups * len(cohort)


def decode(packet):
    if len(packet) < HEADER.size:
        raise ValueError("truncated WPP header")
    magic, version, order, count, errors, source, dmem_end, imem_end, pc = HEADER.unpack_from(packet)
    if magic not in (MAGIC, SPACING_MAGIC) or version != 1 or order not in (1, 2, 3):
        raise ValueError("invalid WPP header")
    groups = 1 if order == 3 else 2
    reader = spacing_visits if magic == SPACING_MAGIC else legacy_visits
    rows, expected = reader(packet, order, count, groups)
    warmup = rows[0] if rows else None
    visits = rows[2:] if magic == SPACING_MAGIC and order != 3 else rows[1:]
    result = dict(order=order, errors=errors, geometry=dict(source=source, dmem_end=dmem_end,
                  imem_end=imem_end, pc=pc), warmup=warmup, visits=visits,
                  contrasts=compare_round(visits, groups), expected_count=expected)
    if magic == SPACING_MAGIC:
        result["clock_origin"], = struct.unpack_from(">I", packet, HEADER.size)
        if order != 3:
            result["spacing_warmup"] = rows[1] if len(rows) >= 2 else None
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, help="raw WPP payload or full cold mailbox")
    parser.add_argument("--report-only", action="store_true", help="show a partial or failed capture")
    args = parser.parse_args()
    try:
        packet = args.packet.read_bytes()
        mailbox = None
        if packet.startswith(scope_mailbox.MAILBOX_MAGIC):
            mailbox, packet = scope_mailbox.decode(packet)
            if mailbox["status"] or mailbox["id"] not in (1576, 2857):
                raise ValueError("mailbox does not contain a WPP capture")
        result = decode(packet)
        if mailbox:
            orders = ({(1576, 3): 1, (1576, 4): 2, (2857, 0): 3}
                      if "clock_origin" in result else {(1576, 1): 1, (1576, 2): 2, (2857, 0): 3})
            expected_order = orders.get((mailbox["id"], mailbox["parameter"]))
            if result["order"] != expected_order:
                raise ValueError("WPP order differs from the mailbox selection")
            result["mailbox"] = mailbox
        print(json.dumps(result, indent=2))
        if not args.report_only:
            visits = result["visits"]
            if (result["errors"] or len(visits) != result["expected_count"] or result["warmup"]["failed"]
                    or any(v["failed"] for v in visits)):
                return 1
            if "spacing_warmup" in result and result["spacing_warmup"]["failed"]:
                return 1
            if mailbox:
                kind, value, lower, upper = mailbox["result"]
                if kind != 8 or not lower <= value <= upper:
                    return 1
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
