#!/usr/bin/env python3
"""Decode and compare standalone byte-store timing under VI scanout."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">32I")
TRIAL = struct.Struct(">32I")
VISITS = 4
VIDEO = {"blank": 0x13016, "aa0": 0x13016, "aa1": 0x13116, "aa0_no_dither_filter": 0x03016}
KERNELS = ("bytes", "word", "word_96_nops")
ORDER = tuple(product(range(VISITS), VIDEO, KERNELS, ("clean", "dirty")))
CLOCKS = ("edge_lo", "edge_hi", "previous", "current", "start", "mid", "end",
          "synced", "finish_line", "victim_first", "victim_last")
DEVICES = ("sp", "dp", "ai_len", "ai_status", "pi", "si", "mi")
TIMES = ("first_half", "second_half", "total", "sync")


def elapsed(end, begin):
    return ((end - begin + 0x80000000) & 0xffffffff) - 0x80000000


def decode(raw):
    size = HEADER.size + len(ORDER) * TRIAL.size
    if len(raw) != size:
        raise ValueError(f"Expected {size} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x42564931, 1, 1) or h[7] != VISITS:
        raise ValueError("Invalid cached byte-stream header")
    rows = []
    for (visit, video, kernel, victim), words in zip(ORDER, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True):
        c = dict(zip(CLOCKS, words[4:15], strict=True))
        rows.append(dict(
            visit=visit, video=video, kernel=kernel, victim=victim,
            failed=words[0], control=words[1], h_start=words[2], line_written=words[3],
            clock=c, start_from_edge=[elapsed(c["start"], c[k]) for k in ("edge_hi", "edge_lo")],
            timing=dict(first_half=elapsed(c["mid"], c["start"]), second_half=elapsed(c["end"], c["mid"]),
                        total=elapsed(c["end"], c["start"]), sync=elapsed(c["synced"], c["end"])),
            before=dict(zip(DEVICES, words[15:22], strict=True)),
            after=dict(zip(DEVICES, words[22:29], strict=True)),
            target_errors=words[29], victim_errors=words[30], guard_errors=words[31],
        ))
    return dict(failed=h[3], memory_bytes=h[4], tv=h[5], complete=h[6], addresses=h[8:11],
                setup_vi=h[11:25], initial=dict(zip(DEVICES, h[25:], strict=True)), rows=rows)


def idle(d):
    return (d["sp"] & 0xd == 1 and not d["dp"] & 0x742 and not d["ai_len"]
            and not d["ai_status"] & 0xc0000000 and not (d["pi"] | d["si"]) & 3
            and not d["mi"] & 0x37)


def check(data):
    errors = []
    if (data["failed"], data["memory_bytes"], data["tv"], data["complete"]) != (0, 0x800000, 1, len(ORDER)):
        return [f"Incomplete setup or trials (state {data['failed']}, {data['complete']}/{len(ORDER)})"]
    if data["addresses"] != (0x240000, 0x242000, 0x640000):
        errors.append("Cache aliases or scanout device placement")
    setup = (0x13016, 0x640000, 320, 1023, None, 0x03e52239,
             525, 3093, 0x0c150c15, 0, 0x002501ff, 0x000e0204, 512, 1024)
    if any(expected is not None and (actual & ~0x10000 if i == 0 else actual) !=
           (expected & ~0x10000 if i == 0 else expected)
           for i, (actual, expected) in enumerate(zip(data["setup_vi"], setup, strict=True))):
        errors.append("NTSC VI geometry")
    for row in data["rows"]:
        label = " ".join(str(row[k]) for k in ("visit", "video", "kernel", "victim"))
        c = row["clock"]
        upper = VIDEO[row["video"]]
        if (row["control"] & ~0x10000 != upper & ~0x10000 or
                row["h_start"] != (0 if row["video"] == "blank" else 0x006c02ec)):
            errors.append(f"{label}: VI mode or horizontal window")
        lo, hi = row["start_from_edge"]
        if (row["line_written"] & 0x3fe != 522 or c["previous"] & 0x3fe != 198 or
                c["current"] & 0x3fe != 200 or not 0 <= lo <= hi < 1000 or
                not 200 <= c["finish_line"] & 0x3fe < 510 or
                min(row["timing"].values()) < 0 or not 0 < row["timing"]["total"] < 100000):
            errors.append(f"{label}: beam or Count chronology")
        tag = 0x72c14e39 if row["victim"] == "clean" else 0x6594ad23
        if (row["failed"] or row["target_errors"] or row["victim_errors"] or row["guard_errors"]
                or (c["victim_first"], c["victim_last"]) != (tag, tag)):
            errors.append(f"{label}: target, victim or guards")
        if not (idle(row["before"]) and idle(row["after"])):
            errors.append(f"{label}: another device was active")
    return errors


def contrasts(data):
    values = {(r["visit"], r["video"], r["kernel"], r["victim"]): r["timing"] for r in data["rows"]}
    groups = {}

    def record(visit, label, a, b):
        groups.setdefault(label, []).append(dict(
            visit=visit, **{metric: values[(visit,) + a][metric] - values[(visit,) + b][metric] for metric in TIMES},
        ))

    for visit, kernel, victim in product(range(VISITS), KERNELS, ("clean", "dirty")):
        for active, reference in (("aa0", "blank"), ("aa1", "blank"), ("aa0", "aa1"),
                                  ("aa0_no_dither_filter", "aa0")):
            record(visit, f"{kernel}.{victim}.{active}_minus_{reference}",
                   (active, kernel, victim), (reference, kernel, victim))
        if victim == "dirty":
            for video in VIDEO:
                record(visit, f"{kernel}.{video}.dirty_minus_clean",
                       (video, kernel, "dirty"), (video, kernel, "clean"))
    return groups


def band(values):
    return [min(values), max(values)]


def comparisons(data, references):
    signed = contrasts(data)
    reference_contrasts = [contrasts(capture) for capture in references]
    by_arm = {(r["video"], r["kernel"], r["victim"]): [] for r in data["rows"]}
    for capture in references:
        for r in capture["rows"]:
            by_arm[r["video"], r["kernel"], r["victim"]].append(r["timing"]["total"])
    for r in data["rows"]:
        limits = band(by_arm[r["video"], r["kernel"], r["victim"]])
        r["hardware_total_band"] = limits
        r["total_minus_hardware"] = [r["timing"]["total"] - bound for bound in reversed(limits)]

    result = {}
    # Score each kernel separately against its same-mode scanout contrast.
    # Other intervals, including AA1 and absolute Count, remain visible.
    for name, samples in signed.items():
        reference_samples = [sample["total"] for capture in reference_contrasts for sample in capture[name]]
        physical = band(reference_samples)
        observed = band([sample["total"] for sample in samples])
        delta = [observed[0] - physical[1], observed[1] - physical[0]]
        scored = name.endswith((".aa0_minus_blank", ".aa0_minus_aa1"))
        overlap = delta[0] <= 0 <= delta[1]
        result[name] = dict(observed=observed, hardware=physical, observed_minus_hardware=delta,
                            scored=scored, overlap=overlap)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, nargs=2, metavar=("COLD_A", "COLD_B"),
                        help="Compare against two independent cold captures of this exact ROM")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    errors = check(data)
    data.update(errors=errors, contrasts=contrasts(data))
    check_failed = bool(errors)
    if args.reference and not errors:
        raw_references = [path.read_bytes() for path in args.reference]
        if raw_references[0] == raw_references[1]:
            parser.error("Hardware references must be independent captures")
        references = [decode(raw) for raw in raw_references]
        if any(check(capture) for capture in references):
            parser.error("Hardware references must pass functional and setup checks")
        data["comparison"] = comparisons(data, references)
        check_failed |= any(c["scored"] and not c["overlap"] for c in data["comparison"].values())
    print(json.dumps(data, indent=2))
    return int(check_failed)


if __name__ == "__main__":
    raise SystemExit(main())
