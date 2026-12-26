#!/usr/bin/env python3
"""Decode the dirty-group crossover and compare observational RAM release fits."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_ros1_ram_admission import ARMS, MARKERS, PORTS, RAM_BASE, ROW as RRA_ROW, analyze, decode_visit
from ram_service_slots import REFRESH_GROUP_BITS, age_windows, covered_width, refresh_hold, skipped_slots
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s45I")
ROW = Struct(RRA_ROW.format + "8I")
MASKS = (0, 0x0200, 0x1000, 0x1200, 0x2000, 0x2200, 1)
AGES = (-420,) * 6 + (-18, -14, -10, -6, -2, 2, 6, 10, 62, 64, 66, 68,
                     70, 72, 74, 76, 78, 80, 82, 84, 90, 110, 220)
BANK_VISITS = MARKERS + len(MASKS) * (len(AGES) + 2) + 32
DONOR_BITS = (0x0200, 0x1000, 0x2000)


def plan(i, reverse):
    cell = 2 * BANK_VISITS - 1 - i if reverse else i
    slot, bank = divmod(cell, 2)
    marker = slot * MARKERS // BANK_VISITS
    placement = (slot + bank + reverse) % 2
    if (slot + 1) * MARKERS // BANK_VISITS != marker:
        step, residue = divmod(marker, 3)
        age = -480 if step == 0 else 220 if step == 1 else 13 * (step - 2) % 47 - 34
        return bank, 0, age, residue + 3 * (step % 2), marker, 0, placement
    j = slot - marker
    if j < len(MASKS) * len(AGES):
        step, treatment = divmod(j, len(MASKS))
        return bank, 4, AGES[step], step % 6, None, MASKS[treatment], placement
    j -= len(MASKS) * len(AGES)
    if j < len(MASKS) * 2:
        step, tap = divmod(j, 2)
        return bank, 3, 74 if tap else -12, step % 6, None, MASKS[step], placement
    j -= len(MASKS) * 2
    return bank, 4, 76 if j & 4 else -9, 4 if j & 4 else 1, None, (
        (0, 0x1200, 0x2000, 1)[j // 8] | (2 if j & 2 else 0)), j % 2


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2497, 0, "RRG1"):
            raise ValueError("expected a completed #2497 RRG1 mailbox")
    h = HEADER.unpack_from(data)
    magic, version, profile, expected, count, flags, elapsed, origin, code, pc, ri, final_ri = h[:12]
    if (magic != b"RRG1" or version != 1 or profile not in (26, 27) or expected != 2 * BANK_VISITS
            or count > expected or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("incorrect RRG1 packet shape")
    donors, live = h[40:43], h[43:45]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        bank, arm, offset, phase, marker, config, placement = plan(i, profile == 27)
        if (w[59], w[66]) != (config, live[placement]):
            raise ValueError(f"incorrect RRG1 dirty-state or trace address at row {i}")
        r = decode_visit(w, i, bank, arm, offset, phase, marker, origin, PORTS[arm], 0xa01b2b00,
                         sync_stamps=False)
        r.update(config=config, live=w[66], pre_status=w[60:63], post_status=w[63:66],
                 dirty_before=w[61] & 0xff00 if not config & 2 else None,
                 dirty_after=w[64] & 0xff00 if not config & 2 else None)
        rows.append(r)
    return dict(version=version, profile=profile, expected=expected, count=count, flags=flags, elapsed=elapsed,
                origin=origin, code=code, slot=pc, ri=(ri, final_ri), boot=h[12:16], saved=h[16:24],
                video=h[24:32], restored=h[32:40], donors=donors, live=live, status_port=h[45],
                mailbox=mailbox, rows=rows)


def dirty_directions(rows):
    witnesses = defaultdict(Counter)
    for r in rows:
        if r["dirty_before"] is None or r["flags"] or r["skipped_toggle"]:
            continue
        for bit in DONOR_BITS:
            if r["dirty_before"] & bit:
                witnesses[bit][r["bank"], bool(r["dirty_after"] & bit)] += 1
    return [dict(bit=bit, evidence=[dict(new_bank=bank, retained=retained, visits=n)
                                   for (bank, retained), n in sorted(counts.items())])
            for bit, counts in sorted(witnesses.items())]


def model_holds(mask, bank):
    # The addresses were selected from the independently probed RBS1/RMB1
    # parity groups. Compare candidates against raw STATUS observations.
    live_group = mask & REFRESH_GROUP_BITS[bank]
    return {
        "bank_polarity": (54, 56)[bank], "constant_low": 54, "constant_high": 56,
        "any_dirty": 54 + 2 * bool(mask),
        "any_refreshed_dirty": refresh_hold(bank, mask),
        "per_refreshed_dirty": 54 + 2 * live_group.bit_count(),
        "target_bit": 54 + 2 * (not bank and bool(mask & DONOR_BITS[0])),
        "target_bit_either_direction": 54 + 2 * bool(mask & DONOR_BITS[0]),
    }


def controls(rows):
    by_cell = defaultdict(list)
    for r in rows:
        if r.get("cutoff_age") is not None:
            by_cell[r["bank"], r["phase"], r["offset"], r["config"] & ~2].append(r)
    contrast = {"status_read": [], "trace_address": []}
    for group in by_cell.values():
        for i, a in enumerate(group):
            for b in group[i + 1:]:
                status_changed = bool((a["config"] ^ b["config"]) & 2)
                moved = a["live"] != b["live"]
                if status_changed == moved:
                    continue
                if (moved and not a["config"] & 2 and not a["config"] & 1 and
                        a["dirty_before"] != b["dirty_before"]):
                    continue
                overlap = (max(a["cutoff_age"][0], b["cutoff_age"][0]) <
                           min(a["cutoff_age"][1], b["cutoff_age"][1]))
                if (status_changed and a["config"] & 2 or moved and a["live"] < b["live"]):
                    first, second = b, a
                else:
                    first, second = a, b
                contrast["status_read" if status_changed else "trace_address"].append(
                    dict(first=first["index"], second=second["index"], age_overlap=overlap,
                         first_minus_second_clocks=first["clocks"] - second["clocks"]))
    return contrast


def summarize(packet):
    fit = analyze(packet, score_service=False)
    if fit is None:
        return
    clock, reference = fit
    rows = [r for r in packet["rows"] if r["stage"] and r["phase_ok"] and not r["flags"]]
    groups = defaultdict(list)
    counts = defaultdict(Counter)
    skipped = []
    for r in rows:
        if r["arm"] != ARMS[4]:
            continue
        age = clock.age(r["corrected_issue"], r["line"])
        slots = skipped_slots(r["clocks"], r["phase"], RAM_BASE[r["arm"]])
        r.update(cutoff_age=[float(x / 2) for x in age], skipped_slots=slots)
        if r["dirty_before"] is None:
            continue
        if r["skipped_toggle"]:
            skipped.append(r["index"])
            continue
        key = r["bank"], r["dirty_before"], r["live"]
        viable = [hold for hold in range(48, 65) if slots is not None and
                  covered_width(age, age_windows(hold, slots))]
        r["candidate_holds"] = viable
        groups[key].append((r["index"], viable))
        for name, hold in model_holds(r["dirty_before"], r["bank"]).items():
            counts[name]["compatible" if hold in viable else "incompatible"] += 1
    cohorts = []
    for (bank, mask, live), reads in sorted(groups.items()):
        histogram = Counter(hold for _, allowed in reads for hold in allowed)
        cohorts.append(dict(new_bank=bank, dirty_before=mask, live=live, visits=len(reads),
                            shared_holds=[k for k, n in sorted(histogram.items()) if n == len(reads)],
                            compatible_counts=dict(sorted(histogram.items()))))
    packet.update(reference=reference, dirty_directions=dirty_directions(rows), cohorts=cohorts,
                  skipped_ram_toggles=skipped, contrasts=controls(rows),
                  hypotheses={name: dict(totals) for name, totals in counts.items()})


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("capture", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true", help="require a complete guest pass and independent clock holdouts")
    a = cli.parse_args()
    p = decode(a.capture.read_bytes())
    try:
        summarize(p)
    except ValueError as error:
        p["clock_error"] = str(error)
    if a.json:
        a.json.write_text(json.dumps(p, indent=2) + "\n")
    print(f"RRG1 profile {p['profile']:#x} {p['count']}/{p['expected']} visits, flags {p['flags']:#x}")
    print(json.dumps(dict(marker=p.get("marker_clock"), hypotheses=p.get("hypotheses"))))
    if a.check and (p["flags"] or p["count"] != p["expected"] or
                    not all(r["stage"] and r["phase_ok"] and not r["flags"] for r in p["rows"]) or
                    p["mailbox"] and not passing_result(p["mailbox"]["result"]) or
                    not p.get("marker_clock", {}).get("verified") or p.get("raw_clock", {}).get("incompatible")):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
