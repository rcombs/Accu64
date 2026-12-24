#!/usr/bin/env python3
"""Fit the ICL1 single-refill openings to independent VI Cause.IP2 reads."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_vi_ri_cutoff import GRID, LINE, clock_rows, difference, period_grid
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox


MAGIC = 0x49564331
FORWARD_PARAMETERS = (7, 15)
REVERSE_PARAMETERS = (8, 16)
PARAMETERS = FORWARD_PARAMETERS + REVERSE_PARAMETERS
HOT, REFILL, CAUSE, CURRENT = range(4)
ARMS = ("hot", "refill", "cause", "current")
FIRST, LAST, FLANK = -96, 160, 256
OBSERVER_HALF = 36
OFFSETS = (-FLANK, *range(FIRST, LAST + 1), FLANK)
MARGIN = 2  # CPU clocks at each field-fit or cutoff endpoint, as in BSC1.
HEAD = Struct(">182I")
ROW = Struct(">4Ii31I")
HEAD_FIELDS = """magic version count flags stride parameter origin elapsed runner open pair close
                 read scan a_pc cold_b hot_b ri_initial ri_final live_status mi_saved mi_restored""".split()
ROW_FIELDS = """visit window field arm offset flags mi_before cause_before mi_after cause_after ack ack_cause
                anchor_old anchor_new anchor_old_lo anchor_new_hi follow_old follow_new follow_old_lo follow_new_hi
                ri_before ri_after pre_open open close post_close gate value
                pre_tag_a pre_tag_b post_tag_a post_tag_b ret_a ret_b trace_arm complete""".split()


def schedule(parameter):
    arms = range(len(ARMS))
    for visit in ((0, 1) if parameter in FORWARD_PARAMETERS else (1, 0)):
        order = (1, 0) if visit else (0, 1)
        for window in order:
            field = 0
            for offset in reversed(OFFSETS) if visit else OFFSETS:
                for arm in reversed(arms) if visit else arms:
                    if (abs(offset) == FLANK or arm == REFILL
                            or (arm == HOT and (offset - FIRST) % 8 == 0)
                            or (arm >= CAUSE and abs(offset) <= OBSERVER_HALF)):
                        yield visit, window, field, arm, offset
                        field += 1


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
        if (mailbox["id"], mailbox["raw_magic"]) != (2414, "IVC1"):
            raise ValueError("Unexpected ICL1 compare mailbox")
    if len(blob) < HEAD.size:
        raise ValueError("Truncated IVC1 header")
    words = HEAD.unpack_from(blob)
    header = dict(zip(HEAD_FIELDS, words[:len(HEAD_FIELDS)], strict=True))
    trials = list(schedule(header["parameter"]))
    if (header["magic"] != MAGIC or header["version"] != 1 or header["parameter"] not in PARAMETERS
            or header["stride"] != ROW.size or header["count"] > len(trials)
            or len(blob) != HEAD.size + header["count"] * ROW.size
            or (mailbox and header["parameter"] != mailbox["parameter"])):
        raise ValueError("Invalid IVC1 packet")
    header["device_snapshots"] = words[len(HEAD_FIELDS):]
    header["rows"] = []
    for index, values in enumerate(ROW.iter_unpack(blob[HEAD.size:])):
        if values[:5] != trials[index]:
            raise ValueError(f"Invalid IVC1 visit order at row {index}")
        r = dict(zip(ROW_FIELDS, values, strict=True))
        r.update(index=index, line=LINE)
        if r["complete"]:
            r["half"] = 2 - difference(r["open"], r["pre_open"])
            r["closing_half"] = difference(r["post_close"], r["close"]) - 1
            r["clocks"] = 2 * difference(r["close"], r["open"]) + r["closing_half"] - r["half"]
            r["phase"] = (2 * (((r["open"] - header["origin"]) & 0xffffffff) % 3) + r["half"]) % 6
        header["rows"].append(r)
    header.update(expected=len(trials), mailbox=mailbox)
    return header


def cutoff(samples, margin):
    # The actual read issues in the instruction after the OPEN stamp.
    old = max((clock + 1 for clock, state in samples if not state), default=None)
    new = min((clock + 1 for clock, state in samples if state), default=None)
    if old is None or new is None:
        return None
    return old - margin, new + margin


def quiet_clocks(phase):
    return 57 + (phase % 3 == 2)


def summarize_group(rows):
    coordinates = list(clock_rows(rows))
    openings = defaultdict(list)
    refill_bounds = defaultdict(list)
    periods, current_offsets, inverted = [], [], []
    for period in period_grid(rows):
        anchor_lo, anchor_hi = -(1 << 31), 1 << 31
        cause, current, refills = [], [], []
        for r, before_lo, before_hi, after_lo, after_hi, start, _ in coordinates:
            advance = (2 * period * r["field"] + GRID // 2) // GRID
            anchor_lo = max(anchor_lo, before_lo - advance - 2, after_lo - advance - 4)
            anchor_hi = min(anchor_hi, before_hi - advance + 2, after_hi - advance + 4)
            clock = start - advance
            if r["arm"] == CAUSE:
                cause.append((clock, bool(r["value"] & 0x400)))
            elif r["arm"] == CURRENT:
                current.append((clock, r["value"] == LINE))
            elif r["arm"] == REFILL:
                refills.append((clock, r))
        cause_band = cutoff(cause, MARGIN)
        if anchor_lo > anchor_hi or cause_band is None or cause_band[0] > cause_band[1]:
            continue
        periods.append(period)
        current_band = cutoff(current, MARGIN)
        if current_band:
            current_offsets.append((min(current_band) - cause_band[1], max(current_band) - cause_band[0]))
        for clock, r in refills:
            refill_bounds[r["index"]].append((clock - cause_band[1] - MARGIN, clock - cause_band[0] + MARGIN))

        # A measured short span inside the stalled openings is retained.
        # The release is the first short witness after the last stall.
        refills.sort(key=lambda sample: (sample[0], sample[1]["index"]))
        stalled = [i for i, (_, r) in enumerate(refills) if r["clocks"] > quiet_clocks(r["phase"])]
        if not stalled:
            continue
        first, last = stalled[0], stalled[-1]
        inverted.append(last - first + 1 - len(stalled))
        candidates = {"first_stalled": first, "last_stalled": last}
        if first:
            candidates["last_short"] = first - 1
        if last + 1 < len(refills):
            candidates["first_release"] = last + 1
        for name, selected in candidates.items():
            clock, r = refills[selected]
            openings[name].append((clock - cause_band[1] - MARGIN, clock - cause_band[0] + MARGIN, r))

    output = dict(visit=rows[0]["visit"], window=rows[0]["window"], period=None, openings={})
    if not periods:
        return output
    output["period"] = [min(periods) / GRID, max(periods) / GRID]
    if current_offsets:
        output["current_minus_cause_cpu_clocks"] = [min(x[0] for x in current_offsets),
                                                    max(x[1] for x in current_offsets)]
    if inverted:
        output["short_samples_between_stalls"] = [min(inverted), max(inverted)]
    core_limit = 52 if rows[0]["window"] else 34
    core = [r["clocks"] for r in rows
            if (bounds := refill_bounds.get(r["index"]))
            and min(b[0] for b in bounds) >= 0 and max(b[1] for b in bounds) <= core_limit]
    if core:
        output.update(held_grade_samples=len(core), held_duration_cpu_clocks=[min(core), max(core)])
    for name, bounds in openings.items():
        output["openings"][name] = {
            "opening_from_cause_cpu_clocks": [min(b[0] for b in bounds), max(b[1] for b in bounds)],
            "samples": [dict(index=r["index"], programmed=r["offset"], phase=r["phase"],
                             duration=r["clocks"], bank_before=(r["ri_before"] >> 16) & 1,
                             bank_after=(r["ri_after"] >> 16) & 1)
                        for r in {b[2]["index"]: b[2] for b in bounds}.values()],
        }
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        groups = defaultdict(list)
        for r in report["rows"]:
            if r["complete"] and not r["flags"]:
                groups[r["visit"], r["window"]].append(r)
        report["fits"] = [summarize_group(rows) for rows in groups.values()]
    except (OSError, ValueError) as error:
        parser.error(str(error))
    if not args.rows:
        del report["rows"]
    print(json.dumps(report, indent=2))
    if args.check:
        verdict = report["mailbox"]["result"] if report["mailbox"] else None
        failed = verdict and (verdict[0] != 8 or not verdict[2] <= verdict[1] <= verdict[3])
        if (failed or report["flags"] or report["count"] != report["expected"]
                or any(group["period"] is None for group in report["fits"])):
            raise SystemExit(f"IVC1 {report['count']}/{report['expected']}, flags {report['flags']:#x}")


if __name__ == "__main__":
    main()
