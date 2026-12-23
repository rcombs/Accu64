#!/usr/bin/env python3
"""Read DPT1 from Accu64 test #2843, including reciprocal signed contrasts."""

import argparse
import json
import struct
from pathlib import Path


HEADER = struct.Struct(">67I")
ROW = struct.Struct(">76I")
SPAN_NAMES = ("whole", "prefix", "posted_issue", "settle", "successor", "second", "second_tail")


def elapsed(end, start):
    return (end - start) & 0xFFFFFFFF


def edge_age(stamp, edge):
    return [elapsed(stamp, edge[1]), elapsed(stamp, edge[0])]


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def comparison(control, treatment):
    return {
        "order": treatment["order"], "control_order": control["order"],
        **{key: treatment[key] for key in ("visible", "placement", "age")},
        "dwell": bool(treatment["arm"] & 2),
        "open_overlap": overlaps(treatment["open_age"], control["open_age"]),
        "bank_overlap": "open_bank_age" in treatment and "open_bank_age" in control
        and not ((treatment["bank_edge"][2] ^ control["bank_edge"][2]) & 0x10000)
        and overlaps(treatment["open_bank_age"], control["open_bank_age"]),
        "delta": {name: treatment["spans"][name] - control["spans"][name] for name in SPAN_NAMES},
    }


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("short DPT1 header")
    header = HEADER.unpack_from(data)
    magic, version, stride, profile, complete, expected, flags, runtime = header[:8]
    if (magic, version, stride) != (0x44505431, 1, ROW.size) or profile not in (0, 1):
        raise ValueError("invalid DPT1 header")
    if expected != (64 if profile else 8) or complete > expected or len(data) != HEADER.size + complete * stride:
        raise ValueError("invalid DPT1 row count")
    addresses = dict(zip(("target", "victim", "sink", "scanout", "code", "loop", "post", "wait", "successor"),
                         header[8:17]))
    survey = [[header[i:i + 3] for i in range(begin, begin + 18, 3)] for begin in (31, 49)]
    rows = []
    pairs = []
    phase_pairs = []
    seen = {}
    ages, arms = (2, 4) if profile else (1, 2)
    cells = 2 * ages * arms
    for index, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        order, placement, arm = raw[:3]
        visible, age, failed = raw[15], raw[17], raw[18]
        want_order, serial = divmod(index, 2 * cells)
        mode, cell = divmod(serial, cells)
        if want_order:
            cell = cells - 1 - cell
        key = (order, visible, placement, age, arm)
        if key != (want_order, mode ^ want_order, cell // (ages * arms), cell // arms % ages, cell % arms):
            raise ValueError(f"unexpected DPT1 coordinate {key} at visit {index}")
        row = {
            "order": order, "visible": visible, "placement": placement, "age": age, "arm": arm,
            "flags": failed, "target": addresses["target"] + 512 * placement,
            "victim": addresses["victim"] + 512 * placement,
            "split_address": addresses["target"] + 512 * placement + 2048,
            "page_crossings": [96, 224] if placement else [128],
            "vertical": raw[5], "h_start": raw[19], "ri": raw[20:22], "mi": raw[22:24],
            "tag_errors": [raw[45], raw[48]], "eviction_errors": raw[26], "data_errors": raw[27],
            "sink_first": raw[6:10], "sink_settled": raw[10:14],
            "beam_open": raw[32:36], "beam_end": raw[39:42],
            "next_beam": raw[73:76], "bank_edge": raw[65:68], "bank_end": raw[68:71],
            "count_origin": raw[71], "opening_triplet": [raw[54], raw[55], raw[36]],
            "stamps": [raw[i] for i in (36, 58, 56, 59, 60, 37, 38)],
        }
        seen[key] = row
        rows.append(row)
        if failed & 0x0F:
            continue
        op, split, post, successor, first, close, _ = row["stamps"]
        row["opening_phase"] = (2 * (elapsed(op, raw[71]) % 3) + elapsed(raw[55], raw[54]) - 1) % 6
        beam_edge = raw[34:36]
        row["open_age"] = edge_age(op, beam_edge)
        if raw[67]:
            row["open_bank_age"] = edge_age(op, raw[65:67])
        row["crossings"] = (raw[40] - raw[33]) // 2
        spans = [elapsed(end, start) for start, end in (
            (op, close), (op, split), (split, post), (post, successor), (successor, first),
            (successor, close), (first, close),
        )]
        row["spans"] = dict(zip(SPAN_NAMES, spans))
        if profile:
            first_edge, last_edge = survey[visible][0], survey[visible][-1]
            steps = (last_edge[2] - first_edge[2]) // 2
            if steps != 5:
                raise ValueError("missing independent VI survey")
            period = [elapsed(last_edge[0], first_edge[1]) // steps,
                      (elapsed(last_edge[1], first_edge[0]) + steps - 1) // steps]
            # Project backwards from the next edge on this same visit.
            # Retain the whole bracket in signed Count from the opening.
            count = (raw[75] - raw[33]) // 2
            end_lo, end_hi = [elapsed(e, op) for e in raw[73:75]]
            row["edges_from_open"] = [[end_lo - (count - n) * period[1],
                                       end_hi - (count - n) * period[0]]
                                      for n in range(1, count + 1)]
    for key, row in sorted(seen.items()):
        order, visible, placement, age, arm = key
        if not arm & 1 or "spans" not in row:
            continue
        for control_order in (order, order ^ 1):
            control = seen.get((control_order, visible, placement, age, arm - 1))
            if not control or "spans" not in control:
                continue
            pair = comparison(control, row)
            if control_order == order:
                pairs.append(pair)
            if pair["open_overlap"] and pair["bank_overlap"]:
                phase_pairs.append(pair)
    return dict(profile=profile, complete=complete, expected=expected, flags=flags, runtime=runtime,
                addresses=addresses, survey=survey, rows=rows, pairs=pairs, phase_pairs=phase_pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    if args.json:
        print(json.dumps(result, indent=2))
    else:
        print(f"{result['complete']}/{result['expected']} visits, flags 0x{result['flags']:x}")
        print("order control-order V placement age dwell beam-match bank-match " + " ".join(SPAN_NAMES))
        for pair in result["pairs"]:
            print(*(value for key, value in pair.items() if key != "delta"), *pair["delta"].values())
        print(f"{len(result['phase_pairs'])} comparisons overlap both VI and RI opening brackets")
    return int(args.check and (result["flags"] or result["complete"] != result["expected"]
                               or any(row["flags"] for row in result["rows"])) != 0)


if __name__ == "__main__":
    raise SystemExit(main())
