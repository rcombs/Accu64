#!/usr/bin/env python3
"""Decode the RVC1 resident SP crossover at a live VI compare."""
import argparse
from collections import Counter
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">36I")
ROW = struct.Struct(">41I")
HEADER_FIELDS = (
    "magic version count failed stride compare cpu release dma handler offer "
    "imem body results stop extension source local bytes "
    "h_start v_start control mask status old_vector old_mask vector_live vector_restored "
    "compare_mac_quiet compare_mac_dma compare_lqv_quiet compare_lqv_dma "
    "work_mac_quiet work_mac_dma work_lqv_quiet work_lqv_dma"
).split()
ROW_FIELDS = (
    "worker dma visit observer skew programmed_release programmed_poll flags "
    "anchor_lo anchor_hi release_lo release_hi dma_lo dma_hi raw_lo raw_hi raw_mi "
    "entry entry_mi status_lo at_irq status_hi offer_lo offer_hi after_offer irq_ack "
    "end_mi end_status end_pc end_mem end_source end_length end_ack "
    "iterations yield worker_hash dma_hash left right ri_before ri_after"
).split()
SKEWS_V1 = (-768, -192, -96, -48, -16, 0, 16, 48, 96, 192, 768)
SKEWS = (-768, -192, -96, -48, -16, 0, 16, 48, 64, 80, 96, 192, 288, 384, 512, 768)
OBSERVERS = ("vi", "sp", "irq")
WORKERS = ("mac", "lqv")


def signed(value):
    return (value + 0x80000000) % 0x100000000 - 0x80000000


def interval(row, stem):
    lo, hi = row[stem + "_lo"], row[stem + "_hi"]
    return [signed(lo - row["anchor_hi"]), signed(hi - row["anchor_lo"])]


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def outcome(row):
    if row["yield"]:
        return "final_poll" if row["iterations"] == 512 else "yield"
    return "offered_after_last_poll" if row["offer_hi"] else "normal_end"


def crossover(rows):
    groups = {}
    for row in rows:
        key = tuple(row[name] for name in ("visit", "worker", "dma", "skew"))
        groups.setdefault(key, {})[row["observer"]] = row
    for (visit, worker, dma, skew), cuts in groups.items():
        if any(o not in cuts or cuts[o]["flags"] for o in range(3)):
            continue
        vi, sp, irq = (cuts[o] for o in range(3))
        compare = interval(vi, "raw")
        end = interval(sp, "raw")
        # Independent dry observations bound only the normal BREAK.
        end_delta = subtract(end, compare)
        match = [max(interval(row, "release")[0] for row in cuts.values()),
                 min(interval(row, "release")[1] for row in cuts.values())]
        yield dict(visit=visit, worker=WORKERS[worker], dma=dma, skew=skew,
                   row=[vi["row"], sp["row"], irq["row"]],
                   release_match=match if match[0] <= match[1] else None,
                   release_to_compare=subtract(compare, interval(irq, "release")),
                   compare_to_raw_sp=end_delta,
                   compare_to_serviced_sp=subtract(interval(irq, "raw"), compare) if irq["raw_hi"] else None,
                   compare_to_irq=[signed(irq["entry"] - irq["anchor_hi"]) - compare[1],
                                   signed(irq["entry"] - irq["anchor_lo"]) - compare[0]],
                   compare_to_sig0=subtract(interval(irq, "offer"), compare) if irq["offer_hi"] else None,
                   dry_order=("unmatched" if match[0] > match[1] else "sp_first" if end_delta[1] < 0
                              else "vi_first" if end_delta[0] > 0 else "overlap"),
                   entry_sp_pending=bool(irq["entry_mi"] & 1), sp_pending_at_vi_ack=bool(irq["irq_ack"] & 1),
                   halted_at_status=bool(irq["at_irq"] & 1), outcome=outcome(irq), iterations=irq["iterations"])


def decode(raw):
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if (report["magic"], report["stride"]) != (0x52564331, ROW.size) or report["version"] not in (1, 2):
        raise ValueError("Expected RVC1")
    skews = SKEWS_V1 if report["version"] == 1 else SKEWS
    report["expected"] = 24 * len(skews)
    start = HEADER.size + 8 * ROW.size
    if report["count"] > report["expected"] or len(raw) != start + report["count"] * ROW.size:
        raise ValueError("Invalid RVC1 size")
    records = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, words, strict=True))
        row["skew"] = signed(row["skew"])
        row["row"] = i - 8
        records.append(row)
    report["calibration"], report["rows"] = records[:8], records[8:]
    report["signed"] = list(crossover(report["rows"]))
    report["outcomes"] = dict(Counter(x["outcome"] for x in report["signed"]))
    return report


def check(report):
    if report["failed"] or report["count"] != report["expected"]:
        bad = [(r["row"], r["flags"]) for r in report["calibration"] + report["rows"] if r["flags"]]
        raise ValueError(f"RVC1 flags={report['failed']:#x}, visits={report['count']}, rows={bad[:12]}")
    if (report["compare"], report["mask"], report["imem"],
          report["source"], report["local"], report["bytes"]) != (192, 8, 0x520, 0x1d0200, 0x500, 320):
        raise ValueError("Unexpected VI, worker or DMA geometry")
    if report["vector_live"] or report["old_vector"] != report["vector_restored"]:
        raise ValueError("Exception vector was not restored")
    skews = SKEWS_V1 if report["version"] == 1 else SKEWS
    expected = [(v, k ^ v, d ^ v, skew, o)
                for v in (0, 1) for k in (0, 1) for d in (0, 1)
                for skew in (skews if not v else reversed(skews))
                for o in ((0, 1, 2) if not v else (2, 1, 0))]
    for row, key in zip(report["rows"], expected, strict=True):
        if tuple(row[k] for k in ("visit", "worker", "dma", "skew", "observer")) != key:
            raise ValueError(f"Unexpected trial order at row {row['row']}")
        irq = row["observer"] == 2
        issued = bool(row["offer_hi"])
        if (row["end_status"] & 15 != 3 or row["end_pc"] != report["stop"] + 4
                or row["end_ack"] & 0x29 or row["end_mi"] & 0x21 != 1
                or row["end_mem"] != report["local"] + row["dma"] * report["bytes"]
                or row["end_source"] != report["source"] + row["dma"] * report["bytes"]
                or row["left"] != 0xda7166d2 or row["right"] != 0x258e992d
                or not 0 < row["iterations"] <= 512 or row["iterations"] % 16):
            raise ValueError(f"Invalid settled state at row {row['row']}")
        if irq:
            if (not row["entry"] or not row["entry_mi"] & 8 or row["irq_ack"] & 8
                    or issued == bool(row["at_irq"] & 1) or row["yield"] and not issued
                    or report["version"] >= 2 and not row["raw_mi"] & 1):
                raise ValueError(f"Invalid VI IRQ or SIG0 at row {row['row']}")
        elif issued or row["entry"] or row["yield"] or not row["raw_mi"] & (8 if row["observer"] == 0 else 1):
            raise ValueError(f"Invalid independent observation at row {row['row']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (ValueError, OSError, IndexError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
