#!/usr/bin/env python3
"""Decode DWA1 stores under silent AI and join actual beam/AI apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_dcache_dense_word import MODES, decode_sample, intersection

HEADER = struct.Struct(">29I")
ROW = struct.Struct(">58I")
AUDIO = ("empty", "single", "full")
PREFIXES = (2, 4, 6, 8, 12, 16, 24, 32, 64, 128, 256, 384, 512)


def signed(value, origin):
    return ((value - origin + (1 << 31)) & 0xffffffff) - (1 << 31)


def classify(row):
    if not row["audio_valid"] or row["audio"] == "empty":
        return None
    before, after = row["ai_before"], row["ai_after"]
    consumed = before["len"] - after["len"]
    if consumed == 0:
        return dict(kind="no-decrement", bytes=0)
    if consumed != 8:
        return dict(kind="multiple-decrements", bytes=consumed)
    first, second = row["history"]
    # Use both measured edges to bound the local public AI_LEN period.
    # The projection identifies publication, not the internal fetch clock.
    n = (second["len"] - before["len"]) // 8 + 1
    period = (signed(second["lo"], first["hi"]), signed(second["hi"], first["lo"]))
    opening, close, _, _ = row["count"]
    issue = row["issue"]
    projection = [signed(second["lo"], opening) + n * period[0],
                  signed(second["hi"], opening) + n * period[1]]
    outer = [signed(before["lo"], opening), signed(after["hi"], opening)]
    edge = intersection(projection, outer)
    return dict(kind="projected-inside" if edge and 0 <= edge[0] <= edge[1] <= issue else "outer-only",
                bytes=8, period=period, projected_from_open=projection,
                outer_from_open=outer, overlap=edge)


def compare(active, empty):
    age = intersection(active["opening_age"], empty["opening_age"]) if active["edge"][1] == empty["edge"][1] else None
    a_lo, a_hi = (signed(active["count"][1], active["edge"][i]) for i in (3, 2))
    e_lo, e_hi = (signed(empty["count"][1], empty["edge"][i]) for i in (3, 2))
    return dict(visit=active["visit"], empty_visit=empty["visit"], mode=active["mode"],
                cell=active["cell"], lines=active["lines"], audio=active["audio"],
                common_age=age, ri_equal=active["ri"] == empty["ri"],
                issue=[empty["issue"], active["issue"]],
                issue_delta=active["issue"] - empty["issue"],
                beam_relative_finish_delta=[a_lo - e_hi, a_hi - e_lo],
                sync_delta=active["through_sync"] - empty["through_sync"],
                ordered_delta=active["through_ordered_read"] - empty["through_ordered_read"],
                publication=active["publication"])


def prefix_compare(first, second):
    common = intersection(first["opening_age"], second["opening_age"])
    if (not common or first["edge"][:2] != second["edge"][:2]
            or first["ri"][0] != second["ri"][0]
            or first["opening_half"] != second["opening_half"]):
        return None
    fields = ("issue", "through_sync", "through_ordered_read", "readback_duration")
    return dict(visits=[first["visit"], second["visit"]], lines=[first["lines"], second["lines"]],
                modes=[first["mode"], second["mode"]], common_age=common, half=first["opening_half"],
                ri_before=first["ri"][0], ri_after_equal=first["ri"][1] == second["ri"][1],
                beam_transitions=[first["line_transitions"], second["line_transitions"]],
                **{field + "_delta": second[field] - first[field] for field in fields})


def prefix_comparisons(rows):
    arms = {(r["visit"], r["cell"], r["mode"]): r for r in rows if not r["flags"]}
    contrasts, increments = [], []
    for (visit, cell, mode), first in arms.items():
        for other_visit in (visit, 1 - visit):
            if mode == "closed" and (second := arms.get((other_visit, cell, "visible"))):
                if comparison := prefix_compare(first, second):
                    contrasts.append(comparison)
            if second := arms.get((other_visit, cell + 1, mode)):
                if comparison := prefix_compare(first, second):
                    increments.append(comparison)
    return dict(visible_minus_closed=contrasts, prefix_increments=increments)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DWA1 header")
    (magic, version, complete, expected, flags, stride, sweep, target, victim, origin,
     pcm, second, code, first_pc, scan_hash, *vi) = HEADER.unpack_from(raw)
    if magic != 0x44574131 or version not in (1, 2, 3) or stride != ROW.size:
        raise ValueError("Invalid DWA1 packet header")
    prefix = version == 3
    valid_sweep = (2,) if prefix else (1,) if version == 2 else (0, 1)
    valid_counts = ((4 * len(PREFIXES),) if prefix else range(88, 153, 2) if version == 2
                    else (80, 88) if sweep else (8,))
    if (sweep not in valid_sweep or expected not in valid_counts
            or not 0 <= complete <= expected or len(raw) != HEADER.size + complete * stride):
        raise ValueError("Invalid DWA1 packet length")
    rows = []
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        visit, mode, dense, phase, failed, horizontal, before_ri, after_ri, before_mi, after_mi, *guards = words[:14]
        cell, audio, delay, issue_lo, issue_hi, edge_lo, edge_hi = words[37:44]
        row = dict(visit=visit, mode=MODES[mode], dense=bool(dense), flags=failed,
                   horizontal=horizontal, ri=[before_ri, after_ri], mi=[before_mi, after_mi],
                   eviction=guards[:2], eviction_errors=guards[2], data_errors=guards[3],
                   cell=cell, audio=AUDIO[audio], offer_delay=delay, offer=[issue_lo, issue_hi],
                   offer_edge=[edge_lo, edge_hi], **decode_sample(words[14:37]))
        tap = ("lo", "len", "status", "hi")
        row["ai_before"] = dict(zip(tap, words[44:48], strict=True))
        row["ai_after"] = dict(zip(tap, words[48:52], strict=True))
        if prefix:
            if (visit > 1 or audio != 0 or cell >= len(PREFIXES)
                    or (not failed and (row["lines"] != PREFIXES[cell] or phase > 1))):
                raise ValueError("Invalid empty-AI prefix arm")
            row.update(opening_half=phase, gate_count=words[52:54],
                       ri_brackets=[words[54:56], words[56:58]],
                       readback_duration=signed(row["count"][3], row["closing_beam"][2]))
            rows.append(row)
            continue
        edge = ("lo", "hi", "len")
        row["history"] = [dict(zip(edge, words[i:i + 3], strict=True)) for i in (52, 55)]
        first, last = row["history"]
        row["audio_valid"] = not failed and (
            audio == 0 or first["len"] == last["len"] + 8 and
            0 < row["ai_after"]["len"] <= row["ai_before"]["len"] <= last["len"])
        row["publication"] = classify(row)
        rows.append(row)

    report = dict(sha256=sha256(raw).hexdigest(), complete=complete, expected=expected, flags=flags,
                  sweep=bool(sweep), target=target, victim=victim, origin=origin, pcm=pcm, second=second,
                  code=code, first_pc=first_pc, scan_hash=scan_hash, vi=vi, rows=rows)
    if prefix:
        return dict(report, **prefix_comparisons(rows))

    pairs = {}
    for row in rows:
        pairs.setdefault((row["visit"], row["mode"], row["cell"]), {})[row["audio"] == "empty"] = row
    comparisons, reciprocal = [], []
    for key, arms in pairs.items():
        if len(arms) != 2:
            continue
        active, empty = arms[False], arms[True]
        comparisons.append(compare(active, empty))
        other = pairs.get((1 - key[0], key[1], key[2]), {}).get(True) if key[0] < 2 else None
        if other:
            reciprocal.append(compare(active, other))
    return dict(report, pairs=comparisons, reciprocal_pairs=reciprocal)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    print(json.dumps(report, indent=2))
    return int(args.check and (report["flags"] or report["complete"] != report["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
