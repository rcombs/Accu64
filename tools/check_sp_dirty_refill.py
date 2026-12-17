#!/usr/bin/env python3
"""Decode DWC1 CPU refill and outgoing SP parcel measurements."""

import argparse
import json
from hashlib import sha256
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import interval, shared
from scope_mailbox import decode as decode_mailbox

ID = 1535
SHORT_ID = 1571
MAGIC = 0x44574331
SLOTS = (48, 64, 72, 76, 80, 84, 88, 90, 92, 94, 96, 98, 100, 102, 104, 108, 112, 120, 136)
TRANSFERS = ("dry", "write128", "write176")
MODES = ("clean", "dirty", "clean_ordered", "dirty_ordered", "cursor")
SHORT_PLAN = ((64, 0, 0), (64, 0, 1), (64, 1, 0), (64, 1, 1), (64, 2, 0),
              (64, 2, 1), (64, 2, 2), (64, 2, 3), (88, 2, 4), (112, 2, 4))
FULL_PLAN = tuple((slot, transfer, mode) for slot in SLOTS
                  for transfer in range(len(TRANSFERS)) for mode in range(len(MODES)))
STATE = "status pc mem dram rd wr".split()
VI = "control origin h_start v_start width x_scale y_scale".split()
HEADER_FIELDS = (
    "magic version count completed errors stride per_visit code live release demand_pc successor_pc "
    "victim demand warm destination single_bytes split_bytes primer local rsp_start rsp_offer rsp_break "
    "beam age parked"
).split()
ROW_FIELDS = "visit slot transfer mode errors ri_before ri_after".split()
AFTER_FIELDS = (
    "busy_polls ack dpc_start dpc_end dpc_current dpc_status victim_settled dma_hash guard_errors"
).split()
SAMPLE_FIELDS = (
    "address victim next warm entry dirty previous beam edge_lo edge_hi release_lo release_hi demand_lo demand_hi "
    "demand_value successor_lo successor_hi successor_value negative_lo negative_hi positive_lo positive_hi cause "
    "mi_lo mi_hi mi tag_before tag_after backing_before cached_victim saved_lo saved_hi"
).split()
HEADER = Struct(f">{len(HEADER_FIELDS) + len(VI)}I")
ROW = Struct(f">{len(ROW_FIELDS) + 2 * len(STATE) + len(AFTER_FIELDS) + len(SAMPLE_FIELDS)}I")


def signed(after, before):
    return ((after - before + (1 << 31)) & 0xFFFFFFFF) - (1 << 31)


def decode_row(words, sequence, mode_name, destination):
    at = len(ROW_FIELDS)
    row = dict(zip(ROW_FIELDS, words[:at], strict=True))
    for state in ("before", "after"):
        row[state] = dict(zip(STATE, words[at:at + len(STATE)], strict=True))
        at += len(STATE)
    row.update(zip(AFTER_FIELDS, words[at:at + len(AFTER_FIELDS)], strict=True))
    sample = dict(zip(SAMPLE_FIELDS, words[at + len(AFTER_FIELDS):], strict=True))
    row.update(sequence=sequence, transfer_name=TRANSFERS[row["transfer"]], mode_name=mode_name, sample=sample)
    if sample["release_lo"] or sample["release_hi"]:
        release = sample["release_lo"], sample["release_hi"]
        row["release_from_beam"] = interval(*release, sample["edge_lo"], sample["edge_hi"])
        row["demand_from_release"] = interval(sample["demand_lo"], sample["demand_lo"], *release)
        row["successor_from_release"] = interval(sample["successor_lo"], sample["successor_hi"], *release)
        row["refill_count"] = signed(sample["demand_hi"], sample["demand_lo"])
        row["successor_count"] = signed(sample["successor_hi"], sample["successor_lo"])
        row["irq_from_release"] = interval(sample["negative_lo"], sample["positive_hi"], *release)
        if mode_name == "cursor":
            row["cursor_bytes"] = (sample["demand_value"] - destination
                                   if sample["demand_value"] >= destination else None)
    return row


def compare(rows, *, reciprocal=False):
    visits = {(r["visit"], r["slot"], r["transfer_name"], r["mode_name"]): r
              for r in rows if not r["errors"] and "refill_count" in r}
    pairs = {}
    for (visit, slot, transfer, mode), clean in visits.items():
        if mode not in ("clean", "clean_ordered"):
            continue
        dirty_visit = 1 - visit if reciprocal else visit
        dirty = visits.get((dirty_visit, slot, transfer, mode.replace("clean", "dirty")))
        if dirty is None:
            continue
        order = "ordered" if mode == "clean_ordered" else "warm"
        result = {
            "visit": visit, "dirty_visit": dirty_visit, "slot": slot, "transfer": transfer,
            "successor_mode": order, "rows": [clean["sequence"], dirty["sequence"]],
            "shared_release": shared(clean["release_from_beam"], dirty["release_from_beam"]),
            "shared_open": shared(clean["demand_from_release"], dirty["demand_from_release"]),
            "equal_ri": clean["ri_before"] == dirty["ri_before"],
            "same_beam": clean["sample"]["beam"] == dirty["sample"]["beam"],
            "refill": dirty["refill_count"] - clean["refill_count"],
            "successor": dirty["successor_count"] - clean["successor_count"],
            "busy_polls": dirty["busy_polls"] - clean["busy_polls"],
            "irq": interval(*dirty["irq_from_release"], *clean["irq_from_release"]),
        }
        if not reciprocal or (result["equal_ri"] and result["same_beam"] and
                              result["shared_release"] is not None and result["shared_open"] is not None):
            pairs[visit, slot, transfer, order] = result
    interactions = []
    for (visit, slot, transfer, order), tested in pairs.items():
        if transfer == "dry":
            continue
        for baseline in (("dry", "write128") if transfer == "write176" else ("dry",)):
            for control_visit in ((visit, 1 - visit) if reciprocal else (visit,)):
                control = pairs.get((control_visit, slot, baseline, order))
                if control is None:
                    continue
                release = tested["shared_release"] and control["shared_release"]
                opening = tested["shared_open"] and control["shared_open"]
                cohort = [rows[i - 1] for i in tested["rows"] + control["rows"]]
                result = {
                    "visit": visit, "control_visit": control_visit, "slot": slot, "transfer": transfer,
                    "baseline": baseline, "successor_mode": order, "rows": [r["sequence"] for r in cohort],
                    "shared_release": shared(tested["shared_release"], control["shared_release"]) if release else None,
                    "shared_open": shared(tested["shared_open"], control["shared_open"]) if opening else None,
                    "equal_ri": len({r["ri_before"] for r in cohort}) == 1,
                    "same_beam": len({r["sample"]["beam"] for r in cohort}) == 1,
                    "refill": tested["refill"] - control["refill"],
                    "successor": tested["successor"] - control["successor"],
                    "busy_polls": tested["busy_polls"] - control["busy_polls"],
                    "irq": interval(*tested["irq"], *control["irq"]),
                }
                if not reciprocal or (result["equal_ri"] and result["same_beam"] and
                                      result["shared_release"] is not None and result["shared_open"] is not None):
                    interactions.append(result)
    return list(pairs.values()), interactions


def decode(raw):
    mailbox_id = None
    if raw.startswith(b"ASMB"):
        header, raw = decode_mailbox(raw)
        mailbox_id = header["id"]
        if mailbox_id not in (ID, SHORT_ID) or (header["status"], header["raw_magic"]) != (0, "DWC1"):
            raise ValueError("expected a DWC1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short DWC1 header")
    words = HEADER.unpack_from(raw)
    packet = dict(zip(HEADER_FIELDS, words[:len(HEADER_FIELDS)], strict=True))
    packet["vi"] = dict(zip(VI, words[len(HEADER_FIELDS):], strict=True))
    version = packet["version"]
    plan, visits = (SHORT_PLAN, 1) if version == 2 else (FULL_PLAN, 2)
    per_visit = len(plan)
    if (version not in (1, 2) or mailbox_id not in (None, SHORT_ID if version == 2 else ID) or
            (packet["magic"], packet["stride"], packet["per_visit"], packet["count"]) !=
            (MAGIC, ROW.size, per_visit, visits * per_visit)):
        raise ValueError("unsupported DWC1 layout")
    if packet["completed"] > packet["count"] or len(raw) != HEADER.size + packet["completed"] * ROW.size:
        raise ValueError("DWC1 length disagrees with completed count")

    rows = []
    for n, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, arm = divmod(n, per_visit)
        if visit:
            arm = per_visit - 1 - arm
        slot, transfer, mode = plan[arm]
        if words[:4] != (visit, slot, transfer, mode):
            raise ValueError(f"unexpected DWC1 visit at row {n + 1}")
        rows.append(decode_row(words, n + 1, MODES[mode], packet["destination"]))
    pairs, interactions = compare(rows)
    matched_pairs, matched_interactions = compare(rows, reciprocal=True)
    packet.update(rows=rows, pairs=pairs, interactions=interactions, equal_ri_pairs=matched_pairs,
                  equal_ri_interactions=matched_interactions, sha256=sha256(raw).hexdigest())
    return packet


def check(packet):
    if packet["errors"] or packet["completed"] != packet["count"] or any(r["errors"] for r in packet["rows"]):
        raise ValueError(f"DWC1 guest result {packet['completed']}/{packet['count']}, flags {packet['errors']:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    opts = parser.parse_args()
    try:
        result = decode(opts.packet.read_bytes())
        print(json.dumps(result, indent=2))
        check(result)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
