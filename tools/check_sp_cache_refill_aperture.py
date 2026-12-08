#!/usr/bin/env python3
"""Decode single-read SP refill apertures and their reciprocal CPU controls."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_sp_cache_refill import HEADER, MODES, PHASES, STAGES, VISITS, WORDS, decode_trial, issues
from check_sp_cache_conflict import bracket, delta, difference

ROW = struct.Struct(">287I")
APERTURE_PHASES = range(7, 12)
SLOTS = range(9)
KINDS = ("none", "register_only", "status", "dram", "rd_len")
CONTROLS = ("no_conflict", "overlap")
ARMS = tuple((mode, 0, 0) for mode in range(len(MODES))) + tuple(
    (mode, slot, kind) for slot, kind, mode in product(SLOTS, range(1, len(KINDS)), range(len(CONTROLS)))
)
TRIALS = VISITS * len(APERTURE_PHASES) * len(ARMS)
BUSY, ISSUED, DRAINED = 4, 0x80, 0x100


def aperture(row, slot, kind, count, value, source):
    rel = difference(count, row["release"])
    result = dict(slot=slot, kind=KINDS[kind], count=count, from_release=rel, value=value,
                  load_minus_read=[difference(load, count) for load in row["loads"]])
    if kind == 2:
        result.update(busy=bool(value & BUSY), issued=bool(value & ISSUED), drained=bool(value & DRAINED))
    elif kind == 3:
        progress = value - source
        result["interior_cursor_bytes"] = progress if 0 < progress < WORDS * 4 else None
    return result


def aperture_issues(row):
    mark = row["aperture"]
    if mark is None:
        return []
    lo, hi = mark["count"]
    slot, kind = mark["slot"], mark["kind"]
    loads = row["loads"]
    prior = row["release"][1] if not slot else loads[min(slot, STAGES) - 1][1]
    if (not bracket(mark["count"]) or delta(lo, prior) < 0
            or (slot < STAGES and delta(loads[slot][0], hi) < 0)
            or delta(row["raw_sp"][1], hi) < 0):
        return ["single-read placement relative to release, loads and CPU IRQ observation"]
    if slot >= 7 and delta(lo, row["release"][1]) < (464, 544)[slot - 7]:
        return ["late read precedes its target"]
    if kind == "register_only" and mark["value"] != 0:
        return ["register-only sham value"]
    return []


def crossing(previous, observed):
    """Cross-repetition witnesses in the same phase, visit, and CPU arm."""
    if not previous or not observed:
        return None
    below = max(previous, key=lambda a: a["from_release"][0])
    at = min(observed, key=lambda a: a["from_release"][1])
    return dict(previous=below, observed=at, interval=[below["from_release"][0], at["from_release"][1]])


def event_windows(rows):
    status = [a for a in rows if a["kind"] == "status"]
    interior = [a for a in rows if a.get("interior_cursor_bytes") is not None]
    issues_seen = [a for a in status if a["busy"] or a["issued"]]
    active = [a for a in status if a["busy"]]
    clear = [a for a in status if a["issued"] and not a["busy"]]
    return dict(issue=crossing([a for a in status if not a["busy"] and not a["issued"]], issues_seen),
                drain=crossing(active, clear),
                drain_signal=crossing([a for a in status if not a["drained"]], [a for a in status if a["drained"]]),
                active_cursor=min(interior, key=lambda a: a["from_release"][1]) if interior else None)


def closes(row):
    return [difference([hi, hi], row["release"]) for _, hi in row["loads"]]


def compare_loads(row, peer):
    return dict(load_aperture=[difference(a, b) for a, b in zip(
        row["load_from_release"], peer["load_from_release"], strict=True)],
        close_stamp=[difference(a, b) for a, b in zip(closes(row), closes(peer), strict=True)],
        duration=[a - b for a, b in zip(row["load_duration"], peer["load_duration"], strict=True)])


def compare_crossings(a, b):
    return {k: difference(a[k]["interval"], b[k]["interval"])
            if a[k] and b[k] and all(w[k]["interval"][0] <= w[k]["interval"][1] for w in (a, b))
            else None for k in ("issue", "drain", "drain_signal")}


def compare(rows):
    by_key = {(r["visit"], r["phase"], r["mode"], r["aperture"]["slot"] if r["aperture"] else 0,
               r["aperture"]["kind"] if r["aperture"] else "none"): r for r in rows}
    summary = []
    for visit, phase, mode in product(range(VISITS), APERTURE_PHASES, CONTROLS):
        base = by_key[visit, phase, mode, 0, "none"]
        plain = by_key[visit, phase, "no_conflict", 0, "none"]
        windows, readouts = [], []
        for slot, kind in product(SLOTS, KINDS[1:]):
            row = by_key[visit, phase, mode, slot, kind]
            sham = by_key[visit, phase, mode, slot, "register_only"]
            match = by_key[visit, phase, "no_conflict", slot, kind]
            windows.append(row["aperture"])
            readouts.append(dict(aperture=row["aperture"],
                                 from_no_read=compare_loads(row, base), from_register_sham=compare_loads(row, sham),
                                 from_no_conflict=compare_loads(row, match),
                                 new_bytes=4 * sum(line.count("N") for line in row["line_pattern"])))
        summary.append(dict(visit=visit, phase=phase, delay_iterations=PHASES[phase], mode=mode,
                            **event_windows(windows), no_read_loads=base["load_from_release"],
                            no_read_close_stamps=closes(base),
                            no_read_minus_no_conflict=compare_loads(base, plain),
                            no_read_new_bytes=4 * sum(line.count("N") for line in base["line_pattern"]),
                            one_read_comparisons=readouts))
    for no_conflict, overlap in zip(summary[::2], summary[1::2], strict=True):
        overlap["crossing_minus_no_conflict"] = compare_crossings(overlap, no_conflict)
    return summary


def decode(data):
    if len(data) != HEADER.size + TRIALS * ROW.size:
        raise ValueError(f"Unexpected aperture packet size {len(data)}")
    (magic, version, ready, error, complete, source, conflict, control, local, stages, phases, visits,
     modes, words, break_pc, tv) = HEADER.unpack_from(data)
    if ((source, conflict, control) not in ((0x3e000, 0x40000, 0x40200), (0x1ae000, 0x1b0000, 0x1b0200))
            or (magic, version, ready, local, stages, phases, visits, modes, words, tv) != (
                0x53524631, 2, 1, 0x380, STAGES, len(APERTURE_PHASES), VISITS, len(MODES), WORDS, 1)):
        raise ValueError("Invalid SP refill aperture header")
    problems = []
    if error or complete != TRIALS:
        problems.append(f"guest setup {error:#x}, {complete}/{TRIALS} completed")
    records = iter(ROW.iter_unpack(data[HEADER.size:]))
    rows = []
    for visit in range(VISITS):
        phases = reversed(APERTURE_PHASES) if visit else APERTURE_PHASES
        for phase in phases:
            for mode, slot, kind in (reversed(ARMS) if visit else ARMS):
                w = next(records)
                label = f"{visit}/{phase}/{MODES[mode]}/{slot}/{KINDS[kind]}"
                if w[:4] != (visit, phase, PHASES[phase], mode) or w[-2:] != (slot, kind):
                    problems.append(f"{label}: missing or misordered row")
                    continue
                row = decode_trial(w[:20] + w[23:-2])
                if not kind and any(w[20:23]):
                    problems.append(f"{label}: uninstrumented row has a read record")
                row["aperture"] = aperture(row, slot, kind, list(w[20:22]), w[22], source) if kind else None
                problems.extend(f"{label}: {error}" for error in (
                    issues(row, source, local, break_pc) + aperture_issues(row)))
                rows.append(row)
    return dict(sha256=sha256(data).hexdigest(), source=source, conflict=conflict, control=control,
                complete=complete, issues=problems, rows=rows, comparisons=compare(rows) if not problems else [])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        if args.json:
            args.json.write_text(json.dumps(result, indent=2) + "\n")
        print(f"{result['complete']}/{TRIALS} completed trials, {len(result['issues'])} differences")
        for issue in result["issues"]:
            print(issue)
        return bool(result["issues"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
