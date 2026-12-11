#!/usr/bin/env python3
"""Check the original uncached row 13 or 48 body at measured VI opening ages."""

import argparse
from dataclasses import dataclass
from itertools import combinations, product
import json
from pathlib import Path
import struct

from check_ifetch_uncached import DEVICES, H_VISIBLE, ORIGINS, RI_ENABLE, VI_SETUP, elapsed, idle, overlaps

HEADER, ROW = struct.Struct(">63I"), struct.Struct(">22I")
AGES_X2 = (1192, 1333)
VISITS, SEEDS, PHASES = 2, 7, 6
AXES = tuple(product(range(VISITS), (False, True), range(2), range(SEEDS), range(PHASES)))
SIZE = HEADER.size + len(AXES) * ROW.size
WORDS = (0x40084800, *([0] * 10), 0x2484ffff, 0x1480fff5, 0,
         0x40024800, 0, 0x00481023, 0x03e00008, 0)
METRICS = ("inner_count", "outer_count", "outer_cpu_cycles")


@dataclass(frozen=True)
class Probe:
    number: int
    magic: int
    words: tuple
    ages_x4: tuple
    seeds: int
    first_delay: int
    age_spacing: int
    seed_spacing: int
    version: int = 1
    late_delay: int | None = None

    @property
    def axes(self):
        return tuple(product(range(VISITS), (False, True), range(len(self.ages_x4)), range(self.seeds), range(PHASES)))

    def delay(self, age, seed):
        first = self.late_delay if self.late_delay is not None and age == len(self.ages_x4) - 1 else (
            self.first_delay + self.age_spacing * age)
        return first + self.seed_spacing * seed

    @property
    def ages_x2(self):
        return tuple(age // 2 if age % 2 == 0 else age / 2 for age in self.ages_x4)


ROW13 = Probe(13, 0x55494633, WORDS, (2384, 2666), SEEDS, 506, 70, 10)
ROW13_LATE = Probe(13, 0x55494633, WORDS, (2384, 2666, 2996), SEEDS, 506, 70, 10, 2, 640)
ROW48 = Probe(48, 0x55494634,
              (0x40084800, 0, 0, 0x2484ffff, 0x1480fffd, 0, 0x40024800, 0,
               0x00481023, 0x03e00008, 0),
              (2697, 2817), 13, 572, 30, 7)


def span(values):
    values = list(values)
    return [min(values), max(values)] if values else None


def triple(start, middle, end, steps):
    first, second = elapsed(middle, start), elapsed(end, middle)
    a, b = steps
    if first not in (a // 2, a // 2 + 1) or second not in (b // 2, b // 2 + 1):
        return None
    if first + second != (a + b) // 2:
        return None
    return first - a // 2


def sample(words, axes, probe=ROW13):
    visit, visible, age, seed, requested = axes
    deadline, target = words[:2]
    opening, closing = words[2:5], words[5:8]
    inner, duration, counter = words[8:11]
    previous, current, post = words[11:14], words[14:17], words[17:20]
    h_start, sequence = words[20:]
    # The eight cycles from the first to the third opening read preserve the half.
    open_half = triple(*opening, (3, 5))
    close_half = triple(*closing, (3, 3))
    outer = elapsed(closing[0], opening[2])
    cycles = None if close_half is None or open_half is None else 2 * outer + close_half - open_half
    age_inner = [2 * elapsed(inner, current[2]) - 1, 2 * elapsed(inner, previous[0]) + 1]
    cycle = None if open_half is None else (2 * opening[2] + open_half) & 0xffffffff
    opening_phase = None if cycle is None else cycle % 6
    launch_age = None if open_half is None else [
        2 * elapsed(opening[2], current[2]) + open_half - 1,
        2 * elapsed(opening[2], previous[0]) + open_half,
    ]
    return dict(visit=visit, visible=visible, target_age_x2=probe.ages_x2[age], seed=seed,
                request=probe.delay(age, seed), requested_phase=requested, deadline=deadline,
                target_launch_cycle=target, launch_cycle=cycle, launch_half=open_half,
                launch_phase=opening_phase, launch_mod3=opening_phase % 3 if opening_phase is not None else None,
                closing_half=close_half, inner_opening_age_x2=age_inner, launch_age_x2=launch_age,
                inner_count=duration, outer_count=outer, outer_cpu_cycles=cycles,
                outer_opening=opening, outer_closing=closing, inner_opening=inner,
                inner_closing=(inner + duration) & 0xffffffff, counter=counter,
                vi_previous=previous, vi_current=current, vi_post=post, h_start=h_start, sequence=sequence)


def packet_probe(raw):
    if len(raw) >= 8:
        key = struct.unpack_from(">2I", raw)
        for probe in (ROW13, ROW13_LATE, ROW48):
            if key == (probe.magic, probe.version):
                return probe
    raise ValueError("Unknown opcode-row phase packet")


def decode(raw, probe=None):
    probe = probe or packet_probe(raw)
    header = struct.Struct(f">{44 + len(probe.words)}I")
    axes = probe.axes
    size = header.size + len(axes) * ROW.size
    if len(raw) != size:
        raise ValueError(f"Expected {size} bytes, got {len(raw)}")
    h = header.unpack_from(raw)
    if h[:3] != (probe.magic, probe.version, 1):
        raise ValueError(f"Invalid row {probe.number} phase packet")
    format_info = {"probe_version": probe.version} if probe.version != 1 else {}
    return dict(**format_info, failed=h[3], complete=h[4], ram=h[5], tv=h[6], target=h[7], origin=h[8], words=h[9],
                ri_before=h[10], ri_after=h[11], guard_errors=h[12], pixel_errors=h[13], vi=h[14:28],
                before=dict(zip(DEVICES, h[28:36], strict=True)),
                after=dict(zip(DEVICES, h[36:44], strict=True)), code=h[44:],
                rows=[sample(w, arm, probe) for arm, w in zip(axes, ROW.iter_unpack(raw[header.size:]), strict=True)])


def check(data, probe=None):
    probe = probe or (ROW48 if data["words"] == len(ROW48.words) else
                      ROW13_LATE if data.get("probe_version") == 2 else ROW13)
    out = []
    total = len(probe.axes)
    if data["failed"] or data["complete"] != total:
        out.append(f"Setup {data['failed']:#x}, {data['complete']}/{total} completed")
        return out
    origins = (0x38fa80,) if probe is ROW13_LATE else ORIGINS
    if (data["origin"] not in origins or (data["tv"], data["ram"], data["target"], data["words"])
            != (1, 0x800000, 0xa0764000, len(probe.words))
            or data["code"] != probe.words or data["guard_errors"] or data["pixel_errors"]):
        out.append("Changed opcode body, arena, or guards")
    if any((data["vi"][i] & (~0x10000 if i == 0 else 0xffffffff))
           != (v & (~0x10000 if i == 0 else 0xffffffff)) for i, v in (VI_SETUP | {1: data["origin"]}).items()):
        out.append("Changed VI geometry")
    if (not idle(data["before"]) or not idle(data["after"])
            or any(data["before"][k] != data["after"][k] for k in ("dpc", "dpc_current"))
            or not data["ri_before"] & data["ri_after"] & RI_ENABLE):
        out.append("Active device, changed DPC state, or disabled refresh")
    size = total // VISITS
    for index, r in enumerate(data["rows"]):
        early, late, post = (r[k] for k in ("vi_previous", "vi_current", "vi_post"))
        times = [elapsed(t, early[0]) for t in (early[2], late[0], late[2], *r["outer_opening"],
                 r["inner_opening"], r["inner_closing"], *r["outer_closing"], post[0], post[2])]
        expected_seq = index + 1 if not r["visit"] else 2 * size - index % size
        if (r["counter"] or not 0 < r["inner_count"] <= r["outer_count"] < 2000
                or r["sequence"] != expected_seq
                or r["h_start"] != (H_VISIBLE if r["visible"] else 0)):
            out.append(f"Row {index}: body return, sample order or aperture")
        if ([b[1] & 0x3fe for b in (early, late, post)] != [112, 114, 114]
                or times != sorted(times) or not 0 < times[2] < 256
                or not r["request"] <= elapsed(r["deadline"], late[2]) <= r["request"] + 2):
            out.append(f"Row {index}: independent VI and Count brackets")
    return out


def focus(rows):
    return [r for r in rows if r["launch_cycle"] == r["target_launch_cycle"] and r["outer_cpu_cycles"] is not None
            and overlaps(r["inner_opening_age_x2"], [r["target_age_x2"]] * 2)]


def phase_groups(rows, ages_x4=None):
    """Index nominal targets or exact master-clock openings inside the measured edge bracket."""
    groups = {}
    for r in focus(rows) if ages_x4 is None else rows:
        if r["launch_cycle"] != r["target_launch_cycle"] or r["outer_cpu_cycles"] is None:
            continue
        lo, hi = r["inner_opening_age_x2"]
        ages = (r["target_age_x2"],) if ages_x4 is None else (age / 2 for age in ages_x4)
        for age in ages:
            if lo <= age <= hi:
                key = r["visit"], r["visible"], age, r["launch_mod3"], r["launch_half"]
                groups.setdefault(key, []).append(r)
    return groups


def paired(left, right):
    pairs = [(a, b) for a, b in product(left, right) if overlaps(a["inner_opening_age_x2"], b["inner_opening_age_x2"])]
    return dict(pairs=len(pairs), signed={k: span(a[k] - b[k] for a, b in pairs) for k in METRICS})


def summarize(data, probe=None, *, ages_x4=None):
    probe = probe or (ROW48 if data["words"] == len(ROW48.words) else
                      ROW13_LATE if data.get("probe_version") == 2 else ROW13)
    rows = data["rows"]
    groups = phase_groups(rows, ages_x4)
    ages = probe.ages_x2 if ages_x4 is None else tuple(age / 2 for age in ages_x4)
    absolute, halves, visibility = [], [], []
    for visit, visible, age, phase in product(range(VISITS), (False, True), ages, range(3)):
        label = dict(visit=visit, visible=visible, age_x2=age, phase=phase)
        for half in (0, 1):
            r = groups.get((visit, visible, age, phase, half), [])
            absolute.append(dict(**label, half=half, samples=len(r), **{k: span(s[k] for s in r) for k in METRICS}))
        halves.append(dict(**label, **paired(groups.get((visit, visible, age, phase, 1), []),
                                            groups.get((visit, visible, age, phase, 0), []))))
    for visit, age, phase, half in product(range(VISITS), ages, range(3), (0, 1)):
        visibility.append(dict(visit=visit, age_x2=age, phase=phase, half=half,
                               **paired(groups.get((visit, True, age, phase, half), []),
                                        groups.get((visit, False, age, phase, half), []))))
    age_deltas = []
    for earlier, later in combinations(ages, 2):
        for visit, visible, phase, half in product(range(VISITS), (False, True), range(3), (0, 1)):
            early, late = (groups.get((visit, visible, age, phase, half), []) for age in (earlier, later))
            age_labels = dict(early_age_x2=earlier, late_age_x2=later) if len(ages) > 2 else {}
            age_deltas.append(dict(visit=visit, visible=visible, phase=phase, half=half, **age_labels,
                                   signed={k: span(a[k] - b[k] for a, b in product(late, early)) for k in METRICS}))
    return dict(functional_issues=check(data, probe),
                phase_mismatches=sum(r["target_launch_cycle"] != r["launch_cycle"] for r in rows),
                focus_samples=sum(map(len, groups.values())), absolute=absolute, half1_minus_half0=halves,
                visible_minus_closed=visibility, late_minus_early=age_deltas)


def compare(candidate, reference, probe, reference_probe=None, *, ages_x4=None):
    """Compare actual age intersections at each reciprocal visit and launch phase."""
    for data, profile in ((candidate, probe), (reference, reference_probe or probe)):
        if problems := check(data, profile):
            raise ValueError(f"Cannot compare invalid packets: {problems[0]}")
    if (ages_x4 is not None or probe.version == 2 or (reference_probe and reference_probe.version == 2)) and (
            candidate["code"], candidate["origin"]) != (reference["code"], reference["origin"]):
        raise ValueError("The opcode body and scanout origin must match")
    left, right = (phase_groups(data["rows"], ages_x4) for data in (candidate, reference))
    ages = probe.ages_x4 if ages_x4 is None else ages_x4
    same_request = "seed" if ages_x4 is None else "request"
    result = []
    for visit, visible, age, phase, half in product(range(VISITS), (False, True), ages, range(3), (0, 1)):
        key = visit, visible, age / 2, phase, half
        cand, ref = left.get(key, []), right.get(key, [])
        same_seed = [(a, b) for a, b in product(cand, ref) if a[same_request] == b[same_request]]
        result.append(dict(visit=visit, visible=visible, age_x4=age, phase=phase, half=half,
                           candidate=[r["sequence"] for r in cand], reference=[r["sequence"] for r in ref],
                           opening_intersections_x4=[dict(candidate=a["sequence"], reference=b["sequence"],
                               bounds=[2 * max(a["inner_opening_age_x2"][0], b["inner_opening_age_x2"][0]),
                                       2 * min(a["inner_opening_age_x2"][1], b["inner_opening_age_x2"][1])])
                               for a, b in product(cand, ref)],
                           **paired(cand, ref),
                           same_request_pairs=len(same_seed),
                           same_request_signed={k: span(a[k] - b[k] for a, b in same_seed) for k in METRICS}))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check-phase", action="store_true", help="require each requested age and all phase pairs")
    parser.add_argument("--row48", action="store_true", help="decode the four-repeat row 48 fixture")
    parser.add_argument("--reference", type=Path, help="report signed differences from this packet")
    parser.add_argument("--age-master", type=int, action="append",
                        help="select an actual VI opening in master clocks (4 per Count); repeat for multiple ages")
    args = parser.parse_args()
    ages = None if args.age_master is None else tuple(sorted(set(args.age_master)))
    try:
        raw = args.packet.read_bytes()
        probe = ROW48 if args.row48 else packet_probe(raw)
        data = decode(raw, probe)
        result = summarize(data, probe, ages_x4=ages)
        if args.reference:
            raw_reference = args.reference.read_bytes()
            profile = packet_probe(raw_reference)
            result["candidate_minus_reference"] = compare(data, decode(raw_reference, profile), probe, profile,
                                                          ages_x4=ages)
        errors = result["functional_issues"]
        if args.check_phase and not errors and (
                result["phase_mismatches"] or any(not r["pairs"] for k in
                ("half1_minus_half0", "visible_minus_closed") for r in result[k])):
            errors.append("Phase mismatch or missing matched aperture")
        if args.check_phase and ages is not None and any(
                not row["pairs"] for row in result.get("candidate_minus_reference", ())):
            errors.append("Reference lacks a matched visit, scanout or launch phase at a requested opening")
        if args.json:
            args.json.write_text(json.dumps(result if args.summary else dict(data, **result), indent=2) + "\n")
        print(f"{data['complete']}/{len(probe.axes)} trials, {result['focus_samples']} focus samples, "
              f"{result['phase_mismatches']} phase mismatches")
        for problem in errors:
            print(problem)
        return bool(errors)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
