#!/usr/bin/env python3
"""Decode QDR1 and compare apertures without treating a pixel marker as draw issue."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from check_rdp_triangle_pipeline import delta, interval, shared, signed
from scope_mailbox import decode as decode_mailbox

HEADER = """
magic version count completed flags stride per_visit command end color depth predecessor successor
texture scan target alias code bytes offer_pc lw_pc live line age step stop poll control origin
width vsync hstart vstart xscale yscale
""".split()
ROW = """
visit draw refill flags ri_before ri_after vi_after sp_before sp_after command_hash color_hash z_hash
first_pixels second_pixels guards final_predecessor final_successor final_start final_end final_current
final_status final_mi ack start end demand seed age count port mode match prior_beam beam edge_lo
edge_hi offer_lo offer_hi
""".split()
SLOT = "gate lo hi data tag_before tag_after".split()
CUT = "lo value hi".split()
QUIET, MARKER, FETCH, TERMINAL, IRQ = range(5)
MODES = ("quiet", "marker", "fetch", "terminal", "irq")
BG = 0x296B


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1542, 0, 0):
            raise ValueError("expected #1542 QDR1 mailbox")
    off = 4 * len(HEADER)
    head = dict(zip(HEADER, struct.unpack_from(f">{len(HEADER)}I", data)))
    count, completed, stride = [head[k] for k in ("count", "completed", "stride")]
    if ((head["magic"], head["version"], stride) != (0x51445231, 1, 276)
            or completed > count or count != 2 * head["per_visit"]
            or len(data) != off + stride * completed):
        raise ValueError("invalid QDR1 header or length")

    rows = []
    for i in range(completed):
        words = struct.unpack_from(">69I", data, off + stride * i)
        row = dict(zip(ROW, words))
        if row["visit"] != i // head["per_visit"] or row["mode"] >= len(MODES) or row["count"] > 4:
            raise ValueError(f"invalid QDR1 visit {i}")
        ix = len(ROW)
        row["slots"] = []
        for j in range(4):
            slot = dict(zip(SLOT, words[ix:ix + len(SLOT)]))
            ix += len(SLOT)
            if j < row["count"]:
                slot["duration"] = signed(slot["hi"], slot["lo"])
                slot["opening"] = relative(row, slot["lo"], slot["lo"])
                slot["close"] = relative(row, slot["hi"], slot["hi"])
                row["slots"].append(slot)
        for key in ("prior", "first"):
            row[key] = dict(zip(CUT, words[ix:ix + len(CUT)]))
            ix += len(CUT)
        row["done"] = words[ix]
        row["phase"] = interval(row["offer_lo"], row["offer_hi"], row["edge_lo"], row["edge_hi"])
        row["watch"] = row["port"] & 0x1FFFFFFF
        if row["first"]["hi"]:
            row["observation"] = relative(row, row["first"]["lo"], row["first"]["hi"])
        if row["mode"] in (TERMINAL, IRQ) and row["first"]["hi"]:
            row["left_censored"] = not row["prior"]["hi"]
            row["event"] = relative(row, row["prior"]["lo"] if not row["left_censored"]
                                    else row["offer_lo"], row["first"]["hi"])
        rows.append(row)

    def treatment(r):
        return tuple(r[k] for k in ("draw", "refill", "age", "count", "mode", "port"))

    if not head["flags"] and (
            completed != count or any(
                treatment(rows[i]) != treatment(rows[-i - 1]) for i in range(head["per_visit"])
            )):
        raise ValueError("QDR1 reciprocal treatments do not match")
    return head, rows


def relative(row, lo, hi):
    return interval(lo, hi, row["offer_lo"], row["offer_hi"])


def phase_of(*rows):
    if len({row["beam"] for row in rows}) != 1:
        return None
    return shared(*(row["phase"] for row in rows))


def publication(rows):
    old = [row["observation"][0] for row in rows if row["first"]["value"] == BG]
    new = [row["observation"][1] for row in rows if row["first"]["value"] != BG]
    window = [max(old) if old else None, min(new) if new else None]
    return {
        "window": window, "old": len(old), "new": len(new),
        "common_offer_phase": phase_of(*rows),
        "monotone_window": None not in window and window[0] <= window[1],
    }


def comparisons(head, rows):
    report = {"flags": head["flags"], "rows": len(rows), "markers": {}, "pairs": [], "crossover": []}
    for visit in range(2):
        for address in ("predecessor", "successor"):
            subset = [r for r in rows if r["visit"] == visit and r["mode"] == MARKER
                      and r["draw"] and not r["flags"] and r["watch"] == head[address]]
            if subset:
                marker = publication(subset)
                marker["by_ri"] = {
                    f"{ri:08x}": publication([r for r in subset if r["ri_before"] == ri])
                    for ri in sorted({r["ri_before"] for r in subset})
                }
                report["markers"][f"{visit}:{address}"] = marker

    paired = {}
    for r in rows:
        if r["mode"] not in (QUIET, TERMINAL, IRQ) or r["flags"]:
            continue
        key = (r["visit"], r["draw"], r["age"], r["mode"])
        paired.setdefault(key, {})[r["refill"]] = r

    changes = {}
    endpoint_observations = []
    for r in rows:
        if "event" in r:
            endpoint_observations.append({
                "visit": r["visit"], "draw": bool(r["draw"]), "refill": bool(r["refill"]),
                "age": r["age"], "observer": MODES[r["mode"]], "phase": r["phase"],
                "interval": r["event"], "left_censored": r["left_censored"],
            })
    report["endpoints"] = endpoint_observations
    for (visit, draw, age, mode), arms in sorted(paired.items()):
        if set(arms) != {0, 1}:
            continue
        warm, refill = arms[0], arms[1]
        increments = [
            b["duration"] - a["duration"] for a, b in zip(warm["slots"], refill["slots"])
        ]
        entry = {
            "visit": visit, "draw": bool(draw), "age": age, "observer": MODES[mode],
            "common_offer_phase": phase_of(warm, refill),
            "opening_matched": [bool(shared(a["opening"], b["opening"]))
                                for a, b in zip(warm["slots"], refill["slots"])],
            "refill_minus_warm": increments,
        }
        if "event" in warm and "event" in refill:
            entry["event_refill_minus_warm"] = delta(refill["event"], warm["event"])
            entry["left_censored"] = warm["left_censored"] or refill["left_censored"]
        if mode == QUIET:
            marker = report["markers"].get(f"{visit}:successor")
            if draw and marker and marker["monotone_window"] and marker["common_offer_phase"]:
                slot = refill["slots"][0]
                first, last = marker["window"]
                phased = entry["common_offer_phase"] and shared(
                    marker["common_offer_phase"], entry["common_offer_phase"])
                if phased:
                    entry["intersects_publication_window"] = bool(shared(
                        [slot["opening"][0], slot["close"][1]], marker["window"]))
                    entry["straddles_publication_window"] = (
                        slot["opening"][1] < first and slot["close"][0] > last
                    )
        changes[visit, draw, age, mode] = entry
        report["pairs"].append(entry)

    for (visit, draw, age, mode), first in changes.items():
        if not draw:
            continue
        sham = changes.get((visit, 0, age, mode))
        if not sham or not first["common_offer_phase"] or not sham["common_offer_phase"]:
            continue
        common = shared(first["common_offer_phase"], sham["common_offer_phase"])
        if not common:
            continue
        slots = zip(*(r["slots"] for r in (
            paired[visit, 0, age, mode][0], paired[visit, 0, age, mode][1],
            paired[visit, 1, age, mode][0], paired[visit, 1, age, mode][1],
        )))
        entry = {
            "visit": visit, "age": age, "observer": MODES[mode], "common_offer_phase": common,
            "opening_matched": [bool(shared(*(s["opening"] for s in slot))) for slot in slots],
            "interaction": [b - a for a, b in zip(sham["refill_minus_warm"], first["refill_minus_warm"])],
        }
        if "event_refill_minus_warm" in first and "event_refill_minus_warm" in sham:
            entry["event_interaction"] = delta(first["event_refill_minus_warm"], sham["event_refill_minus_warm"])
            entry["left_censored"] = first["left_censored"] or sham["left_censored"]
        report["crossover"].append(entry)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--rows", action="store_true", help="include decoded raw rows")
    parser.add_argument("--allow-incomplete", action="store_true", help="inspect an unsuccessful capture")
    args = parser.parse_args()
    output = []
    invalid = False
    for path in args.packet:
        head, rows = decode(path.read_bytes())
        result = comparisons(head, rows)
        result["packet"] = str(path)
        result["header"] = head
        result["row_flags"] = Counter(row["flags"] for row in rows)
        if args.rows:
            result["raw"] = rows
        output.append(result)
        invalid |= bool(head["flags"] or head["completed"] != head["count"])
    print(json.dumps(output, indent=2))
    return int(invalid and not args.allow_incomplete)


if __name__ == "__main__":
    raise SystemExit(main())
