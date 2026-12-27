#!/usr/bin/env python3
"""Read DBR1 with independent command, return and local-observer apertures."""
import argparse
import json
from pathlib import Path
import struct


STATE = "mask lat pwd pgs rls cart status dram vi_control vi_h vi_v busy".split()
HEADER = """
magic version profile expected count flags stride origin code access write_early
write_near write_post rsp_entry offer observe ram primer other elapsed
cart_signature usb_status hardware_revision firmware_version firmware_revision
""".split() + [f"{prefix}_{word}" for prefix in ("saved", "restored") for word in STATE]
ROW = """
order flags outer pi_before pi_after domain ri_after local marked ram0 ram1
sp_status sp_local sp_dram mi errors kind endpoint store equal direction other
pre post target origin phase release pointer tag delay cal edge_lo edge_hi bank
prime_lo prime_hi prime_value launch_lo launch_hi gate0 gate1 gate2 early_hi
near_lo near_hi open0 open1 open2 close0 close1 close2 post_lo post_hi cause_before
cause_after value irq_lo irq_hi done
""".split()
KINDS = ("quiet", "mark", "calibration", "dma", "backing", "offer")
ENDPOINTS = ("dry", "fast", "cart", "long-cart", "ram")
STORES = ("none", "early", "near", "after")
DIRECTIONS = ("parked", "into-sp", "from-sp")
OLD, NEW = 0xb34907d1, 0xa73c08f2
RAM0, LOCAL0 = 0x79603c82, 0x18be751b


def delta(before, after):
    return (after - before) & 0xffffffff


def load(path):
    raw = Path(path).read_bytes()
    if raw.startswith(b"ASMB"):
        from scope_mailbox import decode
        _, raw = decode(raw)
    header = dict(zip(HEADER, struct.unpack_from(f">{len(HEADER)}I", raw), strict=True))
    names = ROW + (["release0", "release1", "release2"] if header["version"] == 2 else [])
    if header["magic"] != 0x44425231 or header["version"] not in (1, 2) or header["stride"] != 4 * len(names):
        raise ValueError(f"{path}: invalid DBR1 packet")
    rows = [dict(zip(names, row, strict=True))
            for row in struct.iter_unpack(f">{len(names)}I", raw[len(HEADER) * 4:])]
    if len(rows) != header["count"]:
        raise ValueError(f"{path}: inconsistent row count")
    return header, rows


def signed_delta(before, after):
    return ((after - before + 0x80000000) & 0xffffffff) - 0x80000000


def interval(r, lo, hi):
    return [signed_delta(r["launch_hi"], r[lo]), signed_delta(r["launch_lo"], r[hi])]


def measure(r):
    r["geometry"] = KINDS[r["kind"]]
    r["endpoint_name"] = ENDPOINTS[r["endpoint"]]
    r["store_name"] = STORES[r["store"]]
    r["direction_name"] = DIRECTIONS[r["direction"]]
    if not r["done"]:
        return r
    if r["kind"] not in (2, 5):
        r["read_open_from_release"] = interval(r, "open2", "open2")
        r["read_return_from_release"] = interval(r, "close0", "close0")
        r["open_age_from_gate"] = delta(r["gate2"], r["open2"])
        r["open_phase"] = (2 * (delta(r["origin"], r["open2"]) % 3) + delta(r["open0"], r["open1"]) - 1) % 6
        r["read_outer_cpu_clocks"] = 2 * delta(r["open2"], r["close0"]) + delta(r["close0"], r["close1"]) - delta(r["open0"], r["open1"])
    if "release0" in r:
        r["release_phase"] = (2 * (delta(r["origin"], r["release2"]) % 3) + delta(r["release0"], r["release1"]) - 1) % 6
    if r["store"]:
        a, b = {1: ("gate2", "early_hi"), 2: ("near_lo", "near_hi"), 3: ("post_lo", "post_hi")}[r["store"]]
        r["cpu_store_issue_bracket"] = interval(r, a, b)
    if r["kind"]:
        r["break_from_release"] = interval(r, "irq_lo", "irq_hi")
        if r["direction"]:
            # Earliest offer from scalar issue alone; a measured BREAK
            # follows offer and the separate local observer.
            r["dma_offer_lower_from_release_lo"] = (3 * r["pre"] + 2) * 3 // 4
        if r["kind"] in (1, 2):
            r["tag_observed"] = {OLD: "old", NEW: "changed"}.get(r["marked"], "other")
            r["marker_before_read"] = bool(r["cause_before"] & 0x400)
            r["marker_by_after_read"] = bool(r["cause_after"] & 0x400)
        if r["kind"] in (3, 5):
            values = {RAM0: "new", LOCAL0: "old"} if r["direction"] == 1 else {0: "idle", 1: "busy"}
            r["rsp_dma_observed"] = values.get(r["marked"], "other")
        if r["kind"] == 4:
            r["backing_observed"] = {RAM0: "old", LOCAL0: "changed"}.get(r["value"], "other")
    return r


def valid(r):
    return r["done"] and not r["flags"] & ~32


def key(r):
    return (r["order"], r["phase"], r["kind"], r["endpoint"], r["store"],
            r["equal"], r["direction"], r["other"], r["pre"], r["post"])


def compare(a, b):
    release_a = [delta(a["edge_hi"], a["launch_lo"]), delta(a["edge_lo"], a["launch_hi"])]
    release_b = [delta(b["edge_hi"], b["launch_lo"]), delta(b["edge_lo"], b["launch_hi"])]
    return {
        "dependent_return_delta_cpu_clocks": a["read_outer_cpu_clocks"] - b["read_outer_cpu_clocks"],
        "open_delta_count": a["open_age_from_gate"] - b["open_age_from_gate"],
        "matched_bank_release": a["bank"] == b["bank"] and
        max(release_a[0], release_b[0]) <= min(release_a[1], release_b[1]),
        "open_phase_a": a["open_phase"], "open_phase_b": b["open_phase"],
        "return_delta_from_release_count": [
            a["read_return_from_release"][0] - b["read_return_from_release"][1],
            a["read_return_from_release"][1] - b["read_return_from_release"][0],
        ],
    }


def report(path):
    h, rows = load(path)
    for r in rows:
        measure(r)
    lookup = {key(r): r for r in rows}
    if len(lookup) != len(rows):
        raise ValueError("Duplicate DBR1 cells")
    contrasts = []
    for r in rows:
        if not valid(r):
            continue
        order, phase, kind, end, store, equal, direction, other, pre, post = key(r)
        choices = []
        if kind in (0, 1) and store:
            choices.append(("posted-vs-none", (order, phase, kind, end, 0, 0, 0, 0, pre, post)))
        if kind == 1 and store and equal:
            choices.append(("equal-vs-changed", (order, phase, kind, end, store, 0, direction, other, pre, post)))
        if kind in (0, 1, 3) and end == 3:
            choices.append(("long-vs-stock", (order, phase, kind, 2, store, equal, direction, other, pre, post)))
        if kind == 3 and end != 0:
            choices.append(("dma-vs-parked", (order, phase, 0, end, 0, 0, 0, 0, 1, 1)))
            solo = lookup.get((order, phase, 5, 0, 0, 0, direction, other, pre, 1))
            if solo and valid(solo):
                lower = r["dma_offer_lower_from_release_lo"] - delta(r["launch_lo"], r["launch_hi"])
                upper = solo["break_from_release"][1]
                r["dma_offer_calibration_from_release"] = [lower, upper]
                r["offer_before_return_on_solo"] = upper < r["read_return_from_release"][0]
                r["offer_calibration_after_read_open"] = lower > r["read_open_from_release"][1]
            solo = lookup.get((order, phase, kind, 0, 0, 0, direction, other, pre, post))
            if solo and valid(solo):
                r["solo_rsp_dma_observed"] = solo["rsp_dma_observed"]
                r["solo_break_from_release"] = solo["break_from_release"]
        if kind in (3, 4) and other:
            choices.append(("next-row-vs-open", (order, phase, kind, end, store, equal, direction, 0, pre, post)))
        for name, target in choices:
            base = lookup.get(target)
            if base is not None and valid(base):
                contrasts.append({"cell": key(r), "reference": target, "comparison": name, **compare(r, base)})
    return {"header": h, "rows": rows, "contrasts": contrasts}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet")
    parser.add_argument("--check", action="store_true", help="reject incomplete or failing packets")
    args = parser.parse_args()
    result = report(args.packet)
    print(json.dumps(result, indent=2))
    header = result["header"]
    if args.check and (header["flags"] or header["count"] != header["expected"] or not header["count"] or
                       any(row["flags"] or not row["done"] for row in result["rows"])):
        parser.exit(1, "DBR1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
