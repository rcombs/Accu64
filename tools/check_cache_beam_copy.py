#!/usr/bin/env python3
"""Decode the #1362 beam snapshot, copy, return and AI submission apertures."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_cache_victim_admission import intersection, relative
    from .check_cache_victim_short import HEADER, MAGIC
    from .check_cache_victim_walk import VI_NAMES, count_delta, edge, sound
else:
    from check_cache_victim_admission import intersection, relative
    from check_cache_victim_short import HEADER, MAGIC
    from check_cache_victim_walk import VI_NAMES, count_delta, edge, sound

ROW = struct.Struct(">37I")
MODES = ("sham", "words", "memcpy")
ARMS = tuple(product((0, 4), ("cold", "resident"), ("uncached", "cold", "resident"), MODES))
ROWS = 2 * len(ARMS)


def decode(raw):
    if len(raw) != HEADER.size + ROWS * ROW.size:
        raise ValueError("Unexpected beam-copy packet size")
    magic, version, ready, failed, tv, completed, code, pcm, scan, pcm_errors, *vi = HEADER.unpack_from(raw)
    if (magic, version, ready) != (MAGIC, 9, 1) or completed > ROWS:
        raise ValueError("Unexpected beam-copy packet header")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, arm = divmod(i, len(ARMS))
        align, source_state, dest_state, mode = ARMS[arm]
        launch, anchor = edge(w[6:10]), edge(w[20:24])
        copy, return_call, submit = list(w[14:16]), list(w[16:18]), list(w[18:20])
        opening = sound(w[24:31])
        at_edge = launch["count"]
        spans = dict(beam=count_delta(at_edge[1], at_edge[0]), stage=count_delta(copy[0], at_edge[1]),
                     copy=count_delta(copy[1], copy[0]), callee_tail=count_delta(return_call[0], copy[1]),
                     caller_return=count_delta(return_call[1], return_call[0]),
                     caller_setup=count_delta(submit[0], return_call[1]), submit=count_delta(submit[1], submit[0]),
                     before_submit=count_delta(submit[0], at_edge[1]))
        rows.append(dict(visit=visit, arm=arm, alignment=align, source_state=source_state, dest_state=dest_state,
                         mode=mode, source=w[0], dest=w[1], kernel=w[2], library=w[3], tags=list(w[10:14]),
                         launch=launch, copy=copy, return_call=return_call, submit=submit, anchor=anchor,
                         opening=opening, devices=list(w[31:35]), errors=w[35], failed=w[36], durations=spans,
                         copy_phase=relative(copy[0], at_edge), submit_phase=relative(submit[0], at_edge),
                         pcm_age=relative(anchor["count"][1], submit)))
    return dict(version=version, sha256=sha256(raw).hexdigest(), completed=completed, failed=failed,
                tv=tv, code=code, pcm=pcm, scan=scan, pcm_errors=pcm_errors,
                vi=dict(zip(VI_NAMES, vi, strict=True)), rows=rows)


def compare(a, b):
    return dict(visit=a["visit"], arms=[a["arm"], b["arm"]], modes=[a["mode"], b["mode"]],
                copy_phase=intersection([a["copy_phase"], b["copy_phase"]]),
                submit_phase=intersection([a["submit_phase"], b["submit_phase"]]),
                pcm_age=intersection([a["pcm_age"], b["pcm_age"]]),
                ai_lengths=[a["opening"]["length"], b["opening"]["length"]],
                failed=[a["failed"], b["failed"]],
                signed={name: value - b["durations"][name] for name, value in a["durations"].items()})


def paired(rows):
    result = []
    for sham, words, library in zip(rows[::3], rows[1::3], rows[2::3], strict=True):
        result.extend((compare(words, sham), compare(library, sham), compare(library, words)))
    return result


def placement_controls(rows):
    lookup = {(row["visit"], row["alignment"], row["source_state"], row["dest_state"], row["mode"]): row
              for row in rows}
    source, destination, alignment = [], [], []
    for key, row in lookup.items():
        visit, offset, src, dst, mode = key
        if src == "cold":
            source.append(compare(row, lookup[visit, offset, "resident", dst, mode]))
        if dst == "cold":
            destination.append(compare(row, lookup[visit, offset, src, "resident", mode]))
        if offset == 4:
            alignment.append(compare(row, lookup[visit, 0, src, dst, mode]))
    return dict(cold_minus_resident_source=source, cold_minus_resident_dest=destination,
                shifted_minus_aligned_dest=alignment)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    p.add_argument("--json", type=Path)
    args = p.parse_args()
    report = decode(args.packet.read_bytes())
    report["pairs"] = paired(report["rows"])
    report["placement_controls"] = placement_controls(report["rows"])
    report["references"] = {}
    for path in args.reference:
        reference = decode(path.read_bytes())
        distances = [compare(a, b) for a, b in zip(report["rows"], reference["rows"], strict=True)]
        report["references"][reference["sha256"]] = distances
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{report['completed']}/{ROWS} arms, ROM failure mask {report['failed']:#x}")
    return bool(report["failed"] or report["completed"] != ROWS)


if __name__ == "__main__":
    raise SystemExit(main())
