#!/usr/bin/env python3
"""Decode DPX1, DPH1, DPE1 and DPR1 allocating-store cuts from #2843."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_dirty_posted_train import edge_age, elapsed
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">66I")
ROW_LAYOUT_HEADER = Struct(">178I")
ROW = Struct(">80I")
HOLD_ROW = Struct(">88I")
HOLD_PHASE_ROW = Struct(">90I")
FRESH_ROW = Struct(">98I")
LATE = [(age, prefix, post, 0) for age in (52, 76) for prefix in range(163, 168) for post in (0, 1)]
SCHEDULES = {
    4 * (13 * (86 - first) + len(LATE)):
        [(age, prefix, 0, 0) for age in range(46, 83, 3) for prefix in range(first, 86)] + LATE
    for first in (78, 80)
}
HOLDS = [(42, prefix, post, step * 6)
         for step in range(5) for prefix in range(162, 173) for post in (0, 1)]
ADMISSION = [(age, prefix, 0, 0) for age in (42, 138) for prefix in (1, 64, 81, 82, 83, 84, 85)]
SPANS = ("prefix", "allocation", "whole", "tail")
ROW_OFFSETS = (0, 608, 616, 640)
ROW_LABELS = ("baseline", "unbroken", "split", "between-taps")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated crossing header")
    h = HEADER.unpack_from(raw)
    translated = h[0] == 0x44505231
    early = h[0] == 0x44504531 or translated
    terminal = h[0] == 0x44504831 or early
    header_size = HEADER.size
    origins = [h[11]]
    if translated:
        magic, parameter = "DPR1", 6
        layout = {1: HOLD_PHASE_ROW, 2: FRESH_ROW}.get(h[1])
        cases = ADMISSION if h[4] == 4 * len(ADMISSION) * len(ROW_OFFSETS) else None
        if len(raw) < ROW_LAYOUT_HEADER.size:
            raise ValueError("Truncated DPR1 header")
        header_size = ROW_LAYOUT_HEADER.size
        h = ROW_LAYOUT_HEADER.unpack_from(raw)
        origins = list(h[30:34])
        if tuple(origin - h[11] for origin in origins) != ROW_OFFSETS:
            raise ValueError("Unexpected DPR1 origins")
    elif early:
        magic, parameter = "DPE1", 4
        layout = HOLD_PHASE_ROW if h[1] == 2 else None
        cases = ADMISSION if h[4] == 4 * len(ADMISSION) else None
    elif terminal:
        magic, parameter = "DPH1", 3
        layout = {1: HOLD_ROW, 2: HOLD_PHASE_ROW}.get(h[1])
        cases = HOLDS if h[4] == 4 * len(HOLDS) else None
    else:
        magic, parameter = "DPX1", 2
        layout = ROW if h[1] == 1 else None
        cases = SCHEDULES.get(h[4])
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (
        2843, parameter, 0, magic
    ):
        raise ValueError(f"Expected the #2843 parameter-{parameter} {magic} mailbox")
    if h[0] != int.from_bytes(magic.encode(), "big") or layout is None or h[2] != layout.size or cases is None:
        raise ValueError(f"Unexpected {magic} header")
    if h[3] > h[4] or len(raw) != header_size + h[3] * layout.size:
        raise ValueError(f"Unexpected {magic} row count")
    start = 34 if translated else 30
    surveys = [[[h[i:i + 3] for i in range(first, first + 18, 3)] for first in (start, start + 18)]
               for start in range(start, start + 36 * len(origins), 36)]
    rows = []
    for i, w in enumerate(layout.iter_unpack(raw[header_size:])):
        order, index = divmod(i, 2 * len(cases) * len(origins))
        group, index = divmod(index, 2 * len(cases))
        origin_index = len(origins) - 1 - group if order else group
        mode, case = divmod(index, len(cases))
        expected_age, expected_prefix, expected_post, shift = cases[len(cases) - 1 - case if order else case]
        prefix, age, open_tap, close_tap = w[76:80]
        if (w[0], w[1], w[2], w[15], age, prefix) != (order, 0, expected_post, mode ^ order,
                                                     expected_age, expected_prefix):
            raise ValueError(f"Unexpected {magic} coordinate at visit {i}")
        row = dict(order=order, visible=w[15], post=w[2], flags=w[18], prefix=prefix,
                   age=age, ri=w[20:22], mi=w[22:24], tag_errors=[w[45], w[48]],
                   payload_errors=w[26:28], sink_first=w[6:10], sink_settled=w[10:14],
                   beam=w[32:36], final_beam=w[39:42], next_beam=w[73:76], ri_edge=w[65:68],
                   stamps=dict(open=w[36], before_fill=open_tap, after_fill=close_tap,
                               midpoint=w[58], post=w[56], midpoint_successor=w[59:61], final=w[37]))
        if translated:
            row.update(layout=ROW_LABELS[origin_index], source=origins[origin_index],
                       prime_word=w[44], ri_end=w[68:71])
        if layout is FRESH_ROW:
            row["anchor"] = dict(zip(
                ("pending_cause", "prior_beam", "prior_count", "ack", "clear_lo",
                 "clear_cause", "clear_hi", "after_cause"), w[90:98]))
        if terminal:
            step, *words = w[80:88]
            if step * 6 != shift:
                raise ValueError(f"Unexpected DPH1 shift at visit {i}")
            row.update(shift=shift, words=list(map(hex, words)))
            if early:
                if prefix == 1:
                    sw_pc = h[13]
                else:
                    slot = prefix - (62 if prefix == 64 else 80) - 1
                    sw_pc = h[15] + 4 * (2 + 10 * (slot // 2) + 4 * (slot % 2) + 1)
                row.update(sw_pc=hex(sw_pc), window_handoff_clocks=0 if prefix == 1 else 6)
            elif layout is HOLD_PHASE_ROW:
                row["stamps"]["pad"] = w[88:90]
        rows.append(row)
        if row["flags"]:
            continue
        start = w[36]
        row["open_age"] = edge_age(start, w[34:36])
        row["phase"] = (2 * (elapsed(start, h[7]) % 3) + elapsed(w[55], w[54]) - 1) % 6
        if early:
            row["opening_half"] = elapsed(w[55], w[54]) - 1
        row["bank_age"] = edge_age(start, w[65:67]) if w[67] else None
        row["spans"] = dict(zip(SPANS, (elapsed(open_tap, start), elapsed(close_tap, open_tap),
                                       elapsed(w[37], start), elapsed(w[37], close_tap))))
        survey = surveys[origin_index][row["visible"]]
        first, last = survey[0], survey[-1]
        steps = (last[2] - first[2]) // 2
        if steps != 5:
            raise ValueError("Missing independent VI survey")
        period = [elapsed(last[0], first[1]) // steps,
                  (elapsed(last[1], first[0]) + steps - 1) // steps]
        row["vi_period"] = period
        lines = (w[75] - w[33]) // 2
        fast, slow = period[0] - 2, period[1] + 2
        row["cause_from_public_192"] = [
            lines * fast - elapsed(w[74], w[34]),
            lines * slow - elapsed(w[73], w[35]),
        ]
        row["line_edges_from_open"] = [
            [elapsed(w[73], w[36]) - n * slow, elapsed(w[74], w[36]) - n * fast]
            for n in range(lines, -1, -1)
        ]
    report = dict(mailbox=mailbox, complete=h[3], expected=h[4], flags=h[5], elapsed=h[6],
                  clock_origin=h[7], addresses=dict(zip(
                      ("target", "victim", "sink", "source", "code", "loop", "post", "observer"), h[8:16])),
                  initial_vi=h[16:30], survey=surveys if translated else surveys[0], rows=rows, pairs=compare(rows))
    if translated:
        report.update(origins=dict(zip(ROW_LABELS, origins)), contrasts=compare_origins(rows))
    return report


def matched(rows):
    return (len({r["phase"] for r in rows}) == 1 and
            max(r["open_age"][0] for r in rows) <= min(r["open_age"][1] for r in rows))


def bank_overlap(rows):
    return (all(r["bank_age"] is not None for r in rows) and
            len({r["ri_edge"][2] & 0x10000 for r in rows}) == 1 and
            max(r["bank_age"][0] for r in rows) <= min(r["bank_age"][1] for r in rows))


def differences(a, b):
    return {key: b["spans"][key] - a["spans"][key] for key in SPANS}


def compare(rows):
    groups = defaultdict(list)
    for row in rows:
        if not row["flags"]:
            groups[row["age"], row["prefix"], row.get("shift", 0), row.get("layout", "")].append(row)
    pairs = []
    for (age, prefix, shift, layout), group in sorted(groups.items()):
        for a in group:
            for b in group:
                vertical = a["visible"] == 0 and b["visible"] == 1 and a["post"] == b["post"]
                posted = a["post"] == 0 and b["post"] == 1 and a["visible"] == b["visible"]
                if not (vertical or posted) or not matched((a, b)):
                    continue
                pairs.append(dict(age=age, prefix=prefix, contrast="passing-minus-empty" if vertical else "posted-minus-sham",
                                  post=b["post"], visible=b["visible"], orders=[a["order"], b["order"]],
                                  bank_overlap=bank_overlap((a, b)), delta=differences(a, b)))
                if "shift" in a:
                    pairs[-1]["shift"] = shift
                if layout:
                    pairs[-1]["layout"] = layout
    return pairs


def compare_origins(rows):
    """Subtract each empty-V sham before comparing origins in the same order."""
    groups = defaultdict(dict)
    for row in rows:
        if not row["flags"]:
            groups[row["order"], row["age"], row["prefix"]][row["layout"], row["visible"]] = row
    result = []
    for (order, age, prefix), group in groups.items():
        for reference, candidate in (("baseline", "unbroken"), ("unbroken", "split"),
                                     ("unbroken", "between-taps"), ("between-taps", "split")):
            keys = [(layout, visible) for layout in (reference, candidate) for visible in (0, 1)]
            if any(key not in group for key in keys):
                continue
            quartet = tuple(group[key] for key in keys)
            if not matched(quartet):
                continue
            a, b, c, d = quartet
            empty, passing = differences(a, c), differences(b, d)
            result.append(dict(order=order, age=age, prefix=prefix, reference=reference, candidate=candidate,
                               bank_overlap=bank_overlap(quartet), empty=empty, passing=passing,
                               net={key: passing[key] - empty[key] for key in SPANS}))
    return result


def passes(report):
    if report["flags"] or report["complete"] != report["expected"]:
        return False
    mailbox = report["mailbox"]
    if mailbox is None or mailbox["result"] == [1, 0, 0, 0]:
        return True
    kind, observed, low, high = mailbox["result"]
    return kind == 8 and elapsed(observed, low) <= elapsed(high, low)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing ROM verdict")
    args = parser.parse_args()
    report = decode(args.capture.read_bytes())
    print(json.dumps(report, indent=2))
    return int(args.check and not passes(report))


if __name__ == "__main__":
    raise SystemExit(main())
