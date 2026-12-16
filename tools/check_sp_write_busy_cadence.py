#!/usr/bin/env python3
"""Decode DWB1's exact BUSY loop and independent one-shot taps."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, shared
from check_sp_dirty_refill import HEADER, HEADER_FIELDS, ID, MODES, ROW, TRANSFERS, VI, decode_row
from scope_mailbox import decode as decode_mailbox


MAGIC = 0x44574231
LOOP, TRAIN, SHAM = 0, 0xfffffffe, 0xffffffff
TAPS = tuple(range(1, 72, 5))
CPU = ("cause_only", "clean_ordered")
VISITS = tuple((transfer, gap, mode, tap)
               for transfer in range(len(TRANSFERS))
               for gap in range(2)
               for mode in (len(MODES), MODES.index("clean_ordered"))
               for tap in (LOOP, *TAPS, TRAIN, SHAM))
CADENCE_ROW = Struct(f">{ROW.size // 4 + 2}I")


def match(a, b):
    return dict(
        beam_match=a["sample"]["beam"] == b["sample"]["beam"],
        equal_ri=a["ri_before"] == b["ri_before"],
        shared_release=shared(a["release_from_beam"], b["release_from_beam"]),
        shared_open=shared(a["demand_from_release"], b["demand_from_release"]),
    )


def cohorts(rows):
    groups = defaultdict(dict)
    for row in rows:
        if not row["errors"] and "irq_from_release" in row:
            groups[row["visit"], row["transfer_name"], row["gap"], row["mode_name"]][row["tap"]] = row
    results, matched_taps = [], []
    for (visit, transfer, gap, cpu), group in sorted(groups.items()):
        if len(group) != len(TAPS) + 3:
            continue
        loop, train, sham = group[LOOP], group[TRAIN], group[SHAM]
        first_low = next((slot for slot in TAPS if not group[slot]["busy_polls"]), None)
        last_high = next((slot for slot in reversed(TAPS) if group[slot]["busy_polls"]), None)
        positives = sum(group[slot]["busy_polls"] for slot in TAPS)
        train_bits = [(train["busy_polls"] >> bit) & 1 for bit in reversed(range(len(TAPS)))]
        support = [group[slot] for slot in (last_high, first_low) if slot is not None]
        reference = next((group[slot] for slot in TAPS if not group[slot]["busy_polls"]), group[TAPS[-1]])
        alternate = groups.get((1 - visit, transfer, gap, cpu), {})
        for slot, bit in zip(TAPS, train_bits, strict=True):
            observers = (group[slot], alternate.get(slot))
            for tap in (row for row in observers if row is not None):
                phase = match(train, tap)
                if all(phase[key] for key in ("beam_match", "equal_ri")) and all(
                        phase[key] is not None for key in ("shared_release", "shared_open")):
                    matched_taps.append(dict(visit=visit, tap_visit=tap["visit"], transfer=transfer, gap=gap, cpu=cpu,
                                             slot=slot, train_row=train["sequence"], tap_row=tap["sequence"],
                                             train_value=bit, tap_value=tap["busy_polls"], **phase))
        results.append(dict(
            visit=visit, transfer=transfer, gap=gap, cpu=cpu,
            repeated_positives=loop["busy_polls"], one_shot_positives=positives,
            loop_minus_one_shot=loop["busy_polls"] - positives,
            train_positives=sum(train_bits), train_minus_one_shot=sum(train_bits) - positives,
            loop_nominal_first_low=TAPS[0] + 5 * loop["busy_polls"],
            one_shot_last_high=last_high, one_shot_first_low=first_low,
            one_shot_values=[group[slot]["busy_polls"] for slot in TAPS], train_values=train_bits,
            loop_row=loop["sequence"], sham_row=sham["sequence"], train_row=train["sequence"],
            one_shot_support=[dict(row=r["sequence"], slot=r["tap"], **match(loop, r)) for r in support],
            tap_minus_sham_irq=delta(reference["irq_from_release"], sham["irq_from_release"]),
            tap_sham_match=match(reference, sham),
            train_minus_sham_irq=delta(train["irq_from_release"], sham["irq_from_release"]),
            train_sham_match=match(train, sham),
        ))

    comparisons = []
    for (visit, transfer, gap, cpu), group in sorted(groups.items()):
        if LOOP not in group:
            continue
        controls = []
        if cpu == "clean_ordered":
            controls.append(("clean demand minus register control", gap, "cause_only"))
        if gap:
            controls.append(("gap minus adjacent writes", 0, cpu))
        for name, base_gap, base_cpu in controls:
            for base_visit in (visit, 1 - visit):
                base = groups.get((base_visit, transfer, base_gap, base_cpu), {}).get(LOOP)
                if base is None:
                    continue
                loop = group[LOOP]
                comparisons.append(dict(
                    name=name, visit=visit, base_visit=base_visit, transfer=transfer, gap=gap, cpu=cpu,
                    loop_row=loop["sequence"], base_row=base["sequence"], **match(loop, base),
                    signed_poll_count=loop["busy_polls"] - base["busy_polls"],
                    signed_irq=delta(loop["irq_from_release"], base["irq_from_release"]),
                ))
    return results, comparisons, matched_taps


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (ID, 1, 0, "DWB1"):
            raise ValueError("expected a #1535 DWB1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short DWB1 header")
    words = HEADER.unpack_from(raw)
    packet = dict(zip(HEADER_FIELDS, words[:len(HEADER_FIELDS)], strict=True))
    packet["vi"] = dict(zip(VI, words[len(HEADER_FIELDS):], strict=True))
    count = len(VISITS)
    if (packet["magic"], packet["version"], packet["stride"], packet["per_visit"], packet["count"]) != (
            MAGIC, 1, CADENCE_ROW.size, count, 2 * count
    ):
        raise ValueError("unsupported DWB1 layout")
    if packet["completed"] > packet["count"] or len(raw) != HEADER.size + packet["completed"] * CADENCE_ROW.size:
        raise ValueError("DWB1 length disagrees with completed count")
    rows = []
    for index, words in enumerate(CADENCE_ROW.iter_unpack(raw[HEADER.size:])):
        visit, arm = divmod(index, count)
        if visit:
            arm = count - 1 - arm
        transfer, gap, mode, tap = VISITS[arm]
        if words[:4] != (visit, 48, transfer, mode) or words[-2:] != (gap, tap):
            raise ValueError(f"unexpected DWB1 visit at row {index + 1}")
        row = decode_row(words[:-2], index + 1, CPU[mode == MODES.index("clean_ordered")], packet["destination"])
        rows.append(dict(row, gap=gap, tap=tap, tap_pc=packet["rsp_offer"] + 4 * tap if tap in TAPS else None))
    summary, comparisons, matched_taps = cohorts(rows)
    return dict(packet, rows=rows, cohorts=summary, comparisons=comparisons, sha256=sha256(raw).hexdigest(),
                matched_train_taps=matched_taps,
                mailbox_result=mailbox["result"] if mailbox else None)


def check(packet):
    bad = [row["sequence"] for row in packet["rows"] if row["errors"]]
    if packet["errors"] or packet["completed"] != packet["count"] or bad:
        raise ValueError(f"DWB1 {packet['completed']}/{packet['count']}, flags {packet['errors']:#x}, rows {bad[:12]}")
    if (packet["rsp_start"], packet["rsp_offer"], packet["rsp_break"], packet["destination"], packet["local"],
        packet["release"], packet["demand_pc"], packet["successor_pc"], packet["vi"]["h_start"]) != (
            0x500, 0x5d8, 0xb0c, 0x460000, 0x400, 0x801ea13c, 0x801ea394, 0x801ea3a4, 0
    ):
        raise ValueError("DWB1 placement or beam differs")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data, indent=2))
        check(data)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
