#!/usr/bin/env python3
"""Decode matched END offers with one or repeated RGBA16 LoadBlock commands."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import subtract

HEADER = struct.Struct(">16I")
ROW = struct.Struct(">235I")
PHASE_ROW = struct.Struct(">238I")
PAIR_ROW = struct.Struct(">109I")
PROFILES = ("2048_dxt256", "3200_dxt103")
SIZE_LAYOUTS = ((0, 1024, 0x100), (0x0c8, 1024, 0x100), (0x3c8, 1024, 0x100),
                (0, 1600, 0x067), (0x740, 1600, 0x067))
SIZE_CASES = tuple((offset, texels, dxt, gap)
                   for offset, texels, dxt in SIZE_LAYOUTS for gap in (384, 1024))
SIZE_PROFILES = tuple(f"{texels * 2}_dxt{dxt}_src{offset:03x}_gap{gap}"
                      for offset, texels, dxt, gap in SIZE_CASES)
GEOMETRY = struct.Struct(">5I")
TMEM_BUSY = 0x10
PAIR_PROFILES = ("gap_384", "gap_1024")
SECOND_GAPS = (384, 1024)
ARMS = ("single", "repeated", "single_pipe", "repeated_pipe")
PASSES = 4
OFFERS = 17
STEP = 384
SYNC_TARGET = OFFERS * STEP + 32768
CUTS = (128, 384, 768, 1536)
STREAM_REFRESH_AGES = {
    4: (1024, 512, 1024, 1536),
    5: (1024, 512, 1024, 1280),
    6: (1024, 512, 1024, 896),
}
MI_DP = 0x20
GATES = (
    "repeated_minus_single",
    "repeated_minus_single_with_pipe",
)


def sample(words):
    lo, hi, current, end, status, mi, tmem = words
    return dict(count=[lo, hi], current=current, end=end, status=status, mi=mi, tmem=tmem)


def trial(words, data_end, pair=False):
    offers = []
    for i in range(3 if pair else OFFERS):
        pos = 59 + 10 * i
        offers.append(dict(before=sample(words[pos:pos + 7]), count=list(words[pos + 7:pos + 9]),
                           end=words[pos + 9]))
    cuts = {offset: sample(words[17 + i * 7:24 + i * 7]) for i, offset in enumerate(CUTS)}
    for i, offer in enumerate(offers[1:], 1):
        offer["before"]["unread"] = offers[i - 1]["end"] - offer["before"]["current"]
    for s in cuts.values():
        s["unread"] = data_end - s["current"]
        s["from_final_end"] = subtract(s["count"], offers[-1]["count"])
    fetched, sync, sync_fetched, irq = (list(words[i:i + 2]) for i in (9, 11, 13, 15))
    pos = 59 + 10 * len(offers)
    data = dict(failed=words[0], sequence=words[1], profile=words[2], arm=words[3],
                load_count=words[4], pipe_count=words[5], source_errors=words[6],
                pixel_errors=words[7], guard_errors=words[8], cuts=cuts, offers=offers,
                data_current=fetched, sync_offer=sync, sync_current=sync_fetched, raw_dp=irq,
                before_sync=sample(words[45:52]), terminal=sample(words[52:59]),
                pixels=list(words[pos:pos + 4]), start_tmem=words[pos + 4], ack=words[pos + 5],
                data_end_to_current=subtract(fetched, offers[-1]["count"]),
                sync_end_to_current=subtract(sync_fetched, sync),
                sync_end_to_dp=subtract(irq, sync), sync_current_to_dp=subtract(irq, sync_fetched))
    if pair:
        before = offers[-1]["before"]
        data.update(
            write_gap=subtract(offers[2]["count"], offers[1]["count"]),
            pre_second_from_first=subtract(before["count"], offers[1]["count"]),
            pre_second_tmem_increment=(before["tmem"] - offers[1]["before"]["tmem"]) & 0xffffff,
            last_data_pending=sample(words[pos + 6:pos + 13]),
            first_data_done=sample(words[pos + 13:pos + 20]),
        )
    elif len(words) == 238:
        value, edge, opening = words[pos + 6:pos + 9]
        data.update(refresh_value=value, refresh_edge=edge, refresh_open=opening)
    return data


def compare(a, b):
    events = ("data_end_to_current", "sync_end_to_current", "sync_end_to_dp", "sync_current_to_dp")
    result = dict(pre_offer_unread=[v["before"]["unread"] - u["before"]["unread"]
                                  for u, v in zip(a["offers"][1:], b["offers"][1:], strict=True)],
                post_final_unread=[b["cuts"][n]["unread"] - a["cuts"][n]["unread"] for n in CUTS],
                **{name: subtract(b[name], a[name]) for name in events})
    if "pre_second_tmem_increment" in a:
        result["pre_second_tmem_increment"] = (
            b["pre_second_tmem_increment"] - a["pre_second_tmem_increment"])
    return result


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing paced LoadBlock/PipeSync header")
    h = HEADER.unpack_from(raw)
    size = h[0] == 0x4c505a31
    pair = size or h[0] == 0x4c505032
    row = PAIR_ROW if pair else PHASE_ROW if h[1] in STREAM_REFRESH_AGES else ROW
    names = PAIR_PROFILES if pair else PROFILES
    if size:
        names = SIZE_PROFILES
    body = HEADER.size + row.size * PASSES * len(names) * len(ARMS)
    expected = body + GEOMETRY.size * len(names) if size else body
    if len(raw) != expected:
        raise ValueError(f"Expected {expected} bytes, got {len(raw)}")
    versions = (1, 2) if pair else (1, 2, 3, 4, 5, 6)
    if (h[0] not in (0x4c505631, 0x4c505032, 0x4c505a31) or h[1] not in versions or h[2] != 1
            or h[10:15] != (STEP, 3 * STEP + 32768 if pair else SYNC_TARGET,
                            len(names), len(ARMS), PASSES)):
        raise ValueError("Invalid paced LoadBlock/PipeSync header")
    rows = iter(row.iter_unpack(raw[HEADER.size:body]))
    passes = []
    for _ in range(PASSES):
        profiles = {}
        for profile in names:
            data = {arm: trial(next(rows), h[7], pair) for arm in ARMS}
            data["contrasts"] = {
                "repeated_minus_single": compare(data["single"], data["repeated"]),
                "repeated_minus_single_with_pipe": compare(data["single_pipe"], data["repeated_pipe"]),
                "pipe_minus_nop_single": compare(data["single"], data["single_pipe"]),
                "pipe_minus_nop_repeated": compare(data["repeated"], data["repeated_pipe"]),
            }
            profiles[profile] = data
        passes.append(profiles)
    data = dict(version=h[1], failed=h[3], tv=h[4], complete=h[5], start=h[6], data_end=h[7], sync_end=h[8],
                source=h[9], warmup=h[15], passes=passes)
    if size:
        layouts = {}
        for name, (offset, texels, dxt, gap), words in zip(
                names, SIZE_CASES, GEOMETRY.iter_unpack(raw[body:]), strict=True):
            source, image, hi, lo, deadline = words
            if words != (h[9] + offset, 0xfd100000, 0xf3000000,
                         (7 << 24) | ((texels - 1) << 12) | dxt, gap):
                raise ValueError(f"Unexpected source or LoadBlock encoding for {name}")
            layouts[name] = dict(source=source, offset=offset, bytes=2 * texels, dxt=dxt,
                                 image_word=image, load_words=[hi, lo], gap=deadline)
        data["layouts"] = layouts
    return data


def tag(i):
    return 0xa001 | (((i * 293 + 17) & 2047) << 1)


def functional(data):
    errors = []
    profiles_seen = tuple(data["passes"][0])
    size = profiles_seen == SIZE_PROFILES
    pair = size or profiles_seen == PAIR_PROFILES
    planned = PASSES * len(profiles_seen) * len(ARMS)
    if (data["failed"], data["tv"], data["complete"], data["warmup"]) != (0, 1, planned, 1):
        errors.append(f"setup {data['failed']:#x}, {data['complete']}/{planned} completed")
    base, end, sync_end = (data[n] for n in ("start", "data_end", "sync_end"))
    offer_count = 3 if pair else OFFERS
    ends = [base + 8 * (4 + 32 * i) for i in range(offer_count)]
    if (base & 63 or end != ends[-1] or sync_end != end + 8 or data["source"] & 2047):
        errors.append("command or texture placement")
    for p, profiles in enumerate(data["passes"]):
        for i, profile in enumerate(profiles_seen):
            if size:
                layout = data["layouts"][profile]
                cols = 32 if layout["bytes"] == 2048 else 80
                final_target = 2 * STEP + layout["gap"]
            else:
                cols = 32 if pair or i == 0 else 80
                final_target = 2 * STEP + SECOND_GAPS[i] if pair else OFFERS * STEP
            sync_target = final_target + 32768
            for j, arm in enumerate(ARMS):
                r = profiles[profile][arm]
                label = f"pass {p + 1} {profile} {arm}"
                slot = i * 4 + j
                stride = len(profiles_seen) * len(ARMS)
                sequence = 1 + stride * p + (stride - 1 - slot if p & 1 else slot)
                if (r["sequence"], r["profile"], r["arm"], r["load_count"], r["pipe_count"]) != (
                        sequence, i, j, offer_count - 1 if j & 1 else 1,
                        (1 if pair else OFFERS - 1) if j & 2 else 0):
                    errors.append(f"{label}: arm or reciprocal order")
                if (r["failed"] or r["source_errors"] or r["pixel_errors"] or r["guard_errors"]
                        or r["pixels"] != [tag(k) for k in (0, cols - 1, cols, 2 * cols - 1)]):
                    errors.append(f"{label}: render or guards")
                previous_current = base
                for k, (o, offered) in enumerate(zip(r["offers"], ends, strict=True)):
                    target = final_target if k == len(ends) - 1 else STEP * (k + 1)
                    before = o["before"]
                    if (o["end"] != offered or before["mi"] & MI_DP or before["status"] & 2
                            or not target - 112 <= before["count"][0] <= before["count"][1]
                            <= o["count"][0] <= o["count"][1] <= target + 128):
                        errors.append(f"{label}: END schedule {k}")
                    if k and (not previous_current <= before["current"] <= ends[k - 1]
                              or before["current"] & 7 or before["end"] != ends[k - 1]):
                        errors.append(f"{label}: interim cursor {k}")
                    if k:
                        previous_current = before["current"]
                cut_end = r["offers"][-1]["count"][1]
                for offset, s in r["cuts"].items():
                    target = final_target + offset
                    latest = s["count"][0] if pair else s["count"][1]
                    if (s["end"] != end or s["mi"] & MI_DP or s["status"] & 2 or s["current"] & 7
                            or not previous_current <= s["current"] <= end
                            or not max(target, cut_end) <= s["count"][0] <= s["count"][1]
                            or (not size and latest > target + 128)):
                        errors.append(f"{label}: cut +{offset}")
                    previous_current = s["current"]
                    cut_end = s["count"][1]
                before, after = r["before_sync"], r["terminal"]
                if (before["current"] != end or before["end"] != end or before["mi"] & MI_DP
                        or before["count"][0] < cut_end
                        or after["current"] != sync_end or after["end"] != sync_end
                        or after["status"] & 0x742 or not after["mi"] & MI_DP or r["ack"] & MI_DP
                        or not r["offers"][-1]["count"][0] <= r["data_current"][0]
                        <= r["data_current"][1] <= before["count"][1]
                        <= r["sync_offer"][0] <= r["sync_offer"][1] <= sync_target + 128
                        or r["sync_offer"][0] < sync_target
                        or not all(r["sync_offer"][0] <= r[name][0] <= r[name][1] <= after["count"][1]
                                   for name in ("sync_current", "raw_dp"))):
                    errors.append(f"{label}: terminal CURRENT, FullSync or ACK")
                if pair:
                    pending, done = r["last_data_pending"], r["first_data_done"]
                    if (done["end"] != end or done["current"] != end or done["mi"] & MI_DP
                            or done["status"] & 2 or done["count"][1] != r["data_current"][1]
                            or not r["offers"][-1]["count"][1] <= done["count"][0] <= done["count"][1]
                            or (pending["count"][1] and (
                                pending["end"] != end or not base <= pending["current"] < end
                                or pending["current"] & 7 or pending["status"] & 2 or pending["mi"] & MI_DP
                                or pending["count"][0] != r["data_current"][0]
                                or not r["offers"][-1]["count"][1] <= pending["count"][0]
                                <= pending["count"][1] <= done["count"][0]))):
                        errors.append(f"{label}: final-data transition witness")
    return errors


def extent(intervals):
    values = [value for ends in intervals for value in ends]
    return [min(values), max(values)]


def timing_summary(*runs):
    summary = {}
    names = tuple(runs[0]["passes"][0])
    size = names == SIZE_PROFILES
    pair = size or names == PAIR_PROFILES
    for profile in names:
        visits = [p[profile] for run in runs for p in run["passes"]]
        contrasts = {name: [v["contrasts"][name] for v in visits]
                     for name in visits[0]["contrasts"]}
        summary[profile] = dict(
            arms={arm: {name: extent(v[arm][name] for v in visits)
                        for name in ("data_end_to_current", "sync_end_to_current",
                                     "sync_end_to_dp", "sync_current_to_dp")}
                  for arm in ARMS},
            contrasts={name: dict(
                pre_final_unread=extent([row["pre_offer_unread"][-1]] for row in pairings),
                post_final_unread=[extent([row["post_final_unread"][i]] for row in pairings)
                                   for i in range(len(CUTS))],
                **{event: extent(row[event] for row in pairings)
                   for event in ("data_end_to_current", "sync_end_to_dp")})
                       for name, pairings in contrasts.items()},
        )
        if pair:
            for arm in ARMS:
                before = [v[arm]["offers"][2]["before"] for v in visits]
                extra = dict(
                    write_gap=extent(v[arm]["write_gap"] for v in visits),
                    pre_second_from_first=extent(v[arm]["pre_second_from_first"] for v in visits),
                    pre_second_unread=extent([s["unread"]] for s in before),
                    pre_second_status=sorted({s["status"] for s in before}),
                    pre_second_tmem_increment=extent(
                        [v[arm]["pre_second_tmem_increment"]] for v in visits),
                )
                if size:
                    extra.update(pre_second_tmem_busy=sorted({bool(s["status"] & TMEM_BUSY)
                                                               for s in before}),
                                 pre_second_raw_mi=sorted({s["mi"] for s in before}),
                                 pre_second_raw_dp=sorted({bool(s["mi"] & MI_DP) for s in before}))
                summary[profile]["arms"][arm].update(extra)
            for name, pairings in contrasts.items():
                summary[profile]["contrasts"][name]["pre_second_tmem_increment"] = extent(
                    [row["pre_second_tmem_increment"]] for row in pairings)
    return summary


def size_contrasts(data):
    """Keep equal-gap size deltas and the actual sampling apertures per visit."""
    aligned = {(layout["bytes"], layout["gap"]): name
               for name, layout in data["layouts"].items() if layout["offset"] == 0}
    comparisons = []
    for p, profiles in enumerate(data["passes"], 1):
        for gap in SECOND_GAPS:
            small, large = aligned[2048, gap], aligned[3200, gap]
            for arm in ARMS:
                a, b = profiles[small][arm], profiles[large][arm]
                before = [r["offers"][2]["before"] for r in (a, b)]
                comparisons.append(dict(
                    visit=p, arm=arm, gap=gap,
                    aligned_2048_from_first_end=a["pre_second_from_first"],
                    aligned_3200_from_first_end=b["pre_second_from_first"],
                    unread_delta=before[1]["unread"] - before[0]["unread"],
                    tmem_busy_delta=bool(before[1]["status"] & TMEM_BUSY)
                                    - bool(before[0]["status"] & TMEM_BUSY),
                    tmem_count_delta=b["pre_second_tmem_increment"] - a["pre_second_tmem_increment"],
                    terminal_current_delta=subtract(b["data_end_to_current"], a["data_end_to_current"]),
                    fullsync_to_dp_delta=subtract(b["sync_end_to_dp"], a["sync_end_to_dp"])))
    return comparisons


def late_post_final_cuts(data):
    misses = []
    for p, profiles in enumerate(data["passes"], 1):
        for profile, layout in data["layouts"].items():
            for arm in ARMS:
                for offset, s in profiles[profile][arm]["cuts"].items():
                    lateness = s["count"][0] - (2 * STEP + layout["gap"] + offset)
                    if lateness > 128:
                        misses.append(dict(visit=p, profile=profile, arm=arm, offset=offset,
                                           lateness=lateness, count=s["count"]))
    return misses


def size_timing_issues(data, reference):
    errors = []
    if set(reference) != set(SIZE_PROFILES):
        raise ValueError("Expected the qualified size-matrix reference")
    for p, profiles in enumerate(data["passes"], 1):
        for profile, v in profiles.items():
            for arm in ARMS:
                r = v[arm]
                target = reference[profile][arm]
                label = f"pass {p} {profile} {arm}"
                lo, hi = r["pre_second_from_first"]
                low, high = target["from_first_end"]
                if hi < low or lo > high:
                    errors.append(f"{label}: pre-second aperture [{lo}, {hi}] outside [{low}, {high}]")
                    continue
                before = r["offers"][2]["before"]
                for name, actual in (
                        ("unread", before["unread"]),
                        ("tmem_busy", bool(before["status"] & TMEM_BUSY)),
                        ("tmem_advanced", bool(r["pre_second_tmem_increment"]))):
                    if actual not in target[name]:
                        errors.append(f"{label}: pre-second {name} {actual}, expected {target[name]}")
    return errors


def timing_issues(data, reference):
    if "layouts" in data:
        return size_timing_issues(data, reference)
    errors = []
    if data["version"] in STREAM_REFRESH_AGES:
        ages = STREAM_REFRESH_AGES[data["version"]]
        for index, visit in enumerate(data["passes"]):
            target = ages[index]
            for profile, rows in visit.items():
                for arm in ARMS:
                    row = rows[arm]
                    age = (row["refresh_open"] - row["refresh_edge"]) & 0xffffffff
                    falling = not (row["refresh_value"] & 0x10000)
                    if not (row["refresh_value"] & 0x20000 and target <= age <= target + 3
                            and (data["version"] == 4 or falling)):
                        errors.append(f"pass {index + 1} {profile} {arm}: invalid pre-START RI phase")
    pair = tuple(data["passes"][0]) == PAIR_PROFILES
    for profile in data["passes"][0]:
        for name in GATES:
            observed = [v[profile]["contrasts"][name] for v in data["passes"]]
            qualified = reference[profile]["contrasts"][name]
            latency = [o["data_end_to_current"] for o in observed]
            standard = qualified["data_end_to_current"]
            by_backlog = qualified.get("data_end_to_current_by_pre_final_unread")
            checks = [("final END to CURRENT", latency, standard)]
            if by_backlog:
                single = "single_pipe" if name.endswith("_with_pipe") else "single"
                windows = [
                    by_backlog.get(str(o["pre_offer_unread"][-1]), standard)
                    if v[profile][single]["offers"][-1]["before"]["unread"] == 0 else standard
                    for v, o in zip(data["passes"], observed, strict=True)
                ]
                early = sum(hi < minimum for (_, hi), (minimum, _) in zip(latency, windows, strict=True))
                late = sum(lo > maximum for (lo, _), (_, maximum) in zip(latency, windows, strict=True))
                if early or late:
                    errors.append(f"{profile} {name} final END to CURRENT outside backlog-matched windows "
                                  f"({early} early, {late} late)")
                checks = []
            if pair:
                lo, hi = qualified["pre_final_unread"]
                for p, visit in enumerate(observed, 1):
                    value = visit["pre_offer_unread"][-1]
                    if not lo <= value <= hi:
                        errors.append(f"pass {p} {profile} {name}: unread before second END {value} outside [{lo}, {hi}]")
            else:
                for i, cut in enumerate(CUTS):
                    values = [o["post_final_unread"][i] for o in observed]
                    checks.append((f"unread at +{cut}", [(v, v) for v in values], qualified["post_final_unread"][i]))
            for label, samples, (min_count, max_count) in checks:
                for p, (lo, hi) in enumerate(samples, 1):
                    if hi < min_count or lo > max_count:
                        errors.append(f"pass {p} {profile} {name} {label}: [{lo}, {hi}] outside [{min_count}, {max_count}]")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--summary", action="store_true", help="print signed timing and cursor ranges")
    parser.add_argument("--timing-reference", type=Path,
                        help="check fetch contrasts against a qualified timing summary")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["functional_issues"] = functional(data)
    data["summary"] = timing_summary(data)
    if "layouts" in data:
        data["aligned_size_contrasts"] = size_contrasts(data)
        data["late_post_final_cuts"] = late_post_final_cuts(data)
    data["timing_issues"] = (
        timing_issues(data, json.loads(args.timing_reference.read_text()))
        if args.timing_reference and not data["functional_issues"] else [])
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    if args.summary:
        print(json.dumps(data["summary"], indent=2))
    for issue in data["functional_issues"] + data["timing_issues"]:
        print(issue)
    if "late_post_final_cuts" in data:
        print(f"{len(data['late_post_final_cuts'])} post-final cuts started over 128 Count late"
              " (actual brackets retained)")
    planned = PASSES * len(data["passes"][0]) * len(ARMS)
    print(f"{data['complete']}/{planned} completed, {len(data['functional_issues'])} functional issues, "
          f"{len(data['timing_issues'])} timing issues")
    return bool(data["functional_issues"] or data["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
