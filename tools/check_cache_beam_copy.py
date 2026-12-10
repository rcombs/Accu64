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
STORE_ROW = struct.Struct(">47I")
STORE_ARMS = tuple(product(("idle", "active"), (0, 8), ("cold", "resident"),
                           ("none", "first", "group")))
MODES = ("sham", "words", "memcpy")
ARMS = tuple(product((0, 4), ("cold", "resident"), ("uncached", "cold", "resident"), MODES))
ROWS = 2 * len(ARMS)
STORE_ROWS = 2 * len(STORE_ARMS)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Incomplete beam-copy packet")
    magic, version, ready, failed, tv, completed, code, pcm, scan, pcm_errors, *vi = HEADER.unpack_from(raw)
    if (magic, ready) != (MAGIC, 1) or version not in (9, 10):
        raise ValueError("Unexpected beam-copy packet header")
    total, layout = (ROWS, ROW) if version == 9 else (STORE_ROWS, STORE_ROW)
    if len(raw) != HEADER.size + total * layout.size or completed > total:
        raise ValueError("Unexpected beam-copy packet size")
    if version == 10:
        rows = decode_stores(raw[HEADER.size:])
    else:
        rows = decode_copies(raw[HEADER.size:])
    return dict(version=version, sha256=sha256(raw).hexdigest(), completed=completed, failed=failed,
                tv=tv, code=code, pcm=pcm, scan=scan, pcm_errors=pcm_errors,
                vi=dict(zip(VI_NAMES, vi, strict=True)), rows=rows)


def decode_copies(raw):
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw)):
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
    return rows


def decode_stores(raw):
    rows = []
    for i, w in enumerate(STORE_ROW.iter_unpack(raw)):
        visit, arm = divmod(i, len(STORE_ARMS))
        audio, source_offset, source_state, tap = STORE_ARMS[arm]
        launch, audio_edge = edge(w[6:10]), edge(w[21:25])
        copy, return_call, offer = list(w[14:16]), list(w[16:18]), list(w[25:27])
        opening = launch["count"][1]
        before, after = sound(w[27:34]), sound(w[34:41])
        spans = dict(stage=count_delta(copy[0], opening), copy=count_delta(copy[1], copy[0]),
                     caller_return=count_delta(return_call[1], return_call[0]),
                     beam=count_delta(opening, launch["count"][0]),
                     offer=count_delta(offer[1], offer[0]))
        if tap != "none":
            spans["store_cut"] = count_delta(w[20], opening)
            spans["cut_to_copy"] = count_delta(copy[0], w[20])
        rows.append(dict(visit=visit, arm=arm, audio=audio, source_offset=source_offset,
                         source_state=source_state, tap=tap, source=w[0], dest=w[1], kernel=w[2],
                         tags=list(w[10:14]), launch=launch, copy=copy, return_call=return_call,
                         stamp=w[20], audio_edge=audio_edge, offer=offer, before=before, after=after,
                         devices=list(w[41:45]), errors=w[45], failed=w[46], durations=spans,
                         launch_phase=relative(opening, audio_edge["count"]),
                         offer_age=relative(opening, offer)))
    return rows


def compare_stores(a, b):
    beam = intersection([a["launch_phase"], b["launch_phase"]])
    same_audio = a["audio"] == b["audio"]
    lengths = [[r["before"]["length"], r["after"]["length"]] for r in (a, b)]
    durations = a["durations"].keys() & b["durations"].keys()
    return dict(visits=[a["visit"], b["visit"]], arms=[a["arm"], b["arm"]],
                launch_phase=beam, offer_age=intersection([a["offer_age"], b["offer_age"]]),
                ai_lengths=lengths, same_audio=same_audio, failed=[a["failed"], b["failed"]],
                signed={name: a["durations"][name] - b["durations"][name] for name in sorted(durations)})


def store_controls(rows):
    key = ("visit", "audio", "source_offset", "source_state", "tap")
    lookup = {tuple(row[k] for k in key): row for row in rows}
    controls = {name: [] for name in ("cold_minus_resident", "split_minus_same", "active_minus_idle",
                                     "first_minus_unstamped", "group_minus_unstamped", "group_minus_first")}
    for (visit, audio, offset, state, tap), row in lookup.items():
        if state == "cold":
            controls["cold_minus_resident"].append(compare_stores(
                row, lookup[visit, audio, offset, "resident", tap]))
        if offset:
            controls["split_minus_same"].append(compare_stores(
                row, lookup[visit, audio, 0, state, tap]))
        if audio == "active":
            controls["active_minus_idle"].append(compare_stores(
                row, lookup[visit, "idle", offset, state, tap]))
        if tap != "none":
            controls[f"{tap}_minus_unstamped"].append(compare_stores(
                row, lookup[visit, audio, offset, state, "none"]))
        if tap == "group":
            controls["group_minus_first"].append(compare_stores(
                row, lookup[visit, audio, offset, state, "first"]))
    return controls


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
    store_scope = report["version"] == 10
    comparator = compare_stores if store_scope else compare
    rows = STORE_ROWS if store_scope else ROWS
    if store_scope:
        report["store_controls"] = store_controls(report["rows"])
    else:
        report["pairs"] = paired(report["rows"])
        report["placement_controls"] = placement_controls(report["rows"])
    report["references"] = {}
    for path in args.reference:
        reference = decode(path.read_bytes())
        if reference["version"] != report["version"]:
            p.error("comparison packets must use the same version")
        distances = [comparator(a, b) for a, b in zip(report["rows"], reference["rows"], strict=True)]
        report["references"][reference["sha256"]] = distances
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{report['completed']}/{rows} arms, ROM failure mask {report['failed']:#x}")
    return bool(report["failed"] or report["completed"] != rows)


if __name__ == "__main__":
    raise SystemExit(main())
