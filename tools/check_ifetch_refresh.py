#!/usr/bin/env python3
"""Decode line-anchored I-cache demand across VI windows and refresh states."""
import argparse
import json
from pathlib import Path
import struct

MAGIC = 0x49524631
SIZE = 30948
ENABLE = 0x20000
BUSY_FULL = 0xc0000000
LINE_COUNT = 2978
MODES = ("passing-refresh", "passing-paused", "closed-refresh", "closed-paused")
PHASES = (-168, -72, -60, -48, -36, -24, -12, 0, 12, 24, 36, 60, 168)
AI_PHASES = (-96, -64, -48, -40, -32, -24, -16, -8, 0, 8, 16, 32)


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def span(values):
    values = list(values)
    return [min(values), max(values)] if values else None


def sample(raw, at, audio=False):
    w = struct.unpack_from(">30I", raw, at)
    if not any(w):
        return None
    count = delta(w[1], w[0]) if w[2] else None
    start, finish, tag, deadline = w[:4]
    reads = {key: dict(lo=w[index], value=w[index + 1], hi=w[index + 2])
             for key, index in (("beam_before", 4), ("length_before", 7),
                                ("length_after", 10), ("beam_after", 13))}
    a, b = reads["length_before"], reads["length_after"]
    length_change = a["value"] - b["value"]
    anchor_lo, anchor_hi, anchor_line, prior_line = w[18:22]
    if not audio or (reads["beam_before"]["value"] & 0x3fe) == (anchor_line & 0x3fe):
        correction = 0 if audio else LINE_COUNT
        from_edge = [delta(start, anchor_hi + correction), delta(start, anchor_lo + correction)] if count else None
    else:
        from_edge = None
    return dict(count=count, demand=[start, finish], tag=tag, deadline=deadline,
                reads=reads, status=[w[16], w[17]], edge=[anchor_lo, anchor_hi],
                edge_beam=[prior_line, anchor_line], start_from_beam_edge=from_edge,
                beam_edge_kind="observed" if audio else "projected",
                ri=w[22:25], pause=[w[25], w[26]], pause_count=delta(w[26], w[25]) if w[26] else None,
                prior_ai_edge=w[27:29], prior_ai_len=w[29],
                decrement_from_demand=[delta(a["lo"], start), delta(b["hi"], start)]
                if count and length_change == 8 else None)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    (magic, version, ready, failed, tv, completed, ai_completed, target, caller,
     initial_ri, final_ri, pcm, off_max) = struct.unpack_from(">13I", raw)
    if (magic, version, ready) != (MAGIC, 1, 1) or completed > 208 or ai_completed > 48:
        raise ValueError("Invalid refresh fixture header")
    vi = struct.unpack_from(">14I", raw, 52)
    initial_ai, errors, quiet_begin, quiet_end, recoveries = struct.unpack_from(">5I", raw, 108)
    grid = struct.unpack_from(">25i", raw, 128)
    if grid != PHASES + AI_PHASES:
        raise ValueError("Unknown phase grid")
    at = 228
    visits = []
    for _ in range(2):
        modes = {}
        for mode in MODES:
            pairs = []
            for offset in PHASES:
                pairs.append(dict(phase=offset, warm=sample(raw, at), cold=sample(raw, at + 120)))
                at += 240
            modes[mode] = pairs
        visits.append(modes)

    active = []
    for _ in range(2):
        pairs = []
        for offset in AI_PHASES:
            pairs.append(dict(phase=offset, warm=sample(raw, at, True), cold=sample(raw, at + 120, True)))
            at += 240
        active.append(pairs)

    return dict(failed=failed, completed=completed, active_completed=ai_completed, tv=tv, target=target,
                caller=caller, initial_ri=initial_ri, final_ri=final_ri, off_max=off_max, vi=vi, pcm=pcm,
                initial_ai=initial_ai, pcm_errors=errors, quiet=[quiet_begin, quiet_end],
                recoveries=recoveries, visits=visits, active_ai=active)


def check_sample(row):
    if not row or row["tag"] != 0x6104 or not 0 < (row["count"] or 0) < 512:
        raise ValueError("Missing branch signature or Count bracket")
    reads = list(row["reads"].values())
    stamp = row["demand"]
    chronology = [reads[0]["lo"], reads[0]["hi"], reads[1]["lo"], reads[1]["hi"], *stamp,
                  reads[2]["lo"], reads[2]["hi"], reads[3]["lo"], reads[3]["hi"]]
    if any(delta(b, a) < 0 for a, b in zip(chronology, chronology[1:])):
        raise ValueError("Beam/AI sample ordering failed")
    if not 0 < delta(row["edge"][1], row["edge"][0]) < 256:
        raise ValueError("Unbounded VI edge aperture")


def check(data):
    if data["failed"] or (data["completed"], data["active_completed"]) != (208, 48):
        raise ValueError(f"Guest setup {data['failed']:#x}, "
                         f"{data['completed']} empty and {data['active_completed']} active samples")
    origin_by_target = {0x80380020: 0x340000, 0x80240020: 0x200000}
    if (data["vi"][1] != origin_by_target.get(data["target"]) or data["tv"] != 1 or data["target"] not in (0x80380020, 0x80240020) or data["off_max"] != 6000 or
            (data["vi"][0], data["vi"][7], data["vi"][9], data["vi"][10]) != (0x13016, 3093, 0, 0x002501ff)
            or data["recoveries"] != 104 or data["pcm_errors"] or any(data["quiet"])
            or data["final_ri"] & ENABLE == 0 or data["initial_ri"] & ENABLE == 0):
        raise ValueError("Wrong geometry, refresh recovery, PCM or idle device state")
    for visit in data["visits"]:
        for index, mode in enumerate(MODES):
            for pair in visit[mode]:
                for arm in ("cold", "warm"):
                    r = pair[arm]
                    check_sample(r)
                    before, inside, after = (bool(word & ENABLE) for word in r["ri"])
                    if ((before, inside, after) != (True, not (index & 1), True)
                            or not 0 < r["pause_count"] < data["off_max"]
                            or [beam & 0x3fe for beam in r["edge_beam"]] != [112, 114]
                            or any(status & BUSY_FULL for status in r["status"])
                            or any(r["reads"][key]["value"] for key in ("length_before", "length_after"))):
                        raise ValueError(f"Unsafe refresh state or wrong anchor in {mode}")
    for visit in data["active_ai"]:
        for pair in visit:
            for arm in ("cold", "warm"):
                r = pair[arm]
                check_sample(r)
                before, after = (r["reads"][key]["value"] for key in ("length_before", "length_after"))
                if (r["prior_ai_len"] < before or before - after not in (0, 8) or not after
                        or any(status & BUSY_FULL != 0x40000000 for status in r["status"])
                        or any(r["ri"]) or r["pause_count"] is not None):
                    raise ValueError("Wrong active-AI descriptor or refresh witness")


def check_contrasts(data):
    for visit, modes in enumerate(data["visits"], 1):
        near = {}
        for mode, pairs in modes.items():
            near[mode] = next(pair["cold"]["count"] for pair in pairs if pair["phase"] == -12)
            flank = max(pair["cold"]["count"] for pair in pairs if abs(pair["phase"]) == 168)
            overhead = near[mode] - flank
            if mode == "closed-paused":
                if abs(overhead) > 4:
                    raise ValueError(f"Visit {visit}: closed/paused near-minus-flank {overhead:+d} Count")
            elif overhead < (24 if mode == "passing-refresh" else 8):
                raise ValueError(f"Visit {visit}: {mode} near-minus-flank {overhead:+d} Count")
        baseline = near["closed-paused"]
        for mode in ("passing-paused", "closed-refresh"):
            contrast = near[mode] - baseline
            if contrast < 8:
                raise ValueError(f"Visit {visit}: {mode} minus closed-paused {contrast:+d} Count")


def window_contrasts(data):
    """Match the two independent effects within their realized launch apertures."""
    observations = []
    for visit, modes in enumerate(data["visits"], 1):
        indexed = {mode: {p["phase"]: p["cold"] for p in pairs} for mode, pairs in modes.items()}
        for name, active, inactive in (
                ("vertical window", "passing-paused", "closed-paused"),
                ("automatic refresh", "closed-refresh", "closed-paused")):
            a, b = indexed[active], indexed[inactive]
            flanks = [a[phase]["count"] for phase in (-168, 168) if a[phase] and a[phase]["count"] is not None]
            cuts = []
            for phase in (-12, 0, 12):
                one, two = a[phase], b[phase]
                if not flanks or not one or not two or not one["start_from_beam_edge"] or not two["start_from_beam_edge"]:
                    continue
                lo = max(one["start_from_beam_edge"][0], two["start_from_beam_edge"][0])
                hi = min(one["start_from_beam_edge"][1], two["start_from_beam_edge"][1])
                cuts.append(dict(phase=phase, shared_opening=[lo, hi] if lo <= hi else None,
                                 signed=one["count"] - two["count"], near_minus_far=one["count"] - max(flanks)))
            observations.append(dict(visit=visit, effect=name, cuts=cuts))
    return observations


def check_window_contrasts(data):
    for row in window_contrasts(data):
        if not any(cut["shared_opening"] and cut["signed"] >= 8 and cut["near_minus_far"] >= 8
                   for cut in row["cuts"]):
            raise ValueError(f"Visit {row['visit']}: {row['effect']} unresolved within the VI edge window")


def values(data, mode, arm, offsets):
    return [p[arm]["count"] for visit in data["visits"] for p in visit[mode]
            if p["phase"] in offsets and p[arm] and p[arm]["count"] is not None]


def summarize(data):
    modes = {mode: {arm: {str(offset): span(values(data, mode, arm, [offset]))
                          for offset in PHASES} for arm in ("cold", "warm")} for mode in MODES}
    near = (-48, -36, -24, -12, 0, 12)
    contrasts = {}
    for a, b in ((0, 1), (2, 3), (0, 2), (1, 3)):
        before, after = MODES[a], MODES[b]
        contrasts[f"{before} minus {after}"] = {
            str(phase): span(p["cold"]["count"] - q["cold"]["count"] for visit in data["visits"]
                            for p, q in zip(visit[before], visit[after], strict=True)
                            if p["phase"] == phase and p["cold"] and q["cold"]
                            and p["cold"]["count"] is not None and q["cold"]["count"] is not None)
            for phase in PHASES
        }
    active = [dict(visit=i + 1, phase=pair["phase"], arm=arm, **pair[arm])
              for i, visit in enumerate(data["active_ai"]) for pair in visit for arm in ("cold", "warm")
              if pair[arm] and pair[arm]["count"] is not None]
    return dict(failed=data["failed"], completed=data["completed"], active_completed=data["active_completed"],
                edge_window=window_contrasts(data) if (data["completed"], data["active_completed"]) == (208, 48) else [],
                pause_count=span(r["pause_count"] for visit in data["visits"] for mode in MODES[1::2]
                                 for pair in visit[mode] for r in (pair["cold"], pair["warm"])
                                 if r and r["pause_count"] is not None),
                near_cold={mode: span(values(data, mode, "cold", near)) for mode in MODES},
                far_cold={mode: span(values(data, mode, "cold", (-168, 168))) for mode in MODES},
                phase_count=modes, cold_contrasts=contrasts, active_ai=active)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--check-contrasts", action="store_true",
                        help="also check the relative N64 timing at the -12 Count phase")
    parser.add_argument("--check-window-contrasts", action="store_true",
                        help="also check each independent effect at matched −12, 0 or +12 openings")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_contrasts or args.check_window_contrasts:
            check(data)
        if args.check_contrasts:
            check_contrasts(data)
        if args.check_window_contrasts:
            check_window_contrasts(data)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
