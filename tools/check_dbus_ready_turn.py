#!/usr/bin/env python3
"""Decode DRT1's independent reply, DMA and empty-command visits."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from check_dbus_reply import delta, interval
from scope_mailbox import decode as decode_mailbox

STATE = "pi_cart pi_dram pi_status lat pwd pgs rls mask vi_control vi_h vi_v ri".split()
HEADER = """magic version profile expected count flags stride origin code access write_pc rsp_entry offer tap
rsp_break ram primer elapsed mi_version configured cart_signature usb_status hardware_revision firmware_version
firmware_revision""".split() + [f"{prefix}_{word}" for prefix in ("saved", "restored") for word in STATE]
PLAN = "endpoint latency rsp tap_kind pre cut tail write delay".split()
ROW = PLAN + """order flags outer pi_cart pi_status pi_latency ri_after sp sp_pc sp_dram sp_local mi mask tap tag
ram0 ram1 local0 local1 start end current dp guards target origin phase release pointer cpu_tag delay_active cal
edge_lo edge_hi bank prime_lo prime_hi prime_value launch_lo launch_hi gate0 gate1 gate2 early_hi near_lo near_hi
open0 open1 open2 close0 close1 close2 post_lo post_hi cause_before cause_after value irq_lo irq_hi done
release0 release1 release2""".split()
ENDPOINTS = ("calibration", "dry", "mi", "cart", "backing")
RSP = ("off", "sham", "into-sp", "from-sp", "private-end", "offer-donor")
TAPS = ("marker", "local-word", "busy", "end", "write-length", "successor-full", "dram-cursor")
WRITES = ("none", "same-value", "cpu-end")
RAM0, LOCAL0 = 0x79603c82, 0x18be751b


def load(path):
    raw = Path(path).read_bytes()
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    header = dict(zip(HEADER, struct.unpack_from(f">{len(HEADER)}I", raw), strict=True))
    if (header["magic"], header["version"], header["stride"]) != (0x44525431, 1, 4 * len(ROW)):
        raise ValueError("Invalid DRT1 packet")
    rows = [dict(zip(ROW, row, strict=True))
            for row in struct.iter_unpack(f">{len(ROW)}I", raw[len(HEADER) * 4:])]
    if len(rows) != header["count"] or len(rows) > header["expected"]:
        raise ValueError("Incomplete DRT1 packet")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 4040, header["profile"]):
        raise ValueError("DRT1 mailbox selection differs from the packet")
    return header, rows


def valid(r):
    return r["done"] and not r["flags"] & ~64


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def match(a, b):
    return a["phase"] == b["phase"] and a["bank"] == b["bank"] and intersection(
        a["bank_release_count"], b["bank_release_count"]) is not None


def measure(r):
    r["endpoint_name"], r["rsp_name"] = ENDPOINTS[r["endpoint"]], RSP[r["rsp"]]
    r["tap_name"], r["write_name"] = TAPS[r["tap_kind"]], WRITES[r["write"]]
    if r["tap_name"] == "successor-full":
        r["successor_ram"] = [r["local0"], r["local1"]]
    if not r["done"]:
        return
    r["bank_release_count"] = [delta(r["edge_hi"], r["launch_lo"]), delta(r["edge_lo"], r["launch_hi"])]
    r["launch_width"] = delta(r["launch_lo"], r["launch_hi"])
    if not r["cal"]:
        r["cpu_open_count"] = interval(r, "open2", "open2")
        r["cpu_return_count"] = interval(r, "close0", "close0")
        r["cpu_open_phase"] = (2 * (delta(r["origin"], r["open2"]) % 3) +
                               delta(r["open0"], r["open1"]) - 1) % 6
        if r["write"]:
            r["cpu_write_issue_count"] = interval(r, "near_lo", "near_hi")
        if r["endpoint"] == 4:
            r["backing_word"] = {RAM0: "old", LOCAL0: "new"}.get(r["value"])
    if r["rsp"]:
        r["marker_count"] = interval(r, "irq_lo", "irq_hi")
        # Six scalar instructions precede the pre-offer runway.
        # The minimum Count spacing follows from the nominal RSP rate.
        # The marker upper bound includes possible local/observer stalls.
        earliest_offer = 3 * (6 + r["pre"]) // 4 - r["launch_width"]
        r["offer_floor_count"] = earliest_offer
        if r["rsp"] != 5:
            earliest_tap = 3 * (9 + r["pre"] + r["cut"]) // 4 - r["launch_width"]
            min_tail_count = 3 * (4 + r["tail"]) // 4
            r["tap_count"] = [earliest_tap, r["marker_count"][1] - min_tail_count]


def event_bounds(group):
    """Bracket monotonic publications and retain the samples that support them."""
    local = [r for r in group if r["tap_kind"] == 1]
    busy = [r for r in group if r["tap_kind"] == 2]
    old = [r for r in local if r["tap"] == LOCAL0]
    new = [r for r in local if r["tap"] == RAM0]
    active = [r for r in busy if r["tap"] == 1]
    later_idle = [r for r in busy if r["tap"] == 0 and any(a["cut"] < r["cut"] for a in active)]
    lower = lambda rows: max((r["tap_count"][0] for r in rows), default=None)
    upper = lambda rows: min((r["tap_count"][1] for r in rows), default=None)
    return {
        "local_publication_count": [lower(old), upper(new)],
        "acceptance_by_count": upper(active),
        "busy_retirement_count": [lower(active), upper(later_idle)],
        "local_old_cuts": sorted(r["cut"] for r in old),
        "local_new_cuts": sorted(r["cut"] for r in new),
        "busy_asserted_cuts": sorted(r["cut"] for r in active),
        "busy_later_clear_cuts": sorted(r["cut"] for r in later_idle),
    }


def observer_pairs(rows):
    fields = [key for key in PLAN if key != "tap_kind"] + ["order", "phase"]
    markers = {tuple(r[key] for key in fields): r for r in rows if r["tail"] and not r["tap_kind"]}
    for r in rows:
        if not r["tail"] or not r["tap_kind"]:
            continue
        control = markers.get(tuple(r[key] for key in fields))
        if control is not None and match(r, control):
            a, b = r["marker_count"], control["marker_count"]
            yield {"order": r["order"], "phase": r["phase"], "rsp": r["rsp_name"],
                   "endpoint": r["endpoint_name"], "latency": r["latency"], "pre": r["pre"], "cut": r["cut"],
                   "observer": r["tap_name"], "marker_delta_count": [a[0] - b[1], a[1] - b[0]],
                   "dependent_return_delta_cpu_clocks": r["outer"] - control["outer"]}


def backing_pairs(rows):
    parked = {(r["order"], r["phase"], r["delay"]): r for r in rows if r["endpoint"] == 4 and not r["rsp"]}
    fields = ("order", "phase", "latency", "pre", "cut", "tail", "delay")
    controls = {tuple(r[key] for key in fields): r for r in rows if r["endpoint"] == 4 and r["rsp"] == 1}
    for r in rows:
        if r["endpoint"] != 4 or r["rsp"] != 3:
            continue
        control = controls.get(tuple(r[key] for key in fields))
        if control is not None:
            if not intersection(r["cpu_open_count"], control["cpu_open_count"]):
                continue
        else:
            control = parked.get((r["order"], r["phase"], r["delay"]))
        if control is not None and match(r, control):
            yield {"order": r["order"], "phase": r["phase"], "pre": r["pre"], "delay": r["delay"],
                   "latency": r["latency"], "cut": r["cut"], "tap_kind": r["tap_name"],
                   "tap_value": r["tap"], "tap_count": r["tap_count"],
                   "opening_count": r["cpu_open_count"], "consume_count": r["cpu_return_count"],
                   "quiet_opening_count": control["cpu_open_count"], "quiet_consume_count": control["cpu_return_count"],
                   "word": r["backing_word"], "dependent_return_delta_cpu_clocks": r["outer"] - control["outer"]}


def outbound_windows(rows):
    groups = defaultdict(list)
    for r in rows:
        if r["endpoint"] == 3 and r["rsp"] == 3 and r["tail"] == 48 and r["pre"] == 324:
            groups[r["order"], r["phase"], r["latency"]].append(r)
    for (order, phase, latency), group in sorted(groups.items()):
        anchors = [r for r in group if r["tap_kind"] == 2 and r["cut"] == 4]
        if not anchors:
            continue
        matched = [r for r in group if match(r, anchors[0])]
        busy = event_bounds(matched)
        yield {"order": order, "phase": phase, "latency": latency,
               "busy_retirement_count": busy["busy_retirement_count"],
               "busy_asserted_cuts": busy["busy_asserted_cuts"],
               "busy_later_clear_cuts": busy["busy_later_clear_cuts"],
               "write_length": {r["cut"]: r["tap"] for r in matched if r["tap_kind"] == 4},
               "successor_full": {r["cut"]: r["tap"] for r in matched if r["tap_kind"] == 5},
               "dram_cursor": {r["cut"]: r["tap"] - r["target_dram"] for r in matched if r["tap_kind"] == 6}}


def report(path):
    head, rows = load(path)
    for row in rows:
        row["target_dram"] = head["ram"]
        measure(row)
    good = [r for r in rows if valid(r)]
    donors = {(r["order"], r["phase"], r["pre"]): r for r in good if r["rsp"] == 5}
    quiet = {(r["order"], r["phase"], r["latency"]): r for r in good
             if r["endpoint"] == 3 and not r["rsp"] and not r["write"]}
    solo, cohorts = defaultdict(list), defaultdict(list)
    for r in good:
        if r["endpoint"] == 3 and r["rsp"] != 5:
            q = quiet.get((r["order"], r["phase"], r["latency"]))
            if q is not None and match(r, q) and r["cpu_open_phase"] == q["cpu_open_phase"]:
                r["cpu_return_delta_cpu_clocks"] = r["outer"] - q["outer"]
        if r["rsp"] in (2, 3, 4):
            d = donors.get((r["order"], r["phase"], r["pre"]))
            if d is not None and match(r, d):
                r["offer_donor_count"] = [d["offer_floor_count"], d["marker_count"][1]]
        if r["rsp"] in (2, 3) and not r["tail"] and not r["write"]:
            common = (r["order"], r["phase"], r["rsp"], r["pre"])
            if r["endpoint"] == 0:
                solo[common].append(r)
            if r["endpoint"] == 3:
                cohorts[(*common, r["latency"])].append(r)
    windows = []
    for key, group in sorted(cohorts.items()):
        order, phase, rsp, pre, latency = key
        anchor = group[0]
        s = [r for r in solo[key[:-1]] if match(r, anchor)]
        c = [r for r in group if match(r, anchor)]
        q = quiet.get((order, phase, latency))
        publication = event_bounds(s)
        window = publication["local_publication_count" if rsp == 2 else "busy_retirement_count"]
        window_overlap = (intersection(window, q["cpu_return_count"])
                          if q is not None and match(q, anchor) and None not in window else None)
        windows.append({"order": order, "phase": phase, "direction": RSP[rsp], "pre": pre, "latency": latency,
                        "offer_donor_count": anchor.get("offer_donor_count"),
                        "solo": publication, "with_reply": event_bounds(c),
                        "solo_dependent_cpu_return_count": q["cpu_return_count"] if q is not None and match(q, anchor) else None,
                        "solo_return_publication_overlap_count": window_overlap,
                        "cpu_return_delta_cpu_clocks": sorted({r["cpu_return_delta_cpu_clocks"] for r in c
                                                               if "cpu_return_delta_cpu_clocks" in r})})
    return {"header": head, "rows": rows, "windows": windows, "outbound_windows": list(outbound_windows(good)),
            "observer_comparisons": list(observer_pairs(good)),
            "backing_comparisons": list(backing_pairs(good))}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = report(args.packet)
    head = data["header"]
    print(json.dumps(data, indent=2))
    if args.check and (not head["count"] or head["flags"] or head["count"] != head["expected"] or
                       any(r["flags"] or not r["done"] for r in data["rows"])):
        parser.exit(1, "DRT1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
