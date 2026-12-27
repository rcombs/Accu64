#!/usr/bin/env python3
"""Decode RTC1 client observations and conservative deferral witnesses."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

HEAD = """magic version stride profile count flags line h v vi_status dpc_origin phase code opening owner_pc
release_pc follower_pc extend_pc demand_pc probe_pc rsp_offer rsp_tap original_end train_end elapsed""".split()
KEY = "owner window swap placement mask observer slots probe".split()
ROW = KEY + """cpu source list probe_addr end beam_lo beam_hi ri_before ri_after
open_first open_half epoch owner_lo owner_hi release_lo release_hi offer_lo offer_hi demand_lo demand_hi word
rsp_lo rsp_hi rsp_valid sp_done_lo sp_done_hi dp_done_lo dp_done_hi probe_lo probe_hi probe_word prime_word
pre_end pre_status post_status offer_status value tap_status tap_end sp_cursor sp_status dpc_cursor dpc_status
pending ack flags""".split()
HEADER = struct.Struct(">25I")
RECORD_V1 = struct.Struct(">54I")
RECORD = struct.Struct(">55I")
MODES = ("parked", "mapped-owner", "finite-prefix", "replenished")
OBSERVERS = ("donor", "sp-word", "dpc-current", "sp-status")
REQUESTS = ("CPU", "SP", "DPC")
OWNER_LIST = 0x1D1080
PREFIX_END = OWNER_LIST + 896
SP_HIGH = 0xB921AF64
OLD = 0x69784219
COOKIE = 0x5A5A
PARCEL = 128


def delta(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def bound(row, name):
    return [delta(row[name + "_" + edge], row["epoch"]) for edge in ("lo", "hi")]


def intersect(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def load(path):
    raw = unwrap(path.read_bytes())
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    head = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    version = head["version"]
    if head["magic"] != 0x52544331 or (version, head["stride"]) not in ((1, RECORD_V1.size), (2, RECORD.size)):
        raise ValueError("Invalid RTC1 header")
    if version == 1:
        record, fields = RECORD_V1, ROW
    else:
        record = RECORD
        split = ROW.index("sp_cursor")
        fields = ROW[:split] + ["peer"] + ROW[split:]
    rows = [dict(zip(fields, words, strict=True)) for words in record.iter_unpack(raw[HEADER.size:])]
    if len(rows) != head["count"]:
        raise ValueError("Incomplete RTC1 packet")
    if mailbox:
        score = [2 if head["flags"] else 1, head["flags"], 0, 0]
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["result"]) != (
            0, 4036, head["profile"], score
        ):
            raise ValueError("RTC1 mailbox disagrees with its raw result")
    return head, rows


def expected_count(head):
    if head["profile"] == 3:
        return 8
    if head["profile"] in (1, 2):
        return 1000 if head["version"] == 1 else 1128
    return None


def readiness(row):
    if not row["mask"] & 2 or not row["mask"] & 4:
        return None
    if row["pre_end"] == row["end"] or row["pre_status"] & 0x600 == 0x600:
        return "dpc-ahead"
    owner_end = PREFIX_END if row["owner"] == 1 else OWNER_LIST
    if row["pre_end"] == owner_end and not (row["pre_status"] | row["post_status"]) & 0x200 and row["tap_end"] == row["end"]:
        return "sp-ahead"
    return "unresolved"


def same_visit_order(row):
    """Compare closed CPU replies with sampled public endpoints in the same visit."""
    if row["demand_count"] is None or row["rsp_slot_bound_count"] is None or not row["mask"] & 1:
        return []
    demand_first, demand_last = row["demand_count"]
    sample_first, sample_last = row["rsp_slot_bound_count"]
    relations = []
    if row["mask"] & 2 and row["observer"] == 1:
        if row["value"] == OLD and demand_last < sample_first:
            relations.append(("CPU reply", "SP word"))
        elif row["value"] == (SP_HIGH ^ row["swap"]) and sample_last < demand_first:
            relations.append(("SP word", "CPU demand"))
    if row["mask"] & 4 and row["observer"] == 2:
        before_end = row["value"] == row["list"] or OWNER_LIST <= row["value"] <= PREFIX_END
        if before_end and row["value"] != row["end"] and demand_last < sample_first:
            relations.append(("CPU reply", "DPC end"))
        elif row["value"] == row["end"] and sample_last < demand_first:
            relations.append(("DPC end", "CPU demand"))
    return relations


def analyse(head, rows):
    out = []
    for row in rows:
        emit = {key: value for key, value in row.items() if not key.endswith(("_lo", "_hi"))}
        emit["owner_name"] = MODES[row["owner"]]
        emit["requested"] = [client for bit, client in enumerate(REQUESTS) if row["mask"] & (1 << bit)]
        emit["observer_name"] = OBSERVERS[row["observer"]]
        emit["cpu_tag"] = row["word"] ^ COOKIE if row["mask"] & 1 else None
        emit["probe_tag"] = row["probe_word"] ^ COOKIE
        emit["readiness"] = readiness(row)
        for name in ("beam", "owner", "release", "offer", "demand", "sp_done", "dp_done", "probe"):
            emit[name + "_count"] = bound(row, name)
        if row["owner"] >= 2:
            emit["extension_count"] = [bound(row, "offer"), bound(row, "demand")] if row["owner"] == 3 else []
            emit["demand_count"] = None

        emit["rsp_marker_count"] = None
        emit["rsp_slot_bound_count"] = None
        emit["sp_offer_bound_count"] = None
        if row["rsp_valid"] & 1:
            hi = delta(row["rsp_hi"], row["epoch"])
            lo = delta(row["rsp_lo"], row["epoch"]) if row["rsp_valid"] & 2 else None
            emit["rsp_marker_count"] = [lo, hi]
            late_delay = 76 if head["version"] >= 2 else 64
            delay = (late_delay if row["window"] else 24) if row["owner"] >= 2 else 40
            # The copied scalar runway executes at most one instruction
            # per RSP cycle. Any local stall extends the Count upper end.
            start = emit["release_count"][0]
            first = head["rsp_offer"] // 4 + 3 * (delay - 1)
            emit["rsp_slot_bound_count"] = [start + (first + 7 + row["slots"]) * 3 // 4, hi]
            if row["mask"] & 2:
                emit["sp_offer_bound_count"] = [start + first * 3 // 4, hi]
        emit["both_pending"] = bool(
            row["owner"] == 1 and row["observer"] == 2 and row["mask"] & 6 == 6
            and OWNER_LIST <= row["value"] < PREFIX_END and row["tap_end"] == row["end"]
            and row["tap_status"] & 4 and row.get("peer") == OLD
        )
        emit["public_pair_order"] = None
        if row["owner"] < 2 and row["mask"] & 6 == 6 and "peer" in row:
            cursor_open = row["peer"] == row["list"] or OWNER_LIST <= row["peer"] <= PREFIX_END
            if row["observer"] == 1 and row["value"] == (SP_HIGH ^ row["swap"]) and cursor_open:
                emit["public_pair_order"] = "SP-word-before-DPC-end"
            if row["observer"] == 2 and row["value"] == row["end"] and row["peer"] == OLD:
                emit["public_pair_order"] = "DPC-end-before-SP-word"
        emit["same_visit_order"] = same_visit_order(emit)
        out.append(emit)
    return out


def match(a, b):
    """Compare visits only when their physical launch intervals intersect."""
    same_refresh = a["ri_before"] == b["ri_before"]
    names = ("beam_count", "owner_count", "release_count", "offer_count")
    return same_refresh and all(intersect(a[name], b[name]) for name in names)


def station(rows, match_key):
    return [row for row in rows if not row["flags"] and match(row, match_key)]


def service_bounds(rows, client):
    """Use one-shot data or cursor observations to bound public endpoints."""
    lower, upper = [], []
    for r in rows:
        if r["rsp_slot_bound_count"] is None:
            continue
        edge = r["rsp_slot_bound_count"]
        if client == "SP":
            word = r["value"] if r["observer"] == 1 else r.get("peer") if r["observer"] == 2 else None
            if word == OLD:
                lower.append(edge[0])
            if word == SP_HIGH ^ r["swap"]:
                upper.append(edge[1])
        if client == "DPC":
            current = r["value"] if r["observer"] == 2 else r.get("peer") if r["observer"] == 1 else None
            if current == r["end"]:
                upper.append(edge[1])
            elif current is not None and OWNER_LIST <= current < r["end"]:
                lower.append(edge[0])
    return [max(lower, default=None), min(upper, default=None)]


def fastest_page(probes):
    """Use the independent calibrations' three-to-four Count contrast."""
    if len(probes) != 3:
        return None
    widths = [r["probe_count"][1] - r["probe_count"][0] for r in probes]
    floor = min(widths)
    relative = [value - floor for value in widths]
    if relative.count(0) == 1 and all(width in (0, 3, 4) for width in relative):
        return REQUESTS[(1, 2, 0)[relative.index(0)]]
    return None


def trio(rows):
    groups = defaultdict(list)
    for row in rows:
        if row["owner"] < 2:
            groups[tuple(row[k] for k in KEY[:5])].append(row)
    # The parked solos give known last requesters without a competing owner.
    reference = defaultdict(set)
    for key, data in groups.items():
        owner, window, swap, placement, mask = key
        if owner or mask not in (1, 2, 4):
            continue
        probes = sorted((r for r in data if not r["observer"] and not r["flags"]), key=lambda r: r["probe"])
        if len(probes) == 3 and all(match(probes[0], row) for row in probes):
            candidate = fastest_page(probes)
            if candidate == REQUESTS[mask.bit_length() - 1]:
                reference[swap, placement].add(candidate)
    for key, data in sorted(groups.items()):
        owner, window, swap, placement, mask = key
        probes = sorted((r for r in data if not r["observer"] and not r["flags"]), key=lambda r: r["probe"])
        if not probes:
            continue
        sample = probes[0]
        matched = station(data, sample)
        vector = tuple(r["probe_count"][1] - r["probe_count"][0] for r in probes)
        last = fastest_page(probes)
        comparable = len(probes) == 3 and all(match(sample, row) and intersect(sample["probe_count"], row["probe_count"])
                                               for row in probes)
        bounds = {client: service_bounds(matched, client) for client, bit in (("SP", 2), ("DPC", 4)) if mask & bit}
        if mask & 1:
            bounds["CPU reply"] = sample["demand_count"]
        ordered = [(first, second) for first, a in bounds.items() for second, b in bounds.items()
                   if first != second and None not in (*a, *b) and a[0] <= a[1] < b[0] <= b[1]]
        yield {"key": key, "matched_visits": len(matched), "phase_matched_probe": comparable,
               "retained_vector": vector,
               "compatible_last": ("CPU/owner" if last == "CPU" and owner and placement else last)
                                  if comparable and last in reference[swap, placement] else None,
               "both_pending_visits": sum(r["both_pending"] for r in matched),
               "readiness": sorted({r["readiness"] for r in matched if r["readiness"]}),
               "public_pair_order": sorted({r["public_pair_order"] for r in matched if r["public_pair_order"]}),
               "same_visit_order": sorted({relation for r in matched for relation in r["same_visit_order"]}),
               "endpoint_bounds_count": bounds, "separated_public_endpoints": ordered}


def deferral(rows):
    groups = defaultdict(list)
    for row in rows:
        if row["owner"] >= 2:
            groups[tuple(row[k] for k in ("owner", "window", "swap", "mask"))].append(row)
    for key, data in sorted(groups.items()):
        data = [row for row in data if not row["flags"] and row["rsp_slot_bound_count"] is not None]
        if not data:
            continue
        states = [r for r in data if r["observer"] == 3 and r["value"] & 4]
        old = [r for r in data if r["mask"] & 2 and r["observer"] == 1 and r["value"] == OLD
               and any(s["slots"] == r["slots"] and match(s, r) and
                       intersect(s["rsp_slot_bound_count"], r["rsp_slot_bound_count"]) for s in states)]
        cursor = [r for r in data if r["observer"] == 2 and OWNER_LIST <= r["value"] <= r["end"]]
        joint_wait = [r for r in cursor if r["mask"] & 2 and r.get("peer") == OLD and r["tap_status"] & 4]
        advances = []
        for anchor in joint_wait:
            samples = sorted({r["value"] for r in joint_wait if match(r, anchor)})
            if len(samples) > len(advances):
                advances = samples
        witnesses = []
        for a in old:
            for b in old:
                begin, end = a["rsp_slot_bound_count"][1], b["rsp_slot_bound_count"][0]
                progressed = sorted(((r["value"] - OWNER_LIST) // PARCEL, r["slots"]) for r in cursor
                                    if match(r, a) and match(r, b) and begin <= r["rsp_slot_bound_count"][0]
                                    and r["rsp_slot_bound_count"][1] <= end)
                if progressed:
                    first, last = progressed[0][0], progressed[-1][0]
                    if first < last:
                        witnesses.append({"old_slots": [a["slots"], b["slots"]],
                                          "count_interval": [begin, end], "cursor_samples": progressed,
                                          "crossed_milestones": last - first})
        apertures = {}
        if key[-1] & 2:
            for anchor in (joint_wait or old or data):
                matched = station(data, anchor)
                bounds = service_bounds(matched, "SP")
                offer_min = min(r["sp_offer_bound_count"][0] for r in matched)
                wait_cap = bounds[1] - offer_min if bounds[1] is not None else None
                aperture = {"beam_count": anchor["beam_count"], "ri_before": anchor["ri_before"],
                            "sp_local_bounds_count": bounds, "sp_wait_upper_count": wait_cap,
                            "matched_visits": len(matched)}
                apertures[tuple(anchor["beam_count"]) + (anchor["ri_before"],)] = aperture
        # Summarize the most populated phase match and retain every
        # aperture, including ones with a missing completion witness.
        summary = max(apertures.values(), key=lambda a: a["matched_visits"], default={})
        bounds = summary.get("sp_local_bounds_count")
        wait_cap = summary.get("sp_wait_upper_count")
        yield {"key": key, "sp_local_bounds_count": bounds, "old_busy_slots": sorted({r["slots"] for r in old}),
               "sp_wait_upper_count": wait_cap,
                "matched_apertures": list(apertures.values()),
               "cursor_while_sp_waited": advances,
               "joint_cursor_milestones": [(value - OWNER_LIST) // PARCEL for value in advances],
                "distinct_cursor_advances_while_waiting": max(0, len(advances) - 1),
               "published_cursor_samples": [{"slot": r["slots"], "current": r["value"],
                                             "tap_bound_count": r["rsp_slot_bound_count"],
                                             "milestone": (r["value"] - OWNER_LIST) // PARCEL} for r in cursor],
               "distinct_milestone_streak": max((w["crossed_milestones"] for w in witnesses), default=0),
               "deferral_witnesses": witnesses}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    head, raw = load(args.packet)
    if args.check and (head["flags"] or head["count"] != expected_count(head)):
        raise ValueError("RTC1 guest verdict did not pass")
    if args.reciprocal:
        other, counterpart = load(args.reciprocal)
        expected = Counter(tuple(row[key] for key in KEY) for row in raw)
        actual = Counter(tuple(row[key] for key in KEY) for row in counterpart)
        if {head["profile"], other["profile"]} != {1, 2} or expected != actual:
            raise ValueError("RTC1 reciprocal schedules differ")
        if args.check and (other["flags"] or other["count"] != expected_count(other)):
            raise ValueError("Reciprocal RTC1 guest verdict did not pass")
    rows = analyse(head, raw)
    print(json.dumps({"header": head, "rows": rows, "trio": list(trio(rows)),
                      "deferral": list(deferral(rows))}, indent=2))


if __name__ == "__main__":
    main()
