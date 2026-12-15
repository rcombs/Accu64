#!/usr/bin/env python3
"""Decode SPX1 and compare primitive, span, pixel and word cost hypotheses."""

import argparse
import json
from pathlib import Path

from check_rdp_triangle_pipeline import delta, interval, shared, words
from scope_mailbox import decode as decode_mailbox

HEADER = (
    "magic version complete count errors stride list color depth texture code pitch y slot_words "
    "group_words texture_hash status_before status_timed"
).split()
DEVICE = "vi_control h_start v_start beam ri sp ai_len ai_status pi si mask cause".split()
CLOCK = (
    "start initial extension extension_age age observer pixel final gate offer_lo offer_hi extend_lo extend_hi"
).split()
BODY = (
    "sequence visit errors shape mode seed groups tap x width rows parts primitives spans pixels words page_rows "
    "mode_word opcode color_before depth_before color_hash depth_hash changed_color changed_depth "
    "command_hash prefix_hash primer_hash current end status raw_mi ack ri_before ri_after "
    "initial0 initial1 settled0 settled1"
).split()
OBSERVERS = ("tuple", "halfword", "terminal", "raw_irq", "cause", "qword")
SHAPES = ("NOP", "1x16", "2x16", "3x16", "4x16", "4x32", "8x16", "16x16",
          "32x16", "64x16", "128x16", "4x16 X+1", "8x16 split", "32x16 page end", "32x16 page cross")
MODES = ("opaque", "image read", "Z compare", "Z update", "image read + Z compare",
         "image read + Z update", "TMEM", "TMEM + image read", "interpenetrating Z")
SEEDS = ("far", "near", "clustered", "alternating")
TAPS = ("entry", "middle", "far", "row two")
HELD_OUT = (10, 11, 14)
CLOCK_METRICS = ("cause", "terminal", "raw_irq")


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1437, 22, 0):
            raise ValueError("expected a #1437 Span and pixel costs mailbox")
    n = len(HEADER) + len(DEVICE) * 2
    if len(data) < n * 4:
        raise ValueError("short SPX1 header")
    header = dict(zip(HEADER, words(data, 0, len(HEADER)), strict=True))
    if (header["magic"], header["version"], header["stride"], header["count"]) != (
            0x53505831, 1, 256, 482):
        raise ValueError("unsupported SPX1 header")
    if header["complete"] > header["count"] or len(data) != n * 4 + header["count"] * header["stride"]:
        raise ValueError("SPX1 length disagrees with header")
    for i, stage in enumerate(("before", "after")):
        header[stage] = dict(zip(DEVICE, words(data, 4 * (len(HEADER) + i * len(DEVICE)),
                                              len(DEVICE)), strict=True))
    rows = []
    for i in range(header["count"]):
        raw = words(data, n * 4 + i * header["stride"], header["stride"] // 4)
        row = dict(zip(CLOCK + BODY, raw[:len(CLOCK)] + raw[len(CLOCK) + 12:], strict=True))
        if row["sequence"] == 0:
            continue
        cuts = raw[len(CLOCK):len(CLOCK) + 12]
        row["reads"] = [dict(lo=cuts[j], value=cuts[j + 1], hi=cuts[j + 2])
                        for j in range(0, len(cuts), 3)]
        row["observer_name"] = OBSERVERS[row["observer"]]
        row["shape_name"] = SHAPES[row["shape"]]
        row["mode_name"] = MODES[row["mode"]]
        row["seed_name"] = SEEDS[row["seed"]]
        before, after = row["offer_lo"], row["offer_hi"]
        row["offer"] = interval(before, after, row["gate"], row["gate"])
        first, old = row["reads"][:2]
        row["observed"] = interval(first["lo"], first["hi"], before, after) if first["hi"] else None
        if row["observer_name"] in CLOCK_METRICS and first["hi"]:
            row["edge"] = interval(old["lo"] if old["hi"] else before, first["hi"], before, after)
        if row["observer_name"] == "qword":
            row["tap_name"] = TAPS[row["tap"]]
            row["word"] = (first["value"] << 32) | old["value"]
            row["state"] = ("clear" if row["word"] == (row["initial0"] << 32) | row["initial1"] else
                            "settled" if row["word"] == (row["settled0"] << 32) | row["settled1"] else
                            "partial")
        rows.append(row)
    if sorted(r["sequence"] for r in rows) != list(range(1, header["complete"] + 1)):
        raise ValueError("invalid SPX1 visit sequence")
    return header, rows


def case(row):
    return tuple(row[k] for k in ("shape", "groups", "mode", "seed"))


def endpoints(rows):
    data = {}
    for r in rows:
        if r.get("edge") is not None and not r["errors"]:
            data.setdefault((r["visit"], case(r)), {})[r["observer_name"]] = r
    return data


def contrasts(rows):
    pairs = []
    data = endpoints(rows)

    def record(visit, label, tests, signs):
        for metric in CLOCK_METRICS:
            group = [data.get((visit, key), {}).get(metric) for key in tests]
            if any(row is None for row in group):
                continue
            positive = [r["edge"] for r, sign in zip(group, signs) if sign > 0]
            negative = [r["edge"] for r, sign in zip(group, signs) if sign < 0]
            signed = delta([sum(x[i] for x in positive) for i in (0, 1)],
                           [sum(x[i] for x in negative) for i in (0, 1)])
            pairs.append(dict(visit=visit, label=label, metric=metric, cases=tests,
                              overlap=shared(*(r["offer"] for r in group)), signed=signed))

    for visit in range(2):
        for groups in (4, 12):
            for a, b, label in (
                (5, 6, "equal pixels, taller minus wider"),
                (6, 4, "same spans, eight minus four pixels"),
                (12, 6, "split minus single primitive"),
                (11, 4, "X+1 minus aligned"),
                (14, 13, "page crossing minus page end"),
            ):
                record(visit, label, [(a, groups, 0, 0), (b, groups, 0, 0)], (1, -1))
        base = (8, 12, 0, 0)
        record(visit, "image read without Z", [(8, 12, 1, 0), base], (1, -1))
        record(visit, "resident texture", [(8, 12, 6, 0), base], (1, -1))
        record(visit, "resident texture image read", [(8, 12, 7, 0), (8, 12, 6, 0)], (1, -1))
        for seed in range(4):
            record(visit, f"{SEEDS[seed]}: Z update minus compare",
                   [(8, 12, 3, seed), (8, 12, 2, seed)], (1, -1))
            record(visit, f"{SEEDS[seed]}: image read with Z update",
                   [(8, 12, 5, seed), (8, 12, 3, seed)], (1, -1))
        record(visit, "far: compare minus disabled", [(8, 12, 2, 0), base], (1, -1))
        for mode, label in ((2, "compare"), (3, "update"), (5, "read and update")):
            record(visit, f"{label}: alternating minus clustered",
                   [(8, 12, mode, 3), (8, 12, mode, 2)], (1, -1))
        for seed in (0, 1):
            record(visit, f"{SEEDS[seed]}: image read with compare",
                   [(8, 12, 4, seed), (8, 12, 2, seed)], (1, -1))
        for mode, read in ((2, 4), (3, 5)):
            record(visit, f"far: image read × {MODES[mode]} interaction",
                   [(8, 12, read, 0), (8, 12, mode, 0), (8, 12, 1, 0), base], (1, -1, -1, 1))
    return pairs


def dot(a, b):
    return sum(x * y for x, y in zip(a, b, strict=True))


def solve(design, response):
    """Small, scaled least-squares system with pivoting."""
    columns = list(zip(*design, strict=True))
    scale = [max(abs(x) for x in column) or 1 for column in columns]
    columns = [[x / unit for x in column] for column, unit in zip(columns, scale, strict=True)]
    matrix = [[dot(a, b) for b in columns] + [dot(a, response)] for a in columns]
    for i in range(len(matrix)):
        pivot = max(range(i, len(matrix)), key=lambda j: abs(matrix[j][i]))
        matrix[i], matrix[pivot] = matrix[pivot], matrix[i]
        div = matrix[i][i]
        if abs(div) < 1e-10:
            return None
        matrix[i] = [x / div for x in matrix[i]]
        for j, row in enumerate(matrix):
            if j != i:
                matrix[j] = [x - row[i] * y for x, y in zip(row, matrix[i], strict=True)]
    return [row[-1] / unit for row, unit in zip(matrix, scale, strict=True)]


def hypotheses(rows):
    """Fit the marginal cost of an extra group after subtracting matched NOPs."""
    data = endpoints(rows)
    results = []
    for visit in range(2):
        for metric in CLOCK_METRICS:
            points = []
            for shape in range(1, len(SHAPES)):
                cases = ((shape, 12), (0, 12), (shape, 4), (0, 4))
                cohort = [data.get((visit, (g, n, 0, 0)), {}).get(metric) for g, n in cases]
                if any(r is None for r in cohort) or shared(*(r["offer"] for r in cohort)) is None:
                    continue
                long, long_nop, short, short_nop = [r["edge"] for r in cohort]
                growth = delta(delta(long, long_nop), delta(short, short_nop))
                features = {k: cohort[0][k] / 12 for k in ("primitives", "spans", "pixels", "words")}
                points.append(dict(shape=shape, held=shape in HELD_OUT, features=features,
                                   time=[x / 8 for x in growth], long=delta(long, long_nop),
                                   short=delta(short, short_nop)))
            training = [p for p in points if not p["held"]]
            for resources in (("primitives", "spans", "pixels"), ("primitives", "spans", "words"),
                              ("primitives", "spans", "pixels", "words")):
                if len(training) < len(resources):
                    continue
                design = [[p["features"][k] for k in resources] for p in training]
                coeff = solve(design, [sum(p["time"]) / 2 for p in training])
                if coeff is None:
                    continue
                residuals = []
                for p in points:
                    fitted = dot([p["features"][k] for k in resources], coeff)
                    residuals.append(p | dict(fitted=fitted, residual=[t - fitted for t in p["time"]]))
                results.append(dict(visit=visit, metric=metric, count_per=dict(zip(resources, coeff)),
                                    residuals=residuals))
    return results


def publication(rows):
    groups = {}
    for r in rows:
        if r["observer_name"] == "qword" and not r["errors"] and r["observed"]:
            groups.setdefault((r["visit"], case(r), r["tap_name"]), []).append(r)
    result = []
    for (visit, geometry, tap), cohort in groups.items():
        clear = [r["observed"][0] for r in cohort if r["state"] == "clear"]
        first = [r["observed"][1] for r in cohort if r["state"] != "clear"]
        settled = [r["observed"][1] for r in cohort if r["state"] == "settled"]
        unsettled = [r["observed"][0] for r in cohort if r["state"] != "settled"]
        result.append(dict(visit=visit, case=geometry, tap=tap,
                           first_change=[max(clear, default=None), min(first, default=None)],
                           full_word=[max(unsettled, default=None), min(settled, default=None)]))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--require-complete", action="store_true")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("packets", type=Path, nargs="+")
    args = parser.parse_args()
    reports = []
    for packet in args.packets:
        header, rows = decode(packet.read_bytes())
        if args.require_complete and (header["complete"] != header["count"] or header["errors"] or
                                      any(row["errors"] for row in rows)):
            parser.error(f"{packet}: {header['complete']}/{header['count']}, flags {header['errors']:#x}")
        if not args.json:
            print(f"{packet}: {header['complete']}/{header['count']}, flags {header['errors']:#x}")
        reports.append(dict(path=str(packet), header=header, rows=rows, contrasts=contrasts(rows),
                            hypotheses=hypotheses(rows), publication=publication(rows)))
    if args.json:
        print(json.dumps(reports, indent=2))


if __name__ == "__main__":
    main()
