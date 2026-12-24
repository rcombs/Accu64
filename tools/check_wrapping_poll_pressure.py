#!/usr/bin/env python3
"""Decode the WPP1 wrapping-DMA scope captured through the cold mailbox."""

import argparse
import json
import struct
from pathlib import Path

import scope_mailbox


MAGIC = 0x57505031
ARMS = ("sp_status", "resident", "mi_intr")
EVENTS = ("first_done", "second_issued", "second_active", "second_drained", "break_irq")
HEADER = struct.Struct(">9I")
ROW = struct.Struct(">82I")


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
    mask = (1 << 32) - 1
    visit["ri_release_age"] = [
        (phase["release"] - phase["ri_upper"]) & mask,
        (phase["release"] + visit["release_hi"] - phase["ri_lower"]) & mask,
    ] if phase["ri_new"] else None
    return visit


def decode(packet):
    if len(packet) < HEADER.size:
        raise ValueError("truncated WPP1 header")
    magic, version, order, count, errors, source, dmem_end, imem_end, pc = HEADER.unpack_from(packet)
    if magic != MAGIC or version != 1 or order not in (1, 2, 3):
        raise ValueError("invalid WPP1 header")
    groups = 1 if order == 3 else 2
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
    warmup = visits[0] if visits else None
    visits = visits[1:]

    contrasts = []
    for round_id in range(1, groups + 1):
        by_arm = {visit["arm"]: visit for visit in visits if visit["round"] == round_id}
        if len(by_arm) != len(ARMS) or any(visit["failed"] for visit in by_arm.values()):
            continue
        ordinary = by_arm["sp_status"]
        phase = [max(v["ri_release_age"][0] for v in by_arm.values()),
                 min(v["ri_release_age"][1] for v in by_arm.values())]
        for arm in ARMS[1:]:
            other = by_arm[arm]
            rows = {name: signed_delta(other["release_ages"][name], ordinary["release_ages"][name])
                    for name in EVENTS}
            rows["second_duration"] = signed_delta(other["second_duration"], ordinary["second_duration"])
            contrasts.append(dict(round=round_id, arm=arm, common_ri_release_age=phase, deltas=rows))
    return dict(order=order, errors=errors, geometry=dict(source=source, dmem_end=dmem_end,
                imem_end=imem_end, pc=pc), warmup=warmup, visits=visits, contrasts=contrasts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, help="raw WPP1 payload or full cold mailbox")
    parser.add_argument("--report-only", action="store_true", help="show a partial or failed capture")
    args = parser.parse_args()
    try:
        packet = args.packet.read_bytes()
        mailbox = None
        if packet.startswith(scope_mailbox.MAILBOX_MAGIC):
            mailbox, packet = scope_mailbox.decode(packet)
            if mailbox["status"] or mailbox["id"] not in (1576, 2857):
                raise ValueError("mailbox does not contain a WPP1 capture")
        result = decode(packet)
        if mailbox:
            orders = {(1576, 1): 1, (1576, 2): 2, (2857, 0): 3}
            expected_order = orders.get((mailbox["id"], mailbox["parameter"]))
            if result["order"] != expected_order:
                raise ValueError("WPP1 order differs from the mailbox selection")
            result["mailbox"] = mailbox
        print(json.dumps(result, indent=2))
        if not args.report_only:
            visits = result["visits"]
            expected_count = 3 if result["order"] == 3 else 6
            if (result["errors"] or len(visits) != expected_count or result["warmup"]["failed"]
                    or any(v["failed"] for v in visits)):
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
