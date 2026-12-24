#!/usr/bin/env python3
"""Decode BSC1 and compare the RI/VI opening cutoffs with raw VI Cause.IP2."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox


TEST = 2855
LINE = 210
LINE_PERIOD = 2979
FIELD_PERIOD = 783527
GRID = 256
MARGIN = 2  # CPU clocks of Count/field-fit quantization at each endpoint.
BANK = 0x10000
IP2 = 0x400
CAUSE, CURRENT, REFRESH = range(3)
FLANK, MIDDLE, HALF_SWEEP = 160, 12, 48
FULL_OFFSETS = (-FLANK, *range(-HALF_SWEEP, HALF_SWEEP + 1), FLANK)
FULL_VISITS = 3 * len(FULL_OFFSETS)
COMPACT_VISITS = 9
HEAD = Struct(">19I")
ROW = Struct(">5Ii30I")
HEAD_FIELDS = """magic version count flags stride expected parameter elapsed code pc
                 status_live mask_saved mask_restored ri_initial ri_final resume_00
                 resume_01 resume_10 resume_11""".split()
ROW_FIELDS = """pass window field arm line offset flags mi_before cause_before mi_after cause_after ack ack_cause
                anchor_old_lo anchor_old anchor_old_hi anchor_new_lo anchor_new anchor_new_hi
                follow_old_lo follow_old follow_old_hi follow_new_lo follow_new follow_new_hi
                ri_before vi_before ri_after vi_after phase0 phase1 open value close gate complete""".split()


def difference(end, start):
    value = (end - start) & 0xffffffff
    return value - (1 << 32) if value & (1 << 31) else value


def geometry(index, parameter):
    visits = FULL_VISITS if parameter else COMPACT_VISITS
    group, slot = divmod(index, visits)
    visit, order = divmod(group, 2)
    reverse = (visit != 0) ^ (parameter == 2)
    window = order ^ reverse
    if parameter:
        step, arm = divmod(slot, 3)
        if reverse:
            arm = 2 - arm
            step = len(FULL_OFFSETS) - step - 1
        return visit, window, slot, arm, LINE, FULL_OFFSETS[step]
    field, phase = divmod(slot, 3)
    arm = 2 - field if window else field
    offsets = (MIDDLE, FLANK, -FLANK) if window else (MIDDLE, -FLANK, FLANK)
    return visit, window, field, arm, LINE + 8 * phase, offsets[phase]


def decode(blob):
    status = None
    if blob.startswith(MAILBOX_MAGIC):
        status, blob = decode_mailbox(blob)
        if (status["id"], status["raw_magic"]) != (TEST, "BSC1"):
            raise ValueError("unexpected cold selector")
    if len(blob) < HEAD.size:
        raise ValueError("truncated BSC1 header")
    h = dict(zip(HEAD_FIELDS, HEAD.unpack_from(blob), strict=True))
    if (h["magic"] != 0x42534331 or h["version"] != 1 or h["stride"] != ROW.size
            or h["parameter"] not in (0, 1, 2) or h["count"] > h["expected"]
            or h["expected"] != (4 * FULL_VISITS if h["parameter"] else 2 * COMPACT_VISITS)
            or len(blob) != HEAD.size + h["count"] * ROW.size):
        raise ValueError("invalid BSC1 packet size or geometry")
    if status is not None and status["parameter"] != h["parameter"]:
        raise ValueError("BSC1 selector and packet parameter disagree")
    h["rows"] = []
    for index, words in enumerate(ROW.iter_unpack(blob[HEAD.size:])):
        row = dict(zip(ROW_FIELDS, words, strict=True))
        if words[:6] != geometry(index, h["parameter"]):
            raise ValueError(f"invalid BSC1 visit order at row {index}")
        row["index"] = index
        row["half"] = difference(row["phase1"], row["phase0"]) - 1
        row["duration"] = difference(row["close"], row["open"])
        mode, positive = classify(row)
        row.update(mode=mode, positive=positive)
        h["rows"].append(row)
    if status is not None:
        h["mailbox"] = status
    return h


def classify(row):
    arm = row["arm"]
    if arm == CAUSE:
        return "cause", bool(row["value"] & IP2)
    if arm == CURRENT:
        return "current", row["value"] == row["line"]
    if arm != REFRESH:
        raise ValueError("invalid sampler arm")
    if not (row["ri_before"] ^ row["ri_after"]) & BANK:
        return "bank_held", False
    return ("bank_rise" if row["ri_after"] & BANK else "bank_fall",
            bool((row["value"] ^ row["ri_before"]) & BANK))


def period_grid(rows):
    def base(row):
        return (row["line"] - LINE) // 2 * LINE_PERIOD

    first, last = rows[0], rows[-1]
    span = last["field"] - first["field"]
    if not span:
        return range(FIELD_PERIOD * GRID, FIELD_PERIOD * GRID + 1)
    adjust = base(first) - base(last)
    lo = difference(last["anchor_old_lo"], first["anchor_new_hi"]) + adjust - 2
    hi = difference(last["anchor_new_hi"], first["anchor_old_lo"]) + adjust + 2
    return range(max((FIELD_PERIOD - 32) * GRID, lo * GRID // span),
                 min((FIELD_PERIOD + 32) * GRID, (hi * GRID + span - 1) // span) + 1)


def clock_rows(rows):
    origin = rows[0]["anchor_old_lo"]
    for r in rows:
        delta = (r["line"] - LINE) // 2 * LINE_PERIOD
        yield (
            r, 2 * (difference(r["anchor_old_lo"], origin) - delta),
            2 * (difference(r["anchor_new_hi"], origin) - delta),
            2 * (difference(r["follow_old_lo"], origin) - delta - 2 * LINE_PERIOD),
            2 * (difference(r["follow_new_hi"], origin) - delta - 2 * LINE_PERIOD),
            2 * (difference(r["open"], origin) - delta) + r["half"],
            2 * (difference(r["close"], origin) - delta),
        )


def fit(rows, margin=MARGIN):
    """Project both VI anchor reads and the shots onto the same field clock."""
    coords = list(clock_rows(rows))
    fits = []
    names = ("cause", "current", "bank_rise", "bank_fall")
    if len(rows) == COMPACT_VISITS:
        # Compact cuts use widely spaced shots. Report the moving BANK
        # cohorts present in each window.
        modes = {r["mode"] for r in rows}
        names = tuple(name for name in names if name in modes)
    for step in period_grid(rows):
        anchor_lo, anchor_hi = -(1 << 31), 1 << 31
        samples = defaultdict(dict)
        for r, before_lo, before_hi, after_lo, after_hi, start, end in coords:
            advance = (2 * step * r["field"] + GRID // 2) // GRID
            anchor_lo = max(anchor_lo, before_lo - advance - 2, after_lo - advance - 4)
            anchor_hi = min(anchor_hi, before_hi - advance + 2, after_hi - advance + 4)
            if r["mode"] == "bank_held":
                continue
            cuts = samples[r["mode"]]
            next_cut = (start - advance, end - advance, r["index"])
            positive = r["positive"]
            clamp = min if positive else max
            prior = cuts.get(positive, next_cut)
            extremum = clamp(next_cut, prior, key=lambda sample: sample[0])
            cuts[positive] = (extremum[0], clamp(next_cut[1], prior[1]), extremum[2])
        if anchor_lo > anchor_hi:
            continue
        if any(len(samples[name]) != 2 for name in names):
            continue
        if any(samples[name][False][k] - samples[name][True][k] > 2 * margin
               for name in names for k in (0, 1)):
            continue
        fits.append((step, samples))

    output = {"period": [fits[0][0] / GRID, fits[-1][0] / GRID] if fits else None,
              "samples": dict(Counter(r["mode"] for r in rows)), "cutoffs": {}}
    if not fits:
        return output
    for mode in names:
        output["cutoffs"][mode] = {
            f"{endpoint}_cpu_clocks": [
                min(cuts[mode][False][k] - cuts["cause"][True][0] - 2 * margin for _, cuts in fits),
                max(cuts[mode][True][k] - cuts["cause"][False][0] + 2 * margin for _, cuts in fits),
            ] for k, endpoint in enumerate(("opening", "closing"))
        }
        output["cutoffs"][mode]["last_clear_rows"] = sorted({cuts[mode][False][2] for _, cuts in fits})
        output["cutoffs"][mode]["first_set_rows"] = sorted({cuts[mode][True][2] for _, cuts in fits})
    return output


def summarize(packet):
    groups = defaultdict(list)
    for r in packet["rows"]:
        if not r["flags"]:
            groups[r["pass"], r["window"]].append(r)
    return [{"pass": visit, "window": window, **fit(rows)} for (visit, window), rows in groups.items()]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["fits"] = summarize(packet)
        bad = [i for i, r in enumerate(packet["rows"]) if r["flags"]]
        if not args.rows:
            del packet["rows"]
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps(packet, indent=2))
    bad_fit = packet["parameter"] and any(group["period"] is None for group in packet["fits"])
    if args.check and (packet["flags"] or bad or bad_fit or packet["count"] != packet["expected"]):
        raise SystemExit(f"BSC1 {packet['count']}/{packet['expected']}, flags {packet['flags']:#x}, rows {bad[:20]}")


if __name__ == "__main__":
    main()
