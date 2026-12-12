#!/usr/bin/env python3
"""Decode the #1156 medium-row scope without converting overlapping cuts into order."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s13I")
FIELDS = (
    "sequence flags visit shape split peer kind cut repeats source bytes before_status "
    "vi_control vi_h vi_v vi_beam ri_before ri_after release_lo release_hi end_lo end_hi "
    "tap_lo tap_hi negative_lo negative_hi clock_value dp_offer_lo dp_offer_hi "
    "dp_drain_lo dp_drain_hi sample sp_status sp_pc sp_mem sp_dram sp_rd sp_wr "
    "sp_rows_left raw_sp raw_dp ack current dpc_status ram_hash local_hash"
).split()
RECORD = struct.Struct(f">{len(FIELDS)}I")
PAIR = struct.Struct(">2I")
SHAPES = ("read72", "read200", "write112")
PEERS = ("quiet", "mapped", "dp-before-sp", "sp-before-dp")
KINDS = ("pre-offer", "post-offer", "break", "rsp-head", "rsp-tail", "rsp-busy",
         "rsp-dram", "cpu-head", "cpu-tail", "cpu-sham", "cpu-current",
         "busy-bracket-tail", "tail-then-busy", "matched-tail", "matched-busy", "matched-sham")
BUSY_PAIR_SLOTS = {"busy-bracket-tail": (-1, 1), "tail-then-busy": (1, 2)}
SEEDS = (0x76C44D23, 0x1CDF52A9)


def signed(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def delta(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def tag(seed, word):
    return seed ^ ((word * 0x39CB76F1) & 0xFFFFFFFF)


def decode(raw):
    (magic, version, count, complete, flags, stride, local, offer_pc, probe_pc,
     cpu_pc, cpu_read, cpu_dpc, commands, command_end) = HEADER.unpack_from(raw)
    pairs = version == 2
    end = HEADER.size + count * stride
    if ((magic, version) not in ((b"MRH1", 1), (b"MRC1", 1), (b"MRH2", 2)) or stride != RECORD.size or complete > count
            or len(raw) != end + (count * PAIR.size if pairs else 0)):
        raise ValueError("Invalid MRH header or packet length")

    rows = []
    groups = defaultdict(list)
    keys = set()
    for index, data in enumerate(RECORD.iter_unpack(raw[HEADER.size:end])):
        if index >= complete:
            break
        row = dict(zip(FIELDS, data))
        key = tuple(row[name] for name in ("visit", "shape", "split", "peer", "kind", "cut", "repeats"))
        if row["sequence"] != index + 1 or key in keys:
            raise ValueError("Missing, disordered or duplicated visit")
        keys.add(key)
        kind = KINDS[row["kind"]]
        low = row["tap_lo"]
        if not kind.startswith("cpu-"):
            # Negative and positive Cause reads on this visit bracket a signal.
            low = row["negative_lo"] or row["release_lo"]
        opening = [row["release_lo"], row["release_hi"]]
        row["tap_from_release"] = [signed(low, opening[1]), signed(row["tap_hi"], opening[0])]
        row["poll_width"] = signed(row["tap_hi"], row["tap_lo"])
        row["observation"] = kind
        if pairs:
            row["marker_left_censored"] = not kind.startswith("cpu-") and not row["negative_lo"]
        if kind in ("rsp-head", "rsp-tail", "cpu-head", "cpu-tail", "matched-tail", *BUSY_PAIR_SLOTS):
            word = 0 if kind.endswith("head") else row["bytes"] // 4 - 1
            prior, new = SEEDS if kind.startswith("cpu") else SEEDS[::-1]
            row["value_class"] = {tag(prior, word): "old", tag(new, word): "new"}.get(row["sample"], "other")
        if kind in ("rsp-busy", "matched-busy"):
            row["value_class"] = {0: "idle", 1: "busy"}.get(row["sample"], "other")
        if pairs and kind in BUSY_PAIR_SLOTS:
            row["busy_samples"] = list(PAIR.unpack_from(raw, end + index * PAIR.size))
            row["busy_slots"] = [row["cut"] + delta for delta in BUSY_PAIR_SLOTS[kind]]
        if kind == "rsp-dram":
            row["cursor_bytes"] = row["sample"] - row["source"]
        if kind == "cpu-current":
            row["cursor_bytes"] = row["sample"] - commands
            if magic == b"MRC1":
                row["tap_from_end"] = [signed(row["tap_lo"], row["end_hi"]),
                                       signed(row["tap_hi"], row["end_lo"])]
        if row["dp_offer_hi"]:
            row["dp_offer_from_release"] = [signed(row["dp_offer_lo"], opening[1]),
                                            signed(row["dp_offer_hi"], opening[0])]
        if row["dp_drain_hi"]:
            row["dp_drain_from_release"] = [signed(row["dp_drain_lo"], opening[1]),
                                            signed(row["dp_drain_hi"], opening[0])]
        rows.append(row)
        if not row["flags"]:
            groups[key[:4]].append(row)

    measurements = []
    for (visit, shape, split, peer), group in sorted(groups.items()):
        taps = defaultdict(dict)
        for row in group:
            taps[row["observation"]][row["cut"], row["repeats"]] = row
        result = dict(visit=visit, shape=SHAPES[shape], crossing=bool(split), peer=PEERS[peer])
        if not all((0, 1) in taps[k] for k in ("pre-offer", "post-offer", "break")):
            continue
        pre = taps["pre-offer"][0, 1]["tap_from_release"]
        post = taps["post-offer"][0, 1]["tap_from_release"]
        offer = [pre[0], post[1]]
        result["offer_from_release"] = offer
        result["break_from_offer"] = delta(taps["break"][0, 1]["tap_from_release"], offer)
        for repeats in (0, 4):
            stamp = taps["break"].get((0, repeats))
            if stamp:
                result[f"break_{repeats}_from_release"] = stamp["tap_from_release"]
        edges = {}
        for kind, active, finished in (("rsp-head", "old", "new"), ("rsp-tail", "old", "new"),
                                       ("rsp-busy", "busy", "idle"), ("cpu-head", "old", "new"),
                                       ("cpu-tail", "old", "new")):
            samples = sorted(taps[kind].values(), key=lambda row: row["cut"])
            old = None
            for sample in samples:
                value = sample.get("value_class")
                if value == active:
                    old = sample
                if value == finished and old:
                    edge = [old["tap_from_release"][0], sample["tap_from_release"][1]]
                    edges[kind] = dict(last_negative_cut=old["cut"], first_positive_cut=sample["cut"],
                                       from_release=edge, from_offer=delta(edge, offer),
                                       later_negative_cuts=[later["cut"] for later in samples
                                                            if later["cut"] > sample["cut"]
                                                            and later.get("value_class") == active])
                    break
        result["edges"] = edges
        if pairs:
            result["paired_samples"] = [
                dict(sequence=row["sequence"], design=row["observation"], slot=row["cut"],
                     repeats=row["repeats"], busy_slots=row["busy_slots"], busy=row["busy_samples"],
                     tail=row["value_class"], marker_from_release=row["tap_from_release"],
                     marker_from_offer=delta(row["tap_from_release"], offer),
                     marker_left_censored=row["marker_left_censored"])
                for row in group if row["observation"] in BUSY_PAIR_SLOTS
            ]
        if peer == 1 and all(kind in edges for kind in ("rsp-head", "rsp-tail")):
            head, tail = (edges[k]["from_release"] for k in ("rsp-head", "rsp-tail"))
            result["nonterminal_dpc_between_sp_edges"] = [
                row["cut"] for row in taps["cpu-current"].values()
                if 0 < row["cursor_bytes"] < command_end - commands
                and row["tap_from_release"][0] > head[1]
                and row["tap_from_release"][1] < tail[0]
            ]
        measurements.append(result)
    result = dict(sha256=sha256(raw).hexdigest(), count=count, complete=complete, flags=flags,
                layout=dict(local=local, offer_pc=offer_pc, probe_pc=probe_pc, cpu_pc=cpu_pc,
                            cpu_read=cpu_read, cpu_dpc=cpu_dpc, commands=commands, command_end=command_end),
                measurements=measurements, rows=rows)
    if magic == b"MRC1":
        summarize_continuation(result)
    if pairs:
        result["version"] = version
    return result


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def summarize_continuation(result):
    rows = result["rows"]
    cells = defaultdict(dict)
    local = []
    for row in rows:
        if row["observation"] != "cpu-current":
            local.append(row["sequence"])
            continue
        cells[row["visit"], row["cut"]][row["repeats"]] = row
    pairs = []
    for (visit, cut), arms in sorted(cells.items()):
        if set(arms) != {0, 1}:
            continue
        dry, held = arms[0], arms[1]
        comparable = (overlaps(dry["dp_offer_from_release"], held["dp_offer_from_release"])
                      and overlaps(dry["tap_from_end"], held["tap_from_end"])
                      and all(dry[k] == held[k] for k in ("vi_control", "vi_h", "vi_v", "vi_beam")))
        pairs.append(dict(visit=visit, programmed_cut=cut, matched_phase=comparable,
                          same_ri=dry["ri_before"] == held["ri_before"],
                          held_minus_no_sp_bytes=held["cursor_bytes"] - dry["cursor_bytes"],
                          held_sequence=held["sequence"], no_sp_sequence=dry["sequence"],
                          held_from_end=held["tap_from_end"], no_sp_from_end=dry["tap_from_end"],
                          held_bytes=held["cursor_bytes"], no_sp_bytes=dry["cursor_bytes"]))
    issues = []
    ages = (24, 30, 32, 34, 36, 38, 42, 78, 80, 82, 88, 90, 92, 94, 204, 208, 212)
    slots = (16, 20, 22, 28, 48, 56, 60, 64, 72)
    expected = {
        (visit, arm, kind, cut)
        for visit in range(2) for arm in range(2)
        for kind, cuts in (("cpu-current", ages), ("rsp-head", slots), ("rsp-tail", slots),
                           ("rsp-busy", slots), ("pre-offer", (0,)), ("post-offer", (0,)), ("break", (0,)))
        for cut in cuts
    }
    if expected != {(r["visit"], r["repeats"], r["observation"], r["cut"]) for r in rows} or any(
            (r["shape"], r["split"], r["peer"], r["bytes"]) != (1, 1, 1, 200) for r in rows):
        issues.append("missing or unexpected matrix rows")
    result.update(continuation_pairs=pairs, independent_sp_sequences=local, continuation_issues=issues)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Require all functional guards")
    parser.add_argument("--summary", action="store_true", help="Omit individual raw records")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    guards = any(row["flags"] for row in result["rows"])
    if args.summary:
        del result["rows"]
    print(json.dumps(result, indent=2))
    if args.check and (result["flags"] or guards or result["count"] != result["complete"]
                       or result.get("continuation_issues")):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
