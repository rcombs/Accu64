#!/usr/bin/env python3
"""Decode DSC1 command-store and CURRENT aperture records."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">22I")
ROTATION = Struct(">I")
ROW = Struct(">43I")
FIELDS = ("magic version count completed failed stride list owner line h_start v_start vi_control "
          "vi_origin vi_width code seed_pc start_pc end_pc tap_pc color_image compare masked_status").split()
ROW_FIELDS = ("sequence visit direction observer slots seed failed edge_lo edge_hi prewrite seeded "
              "start_lo start_hi end_lo end_hi tap_lo tap_hi ordered value line complete "
              "ri_before ri_after mi_before mi_first mi_irq ack sp_before sp_after "
              "completion_lo completion_hi audit_lo audit_hi irq_lo irq_hi "
              "current status terminal backing color reference guard restore").split()
KINDS = ("store", "current", "register", "early", "late")
SEED = 0x60000000
BAD_TAIL = 128
COLORS = (0xF801F801, 0x07C107C1)


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def interval(row, field, origin_lo, origin_hi=None):
    if origin_hi is None:
        origin_hi = origin_lo
    return [delta(row[field + "_lo"], origin_hi), delta(row[field + "_hi"], origin_lo)]


def decode(blob):
    report = dict(zip(FIELDS, HEADER.unpack_from(blob), strict=True))
    if ((report["magic"], report["stride"]) != (0x44534331, ROW.size) or
            (report["version"], report["count"]) not in ((1, 804), (1, 1428), (2, 1428), (3, 1428))):
        raise ValueError("Unknown DSC1 report")
    rotation = ROTATION.unpack_from(blob, HEADER.size)[0] if report["version"] == 3 else 0
    header_size = HEADER.size + (ROTATION.size if report["version"] == 3 else 0)
    if rotation not in range(3):
        raise ValueError("Bad seed rotation")
    report["seed_rotation"] = rotation
    if len(blob) != header_size + report["count"] * ROW.size:
        raise ValueError("Wrong DSC1 report length")
    report["sha256"] = sha256(blob).hexdigest()
    rows = []
    for sample in ROW.iter_unpack(blob[header_size:]):
        if not sample[0]:
            break
        row = dict(zip(ROW_FIELDS, sample, strict=True))
        row["kind"] = KINDS[row["observer"]]
        row["seed_delta"] = row["seed"] - SEED
        row["phase_order"] = (row["seed_delta"] - rotation) % 3
        row["initial_color"] = COLORS[row["direction"]]
        row["replacement_color"] = COLORS[row["direction"] ^ 1]
        row["capture"] = ("old" if row["color"] == row["initial_color"] else
                          "new" if row["color"] == row["replacement_color"] else "other")
        row["cursor"] = {report["owner"]: "owner", report["list"]: "start",
                         report["list"] + 8: "end"}.get(row["value"], "other")
        # This is the residue of the Count mark, not a device clock.
        row["label_residue"] = ((row["tap_lo"] * 4) & 0xffffffff) % 3
        row["edge_to_count_write"] = [delta(row["prewrite"], row["edge_hi"]),
                                       delta(row["prewrite"], row["edge_lo"])]
        row["seed_relative"] = {key: interval(row, key, row["seed"])
                                for key in ("start", "end", "tap", "completion", "audit", "irq")}
        row["end_to_tap"] = interval(row, "tap", row["end_lo"], row["end_hi"])
        row["store_span"] = delta(row["tap_hi"], row["tap_lo"])
        row["ordered_span"] = delta(row["ordered"], row["tap_lo"])
        rows.append(row)
    report["rows"] = rows
    return report


def issues(r):
    out = []
    functional_mask = ~BAD_TAIL if r["version"] >= 2 else -1
    if r["count"] != r["completed"] or len(r["rows"]) != r["count"] or r["failed"] & functional_mask:
        out.append(("guest result", r["completed"], r["failed"]))
    if r["masked_status"] & 0x8001 or r["h_start"] or r["v_start"] != 0x03ff0000:
        out.append(("timer or VI guards",))
    controls = (2, 3, 4)
    slots = tuple(range(32)) if r["count"] == 804 else (*range(56), 72, 96)
    control_start = 2 * len(slots)
    cases = r["count"] // 4
    for i, row in enumerate(r["rows"]):
        visit, arm = divmod(i, 2 * cases)
        direction, q = divmod(arm, cases)
        tap, seed = divmod(cases - 1 - q if visit else q, 3)
        expected = (i + 1, visit, direction ^ visit,
                    tap % 2 if tap < control_start else controls[tap - control_start],
                    slots[tap // 2] if tap < control_start else 96, SEED + (seed + r["seed_rotation"]) % 3)
        actual = tuple(row[key] for key in ("sequence", "visit", "direction", "observer", "slots", "seed"))
        if actual != expected or row["failed"] & functional_mask or not row["complete"]:
            out.append(("visit or guest guard", row["sequence"], actual, expected, row["failed"]))
        if (row["mi_before"] & 0x29 or row["mi_first"] & 0x29 != 8 or not row["mi_irq"] & 0x20 or
                row["ack"] & 0x29 or row["current"] != r["list"] + 8):
            out.append(("device timeline", row["sequence"]))
    return out


def timing(r):
    return [x["sequence"] for x in r["rows"] if x["failed"] & BAD_TAIL]


def intersect(a, b):
    lo = max(a[0], b[0])
    hi = min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def match(a, b):
    return {"beam": intersect(a["edge_to_count_write"], b["edge_to_count_write"]),
            **{key: intersect(a["seed_relative"][key], b["seed_relative"][key])
               for key in ("start", "end", "tap")}}


def comparisons(r):
    cohorts = {(x["visit"], x["direction"], x["observer"], x["slots"], x["seed_delta"]): x
               for x in r["rows"]}
    for key, a in cohorts.items():
        visit, direction, observer, slot, seed = key
        partners = [("seed", (visit, direction, observer, slot, s))
                    for s in range(seed + 1, 3)]
        if observer in (0, 1):
            partners.append(("extra_cpu_slot", (visit, direction, observer, slot + 1, seed)))
        for axis, other in partners:
            if (b := cohorts.get(other)) is None:
                continue
            phase = match(a, b)
            yield dict(axis=axis, keys=[key, other], rows=[a["sequence"], b["sequence"]],
                       overlap=phase, ri_bank_equal=not (a["ri_before"] ^ b["ri_before"]) & 0x10000,
                       colors=[a["color"], b["color"]], results=[a["capture"], b["capture"]] if observer == 0
                       else [a["cursor"], b["cursor"]] if observer == 1 else None, values=[a["value"], b["value"]],
                       residues=[a["label_residue"], b["label_residue"]],
                       signed_store_count=b["store_span"] - a["store_span"],
                       signed_end_relative_open=b["end_to_tap"][0] - a["end_to_tap"][0])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--json", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    r = decode(args.packet.read_bytes())
    functional, late = issues(r), timing(r)
    if args.json:
        args.json.write_text(json.dumps(dict(report=r, issues=functional, late=late, pairs=list(comparisons(r))),
                                        indent=2) + "\n")
    print(f"DSC1 {r['completed']}/{r['count']} visits, flags {r['failed']:#x}, "
          f"{len(functional)} functional issues, {len(late)} late timing misses")
    print(r["sha256"])
    if functional:
        print(functional[:8])
    return bool((functional or late) and args.check)


if __name__ == "__main__":
    raise SystemExit(main())
