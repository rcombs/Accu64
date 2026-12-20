#!/usr/bin/env python3
"""Decode STR1's tiny-read BUSY ordinals and matched Count contrasts."""

from argparse import ArgumentParser
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from check_rdp_sustained_rsp import CLOCK_FIELDS
from check_rdp_triangle_pipeline import delta, interval, shared
from scope_mailbox import decode as decode_mailbox


HEADER_FIELDS = (
    "magic version count completed errors stride per_visit source toggle primer local repetitions issue_to_poll poll_period "
    "cpu_code cpu_lw live cpu_first cpu_hot cpu_alias cpu_sink sp_start sp_offer sp_poll sp_break "
    "line end_age release_age command command_end scan color depth texture vi_control h_open v_window scan_hash command_hash"
).split()
SP_STATE = "status pc mem dram rd wr".split()
ROW_FIELDS = (
    "visit width clean dma treatment flags ri_before ri_after pending ack start end current dpc_status"
).split() + [f"{prefix}_{field}" for prefix in ("pre", "sp") for field in SP_STATE] + (
    "groups sum source_hash local_hash cpu_backing command_hash color_hash depth_hash color_touched depth_touched guards"
).split()
HEADER = Struct(">4s38I")
ROW = Struct(">141I")
TREATMENT = ("closed-park", "open-park", "draw-current", "draw-irq")


def describe_row(packet, r):
    c = r["clock"]
    r["treatment"] = TREATMENT[r["treatment"]]
    if c["stage"] & 3 == 3:
        r["offer"] = interval(c["offer_lo"], c["offer_hi"], c["edge_lo"], c["edge_hi"])
        r["release"] = interval(c["release_lo"], c["release_hi"], c["edge_lo"], c["edge_hi"])
        if r["treatment"] == "closed-park" and c["reserved0"] != c["reserved1"]:
            r["bank_after_edge"] = (r["ri_before"] >> 16) & 1
            r["release_after_refresh"] = interval(c["release_lo"], c["release_hi"], c["reserved0"], c["reserved1"])
        r["sp_complete"] = interval(c["sp_last_lo"], c["sp_first_hi"], c["release_lo"], c["release_hi"])
        r["sp_cursor"] = c["sp_current"] - packet["command"]
        r["before_sp_cursor"] = c["before_sp_current"] - packet["command"]
        r["cpu_loads"] = 8 * c["iterations"]
        r["poll_histogram"] = dict(sorted(Counter(r["polls"]).items()))
        r["nominal_first_clear_slots"] = [
            packet["issue_to_poll"] + (n - 1) * packet["poll_period"] for n in r["polls"]
        ]
    if c["stage"] & 4:
        # CURRENT is also sampled before HALT and at the SP interruption.
        low, high = c["dp_last_lo"] or c["offer_lo"], c["dp_first_hi"]
        if r["treatment"] == "draw-current":
            if c["before_sp_current"] == packet["command_end"]:
                high = c["before_sp_hi"]
            elif c["sp_current"] == packet["command_end"]:
                low, high = c["before_sp_lo"], c["current_hi"]
            elif not c["dp_last_lo"]:
                low = c["current_lo"]
        r["dp_complete"] = interval(low, high, c["offer_lo"], c["offer_hi"])
        r["dp_complete"][0] = max(0, r["dp_complete"][0])
        r["first_terminal_sample"] = not c["dp_last_lo"]


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if (mail["id"], mail["parameter"], mail["status"]) != (1541, 0, 0):
            raise ValueError("expected a test #1541 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("STR1 header is truncated")
    packet = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if (packet["magic"], packet["version"], packet["stride"], packet["repetitions"]) != (b"STR1", 1, ROW.size, 64):
        raise ValueError("unknown STR1 packet format")
    if packet["count"] != 2 * packet["per_visit"] or packet["completed"] > packet["count"]:
        raise ValueError("invalid STR1 reciprocal count")
    if len(raw) != HEADER.size + packet["completed"] * ROW.size:
        raise ValueError("STR1 packet length disagrees with its completed count")
    packet["magic"] = "STR1"
    packet["rows"] = rows = []
    clock_end = len(ROW_FIELDS) + len(CLOCK_FIELDS)
    for values in ROW.iter_unpack(raw[HEADER.size:]):
        r = dict(zip(ROW_FIELDS, values[:len(ROW_FIELDS)], strict=True))
        c = dict(zip(CLOCK_FIELDS, values[len(ROW_FIELDS):clock_end], strict=True))
        r["clock"] = c
        r["polls"] = values[clock_end:]
        describe_row(packet, r)
        rows.append(r)
    return packet


def check(packet):
    if packet["errors"] or packet["completed"] != packet["count"]:
        raise ValueError("STR1 failed or incomplete guest capture")
    rows = packet["rows"]
    halfway = packet["per_visit"]
    keys = ("width", "clean", "dma", "treatment")
    for a, b in zip(rows[:halfway], reversed(rows[halfway:]), strict=True):
        if a["visit"] != 0 or b["visit"] != 1 or any(a[k] != b[k] for k in keys):
            raise ValueError("STR1 reciprocal order mismatch")
    for r in rows:
        expected_mi = 0x21 if r["treatment"].startswith("draw") else 1
        if r["flags"] or r["groups"] != 64 or r["pending"] & 0x21 != expected_mi or r["ack"] & 0x21:
            raise ValueError("STR1 failed a per-visit guard")
        valid = all(n > 0 for n in r["polls"]) if r["dma"] else all(n == 1 for n in r["polls"])
        if not valid:
            raise ValueError("STR1 failed a BUSY ordinal guard")


def phase(*arms):
    return {"offer": shared(*(r["offer"] for r in arms)),
            "release": shared(*(r["release"] for r in arms)),
            "same_initial_ri": len({r["ri_before"] for r in arms}) == 1}


def paired(a, b):
    result = {"phase": phase(a, b), "sp_count": delta(a["sp_complete"], b["sp_complete"]),
              "cpu_loads": a["cpu_loads"] - b["cpu_loads"], "poll_total": sum(a["polls"]) - sum(b["polls"])}
    if "dp_complete" in a and "dp_complete" in b:
        result["dp_count"] = delta(a["dp_complete"], b["dp_complete"])
    return result


def summarize(packet):
    rows = {(r["visit"], r["treatment"], r["width"], r["clean"], r["dma"]): r
            for r in packet["rows"] if not r["flags"] and "sp_complete" in r}
    contrasts = {}
    for (visit, treatment, width, clean, dma), r in rows.items():
        key = f"{visit}/{treatment}/{width}/{clean}/{dma}"
        ref = rows.get((visit, treatment, width, clean, 0))
        warm = rows.get((visit, treatment, width, 0, dma))
        control32 = rows.get((visit, treatment, 32, clean, dma))
        open_park = rows.get((visit, "open-park", width, clean, dma))
        comparison = {}
        if dma and ref:
            comparison["read_minus_dry"] = paired(r, ref)
        if clean and warm:
            comparison["refill_minus_warm"] = paired(r, warm)
            warm_dry = rows.get((visit, treatment, width, 0, 0))
            if dma and ref and warm_dry:
                comparison["read_refill_minus_dry_refill"] = {
                    "phase": phase(r, warm, ref, warm_dry),
                    "sp_count": delta(delta(r["sp_complete"], warm["sp_complete"]),
                                      delta(ref["sp_complete"], warm_dry["sp_complete"])),
                }
        if width != 32 and control32:
            comparison["width_minus_32"] = paired(r, control32)
        if treatment.startswith("draw") and open_park:
            comparison["draw_minus_open_park"] = paired(r, open_park)
        if comparison:
            contrasts[key] = comparison
    return contrasts


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--rows", action="store_true", help="include all raw clocks, ordinals and witnesses")
    parser.add_argument("--check", action="store_true", help="validate a complete reciprocal packet")
    args = parser.parse_args()
    p = decode(args.raw.read_bytes())
    if args.check:
        check(p)
    p["contrasts"] = summarize(p)
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
