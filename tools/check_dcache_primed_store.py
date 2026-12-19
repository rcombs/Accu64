#!/usr/bin/env python3
"""Decode ISP1 primed store, successor refill and consecutive-store timings."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_dcache_paired_store import intersection, signed, ticks


HEADER = Struct(">39I")
ROW = Struct(">46I")
MAGIC = 0x49535031
STATES = ("warm", "near-clean", "far-clean", "near-dirty", "far-dirty")
GAPS = ("immediate", "aged", "train")
ADDRESSES = ("target", "near", "far", "demand", "same", "adjacent", "common")
SHARED_FIELDS = "code store_pc demand_pc stack origin scan_hash".split()
ROW_FIELDS = """
visit cell state byte adjacent gap flags mi_before mi_after h_before h_after target_backing data_errors
beam_lo beam_hi previous beam ri_lo ri_hi ri_old ri_new common_open common_close common_word
prime_open prime_close prime_word store_open store_close next_open next_close next_word sync ri_end beam_end
pre_first pre_last pre_demand post_first post_last post_demand backing_before
backing_first backing_second backing_third backing_last
""".split()
TIMES = {
    "common": ("common_open", "common_close"),
    "prime": ("prime_open", "prime_close"),
    "store": ("store_open", "store_close"),
    "gap_ticks": ("store_close", "next_open"),
    "successor": ("next_open", "next_close"),
    "suffix": ("next_close", "sync"),
}


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("truncated ISP1 header")
    words = HEADER.unpack_from(data)
    keys = "magic version stride full expected complete flags elapsed".split()
    p = dict(zip(keys, words[:8], strict=True))
    if ((p["magic"], p["stride"]) != (MAGIC, ROW.size) or p["version"] not in (1, 2)
            or p["full"] not in (0, 1) or p["complete"] > p["expected"]
            or p["expected"] != (88 if p["full"] else 24)
            or len(data) != HEADER.size + p["complete"] * ROW.size):
        raise ValueError("invalid ISP1 header or length")
    p["addresses"] = dict(zip(ADDRESSES, words[8:15], strict=True))
    p.update(zip(SHARED_FIELDS, words[15:21], strict=True))
    p["vi"] = words[21:35]
    p["grade"] = dict(zip(("kind", "value", "lower", "upper"), words[35:], strict=True))
    if p["grade"]["kind"] in (3, 8):
        for name in ("value", "lower", "upper"):
            p["grade"][name] = signed(p["grade"][name])
    p["rows"] = []
    beam_anchored = p["version"] == 2
    p["phase_source"] = "beam" if beam_anchored else "refresh-transition"
    fields = ROW_FIELDS
    if beam_anchored:
        aliases = {"ri_lo": "ri_before_lo", "ri_hi": "ri_before_hi", "ri_old": "ri_before",
                   "ri_new": "ri_after_hi", "ri_end": "ri_after"}
        fields = [aliases.get(name, name) for name in ROW_FIELDS]
    for words in ROW.iter_unpack(data[HEADER.size:]):
        r = dict(zip(fields, words, strict=True))
        if (r["visit"] > 1 or r["cell"] >= 44 or r["state"] >= len(STATES)
                or r["gap"] >= len(GAPS) or r["byte"] > 1 or r["adjacent"] > 1):
            raise ValueError("invalid ISP1 treatment")
        for name, (lo, hi) in TIMES.items():
            r[name] = ticks(r[hi], r[lo])
        lo, hi = (("beam_lo", "beam_hi") if beam_anchored else ("ri_lo", "ri_hi"))
        r["phase"] = {name: [ticks(r[f"{name}_open"], r[hi]), ticks(r[f"{name}_open"], r[lo])]
                      for name in ("common", "prime", "store", "next")}
        r["ri_from_beam"] = [ticks(r.get("ri_before_lo", r.get("ri_lo")), r["beam_hi"]),
                             ticks(r.get("ri_before_hi", r.get("ri_hi")), r["beam_lo"])]
        p["rows"].append(r)
    return p


def comparison(a, b):
    return dict(
        cells=[a["cell"], b["cell"]],
        beam=[a["beam"], b["beam"]],
        ri=[r.get("ri_before", r.get("ri_new")) for r in (a, b)],
        phase={name: intersection(a["phase"][name], b["phase"][name]) for name in a["phase"]},
        delta={key: b[key] - a[key] for key in TIMES},
    )


def summarize(packet, reference=None):
    observations = {}
    contrasts = {}
    for r in packet["rows"]:
        if not r["flags"]:
            key = (r["visit"], r["state"], r["byte"], r["adjacent"], r["gap"])
            observations[key] = r
    for key, a in observations.items():
        visit, state, byte, adjacent, gap = key
        label = f"{visit}/{STATES[state]}/{'sb' if byte else 'sw'}/{'adjacent' if adjacent else 'same'}/{GAPS[gap]}"
        options = (
            ("far-minus-near", state in (1, 3), (visit, state + 1, byte, adjacent, gap)),
            ("adjacent-minus-same", not adjacent, (visit, state, byte, 1, gap)),
            ("aged-minus-immediate", gap == 0, (visit, state, byte, adjacent, 1)),
            ("sb-minus-sw", not byte, (visit, state, 1, adjacent, gap)),
        )
        for name, enabled, other in options:
            if enabled and other in observations:
                contrasts.setdefault(name, {})[label] = comparison(a, observations[other])
    result = {k: v for k, v in packet.items() if k != "rows"}
    result["contrasts"] = contrasts
    result["timings"] = [{k: r[k] for k in ("visit", "cell", "flags", "phase", *TIMES)} for r in packet["rows"]]
    if reference is not None:
        if reference["phase_source"] != packet["phase_source"]:
            raise ValueError("ISP1 phase anchors differ")
        baseline = {(r["visit"], r["cell"]): r for r in reference["rows"] if not r["flags"]}
        result["packet_minus_reference"] = {
            f"{r['visit']}/{r['cell']}": comparison(baseline[(r["visit"], r["cell"])], r)
            for r in observations.values() if (r["visit"], r["cell"]) in baseline
        }
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        other = decode(args.reference.read_bytes()) if args.reference else None
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(packet, other) if args.summary or other else packet, indent=2))
    if (args.check or args.check_timing) and (packet["flags"] or packet["complete"] != packet["expected"]):
        parser.exit(1, f"ISP1 flags {packet['flags']:#x}, completed {packet['complete']}/{packet['expected']}\n")
    if args.check_timing:
        grade = packet["grade"]
        if grade["kind"] != 8 or not grade["lower"] <= grade["value"] <= grade["upper"]:
            parser.exit(1, f"ISP1 timing result {grade}\n")


if __name__ == "__main__":
    main()
