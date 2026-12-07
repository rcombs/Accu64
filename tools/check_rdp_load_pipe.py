#!/usr/bin/env python3
"""Decode matched END offers with one or repeated RGBA16 LoadBlock commands."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import subtract

HEADER = struct.Struct(">16I")
ROW = struct.Struct(">235I")
PROFILES = ("2048_dxt256", "3200_dxt103")
ARMS = ("single", "repeated", "single_pipe", "repeated_pipe")
PASSES = 4
OFFERS = 17
STEP = 384
SYNC_TARGET = OFFERS * STEP + 32768
CUTS = (128, 384, 768, 1536)
MI_DP = 0x20
GATES = (
    "repeated_minus_single",
    "repeated_minus_single_with_pipe",
)


def sample(words):
    lo, hi, current, end, status, mi, tmem = words
    return dict(count=[lo, hi], current=current, end=end, status=status, mi=mi, tmem=tmem)


def trial(words, data_end):
    offers = []
    for i in range(OFFERS):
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
    return dict(failed=words[0], sequence=words[1], profile=words[2], arm=words[3],
                load_count=words[4], pipe_count=words[5], source_errors=words[6],
                pixel_errors=words[7], guard_errors=words[8], cuts=cuts, offers=offers,
                data_current=fetched, sync_offer=sync, sync_current=sync_fetched, raw_dp=irq,
                before_sync=sample(words[45:52]), terminal=sample(words[52:59]),
                pixels=list(words[229:233]), start_tmem=words[233], ack=words[234],
                data_end_to_current=subtract(fetched, offers[-1]["count"]),
                sync_end_to_current=subtract(sync_fetched, sync),
                sync_end_to_dp=subtract(irq, sync), sync_current_to_dp=subtract(irq, sync_fetched))


def compare(a, b):
    events = ("data_end_to_current", "sync_end_to_current", "sync_end_to_dp", "sync_current_to_dp")
    return dict(pre_offer_unread=[v["before"]["unread"] - u["before"]["unread"]
                                  for u, v in zip(a["offers"][1:], b["offers"][1:], strict=True)],
                post_final_unread=[b["cuts"][n]["unread"] - a["cuts"][n]["unread"] for n in CUTS],
                **{name: subtract(b[name], a[name]) for name in events})


def decode(raw):
    expected = HEADER.size + ROW.size * PASSES * len(PROFILES) * len(ARMS)
    if len(raw) != expected:
        raise ValueError(f"Expected {expected} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x4c505631, 1, 1) or h[10:15] != (STEP, SYNC_TARGET, 2, 4, PASSES):
        raise ValueError("Invalid paced LoadBlock/PipeSync header")
    rows = iter(ROW.iter_unpack(raw[HEADER.size:]))
    passes = []
    for _ in range(PASSES):
        profiles = {}
        for profile in PROFILES:
            data = {arm: trial(next(rows), h[7]) for arm in ARMS}
            data["contrasts"] = {
                "repeated_minus_single": compare(data["single"], data["repeated"]),
                "repeated_minus_single_with_pipe": compare(data["single_pipe"], data["repeated_pipe"]),
                "pipe_minus_nop_single": compare(data["single"], data["single_pipe"]),
                "pipe_minus_nop_repeated": compare(data["repeated"], data["repeated_pipe"]),
            }
            profiles[profile] = data
        passes.append(profiles)
    return dict(failed=h[3], tv=h[4], complete=h[5], start=h[6], data_end=h[7], sync_end=h[8],
                source=h[9], warmup=h[15], passes=passes)


def tag(i):
    return 0xa001 | (((i * 293 + 17) & 2047) << 1)


def functional(data):
    errors = []
    if (data["failed"], data["tv"], data["complete"], data["warmup"]) != (0, 1, 32, 1):
        errors.append(f"setup {data['failed']:#x}, {data['complete']}/32 completed")
    base, end, sync_end = (data[n] for n in ("start", "data_end", "sync_end"))
    ends = [base + 8 * (4 + 32 * i) for i in range(OFFERS)]
    if (base & 63 or end != ends[-1] or sync_end != end + 8 or data["source"] & 2047):
        errors.append("command or texture placement")
    for p, profiles in enumerate(data["passes"]):
        for i, profile in enumerate(PROFILES):
            cols = (32, 80)[i]
            for j, arm in enumerate(ARMS):
                r = profiles[profile][arm]
                label = f"pass {p + 1} {profile} {arm}"
                slot = i * 4 + j
                sequence = 1 + 8 * p + (7 - slot if p & 1 else slot)
                if (r["sequence"], r["profile"], r["arm"], r["load_count"], r["pipe_count"]) != (
                        sequence, i, j, 16 if j & 1 else 1, 16 if j & 2 else 0):
                    errors.append(f"{label}: arm or reciprocal order")
                if (r["failed"] or r["source_errors"] or r["pixel_errors"] or r["guard_errors"]
                        or r["pixels"] != [tag(k) for k in (0, cols - 1, cols, 2 * cols - 1)]):
                    errors.append(f"{label}: render or guards")
                previous_current = base
                for k, (o, offered) in enumerate(zip(r["offers"], ends, strict=True)):
                    target = STEP * (k + 1)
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
                for offset, s in r["cuts"].items():
                    target = OFFERS * STEP + offset
                    if (s["end"] != end or s["mi"] & MI_DP or s["status"] & 2 or s["current"] & 7
                            or not previous_current <= s["current"] <= end
                            or not target <= s["count"][0] <= s["count"][1] <= target + 128):
                        errors.append(f"{label}: cut +{offset}")
                    previous_current = s["current"]
                before, after = r["before_sync"], r["terminal"]
                if (before["current"] != end or before["end"] != end or before["mi"] & MI_DP
                        or after["current"] != sync_end or after["end"] != sync_end
                        or after["status"] & 0x742 or not after["mi"] & MI_DP or r["ack"] & MI_DP
                        or not r["offers"][-1]["count"][0] <= r["data_current"][0]
                        <= r["data_current"][1] <= before["count"][1]
                        <= r["sync_offer"][0] <= r["sync_offer"][1] <= SYNC_TARGET + 128
                        or r["sync_offer"][0] < SYNC_TARGET
                        or not all(r["sync_offer"][0] <= r[name][0] <= r[name][1] <= after["count"][1]
                                   for name in ("sync_current", "raw_dp"))):
                    errors.append(f"{label}: terminal CURRENT, FullSync or ACK")
    return errors


def extent(intervals):
    values = [value for ends in intervals for value in ends]
    return [min(values), max(values)]


def timing_summary(*runs):
    summary = {}
    for profile in PROFILES:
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
    return summary


def timing_issues(data, reference):
    errors = []
    for p, profiles in enumerate(data["passes"], 1):
        for profile, v in profiles.items():
            for name in GATES:
                observed = v["contrasts"][name]
                qualified = reference[profile]["contrasts"][name]
                checks = [(f"unread at +{cut}", [value, value], bounds)
                          for cut, value, bounds in zip(CUTS, observed["post_final_unread"],
                                                        qualified["post_final_unread"], strict=True)]
                checks.append(("final END to CURRENT", observed["data_end_to_current"],
                               qualified["data_end_to_current"]))
                for label, (lo, hi), (min_count, max_count) in checks:
                    if hi < min_count or lo > max_count:
                        errors.append(
                            f"pass {p} {profile} {name} {label}: "
                            f"[{lo}, {hi}] outside [{min_count}, {max_count}]")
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
    data["timing_issues"] = (
        timing_issues(data, json.loads(args.timing_reference.read_text()))
        if args.timing_reference and not data["functional_issues"] else [])
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    if args.summary:
        print(json.dumps(data["summary"], indent=2))
    for issue in data["functional_issues"] + data["timing_issues"]:
        print(issue)
    print(f"{data['complete']}/32 completed, {len(data['functional_issues'])} functional issues, "
          f"{len(data['timing_issues'])} timing issues")
    return bool(data["functional_issues"] or data["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
