#!/usr/bin/env python3
"""Decode CSP1 and export Count brackets for request, publication, and return."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">17I")
ROW = struct.Struct(">50I")
HEADER_FIELDS = (
    "magic version profile count flags stride origin h v control cpu_pc open_pc rsp_offer_pc "
    "rsp_tap_pc owner_address prime elapsed"
).split()
SCHEDULE_FIELDS = (
    "mode owner geometry swap phase forced_order write offer_wait tap_wait cpu_age probe_page probe_age"
).split()
FIELDS = SCHEDULE_FIELDS + (
    "cpu source probe epoch owner_lo owner_hi release_lo release_hi issue returned value prime "
    "drain_lo drain_hi drain_status probe_lo probe_hi probe_value order_lo order_hi order_status "
    "open_second open_third full tail follower tap_status ri_before ri_after beam status cursor "
    "length dpc mi data0 data1 flags"
).split()
DEMAND, SOLO, DRY, MARKER, DONOR = range(5)
EMPTY, ACTIVE, COMPLETED = range(3)
SIG2 = 0x200
OLD, NEW, CONSUME = 0x69784219, 0x49C07E15, 0x5A5A
EXPECTED = {1: 1296, 2: 1296, 3: 36}
STAMP_FIELDS = (
    "epoch owner_lo owner_hi release_lo release_hi issue returned drain_lo drain_hi "
    "probe_lo probe_hi order_lo order_hi open_second open_third"
).split()


def count_delta(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def read_capture(path):
    data = unwrap(path.read_bytes())
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    header = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    if (header["magic"], header["version"], header["stride"]) != (0x43535031, 1, ROW.size):
        raise ValueError("Invalid CSP1 header")
    rows = [dict(zip(FIELDS, cols, strict=True)) for cols in ROW.iter_unpack(data[HEADER.size:])]
    profile = header["profile"]
    if len(rows) != header["count"] or (not header["flags"] and EXPECTED.get(profile) != len(rows)):
        raise ValueError("Incomplete CSP1 packet")
    if mailbox:
        expected = [2 if header["flags"] else 1, header["flags"], 0, 0]
        if (mailbox["id"], mailbox["parameter"], mailbox["result"]) != (4023, profile, expected):
            raise ValueError("CSP1 mailbox verdict does not match its packet")
    return header, rows


def ages(row):
    stamps = {k: count_delta(row[k], row["release_hi"]) for k in STAMP_FIELDS}
    if not row["probe"] or (row["drain_status"] & 0xD) != 1:
        stamps["probe_lo"] = stamps["probe_hi"] = None
    if not row["forced_order"]:
        stamps["order_lo"] = stamps["order_hi"] = None
    return stamps


def earliest_rsp(row, instruction, *, tap=False):
    # Fixed RSP NOP slides, with no credit for DMEM or COP0 stalls. One
    # Count of allowance accounts for the fractional CPU/RSP clock edge.
    slots = instruction + 3 * row["offer_wait"]
    if tap:
        slots += 3 * row["tap_wait"]
    return count_delta(row["release_lo"], row["release_hi"]) + 3 * slots // 4 - 1


def marker_key(row):
    return tuple(row[k] for k in (
        "geometry", "swap", "phase", "owner", "offer_wait", "tap_wait", "ri_before",
        "full", "tail", "follower",
    )) + (ages(row)["release_lo"],)


def analysis(rows):
    markers = defaultdict(list)
    for r in rows:
        if r["mode"] == MARKER and (r["value"] ^ CONSUME) & SIG2 and not r["flags"]:
            markers[marker_key(r)].append(ages(r)["returned"] + 1)

    results = []
    for r in rows:
        stamps = ages(r)
        live = r["mode"] in (DEMAND, DONOR)
        sampled = r["mode"] != DONOR and not r["flags"]
        same_visit_close = stamps["drain_hi"] + 1 if r["drain_status"] & 0xD == 1 else None
        closes = markers.get(marker_key(r)) if not r["write"] else None
        matched_closes = [min(closes), max(closes)] if closes else None
        first_offer = earliest_rsp(r, 12)
        first_full = earliest_rsp(r, 16, tap=True)
        first_follower = earliest_rsp(r, 18, tap=True)
        queued = sampled and r["full"] == 1 and r["tail"] == r["follower"] == OLD
        old_follower = sampled and r["mode"] != SOLO and not r["write"] and r["follower"] == OLD
        # Only a pre-offer CPU close or a same-visit forced-order control
        # identifies first service. Preserve the marker readings from
        # different visits as calibration evidence.
        service_order = None
        if live and not r["flags"]:
            if r["forced_order"]:
                service_order = "cpu-first" if r["forced_order"] == 1 else "sp-first"
            elif stamps["returned"] + 1 < first_offer:
                service_order = "cpu-before-sp-offer"
        last_service = None
        if not r["flags"] and r["forced_order"] == 2:
            last_service = [stamps["issue"], stamps["returned"] + 1]
        if not r["flags"] and r["forced_order"] == 1:
            last_service = [first_offer, same_visit_close]

        results.append({
            "schedule": {k: r[k] for k in SCHEDULE_FIELDS},
            "cpu_address": r["cpu"], "sp_address": r["source"], "probe_address": r["probe"],
            "ri_before": r["ri_before"], "ri_after": r["ri_after"],
            "count_relative_to_release_hi": stamps,
            "cpu_instruction_to_consume_count": stamps["returned"] - stamps["issue"],
            "cpu_result": r["value"] ^ CONSUME,
            "sp_cursor": r["cursor"], "sp_status": r["status"],
            "local": {k: r[k] for k in ("full", "tail", "follower", "tap_status")},
            "offer_earliest_count": first_offer,
            "rsp_full_sample_count": [first_full, same_visit_close],
            "rsp_data_sample_count": [first_follower, same_visit_close],
            "matched_marker_close_count": matched_closes,
            "queued_with_old_tail_and_follower": queued,
            "cpu_issue_stamp_to_full_sample_at_least_count": first_full - stamps["issue"],
            "old_follower_sample_after_cpu_close_at_least_count":
                first_follower - stamps["returned"] - 1 if old_follower and live else None,
            "first_service_order": service_order,
            "cpu_service_candidate_count": [stamps["issue"], stamps["returned"] + 1] if live else None,
            "tagged_write_visible_to_cpu": r["value"] ^ CONSUME == NEW if r["write"] else None,
            "last_service_count_if_forced": last_service,
            "probe_age_since_last_service_count": (
                [stamps["probe_lo"] - last_service[1], stamps["probe_lo"] + 1 - last_service[0]]
                if last_service and last_service[1] is not None and stamps["probe_lo"] is not None else None
            ),
            "probe_latency_count": (
                stamps["probe_hi"] - stamps["probe_lo"] if stamps["probe_lo"] is not None else None
            ),
            "flags": r["flags"],
        })
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--reciprocal", type=Path, help="Check that a reciprocal packet covers the same schedules")
    args = parser.parse_args()
    header, rows = read_capture(args.capture)
    if args.reciprocal:
        alternate, other_rows = read_capture(args.reciprocal)

        def schedules(visits):
            return Counter(tuple(r[field] for field in SCHEDULE_FIELDS) for r in visits)

        if {header["profile"], alternate["profile"]} != {1, 2} or schedules(rows) != schedules(other_rows):
            raise ValueError("CSP1 reciprocal schedules differ")
    print(json.dumps({"header": header, "rows": analysis(rows)}, indent=2))


if __name__ == "__main__":
    main()
