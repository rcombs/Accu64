#!/usr/bin/env python3
"""Decode #2497 ROS1 single-slot register return and BANK phase apertures."""

import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path
from struct import Struct

from check_ri_collision import BANK, difference
from check_ri_collision_demand import VISIT as DEMAND_VISIT
from ros_slot_fit import ISSUE, model
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s19I")
ROW = Struct(DEMAND_VISIT.format + "2I")
SIX_SLOT_ROW = Struct(DEMAND_VISIT.format + "3I")
ARMS = ("RI_REFRESH", "RI_SELECT", "VI_CONTROL", "MI_VERSION", "resident", "no-load", "cutoff-marker")
PORTS = (0xA4700010, 0xA470000C, 0xA4400000, 0xA4300004, 0x801A6308, 0x801A6308, 0xA4700010)
SCALE = 4096


def plan(profile, version):
    yield from ((-480, phase, bank, arm, False) for phase in range(6) for bank in range(2) for arm in range(6))
    offsets = range(-16, 13) if profile == 15 else range(-24, 17)
    repeats = 1 if profile == 15 and version < 4 else 2
    groups = len(offsets) * repeats * 2
    marker_groups = 25 * repeats * 2
    for g in range(groups):
        cut, bank = divmod(g, 2)
        age, repeat = divmod(cut, repeats)
        holdout = version >= 4 and repeat == 1
        if holdout:
            age = (17 * age + 7) % len(offsets)
        yield from ((offsets[age], (age + 3 * repeat) % 6, bank, arm, holdout) for arm in range(6))
        previous = g * marker_groups // groups
        if version >= 3 and (g + 1) * marker_groups // groups != previous:
            marker, bank = divmod(previous, 2)
            age, repeat = divmod(marker, repeats)
            age = 7 * age % 25
            yield (-20 if profile == 15 else -24) + age, (age + 3 * repeat) % 6, bank, 6, False
    if version == 2:
        yield from ((offset, (i + 3 * repeat) % 6, bank, 6, False)
                    for i, offset in enumerate(range(-24, 1)) for repeat in range(repeats)
                    for bank in range(2))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2497, 0, "ROS1"):
            raise ValueError("Expected the #2497 ROS1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated ROS1 header")
    (magic, version, profile, expected, complete, flags, elapsed, origin, code, pc, ri, ri_after,
     select, mi, control, horizontal, vertical, leap, h_start, v_start) = HEADER.unpack_from(data)
    schedule = list(plan(profile, version))
    if profile == 14:
        schedule.reverse()
    period = 2979 if profile == 15 else 1972
    record = SIX_SLOT_ROW if version == 4 else ROW
    if (magic != b"ROS1" or version not in (1, 2, 3, 4) or profile not in (13, 14, 15)
            or expected != len(schedule) or complete > expected
            or len(data) != HEADER.size + complete * record.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Unexpected ROS1 layout or selection")
    rows = []
    for index, w in enumerate(record.iter_unpack(data[HEADER.size:])):
        offset, phase, bank, arm, holdout = schedule[index]
        samples = [w[i:i + 3] for i in range(0, 27, 3)]
        stamp, prime = w[27:33], w[33:36]
        (value, tag_before, tag_after, forecast, stage, row_origin, row_phase, port, row_bank,
         planned, kind, prime_port, edge_lo, edge_hi, clocks, errors, row_period, row_arm) = w[36:54]
        if (planned, row_phase, row_bank, row_arm, port, row_origin, kind, prime_port, row_period) != (
                offset, phase, bank * BANK, arm, PORTS[arm], origin, 2, 0xa01a6200, period) or (
                version == 4 and w[54] != holdout):
            raise ValueError(f"Invalid visit coordinates at row {index}")
        half = difference(stamp[1], stamp[0]) - 1
        close_half = difference(stamp[4], stamp[3]) - 1
        issue = 2 * difference(stamp[0], forecast) + half + ISSUE
        actual_phase = (2 * ((stamp[0] - origin) & 0xffffffff) + half + ISSUE) % 6
        timing_valid = (half in (0, 1) and close_half in (0, 1)
                        and difference(stamp[2], stamp[0]) == 4 and difference(stamp[5], stamp[3]) == 3
                        and actual_phase == phase and offset <= issue <= offset + 5
                        and 2 * difference(stamp[3], stamp[2]) + close_half - half == clocks)
        old = bool(samples[3][1] & BANK)
        confirm = [bool(sample[1] & BANK) for sample in samples[7:]]
        rows.append(dict(index=index, arm=ARMS[arm], phase=phase, bank=bank, offset=offset,
                         issue=issue, actual_phase=actual_phase, timing_valid=timing_valid,
                         stamp=stamp, halves=(half, close_half), prime=prime, forecast=forecast,
                         pre=samples[:4], post=samples[4:7], confirm=samples[7:],
                         expected_old=old, shot_bank=bool(value & BANK) if arm in (0, 6) else None,
                         missed_toggle=confirm[0] == old, confirmed_bank=confirm,
                         local_age=[issue - 2 * edge_hi - 1, issue - 2 * edge_lo],
                         port=port, value=value, tags=[tag_before, tag_after],
                         clocks=clocks, errors=errors, complete=bool(stage), holdout=holdout))
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags, elapsed=elapsed,
                origin=origin, code=code, pc=pc, ri=[ri, ri_after], select=select, mi=mi, period=period,
                video=[control, horizontal, vertical, leap, h_start, v_start], mailbox=mailbox, rows=rows)


def project(rows, period, issue_clocks=ISSUE):
    """Use only sampled neighbors. Every fifth visit supplies independent holdouts."""
    if not rows:
        return None
    base = rows[0]["pre"][0][0]
    nominal = 16 * period + (3 if period == 2979 else 0)

    def line_at(count):
        return (16 * difference(count, base) + nominal // 2) // nominal

    def tick(count, line, phase):
        return (2 * (difference(count, base) - line * period) + phase) * SCALE

    training, holdout = [], []
    for row in rows:
        target = holdout if row["index"] % 5 == 4 else training
        for lo, _, hi in row["pre"] + row["post"]:
            line = line_at(hi)
            target.append((line, tick(lo, line, -2), tick(hi, line, 3)))
    first, last = training[0], training[-1]
    span = last[0] - first[0]
    if span <= 0:
        return None
    low = -((first[2] - last[1]) // span)
    high = (last[2] - first[1]) // span
    fits = []
    for rate in range(low, high + 1):
        lo = max(a - line * rate for line, a, _ in training)
        hi = min(b - line * rate for line, _, b in training)
        if lo <= hi:
            fits.append((rate, lo, hi))
    if not fits:
        return None
    mismatches = sum(not any(lo + line * rate <= b and hi + line * rate >= a
                             for rate, lo, hi in fits) for line, a, b in holdout)
    issue = [(line_at(r["forecast"]), tick(r["stamp"][0], line_at(r["forecast"]), r["halves"][0] + issue_clocks))
             for r in rows]
    by_marker = defaultdict(lambda: ([], []))
    for row, point in zip(rows, issue, strict=True):
        if row["arm"] == "cutoff-marker":
            by_marker[row["bank"], row["phase"] % 3][row["shot_bank"] != row["expected_old"]].append(point)
    cutoffs = defaultdict(list)
    for group, (old, new) in by_marker.items():
        if not old or not new:
            continue
        for rate, _, _ in fits:
            lo = max(v - n * rate for n, v in old) - SCALE
            hi = min(v - n * rate for n, v in new) + SCALE
            if lo <= hi:
                cutoffs[group].append((rate, lo, hi))
    for row, (line, stamp) in zip(rows, issue, strict=True):
        row["folded_age"] = [min(stamp - line * d - hi for d, _, hi in fits) / SCALE,
                             max(stamp - line * d - lo for d, lo, _ in fits) / SCALE]
        cut = cutoffs[row["bank"], row["phase"] % 3]
        if cut and row["arm"] != "cutoff-marker":
            row["cutoff_age"] = [min(stamp - line * d - hi for d, _, hi in cut) / SCALE,
                                 max(stamp - line * d - lo for d, lo, _ in cut) / SCALE]
    marker_groups = [dict(bank=b, residue=p, old=len(old), new=len(new),
                          candidates=len(cutoffs[b, p]))
                     for (b, p), (old, new) in sorted(by_marker.items())]
    return dict(period_count=[period + fits[i][0] / (2 * SCALE) for i in (0, -1)],
                candidates=len(fits), training=len(training), holdouts=len(holdout),
                holdout_mismatches=mismatches, marker_groups=marker_groups)


def summarize(packet):
    rows = [r for r in packet["rows"] if r["complete"] and not r["errors"]]
    fit = project(rows, packet["period"])
    quiet = {(r["arm"], r["bank"], r["phase"]): r["clocks"] for r in rows if r["offset"] == -480}
    cells = defaultdict(dict)
    folded = defaultdict(Counter)
    for r in rows:
        r["age"] = r.get("folded_age", r["local_age"])
        r["close_age"] = [bound + r["clocks"] - 1 for bound in r["age"]]
        if r["arm"] == "cutoff-marker":
            continue
        r["extra"] = r["clocks"] - quiet.get((r["arm"], r["bank"], r["phase"]), r["clocks"])
        if r["offset"] != -480:
            cells[r["bank"], r["phase"], r["offset"]][r["arm"]] = r
            outcome = (("old" if r["shot_bank"] == r["expected_old"] else "new")
                       if r["arm"] == "RI_REFRESH" else "stable")
            folded[r["arm"], r["bank"], r["phase"], outcome][r["clocks"]] += 1
    pairs = []
    for (bank, phase, offset), arms in cells.items():
        refresh = arms.get("RI_REFRESH")
        if refresh is None:
            continue
        for arm, row in arms.items():
            reference = "cutoff_age" if "cutoff_age" in refresh and "cutoff_age" in row else "age"
            lo = max(refresh[reference][0], row[reference][0])
            hi = min(refresh[reference][1], row[reference][1])
            if arm != "RI_REFRESH" and lo <= hi:
                pairs.append(dict(bank=bank, phase=phase, offset=offset, arm=arm, age=[lo, hi], reference=reference,
                                  delta_clocks=refresh["clocks"] - row["clocks"],
                                  delta_excess=refresh["extra"] - row["extra"]))
    return dict(fit=fit,
                quiet=[dict(arm=a, bank=b, phase=p, clocks=v) for (a, b, p), v in sorted(quiet.items())],
                classes=[dict(arm=a, bank=b, phase=p, value=v, counts=dict(c))
                         for (a, b, p, v), c in sorted(folded.items())],
                phase_matched=pairs, missed_toggles=sum(r["missed_toggle"] for r in rows))


def timing_mismatches(rows):
    failures = []
    for r in rows:
        arm, phase = r["arm"], r["phase"]
        if arm == "no-load":
            expected = 3
        elif arm == "resident":
            expected = 4
        elif arm == "MI_VERSION":
            expected = 15 - (phase % 3 == 2)
        elif r["offset"] == -480:
            expected = 25 + (phase % 3 == 1)
        else:
            continue
        if r["clocks"] != expected:
            failures.append(dict(index=r["index"], arm=arm, phase=phase,
                                 observed=r["clocks"], expected=expected))
    return failures


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("capture", type=Path)
    cli.add_argument("--json", type=Path, help="save raw values, folded age bounds and phase comparisons")
    cli.add_argument("--table", type=Path, help="save a tab-separated folded timing table")
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")
    summary = summarize(packet)
    summary["timing_mismatches"] = timing_mismatches(packet["rows"]) if packet["version"] >= 2 else []
    if packet["version"] >= 4:
        summary["six_slot_training"] = model(packet, include_holdout=False)
        summary["six_slot_holdout"] = model(packet, include_holdout=True)
    print(f"ROS1 /{packet['profile']:02x}: {packet['complete']}/{packet['expected']} visits, "
          f"flags {packet['flags']:#x}")
    print("Visit masks", dict(Counter(r["errors"] for r in packet["rows"])))
    print("Independent BANK fit", summary["fit"])
    print("Missed toggles", summary["missed_toggles"])
    print("Exact timing mismatches", len(summary["timing_mismatches"]))
    if packet["version"] >= 4:
        print("Six-slot training fit", summary["six_slot_training"])
        print("Six-slot fit with holdout", summary["six_slot_holdout"])
    for arm in ARMS:
        quiet = [r["clocks"] for r in summary["quiet"] if r["arm"] == arm]
        values = Counter((r["clocks"], r["shot_bank"] == r["expected_old"] if arm in ("RI_REFRESH", "cutoff-marker") else None)
                         for r in packet["rows"] if r["arm"] == arm and not r["errors"] and r["offset"] != -480)
        print(arm, "quiet", quiet, "near (clocks, old)", dict(sorted(values.items())))
    if args.json:
        args.json.write_text(json.dumps(dict(packet, summary=summary), indent=2) + "\n")
    if args.table:
        with args.table.open("w", newline="") as file:
            names = ("index", "arm", "bank", "phase", "offset", "issue", "holdout", "reference", "age_lo", "age_hi",
                     "opening_half", "closing_half", "clocks", "extra", "previous", "shot", "confirmed",
                     "missed_toggle")
            writer = csv.writer(file, delimiter="\t")
            writer.writerow(names)
            for r in packet["rows"]:
                if "age" not in r:
                    continue
                reference = "cutoff_age" if "cutoff_age" in r else "age"
                writer.writerow([r[k] for k in names[:7]] +
                                [reference, *r[reference], *r["halves"], r["clocks"], r.get("extra"),
                                 int(r["expected_old"]), hex(r["value"]), int(r["confirmed_bank"][0]),
                                 int(r["missed_toggle"])])
    if args.check and (packet["flags"] or packet["complete"] != packet["expected"] or summary["timing_mismatches"]
                       or packet["version"] >= 4 and summary["six_slot_holdout"] is None
                       or any(not r["complete"] or r["errors"] or not r["timing_valid"] for r in packet["rows"])):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
