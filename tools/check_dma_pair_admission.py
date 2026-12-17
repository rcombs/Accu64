#!/usr/bin/env python3
"""Decode Accu64 sequential wrapping DMA admission and drain."""

import argparse
from itertools import product
import json
from pathlib import Path

from check_text import batches

TEST_ID, SHORT_ID = 1050, 1576
ARMS = ("cpu_handshake", "autonomous")
EVENTS = ("first_sig1", "second_sig2", "second_busy", "second_drain", "raw_sp")
SAMPLES = ("accepted", "drained", "count_250000")
WIDTH, ROWS, STRIDE = 4096, 256, 8184
PAYLOAD = ROWS * WIDTH


def minus(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def position(cursor, base, end):
    if cursor == end:
        return PAYLOAD
    offset = cursor - base
    row, column = divmod(offset, STRIDE)
    if not (0 <= row < ROWS and 0 <= column <= WIDTH and not offset & 7):
        return None
    return row * WIDTH + column


def decode(text, generation=None, test_id=TEST_ID):
    by_generation = dict(batches(text))
    generation = generation if generation is not None else max(by_generation)
    kind, words, label = by_generation[generation][test_id]
    rows = {}
    active = False
    for line in text.splitlines():
        if not line.startswith("ACCU64/1 "):
            continue
        _, code, *fields = line.split()
        if code == "BEGIN":
            active = int(fields[0]) == generation
        if active and code == "END":
            break
        if (not active or code not in ("DMACHAIN", "DMACHAINWORDS", "DMACHAINEDGE", "DMACHAINSTATE", "OVERLAPSP")
                or fields[0] != str(test_id)):
            continue
        _, repeat, arm, *rest = fields
        key = int(repeat), int(arm)
        row = rows.setdefault(key, dict(visit=key[0], arm=ARMS[key[1]], events={}, samples={}))
        if code == "DMACHAIN":
            (failed, source, first_end, second_end, launch_hi, handshake_lo, handshake_hi,
             first_mem, first_dram, final_status, final_pc, final_mi, ack) = [
                 int(value, 10 if 4 <= i <= 6 else 16) for i, value in enumerate(rest)]
            row.update(failed=failed, source=source, first_end=first_end, second_end=second_end,
                       launch=[0, launch_hi], handshake=[handshake_lo, handshake_hi],
                       first_mem=first_mem, first_dram=first_dram, final_status=final_status,
                       final_pc=final_pc, final_mi=final_mi, ack=ack)
        elif code == "DMACHAINWORDS":
            row["words"] = [int(x, 16) for x in rest]
        elif code == "DMACHAINEDGE":
            index, lo, hi, status = rest
            row["events"][EVENTS[int(index)]] = dict(count=[int(lo), int(hi)], status=int(status, 16))
        else:
            sample = row["samples"].setdefault(SAMPLES[int(rest[0])], {})
            if code == "OVERLAPSP":
                _, lo, hi, status, pc, dram_before, mem, dram_after = rest
                sample.update(count=[int(lo), int(hi)], status=int(status, 16), pc=int(pc, 16),
                              dram_before=int(dram_before, 16), mem=int(mem, 16), dram_after=int(dram_after, 16))
            else:
                _, status, rd_len, wr_len, mi = rest
                sample.update(status_after=int(status, 16), rd_len=int(rd_len, 16),
                              wr_len=int(wr_len, 16), mi=int(mi, 16))

    for row in rows.values():
        launch = row["launch"]
        events = {key: edge["count"] for key, edge in row["events"].items()}
        for key in ("second_sig2", "second_busy"):
            if key in events and row["handshake"][1]:
                lo, hi = events[key]
                events[key] = [max(lo, row["handshake"][0]), hi]
        timing = {key: minus(count, launch) for key, count in events.items()}
        for key, a, b in (("sig1_to_admission", "second_busy", "first_sig1"),
                          ("second_service", "second_drain", "second_busy"),
                          ("drain_to_raw_sp", "raw_sp", "second_drain")):
            if a in events and b in events:
                timing[key] = minus(events[a], events[b])
        row["timing"] = timing
        for sample in row["samples"].values():
            # The second read's two cursor views share nearly the same
            # RDRAM addresses. Use the SP bank and SIG1 to disambiguate.
            if sample["mem"] & 0x1000 and sample["status"] & sample["status_after"] & 0x100:
                base, end = row["source"] + 8, row["second_end"]
                values = [position(sample[k], base, end) for k in ("dram_before", "dram_after")]
                sample["second_payload"] = values if None not in values and values[0] <= values[1] else None
    pairs = []
    for visit in sorted({visit for visit, _ in rows}):
        if (visit, 0) not in rows or (visit, 1) not in rows:
            continue
        a, b = [rows[visit, arm]["timing"] for arm in range(2)]
        pairs.append(dict(visit=visit, autonomous_minus_cpu={k: minus(b[k], a[k]) for k in a.keys() & b.keys()}))
    return dict(generation=generation, test_id=test_id, result=dict(kind=kind, words=words, label=label),
                rows=list(rows.values()), pairs=pairs)


def functional(report):
    errors = []
    kind, words = report["result"]["kind"], report["result"]["words"]
    if kind != "TIMING_MATCH" and (kind != "MATCH" or words != (0, 0, 0)):
        errors.append("Guest functional bitmap")
    axes = {(t["visit"], t["arm"]) for t in report["rows"]}
    if axes != set(product(range(2 if report.get("test_id") == SHORT_ID else 3), ARMS)):
        errors.append("Incomplete visit matrix")
    for row in report["rows"]:
        if row["failed"] or set(row["events"]) != set(EVENTS) or set(row["samples"]) != set(SAMPLES):
            errors.append(f"{row['visit']}/{row['arm']}: incomplete evidence")
            continue
        accept = row["samples"]["accepted"].get("second_payload")
        drain = row["samples"]["drained"].get("second_payload")
        if (accept is None or accept[1] >= PAYLOAD or drain != [PAYLOAD, PAYLOAD]
                or any(lo > hi for lo, hi in row["timing"].values())
                or row["samples"]["count_250000"]["count"][0] < 250000):
            errors.append(f"{row['visit']}/{row['arm']}: cursor and checkpoint")
    return errors


def windows(reports):
    groups = {}
    for report in reports:
        for row in report["rows"]:
            for key, bounds in row["timing"].items():
                groups.setdefault(f"{row['arm']}/{key}", []).append(bounds)
        for pair in report["pairs"]:
            for key, bounds in pair["autonomous_minus_cpu"].items():
                groups.setdefault(f"autonomous_minus_cpu/{key}", []).append(bounds)
    return {k: [min(x[0] for x in v), max(x[1] for x in v)] for k, v in sorted(groups.items())}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("transcript", type=Path)
    parser.add_argument("--generation", type=int)
    parser.add_argument("--test-id", type=int, choices=(TEST_ID, SHORT_ID), default=TEST_ID)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    if args.check_timing and len(args.reference) < 2:
        parser.error("--check-timing requires two independent console transcripts")
    try:
        report = decode(args.transcript.read_text(), args.generation, args.test_id)
        errors = functional(report)
        report.update(functional_issues=errors, windows=windows([report]))
        timing_issues = []
        if args.reference:
            refs = [decode(path.read_text()) for path in args.reference]
            if any(functional(ref) for ref in refs) or len({str(ref["rows"]) for ref in refs}) != len(refs):
                raise ValueError("References must contain distinct complete hardware visits")
            physical = windows(refs)
            report["comparison"] = {}
            for key, bound in physical.items():
                observed = report["windows"].get(key)
                overlaps = observed is not None and observed[0] <= bound[1] and observed[1] >= bound[0]
                report["comparison"][key] = dict(physical=bound, observed=observed, overlaps=overlaps,
                                                  signed=minus(observed, bound) if observed is not None else None)
                if not overlaps and key.split("/")[1] in ("second_busy", "second_drain", "second_service"):
                    timing_issues.append(key)
            report["timing_issues"] = timing_issues
    except (OSError, ValueError, KeyError, IndexError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2, sort_keys=True))
    return bool(errors or args.check_timing and timing_issues)


if __name__ == "__main__":
    raise SystemExit(main())
