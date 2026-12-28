#!/usr/bin/env python3
"""Decode SLP1 local-port observations relative to the primary offer."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

HEADER = """magic version profile count flags stride origin cpu_entry cpu_open cpu_release cpu_offer
cpu_queue cpu_tap rsp_entry rsp_slot fetch source next vi_h vi_v vi_status elapsed""".split()
ROW = """mode placement cut cpu rsp phase local bank_lo bank_hi bank_ok open_first open_half open_last
release_lo release_hi offer_lo offer_hi queue_lo queue_hi tap_lo tap_hi cookie_value irq_lo irq_hi
ri_before ri_after beam rsp_value marker settled sp_status sp_pc local_end dram_end remaining
mi_before_sync mi_before_ack mi_after_ack dp_current dp_status pixel first_word next_word flags""".split()
HEADER_STRUCT = struct.Struct(">22I")
ROW_SCOUT = struct.Struct(">44I")
ROW_CURRENT = struct.Struct(">45I")
CURRENT_FIELDS = ROW[:24] + ["irq_valid"] + ROW[24:]
KEY = ("mode", "placement", "cut", "cpu", "rsp")
MODES = ("dry", "incoming", "outgoing", "incoming-queue", "outgoing-queue",
         "xbus", "mapped", "fetch-dry", "fetch-same", "fetch-other")
CPU = ("donor", "local-read", "local-write", "dma-cursor", "sp-status", "disjoint-read",
       "opposite-bank-read", "dp-current", "disjoint-write")
RSP = ("donor", "scalar-read", "scalar-write", "dma-cursor", "fetch")
CUTS = ((0, 160), (0, 0), (12, 24), (24, 32), (40, 56), (64, 88),
        (92, 112), (140, 192), (208, 256), (300, 12), (320, 400))
OLD, FIRST, SECOND = 0xB17127CC, 0xE18238DD, 0x2F9349EE


def expected_count(head):
    if head["profile"] in (1, 2):
        return 1402
    if head["profile"] == 3:
        return (68, 68, 102, 117)[head["version"] - 1]
    return None


def signed(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def load(path):
    raw = unwrap(path.read_bytes())
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    head = dict(zip(HEADER, HEADER_STRUCT.unpack_from(raw), strict=True))
    version = head["version"]
    layout, fields = (ROW_SCOUT, ROW) if version == 1 else (ROW_CURRENT, CURRENT_FIELDS)
    if head["magic"] != 0x534C5031 or not 1 <= version <= 4 or head["stride"] != layout.size:
        raise ValueError("Invalid SLP1 header")
    rows = [dict(zip(fields, words, strict=True)) for words in layout.iter_unpack(raw[HEADER_STRUCT.size:])]
    if len(rows) != head["count"]:
        raise ValueError("Incomplete SLP1 packet")
    if mailbox:
        result = [2 if head["flags"] else 1, head["flags"], 0, 0]
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["result"]) != (
            0, 4033, head["profile"], result
        ):
            raise ValueError("SLP1 packet and mailbox verdict differ")
    return head, rows


def aperture(row, name):
    lo, hi = row[name + "_lo"], row[name + "_hi"]
    if name == "queue" and row["mode"] not in (3, 4):
        return None
    measured_lo = True
    if name == "irq":
        valid = row.get("irq_valid", bool(hi) | (2 * bool(lo)))
        if not (valid & 1):
            return None
        measured_lo = bool(valid & 2)
    return [signed(lo, row["offer_hi"]) if measured_lo else None, signed(hi, row["offer_hi"])]


def analyse(rows, cuts=CUTS):
    output = []
    for row in rows:
        record = {key: row[key] for key in ROW if key not in (
            "cookie_value", "bank_lo", "bank_hi", "release_lo", "release_hi", "offer_lo",
            "offer_hi", "queue_lo", "queue_hi", "tap_lo", "tap_hi", "irq_lo", "irq_hi"
        )}
        record.update(mode_name=MODES[row["mode"]], cpu_role=CPU[row["cpu"]], rsp_role=RSP[row["rsp"]],
                      cpu_value=row["cookie_value"] ^ 0x6B3C, irq_valid=row.get("irq_valid"),
                      planned_cpu_count=cuts[row["cut"]][0], rsp_nops=cuts[row["cut"]][1])
        for name in ("bank", "release", "offer", "queue", "tap", "irq"):
            record[f"{name}_count"] = aperture(row, name)
        # The five launch instructions and the NOP sled issue at most
        # one scalar instruction per RSP cycle (three Count per four
        # RSP cycles). For JAL also include its delay slot. A local
        # stall can only extend the independently observed BREAK.
        scalar_cycles = record["rsp_nops"] + (7 if record["rsp_role"] == "fetch" else 5)
        earliest = record["release_count"][0] + scalar_cycles * 3 // 4
        record["rsp_slot_bound_count"] = [earliest, record["irq_count"][1] if record["irq_count"] else None]
        output.append(record)
    return output


def publication(rows):
    """Retain independent data witnesses with honest issue and completion bounds."""
    out = []
    for mode in (1, 2, 3, 4):
        for placement in (0, 1):
            selected = [row for row in rows if row["mode"] == mode and row["placement"] == placement
                        and row["rsp_role"] == "donor" and not row["flags"]]
            if not selected:
                continue
            index = (selected[0]["local"] - 0x400) // 4
            if mode in (1, 3):
                observed = [row for row in selected if row["cpu_role"] == "local-read"]
                witnesses = {"primary": [(row["cpu_value"], row["tap_count"]) for row in observed]}
                if mode == 3:
                    witnesses["successor"] = witnesses["primary"]
            else:
                observed = [row for row in selected if row["cpu_role"] == "local-write"]
                witnesses = {"primary": [(row["first_word"], row["tap_count"]) for row in observed]}
                if mode == 4:
                    witnesses["successor"] = [(row["next_word"], row["tap_count"]) for row in observed]
            for descriptor, observations in witnesses.items():
                incoming = mode in (1, 3)
                new = ((FIRST if descriptor == "primary" else SECOND) ^ index) if incoming else (
                    0x003F003F if placement else 0x07C107C1)
                old = (FIRST if incoming and descriptor == "successor" else OLD) ^ index
                sides = (old, new) if incoming else (new, old)
                lower = [slot[0] for value, slot in observations if value == sides[0]]
                upper = [slot[1] for value, slot in observations if value == sides[1]] if incoming else []
                local_role = "scalar-read" if incoming else "scalar-write"
                rsp_visits = [row for row in rows if row["mode"] == mode and row["placement"] == placement
                              and row["cpu_role"] == "donor" and row["rsp_role"] == local_role and not row["flags"]]
                rsp_obs = []
                for row in rsp_visits:
                    value = (row["rsp_value"] if incoming else
                             row["first_word"] if descriptor == "primary" else row["next_word"])
                    rsp_obs.append({"cut": row["cut"], "value": value, "slot_bound_count": row["rsp_slot_bound_count"]})
                rsp_new = new if incoming else (0x07C107C1 if placement else 0x003F003F)
                rsp_early, rsp_late = (old, rsp_new) if incoming else (rsp_new, old)
                rsp_lower = [r["slot_bound_count"][0] for r in rsp_obs if r["value"] == rsp_early]
                rsp_upper = [r["slot_bound_count"][1] for r in rsp_obs
                             if r["value"] == rsp_late and r["slot_bound_count"][1] is not None]
                out.append({"mode": MODES[mode], "placement": placement, "descriptor": descriptor,
                            "cpu_witness_bounds_count": [max(lower, default=None), min(upper, default=None)],
                            "rsp_witness_bounds_count": [max(rsp_lower, default=None), min(rsp_upper, default=None)],
                            "cpu_observations": observations, "rsp_observations": rsp_obs})
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete passing hardware packets")
    args = parser.parse_args()
    head, raw = load(args.packet)
    if args.check and (head["flags"] or head["count"] != expected_count(head)):
        raise ValueError("SLP1 guest verdict did not pass")
    if args.reciprocal:
        other, rows = load(args.reciprocal)

        def schedule(samples):
            return Counter(tuple(row[k] for k in KEY) for row in samples)

        if {head["profile"], other["profile"]} != {1, 2} or schedule(raw) != schedule(rows):
            raise ValueError("SLP1 reciprocal schedule sets differ")
        if args.check and (other["flags"] or other["count"] != expected_count(other)):
            raise ValueError("Reciprocal SLP1 guest verdict did not pass")
    rows = analyse(raw)
    print(json.dumps({"header": head, "rows": rows, "publication": publication(rows)}, indent=2))


if __name__ == "__main__":
    main()
