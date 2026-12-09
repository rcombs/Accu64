#!/usr/bin/env python3
"""Check Accu64 #1346 and compare signed SP handoff and cached-work timing."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct

MAGIC = 0x53505257
HEADER = struct.Struct(">31I")
ROW = struct.Struct(">45I")
AXES = tuple(product(range(2), range(2), range(2), range(8)))
ARMS = 2 * len(AXES)


def elapsed(later, earlier):
    return (later - earlier) & 0xffffffff


def difference(after, before):
    return [after[0] - before[1], after[1] - before[0]]


def span(intervals):
    intervals = list(intervals)
    return [min(lo for lo, _ in intervals), max(hi for _, hi in intervals)] if intervals else None


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def sample(words):
    visit, cold, audio, aperture, seed, deadline = words[:6]
    older, newer, last_low, first_high = (words[i:i + 3] for i in (6, 9, 12, 15))
    submit_lo, submit_hi, ai_status, ai_len, release_lo, release_hi, sp_status = words[18:25]
    enable, entry, ack_lo, ack_mi, ack_hi, epc, delivered, continued, begin, begin_next, end, end_next = words[25:37]
    returned, beam, ai_after, len_after, mi_after, checksum, resident, failed = words[37:]
    base = older[0]

    def t(count):
        return elapsed(count, base)

    open_half = elapsed(begin_next, begin) - 1
    end_half = elapsed(end_next, end) - 1
    phase_valid = open_half in (0, 1) and end_half in (0, 1)
    edge_x2 = [2 * elapsed(begin, newer[2]) + open_half - 1, 2 * t(begin) + open_half] if phase_valid else None
    phase = (begin * 2 + open_half) % 6 if phase_valid else None
    raw = [t(last_low[0]), t(first_high[2])]
    ack = [t(ack_lo), t(ack_hi)]
    release = [t(release_lo), t(release_hi)]
    count = elapsed(end, begin)
    return dict(visit=visit, cold=cold, audio=audio, aperture=aperture, seed=seed, deadline=deadline,
                vi_previous=older, vi_line=newer, last_mi_clear=last_low, first_mi_set=first_high,
                ai_submit=[submit_lo, submit_hi], ai_status=ai_status, ai_len=ai_len, ai_status_after=ai_after,
                ai_len_after=len_after, ai_bytes_consumed=ai_len - len_after, sp_status=sp_status,
                release=[release_lo, release_hi], enable=enable, entry=entry, ack_mi=ack_mi,
                ack=[ack_lo, ack_hi], epc=epc, delivered=delivered, continued=continued,
                open=[begin, begin_next], close=[end, end_next], returned=returned, vi_after=beam,
                mi_after=mi_after, checksum=checksum, failures=failed, resident=resident, phase=phase,
                open_age_x2=edge_x2, raw_sp_relative=raw, ack_relative=ack, release_relative=release,
                timing=dict(release_to_raw=difference(raw, release), raw_to_ack=difference(ack, raw),
                            ack_to_continue=difference([t(continued)] * 2, ack),
                            ack_to_work=difference([t(begin)] * 2, ack),
                            ack_to_return=difference([t(returned)] * 2, ack),
                            entry_to_continue=[elapsed(continued, entry)] * 2,
                            continue_to_work=[elapsed(begin, continued)] * 2,
                            work_count=[count] * 2,
                            work_cpu_cycles=[2 * count + end_half - open_half] * 2 if phase_valid else None,
                            work_end_to_return=[elapsed(returned, end)] * 2))


def decode(raw):
    if len(raw) != HEADER.size + ROW.size * ARMS:
        raise ValueError("Wrong #1346 packet size")
    h = HEADER.unpack_from(raw)
    if h[:3] != (MAGIC, 1, 1):
        raise ValueError("Wrong or incomplete #1346 packet")
    return dict(completed=h[3], failed=h[4], source=h[5], checksum=h[6], cached_gate=h[7:9], vi=h[9:23],
                initial=h[23:27], final=h[27:31],
                rows=[sample(w) for w in ROW.iter_unpack(raw[HEADER.size:])])


def check(data):
    if data["failed"] or data["completed"] != ARMS:
        return [f"Guest failures {data['failed']:#x}, {data['completed']}/{ARMS} arms completed"]
    problems = []
    expected_sum = sum(16 * (0x33281769 ^ (i * 0x10217)) for i in range(0, 128, 4)) & 0xffffffff
    vi = data["vi"]
    if (data["checksum"] != expected_sum or data["source"] != 0x801d1000 or
            vi[0] & 0xffff != 0x3016 or (vi[2], vi[6], vi[7], vi[9], vi[10], vi[12], vi[13]) !=
            (320, 525, 3093, 0, 0x002501ff, 512, 1024)):
        problems.append("Changed source, checksum or closed-H_START video geometry")
    for sp, dpc, pi, si in (data["initial"], data["final"]):
        if sp & 0xf != 1 or dpc & 0x740 or (pi | si) & 3:
            problems.append("Competing device or unhealthy stopped RSP")
    for index, r in enumerate(data["rows"]):
        visit, offset = divmod(index, len(AXES))
        cold, audio, aperture, seed = AXES[-offset - 1 if visit else offset]
        if (r["visit"], r["cold"], r["audio"], r["aperture"], r["seed"]) != (visit, cold, audio, aperture, seed):
            problems.append(f"Row {index} differs from its reciprocal visit schedule")
        older, newer = r["vi_previous"], r["vi_line"]
        if (older[1] & 0x3fe, newer[1] & 0x3fe) != (112, 114) or (
                elapsed(r["deadline"], newer[2]) != 192 + 512 * aperture + 24 * seed):
            problems.append(f"Row {index} differs from its beam anchor or launch delay")
        last_low, first_high = r["last_mi_clear"], r["first_mi_set"]
        times = [elapsed(count, older[0]) for count in (
            older[2], newer[0], newer[2], r["deadline"], *r["ai_submit"], r["release"][0],
            r["release"][1], first_high[0], first_high[2], r["enable"], r["entry"],
            *r["ack"], r["continued"], *r["open"], *r["close"], r["returned"])]
        if (times != sorted(times) or elapsed(first_high[0], last_low[2]) > 1000 or
                r["open_age_x2"] is None or not 0 < r["open_age_x2"][0] <= r["open_age_x2"][1] < 5600):
            problems.append(f"Row {index} has invalid clocks or an unqualified work opening")
        if (last_low[1] & 1 or not (first_high[1] & 1) or r["delivered"] != 1 or
                (r["ack_mi"] | r["mi_after"]) & 1 or r["sp_status"] & 0x24f != 0x201 or
                not data["cached_gate"][0] <= r["epc"] < data["cached_gate"][1]):
            problems.append(f"Row {index} has incorrect raw SP, acknowledgement or continuation")
        if r["checksum"] != expected_sum or r["resident"] != (0 if cold else 32) or r["failures"]:
            problems.append(f"Row {index} has incorrect data, cache state or functional flags")
        if audio:
            if not (r["ai_status"] & r["ai_status_after"] & 0x40000000) or not 0 < r["ai_len_after"] <= r["ai_len"]:
                problems.append(f"Row {index} lost its live AI descriptor")
        elif r["ai_len"] or r["ai_len_after"] or (r["ai_status"] | r["ai_status_after"]) & 0x40000000:
            problems.append(f"Row {index} has AI traffic in the idle control")
    return problems


def absolute(rows):
    return {metric: span(r["timing"][metric] for r in rows if r["timing"][metric] is not None)
            for metric in rows[0]["timing"]}


def compare(candidate, reference, key):
    left, right = defaultdict(list), defaultdict(list)
    for groups, rows in ((left, candidate), (right, reference)):
        for index, r in enumerate(rows):
            if r["open_age_x2"] is not None:
                groups[key(r)].append((index, r))
    cells = []
    for label in sorted(left.keys() | right.keys()):
        pairs = [(i, j, a, b) for (i, a), (j, b) in product(left[label], right[label])
                 if overlaps(a["open_age_x2"], b["open_age_x2"])]
        metrics = candidate[0]["timing"]
        cells.append(dict(key=label, pairs=[dict(candidate=i, reference=j,
                    opening_age_x2=[max(a["open_age_x2"][0], b["open_age_x2"][0]),
                                    min(a["open_age_x2"][1], b["open_age_x2"][1])])
                    for i, j, a, b in pairs],
                    signed={metric: span(difference(a["timing"][metric], b["timing"][metric])
                                         for _, _, a, b in pairs) for metric in metrics}))
    return cells


def summarize(data, reference=None):
    rows = data["rows"][:data["completed"]]
    groups = []
    for cold, audio, aperture in product(range(2), repeat=3):
        subset = [r for r in rows if (r["cold"], r["audio"], r["aperture"]) == (cold, audio, aperture)]
        if subset:
            groups.append(dict(cold=cold, audio=audio, aperture=aperture, samples=len(subset),
                               ai_bytes_consumed=span([r["ai_bytes_consumed"]] * 2 for r in subset),
                               absolute=absolute(subset)))
    result = dict(absolute=groups)
    if not groups or data["failed"]:
        return result
    result["cold_minus_primed"] = compare([r for r in rows if r["cold"]], [r for r in rows if not r["cold"]],
                                         lambda r: (r["visit"], r["audio"], r["aperture"], r["phase"]))
    result["queued_minus_idle"] = compare([r for r in rows if r["audio"]], [r for r in rows if not r["audio"]],
                                          lambda r: (r["visit"], r["cold"], r["aperture"], r["phase"]))
    if reference:
        result["native_minus_reference"] = compare(
            rows, reference["rows"],
            lambda r: (r["visit"], r["cold"], r["audio"], r["aperture"], r["phase"]))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        problems = check(data)
        ref = decode(args.reference.read_bytes()) if args.reference else None
        if ref and (issues := check(ref)):
            raise ValueError(f"Invalid reference: {issues[0]}")
        result = summarize(data, ref if not problems else None)
        if args.json:
            args.json.write_text(json.dumps(dict(data, **result, issues=problems), indent=2) + "\n")
        print(f"{data['completed']}/{ARMS} arms with {len(problems)} functional or aperture issues")
        for issue in problems:
            print(issue)
        return bool(data["failed"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
