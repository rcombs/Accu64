#!/usr/bin/env python3
"""Decode AFR1 Count apertures, AI bookkeeping, and row-history controls."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

from check_ai_first_divider import projection
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

HEADER_NAMES = (
    "magic version profile count flags stride origin h v vi_status rate precision entry open_pc offer_pc "
    "sp_early_pc sp_late_pc tap_pc elapsed"
).split()
KEY = "state pair mode probe last age sp_age".split()
ROW_NAMES = KEY + (
    "pcm next probe_address sp_address prime_address bank_lo bank_hi bank_ok open_first open_half open_last "
    "offer_lo offer_hi sp_lo sp_hi tap_lo tap_hi value dac prime queue_lo queue_hi queue_status queue_mi dac_lo dac_hi "
    "ri_before ri_after beam idle_len idle_status mi_before sp_before drained last_status last_len raw_mi ack "
    "sp_status sp_cursor sample0 sample1 delay_lo delay_hi flags"
).split()
HEADER = struct.Struct(">19I")
ROW_V1 = struct.Struct(">52I")
ROW = struct.Struct(">55I")
SETTLEMENT = ["first_drain_status", "first_drain_len", "first_drain_mi"]
STATES = ("empty", "delayed-offer", "prefill", "steady-same-page", "steady-seam", "low-single", "queued")
ROLES = ("donor", "len", "status", "mi", "row-probe", "cpu-demand", "sp-local", "cpu-history", "sp-history",
         "focused-row", "focused-donor", "sp-busy")
SP_OFF = 0x7FFFFFFF
COOKIE = 0x5A5A
EXPECTED = {1: 978, 2: 978, 3: 85}


def delta(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def load(path):
    data = unwrap(path.read_bytes())
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    head = dict(zip(HEADER_NAMES, HEADER.unpack_from(data), strict=True))
    version = head["version"]
    if head["magic"] != 0x41465231 or (version, head["stride"]) not in ((1, ROW_V1.size), (2, ROW.size), (3, ROW.size)):
        raise ValueError("Invalid AFR1 header")
    layout = ROW if version >= 2 else ROW_V1
    names = ROW_NAMES + SETTLEMENT if version >= 2 else ROW_NAMES
    rows = []
    for values in layout.iter_unpack(data[HEADER.size:]):
        row = dict(zip(names, values, strict=True))
        row["sp_age"] = delta(row["sp_age"], 0)
        rows.append(row)
    if len(rows) != head["count"] or (not head["flags"] and EXPECTED.get(head["profile"]) != len(rows)
            and not (version == 2 and len(rows) in (966, 972) and head["profile"] in (1, 2))):
        raise ValueError("Incomplete AFR1 packet")
    if mailbox:
        expected = [2 if head["flags"] else 1, head["flags"], 0, 0]
        if (mailbox["id"], mailbox["parameter"], mailbox["result"]) != (4028, head["profile"], expected):
            raise ValueError("AFR1 mailbox verdict differs from its packet")
    return head, rows


def window(row, event):
    return [delta(row[event + "_" + side], row["offer_hi"]) for side in ("lo", "hi")]


def analyse(rows, head=None):
    output = []
    for r in rows:
        role = ROLES[r["mode"]]
        active_sp = r["sp_age"] != SP_OFF
        value = r["value"] ^ COOKIE
        focused = role.startswith("focused-")
        if focused:
            target = {3: 0x802D4, 4: 0x8019C}.get(r["state"], 0x00258 if r["pair"] else 0x90418)
        elif head and head["version"] >= 3 and head["profile"] in (1, 2):
            target = 0x80380 if r["pair"] else 0x002A0
        else:
            target = None
        matched = None
        if target is not None:
            same_status = ((r["dac"] ^ target) & 0xf0000) == 0
            distance = (r["dac"] & 0xffff) - (target & 0xffff)
            matched = same_status and abs(distance) <= 20
        output.append({
            "schedule": {k: r[k] for k in KEY}, "state": STATES[r["state"]], "role": role,
            "addresses": {k: r[k] for k in ("pcm", "next", "sp_address", "probe_address", "prime_address")},
            "ri": {k: r[k] for k in ("ri_before", "ri_after", "bank_ok", "beam")},
            "bank_count": window(r, "bank"),
            "offer_count": window(r, "offer"),
            "sp_offer_count": window(r, "sp") if active_sp else None,
            "sp_payload": [r["sample0"], r["sample1"]], "sp_cursor": r["sp_cursor"],
            "queue": {"offer_count": window(r, "queue"), "status": r["queue_status"], "mi": r["queue_mi"]}
                if r["state"] == 6 else None,
            "delayed_offer_count": window(r, "delay") if r["state"] == 1 else None,
            "dac_before": r["dac"],
            "dac_target": target, "dac_target_match": matched,
            "focused_dac_match": matched if focused else None,
            "dac_sample_count": window(r, "dac"),
            "projected_divider_wrap_count": projection(r["dac"], (r["dac_lo"], r["dac_hi"]), r["offer_hi"], 1522),
            "tap_count": window(r, "tap"), "value": value,
            "duration_count": delta(r["tap_hi"], r["tap_lo"]),
            "first_drain": {k: r[k] for k in SETTLEMENT} if "first_drain_status" in r else None,
            "raw_drain": {k: r[k] for k in ("last_status", "last_len", "raw_mi", "ack")},
            "drained_count": delta(r["drained"], r["offer_hi"]),
            "flags": r["flags"],
        })
    return output


def intersection(a, b):
    if a is None or b is None:
        return None
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def pairs(rows):
    """Keep both measured row-probe apertures and their signed contrast."""
    pairs = defaultdict(dict)
    for r in rows:
        k = r["schedule"]
        if r["role"] in ("row-probe", "cpu-history", "sp-history", "focused-row") and not r["flags"]:
            key = tuple(k[x] for x in KEY if x != "probe")
            pairs[key][k["probe"]] = r
    out = []
    for k, row in pairs.items():
        if row.keys() != {0, 1}:
            continue
        a, b = row[0], row[1]
        difference = b["duration_count"] - a["duration_count"]
        out.append({
            "schedule": k, "lower_probe_count": a["tap_count"], "upper_probe_count": b["tap_count"],
            "lower_probe_duration_count": a["duration_count"], "upper_probe_duration_count": b["duration_count"],
            "upper_minus_lower_count": difference,
            "both_dac_targets_matched": bool(a["dac_target_match"] and b["dac_target_match"]),
            "common_probe_count": intersection(a["tap_count"], b["tap_count"]),
            "common_bank_count": intersection(a["bank_count"], b["bank_count"]),
            "same_ri_endpoints": ((a["ri"]["ri_before"], a["ri"]["ri_after"]) ==
                                  (b["ri"]["ri_before"], b["ri"]["ri_after"])),
            "common_projected_divider_wrap_count": intersection(
                a["projected_divider_wrap_count"], b["projected_divider_wrap_count"]
            ),
        })
    return out

def calibrate(observations):
    """Require the same two-probe signature in the CPU and SP controls."""
    control = defaultdict(set)
    for r in observations:
        state, pair, mode, last, age, sp_age = r["schedule"]
        if mode in (7, 8) and r["common_probe_count"] and r["common_bank_count"]:
            duration = (r["lower_probe_duration_count"], r["upper_probe_duration_count"])
            control[pair, last, mode].add(duration)
    matched = {(pair, last): control[pair, last, 7] & control[pair, last, 8]
               for pair in range(2) for last in range(2)}
    for r in observations:
        state, pair, mode, last, age, sp_age = r["schedule"]
        hit = []
        if mode in (4, 9) and r["common_probe_count"] and r["common_bank_count"]:
            duration = (r["lower_probe_duration_count"], r["upper_probe_duration_count"])
            hit = [page for page in range(2) if duration in matched[pair, page]]
        r["compatible_retained_page"] = hit[0] if len(hit) == 1 else None
    return [{"pair": pair, "last": last, "matched_cpu_sp_durations_count": sorted(values)}
            for (pair, last), values in sorted(matched.items())]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete passing guest packets")
    args = parser.parse_args()
    head, raw = load(args.packet)
    if args.reciprocal:
        counterpart, other = load(args.reciprocal)

        def schedule(data):
            return Counter(tuple(r[k] for k in KEY) for r in data)

        if {head["profile"], counterpart["profile"]} != {1, 2} or schedule(raw) != schedule(other):
            raise ValueError("AFR1 reciprocal schedules differ")
        if args.check and (counterpart["flags"] or counterpart["count"] != EXPECTED[counterpart["profile"]]):
            raise ValueError("Reciprocal AFR1 guest verdict did not pass")
    if args.check and (head["flags"] or head["count"] != EXPECTED[head["profile"]]):
        raise ValueError("AFR1 guest verdict did not pass")
    rows = analyse(raw, head)
    observations = pairs(rows)
    calibration = calibrate(observations)
    print(json.dumps({"header": head, "rows": rows, "row_pairs": observations,
                      "history_calibration": calibration}, indent=2))


if __name__ == "__main__":
    main()
