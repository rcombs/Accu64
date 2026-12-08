#!/usr/bin/env python3
"""Compare cached store service across a closed-H_START VI transition."""

import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_dcache_zero_phase import HEADER, STATES, VI_WINDOW, decode_row, elapsed, intersects
else:
    from check_dcache_zero_phase import HEADER, STATES, VI_WINDOW, decode_row, elapsed, intersects

RI_ENABLE = 0x20000
PAUSE_MAX = 6000
RECOVERY = 2109375
VERTICAL = {"empty": 0x03ff0000, "passing": VI_WINDOW}
REFRESH = ("enabled", "paused")
OBSERVERS = ("bulk", "mid_beam")
DELAYS = (512, 1824)
CASES = tuple(product(range(2), REFRESH, VERTICAL, OBSERVERS, STATES, DELAYS))
ROW = struct.Struct(">35I")
MEASURES = ("first_eight", "eight_to_64", "suffix", "full", "observer_cost")


def halfline(value):
    return value & 0x3fe


def decode(raw):
    if raw[:4] != b"ZCV1" or len(raw) != HEADER.size + len(CASES) * ROW.size:
        raise ValueError("Invalid cached-store crossing packet size or magic")
    _, version, ready, failed, tv, complete, target, alias, origin, line, *vi = HEADER.unpack_from(raw)
    if ((version, ready, failed, tv, complete, line) != (1, 1, 0, 1, len(CASES), 384)
            or not target or not alias or target == alias or (target | alias) & 8191
            or (vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10]) !=
            (0x13016, origin, 320, 525, 3093, 0x0c150c15, 0, VI_WINDOW)):
        failures = [(case, words[0]) for case, words in zip(
            CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True) if words[0]]
        raise ValueError(f"Crossing setup or guards {failed:#x}, {complete}/{len(CASES)} arms, {failures[:8]}")

    rows = []
    for case, words in zip(CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True):
        visit, refresh, window, observer, state, delay = case
        row = decode_row(words[:22], visit, window, state, delay, 0, vertical=VERTICAL[window])
        (pause, probe, before, during, after, pause_start, pause_stop,
         open_lo, open_line, open_hi, mid_line, mid_hi, recovery) = words[22:]
        pause_duration = elapsed(pause_stop, pause_start)
        if (pause != (refresh == "paused") or probe != (observer == "mid_beam") or
                bool(during & RI_ENABLE) == pause or not (before & after & RI_ENABLE) or
                not 0 < pause_duration < PAUSE_MAX or
                (recovery < RECOVERY if pause else recovery != 0)):
            raise ValueError(f"{case}: refresh gate, restoration or recovery")
        start, cut8, cut64, beam_hi = row["count"]
        charged = elapsed(mid_hi, cut8) if probe else 0
        suffix_start = mid_hi if probe else cut8
        suffix = elapsed(cut64, suffix_start)
        end_line = row["beam"][-1]
        if (halfline(open_line) != 384 or halfline(end_line) not in (384, 386)
                or not 0 < elapsed(open_hi, open_lo) < 128
                or elapsed(start, open_hi) > 24 or elapsed(cut64, pause_start) >= pause_duration
                or elapsed(beam_hi, pause_start) >= pause_duration or not 0 < suffix < 8000
                or (not 0 < charged < 128 or halfline(mid_line) not in (384, 386)
                    if probe else (mid_line != 0 or mid_hi != 0))):
            raise ValueError(f"{case}: Count or beam aperture")
        row.update(refresh=refresh, vertical=window, observer=observer, pause_duration=pause_duration,
                   refresh_words=[before, during, after], pause_bracket=[pause_start, pause_stop],
                   recovery=recovery, open=[open_lo, open_line, open_hi],
                   mid=[cut8, mid_line, mid_hi] if probe else None,
                   close=[cut64, end_line, beam_hi], crossed=halfline(open_line) != halfline(end_line),
                   suffix_crossed=(halfline(mid_line) != halfline(end_line)) if probe else None,
                   tail_opening=[elapsed(suffix_start, t) for t in reversed(row["edge"])],
                   suffix=suffix, eight_to_64=elapsed(cut64, cut8), observer_cost=charged)
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), target=target, alias=alias, origin=origin, vi=vi, rows=rows)


def trial_key(row):
    return row["refresh"], row["vertical"], row["observer"], row["state"], row["deadline"]


def index(report):
    groups = defaultdict(list)
    for row in report["rows"]:
        groups[trial_key(row)].append(row)
    return groups


def signed_pair(a, b):
    return dict(visits=[a["visit"], b["visit"]], openings=[a["opening"], b["opening"]],
                tail_openings=[a["tail_opening"], b["tail_opening"]],
                crossed=[a["crossed"], b["crossed"]],
                suffix_crossed=[a["suffix_crossed"], b["suffix_crossed"]],
                signed={key: a[key] - b[key] for key in MEASURES})


def pairs(samples, controls):
    return [signed_pair(a, b) for a, b in product(samples, controls)
            if a["crossed"] == b["crossed"] and intersects(a["opening"], b["opening"])]


def contrasts(report):
    groups = index(report)
    out = {}
    for vertical, obs, state, phase in product(VERTICAL, OBSERVERS, STATES, DELAYS):
        out[f"enabled-minus-paused/{vertical}/{obs}/{state}/{phase}"] = pairs(
            groups["enabled", vertical, obs, state, phase], groups["paused", vertical, obs, state, phase])
    for refresh, obs, state, phase in product(REFRESH, OBSERVERS, STATES, DELAYS):
        out[f"passing-minus-empty/{refresh}/{obs}/{state}/{phase}"] = pairs(
            groups[refresh, "passing", obs, state, phase], groups[refresh, "empty", obs, state, phase])
    for refresh, vertical, state, phase in product(REFRESH, VERTICAL, STATES, DELAYS):
        out[f"mid-beam-minus-bulk/{refresh}/{vertical}/{state}/{phase}"] = pairs(
            groups[refresh, vertical, "mid_beam", state, phase],
            groups[refresh, vertical, "bulk", state, phase])
    for refresh, vertical, obs, state in product(REFRESH, VERTICAL, OBSERVERS, STATES):
        early = groups[refresh, vertical, obs, state, DELAYS[0]]
        late = groups[refresh, vertical, obs, state, DELAYS[1]]
        # This contrast deliberately changes launch phase.
        out[f"late-minus-early/{refresh}/{vertical}/{obs}/{state}"] = [
            signed_pair(a, b) for a, b in zip(late, early, strict=True)]
    return out


def references_report(report, refs):
    groups = index(report)
    result = {}
    for ref in refs:
        if any(report[key] != ref[key] for key in ("target", "alias", "origin")):
            raise ValueError("Reference has a different fixture layout")
        reference = index(ref)
        result[ref["sha256"]] = {"/".join(map(str, key)): pairs(rows, reference[key])
                                 for key, rows in groups.items()}
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        refs = [decode(path.read_bytes()) for path in args.reference]
        report["contrasts"] = contrasts(report)
        report["reference_comparison"] = references_report(report, refs)
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        rows = report["rows"]
        paused = [r["pause_duration"] for r in rows if r["refresh"] == "paused"]
        print(f"{len(rows)} arms verified, {sum(r['crossed'] for r in rows)} crossing, "
              f"pause {min(paused)}…{max(paused)} Count")
    except (OSError, ValueError) as error:
        cli.exit(1, f"{error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
