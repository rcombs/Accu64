#!/usr/bin/env python3
"""Decode RPA1 and compare paired SW recovery to the standalone RRA1 law."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_ri_collision import BANK, difference
from check_ros1_ram_admission import Clock, ISSUE, PERIOD_LABEL, PHASE_CORRECTION, clock_bound, marker_interval
from check_ros1_ram_admission import timeline, validation
from ram_service_slots import LEGACY_TRACE_DIRTY, age_windows, refresh_hold, single_access, skipped_slots
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s44I")
ROW = Struct(">67I")
ARMS = ("marker", "prefix", "pair", "hot", "single")
OFFSETS = (*range(-72, 13, 2), 20, 34, 54, 112)
EARLY, LATE = -420, 220
MARKERS = 60
GAPS = (18, 24, 36, 18)


def schedule():
    shots = [(arm, offset, phase) for offset, phase, arm in product((EARLY, LATE), range(6), range(1, 5))]
    shots += [(arm, offset, phase) for offset, phase, arm in product(OFFSETS, (1, 4), range(1, 5))]
    total = MARKERS + len(shots)
    for bank in (0, 1):
        for i in range(total):
            mark = i * MARKERS // total
            if (i + 1) * MARKERS // total != mark:
                step, residue = divmod(mark, 3)
                age = -480 if step == 0 else LATE if step == 1 else 7 * (step - 2) % 31 - 22
                yield bank, 0, age, residue + 3 * (step & 1), mark
            else:
                yield bank, *shots[i - mark], None


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2497, 0, "RPA1"):
            raise ValueError("Expected completed #2497 RPA1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RPA1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, expected, count, flags, elapsed, origin, code, first, ri, final_ri = h[:12]
    second, target, victim, gap, marker_pc = h[40:]
    plan = list(schedule())
    if (magic != b"RPA1" or version != 1 or not 18 <= profile <= 25 or expected != len(plan) or count > expected
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Inconsistent RPA1 layout/selection")
    if (target, victim, gap) != (0x801b2a00, 0x801b0a00, GAPS[(profile - 18) // 2]):
        raise ValueError("Inconsistent RPA1 line layout/spacing")
    if profile & 1:
        plan.reverse()
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        bank, arm, offset, phase, marker = plan[i]
        cold = arm in (1, 2)
        setup = int(marker % 5 == 4) if marker is not None else cold + 2 * (profile >= 24)
        if (w[41], w[42], w[43], w[44], difference(w[45], 0), w[52], w[53], w[60]) != (
                origin, phase, 0xa4700010 if not arm else target, bank * BANK, offset, PERIOD_LABEL, arm, setup):
            raise ValueError(f"Inconsistent RPA1 row coordinates at {i}")
        if arm and w[59] != second - 4 * (gap - 4):
            raise ValueError(f"Inconsistent RPA1 runway at {i}")

        opening, closing, sync = w[27:30], w[30:33], w[54:57]
        half = difference(opening[1], opening[0]) - 1
        close_half = difference(closing[1], closing[0]) - 1
        sync_half = difference(sync[1], sync[0]) - 1
        phase_ok = (half in (0, 1) and close_half in (0, 1) and sync_half in (0, 1)
                    and difference(opening[2], opening[0]) == 4
                    and difference(closing[2], closing[0]) == difference(sync[2], sync[0]) == 3
                    and (2 * ((opening[0] - origin) & 0xffffffff) + half + ISSUE) % 6 == phase
                    and 2 * difference(closing[0], opening[2]) + close_half - half == w[50])
        pre = [w[j:j + 3] for j in range(0, 12, 3)]
        post = [w[j:j + 3] for j in range(12, 21, 3)]
        confirm = [w[j:j + 3] for j in range(21, 27, 3)]
        old, following = bool(pre[-1][1] & BANK), bool(confirm[0][1] & BANK)
        rows.append(dict(index=i, bank=bank, old_bank=int(old), actual_new=int(following),
                         alternated=old != following and bool(confirm[1][1] & BANK) == old,
                         arm=ARMS[arm], marker=marker, heldout=bool(setup) if marker is not None else False,
                         offset=offset, phase=phase, half=half, phase_ok=phase_ok, opening=opening, closing=closing,
                         synced=sync, clocks=w[50], stage=w[40], flags=w[51],
                         drain=2 * difference(sync[0], closing[2]) + sync_half - close_half,
                         prime=w[33:36], forecast=w[39], pre=pre, post=post, confirm=confirm,
                         value=w[36], port=w[43], target=target, before=w[57:59], words=w[63:65],
                         victims=w[65:67], tags=[w[37:39], w[61:63]]))
    return dict(profile=profile, expected=expected, count=count, flags=flags, elapsed=elapsed,
                origin=origin, code=code, first=first, second=second, marker_pc=marker_pc, gap=gap,
                target=target, victim=victim, dirty=profile >= 24, ri=(ri, final_ri), boot=h[12:16],
                saved=h[16:24], video=h[24:32], restored=h[32:40], mailbox=mailbox, rows=rows)


def reference(rows):
    _, anchors = timeline(rows)
    # A sparse independent BANK rate fit labels the poller's epoch as a
    # control. Keep the last bracket of each visit out of that fit.
    raw = Clock([(x["line"], x["lo"], x["hi"]) for x in anchors if not x["withheld"] and x["row"] % 12 == 0])
    raw_holdout = [x for x in anchors if x["withheld"]]
    bad_edges = [x["row"] for x in raw_holdout if validation(raw.at(x["line"]), (x["lo"], x["hi"])) == "contradiction"]

    marks = [r for r in rows if r["marker"] is not None and not r["skipped_toggle"]]
    train, held = [], []
    for r in marks:
        span = marker_interval(r)
        if not span:
            raise ValueError(f"Marker return and BANK word disagree at row {r['index']}")
        (held if r["heldout"] else train).append((r, span))
    training = Clock([clock_bound(r, span) for r, span in train])
    checks = Counter()
    for r, span in held:
        age = training.age(r["corrected_issue"], r["line"])
        r["withheld_verdict"] = validation(age, span)
        r["withheld_age_half"] = list(map(float, age))
        checks[r["withheld_verdict"]] += 1
    full = Clock([clock_bound(r, span) for r, span in train + held])
    overlap = max(raw.rates[0], full.rates[0]) <= min(raw.rates[1], full.rates[1])
    verified = ({r["bank"] for r, _ in held} == {0, 1} and not bad_edges
                and not checks["contradiction"] and overlap)
    return full, dict(verified=verified, marker_clock=full.report(), raw_clock=raw.report(),
                      training=len(train), heldout=len(held), classifications=dict(checks),
                      raw_heldout=len(raw_holdout), incompatible_edges=bad_edges,
                      skipped_markers=sum(r["skipped_toggle"] for r in rows if r["marker"] is not None))


def shift_age(age, clocks, phase1, phase2):
    old = PHASE_CORRECTION[phase1 % 3]
    new = PHASE_CORRECTION[phase2 % 3]
    return tuple(x + 2 * clocks + old - new for x in age)


def overlap(a, b):
    return max(a[0], b[0]) < min(a[1], b[1])


def isolated_costs(age, bank, phase):
    correction = PHASE_CORRECTION[phase % 3]
    hold = refresh_hold(bank, LEGACY_TRACE_DIRTY)
    return [(80 + 3 * n - correction + 1) // 2 for n in range(hold + 1)
            if any(validation(age, bounds) != "contradiction" for bounds in age_windows(hold, n))]


def issue_delta(a, b, clock):
    return sorted(a["corrected_issue"] - b["corrected_issue"] - (a["line"] - b["line"]) * rate
                  for rate in clock.rates)

def bank_contrasts(comparisons, issue_ages):
    """Compare phase-matched SW2 slots without letting RAM retime the cutoff."""
    cells = defaultdict(lambda: [[], []])
    for pair in comparisons:
        if not pair["resolved_predictor"]:
            continue
        lo, hi = issue_ages[pair["pair"]]
        slot = int(lo // 3)
        if hi > 3 * (slot + 1):
            continue
        cells[pair["phase"], slot][pair["bank"]].append(pair)
    result = []
    for (phase, slot), (falling, rising) in sorted(cells.items()):
        for fall in falling:
            for rise in rising:
                result.append(dict(phase=phase, slot=slot, fall=fall["pair"], rise=rise["pair"],
                                   age_overlap=overlap(issue_ages[fall["pair"]], issue_ages[rise["pair"]]),
                                   observed=rise["clocks"] - fall["clocks"],
                                   isolated=rise["isolated"][0] - fall["isolated"][0]))
    return result


def compare(rows, clock, gap):
    grouped = defaultdict(dict)
    quiet = defaultdict(set)
    lone = defaultdict(list)
    projections = {}
    for row in rows:
        age = clock.age(row["corrected_issue"], row["line"])
        projections[row["index"]] = age
        row["age_half"] = list(map(float, age))
        if row["arm"] == "marker":
            continue
        grouped[row["bank"], row["offset"], row["phase"]][row["arm"]] = row
        if row["offset"] in (EARLY, LATE):
            quiet[row["phase"], row["arm"]].add(row["clocks"])
        if row["arm"] in ("prefix", "single", "hot") and not row["skipped_toggle"]:
            displacement = 0 if row["arm"] == "prefix" else gap
            phase = (row["phase"] + displacement) % 6
            ram_age = shift_age(age, displacement, row["phase"], phase)
            clocks = row["clocks"] - gap
            slots = skipped_slots(clocks, phase, 80)
            row["single_model"] = single_access(ram_age, row["actual_new"], slots) if slots is not None else "contradiction"
            if displacement:
                row["sw2"] = dict(age_half=list(map(float, ram_age)), phase=phase, clocks=clocks)
            if row["arm"] == "single":
                lone[row["actual_new"], phase].append((row, ram_age))

    comparisons = []
    issue_ages = {}
    dispositions = Counter()
    for group in grouped.values():
        if "prefix" not in group or "pair" not in group:
            continue
        prefix, pair = group["prefix"], group["pair"]
        first_age, pair_age = (projections[r["index"]] for r in (prefix, pair))
        if prefix["skipped_toggle"] or pair["skipped_toggle"] or prefix["actual_new"] != pair["actual_new"]:
            dispositions["unresolved BANK"] += 1
            continue
        bank, phase = pair["actual_new"], pair["phase"]
        launch_delta = issue_delta(pair, prefix, clock)
        first_cost = prefix["clocks"] - gap
        inferred_gap = prefix["clocks"] - 3
        slot = skipped_slots(first_cost, phase, 80)
        both_contained = (slot is not None and single_access(first_age, bank, slot) == "contained" and
                          single_access(pair_age, bank, slot) == "contained")

        # The independent prefix closes two clocks past its omitted SW2.
        # Add three to the difference to use the RRA1 opening convention.
        second_phase = (phase + inferred_gap) % 6
        second_age = shift_age(pair_age, inferred_gap, phase, second_phase)
        second_cost = pair["clocks"] - prefix["clocks"] + 3
        possible = sorted(set(isolated_costs(second_age, bank, second_phase)))
        matches = [r["index"] for r, age in lone[bank, second_phase] if overlap(age, second_age)]
        resolved_predictor = both_contained and len(possible) == 1
        issue_ages[pair["index"]] = second_age
        pair["sw2"] = dict(gap=inferred_gap, phase=second_phase, clocks=second_cost,
                           age_half=list(map(float, second_age)), isolated=possible,
                           prefix=prefix["index"], resolved=both_contained)
        dispositions["resolved SW1" if both_contained else "ambiguous SW1"] += 1
        comparisons.append(dict(bank=bank, sw1_phase=phase, pair=pair["index"],
                                launch_delta_half=list(map(float, launch_delta)), sw1_clocks=first_cost,
                                resolved_predictor=resolved_predictor, matched_single=matches,
                                excess=[second_cost - max(possible), second_cost - min(possible)], **pair["sw2"]))
    single_models = {
        arm: dict(Counter(r["single_model"] for r in rows if r["arm"] == arm and "single_model" in r))
        for arm in ("prefix", "hot", "single")
    }
    return dict(pairs=comparisons, prefixes=dict(dispositions), single_models=single_models,
                bank_contrasts=bank_contrasts(comparisons, issue_ages),
                quiet=[dict(phase=p, arm=a, clocks=sorted(c)) for (p, a), c in sorted(quiet.items())],
                toggles=[dict(arm=a, expected_bank=b, disposition=d, visits=n)
                         for (a, b, d), n in sorted(Counter(
                             (r["arm"], r["old_bank"] ^ 1, "retained" if r["skipped_toggle"] else
                              "alternated" if r["alternated"] else "advanced only") for r in rows).items())])


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("capture", type=Path)
    cli.add_argument("--json", type=Path, help="save individual stamps, data, and fitted comparisons")
    cli.add_argument("--check", action="store_true", help="check ROM verdict and independent BANK reference")
    args = cli.parse_args()
    try:
        p = decode(args.capture.read_bytes())
        valid = [r for r in p["rows"] if r["stage"] and r["phase_ok"] and not r["flags"]]
        if len(valid) == p["expected"]:
            try:
                clock, p["reference"] = reference(valid)
                p["analysis"] = compare(valid, clock, p["gap"])
            except ValueError as error:
                p["reference"] = dict(error=str(error))
        report = p.get("reference", {})
        print(f'RPA1 /{p["profile"]:02x} {p["count"]}/{p["expected"]}, flags {p["flags"]:#x}')
        print(f'Independent reference {json.dumps({k: v for k, v in report.items() if not k.endswith("_clock")})}')
        if "analysis" in p:
            print(f'Prefix classification {json.dumps(p["analysis"]["prefixes"])}')
            print(f'Isolated SW controls {json.dumps(p["analysis"]["single_models"])}')
        if args.json:
            args.json.write_text(json.dumps(p, indent=2) + "\n")
        if args.check:
            if (p["flags"] or len(valid) != p["expected"] or not report.get("verified")
                    or p["mailbox"] and not passing_result(p["mailbox"]["result"])):
                raise ValueError("RPA1 ROM, packet or held-out clock check failed")
            if any(states.get("contradiction") for states in p["analysis"]["single_models"].values()):
                raise ValueError("An isolated SW control disagrees with the RRA1 law")
    except (OSError, ValueError) as error:
        cli.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
