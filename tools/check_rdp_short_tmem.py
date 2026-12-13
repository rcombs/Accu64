#!/usr/bin/env python3
"""Decode the isolated short LoadBlock owner, counters and retirement cuts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct


HEADER = Struct(">14I")
ROW = Struct(">51I")
GEOMETRIES = ((128, 0), (128, 128), (512, 0))
AGES = (0, 24, 64, 72, 80, 88, 96, 104, 112, 120, 144, 192, 224)
EDGES = ("busy", "current", "irq")
TAPS = ("status", "tmem", "clock")
OBSERVERS = EDGES + TAPS
PER_ARM = len(EDGES) + len(AGES) * len(TAPS)
PER_VISIT = len(GEOMETRIES) * 2 * PER_ARM
BUSY = 0x10
COUNTER_MASK = 0xffffff


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def relative(count, offer):
    return [delta(count[0], offer[1]), delta(count[1], offer[0])]


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]] if a is not None and b is not None else None


def read(words, offer):
    lo, value, hi = words
    if not any(words):
        return None
    return dict(count=[lo, hi], value=value, age=relative([lo, hi], offer),
                issue=relative([lo, lo], offer))


def edge(words, offer):
    before, after = (read(words[i:i + 3], offer) for i in (0, 3))
    bound = [before["age"][0] if before else 0, after["age"][1]] if after else None
    return dict(before=before, after=after, bound=bound)


def state(words, offer):
    lo, hi, clock, tmem, status, current, mi = words
    return dict(count=[lo, hi], age=relative([lo, hi], offer),
                clock=clock, tmem=tmem, status=status, current=current, mi=mi)


def decode(raw):
    total_rows = 2 * PER_VISIT
    if raw[:4] != b"TMS1" or len(raw) != HEADER.size + total_rows * ROW.size:
        raise ValueError("Invalid TMS1 packet length or signature")
    (_, stride, total, complete, flags, base, end, code, plan, frame, seed,
     vi_control, h_start, v_start) = HEADER.unpack_from(raw)
    if ((stride, total) != (ROW.size, total_rows) or complete > total or
            (base, end, code, plan, frame, seed) !=
            (0x1a30c0, 0x1a30d8, 0x801a6000, 0x801a6400, 0x1a3300, 0x1a3780)):
        raise ValueError("Unexpected TMS1 layout")
    if complete and (vi_control, h_start, v_start) != (0, 0, 0x03ff0000):
        raise ValueError("Unexpected TMS1 stopped VI state")
    rows = []
    for i in range(complete):
        w = ROW.unpack_from(raw, HEADER.size + i * stride)
        visit, profile, load, observer, errors, source, size, image, block, block_data = w[:10]
        ordinal = i if i < PER_VISIT else total - 1 - i
        tested, slot = divmod(ordinal, PER_ARM)
        wanted_profile, wanted_load = divmod(tested, 2)
        cut, tap = divmod(max(0, slot - len(EDGES)), len(TAPS))
        wanted_observer = slot if slot < len(EDGES) else len(EDGES) + tap
        if (visit, profile, load, observer) != (i // PER_VISIT, wanted_profile, wanted_load, wanted_observer):
            raise ValueError(f"Unexpected TMS1 visit at row {i}")
        bytes_count, offset = GEOMETRIES[profile]
        if (source, size, image, block, block_data) != (
                0x1a4800 + offset, bytes_count, 0xfd10001f, 0xf3000000 if load else 0,
                (7 << 24) | ((size // 2 - 1) << 12) | 256 if load else 0):
            raise ValueError(f"Unexpected short LoadBlock geometry at row {i}")
        offered_end, age, kind = w[10:13]
        expected_age = 0 if observer < len(EDGES) else AGES[cut]
        expected_kind = 2 if observer == 0 else int(observer < len(EDGES))
        if (offered_end, age, kind) != (end, expected_age, expected_kind):
            raise ValueError(f"Unexpected observer plan at row {i}")
        offer = list(w[13:15])
        first, second = (edge(w[k:k + 6], offer) for k in (15, 21))
        initial_clock = read(w[27:30], offer)
        if initial_clock is None:
            raise ValueError(f"Missing idle CLOCK sample at row {i}")
        before, after = (state(w[k:k + 7], offer) for k in (30, 37))
        ack, beam_before, beam_after, pixels, bad_pixels, bad_guards, bad_source = w[44:51]
        baseline = dict(tmem=before["tmem"], clock=initial_clock["value"])
        counter_delta = {name: (after[name] - baseline[name]) & COUNTER_MASK for name in baseline}
        tap_value = first["after"] if not kind else None
        if tap_value and OBSERVERS[observer] in counter_delta:
            channel = OBSERVERS[observer]
            tap_value["increment"] = (tap_value["value"] - baseline[channel]) & COUNTER_MASK
        rows.append(dict(visit=visit, profile=profile, load=bool(load), observer=OBSERVERS[observer], age=age,
                         flags=errors, source=source, bytes=size, image=image, block=[block, block_data],
                         offer=offer, first=first, second=second, initial_clock=initial_clock,
                         before=before, after=after, ack=ack,
                         counters=counter_delta, tap=tap_value, beam=[beam_before, beam_after],
                         pixels_hash=pixels, bad_pixels=bad_pixels, bad_guards=bad_guards, bad_source=bad_source))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, total=total, flags=flags, start=base, end=end,
                code=code, plan=plan, frame=frame, seed=seed, vi=[vi_control, h_start, v_start], rows=rows)


def matched_taps(*rows):
    if not all(row and row["tap"] for row in rows) or len({tuple(row["beam"]) for row in rows}) != 1:
        return None
    lo = max(row["tap"]["issue"][0] for row in rows)
    hi = min(row["tap"]["issue"][1] for row in rows)
    return [lo, hi] if lo <= hi else None


def comparisons(report):
    indexed = {(r["visit"], r["profile"], r["load"], r["observer"], r["age"]): r for r in report["rows"]}
    pairs, cuts, counter_contrasts = [], [], []
    for visit in range(2):
        for profile, (size, offset) in enumerate(GEOMETRIES):
            for obs in EDGES:
                quiet = indexed.get((visit, profile, False, obs, 0))
                load = indexed.get((visit, profile, True, obs, 0))
                if quiet is None or load is None:
                    continue
                pair = dict(visit=visit, size=size, offset=offset, observer=obs,
                            quiet=quiet["first"]["bound"], load=load["first"]["bound"],
                            settled_load_minus_quiet={name: load["counters"][name] - quiet["counters"][name]
                                                      for name in ("tmem", "clock")})
                if obs == "busy":
                    pair["clear"] = load["second"]["bound"]
                    duration = difference(pair["clear"], pair["load"])
                    pair["duration"] = [max(0, duration[0]), duration[1]] if duration is not None else None
                else:
                    pair["load_minus_quiet"] = difference(pair["load"], pair["quiet"])
                pairs.append(pair)
            for age in AGES:
                for load in (False, True):
                    statuses = [indexed.get((visit, profile, load, name, age)) for name in TAPS]
                    launch = matched_taps(*statuses)
                    if any(row is None for row in statuses):
                        continue
                    taps = {row["observer"]: row["tap"] for row in statuses}
                    cuts.append(dict(visit=visit, size=size, offset=offset, load=load, age=age,
                                     open_overlap=launch, taps=taps,
                                     busy=taps["status"] and bool(taps["status"]["value"] & BUSY)))
                arms = [[indexed.get((visit, profile, load, name, age)) for name in TAPS]
                        for load in (False, True)]
                phase = matched_taps(*arms[0], *arms[1])
                if phase is not None:
                    quiet, active = [[r["tap"] for r in arm] for arm in arms]
                    counter_contrasts.append(dict(visit=visit, size=size, offset=offset, age=age,
                                                  open_overlap=phase,
                                                  busy=[bool(arm[0]["value"] & BUSY) for arm in (quiet, active)],
                                                  tmem=active[1]["increment"] - quiet[1]["increment"],
                                                  clock=active[2]["increment"] - quiet[2]["increment"]))
    placements = []
    for visit in range(2):
        for load in (False, True):
            for name in EDGES:
                a, b = (indexed.get((visit, profile, load, name, 0)) for profile in (0, 1))
                if a is None or b is None or a["beam"] != b["beam"]:
                    continue
                placements.append(dict(visit=visit, load=load, observer=name,
                                       later_source_minus_base=difference(b["first"]["bound"], a["first"]["bound"]),
                                       clear_difference=difference(b["second"]["bound"], a["second"]["bound"]),
                                       settled_tmem_difference=b["counters"]["tmem"] - a["counters"]["tmem"]))
    return dict(pairs=pairs, cuts=cuts, counter_contrasts=counter_contrasts, placements=placements)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require the guest checks")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["compared"] = comparisons(report)
    except (OSError, ValueError) as err:
        parser.exit(1, f"{err}\n")
    print(json.dumps(report, indent=2))
    return int(args.check and (report["flags"] or report["complete"] != report["total"]))


if __name__ == "__main__":
    raise SystemExit(main())
