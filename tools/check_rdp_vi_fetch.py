#!/usr/bin/env python3
"""Decode paired VI scanout measurements from the paced RDP fetch guest."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">38I")
TRIAL = struct.Struct(">150I")
MODES = ("blank", "visible")
LINES = (192, 416)
VISITS = 4
CUTS = ("immediate", "plus_65536", "plus_147456")
DELAYS = (0, 65536, 147456)
OFFER_COUNT = 26
FIRST, STEP = 384, 8192
MI_DP, FREEZE = 0x20, 2
VISIBLE_H = 0x006c02ec
NTSC_RGBA16 = 0x13016
PIXELS = [0xffc1ffc1, 0xffc1ffc1, 0x07ff07ff, 0x07ff07ff]
DEVICE_NAMES = ("sp_status", "ai_len", "ai_status", "pi_status", "si_status")
VI_NAMES = ("control", "origin", "width", "intr", "current", "burst", "v_sync",
            "h_sync", "leap", "h_start", "v_start", "v_burst", "x_scale", "y_scale")
SIZE = HEADER.size + (len(LINES) * VISITS + 1) * len(MODES) * TRIAL.size

FETCH_LAYOUTS = (
    (0x23000, 0x275f0, 0x2b000, 0x2b820, 0x3c020, 0x4c800),
    (0x1b3000, 0x1b75f0, 0x1bb000, 0x1bb820, 0x1cc020, 0x1dc800),
)


def sample(words):
    lo, hi, end, current, status, mi, beam = words
    return dict(count=[lo, hi], end=end, current=current, status=status, mi=mi,
                beam=beam, unread=end - current)


def subtract(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def trial(words):
    offers = [dict(count=[lo, hi], end=end) for lo, hi, end in zip(
        words[72::3], words[73::3], words[74::3], strict=True)]
    cuts = {name: sample(words[i:i + 7]) for name, i in zip(CUTS, (32, 39, 46), strict=True)}
    last = offers[-1]["count"]
    snapshots = dict(pre_final=sample(words[25:32]), **cuts, terminal=sample(words[53:60]))
    for s in snapshots.values():
        s["from_final_end"] = subtract(s["count"], last)
    fetched, irq = list(words[21:23]), list(words[23:25])
    return dict(failed=words[0], line=words[1], control=words[2], h_start=words[3],
                mode_write_beam=words[4], beam_edge_count=[words[6], words[5]],
                beam_edge_lines=list(words[7:9]),
                devices_before=dict(zip(DEVICE_NAMES, words[9:14], strict=True)),
                devices_after=dict(zip(DEVICE_NAMES, words[14:19], strict=True)),
                start=list(words[19:21]), offers=offers, snapshots=snapshots,
                current_at_end=fetched, raw_dp=irq,
                current_at_end_from_final_end=subtract(fetched, last),
                raw_dp_from_final_end=subtract(irq, last),
                raw_dp_from_current_at_end=subtract(irq, fetched), ack=words[60],
                pixels=list(words[61:65]), depth=list(words[65:69]),
                color_hash=words[69], depth_hash=words[70], guard_errors=words[71])


def compare(blank, visible):
    cuts = {}
    for name in CUTS:
        a, b = blank["snapshots"][name], visible["snapshots"][name]
        cuts[name] = dict(unread=b["unread"] - a["unread"],
                          current=b["current"] - a["current"],
                          sample_from_final_end=subtract(b["from_final_end"], a["from_final_end"]),
                          both_dp_clear=not (a["mi"] | b["mi"]) & MI_DP)
    return dict(cuts=cuts, **{event: subtract(visible[event], blank[event]) for event in (
        "current_at_end_from_final_end", "raw_dp_from_final_end", "raw_dp_from_current_at_end")},
        offer_count=[subtract(v["count"], b["count"]) for b, v in
                     zip(blank["offers"], visible["offers"], strict=True)])


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52564631, 1, 1) or h[14:23] != (24, STEP, FIRST, OFFER_COUNT, *DELAYS, *LINES):
        raise ValueError("Invalid paced VI fetch packet header")
    rows = iter(TRIAL.iter_unpack(raw[HEADER.size:]))
    warm = {mode: trial(next(rows)) for mode in MODES}
    phases = {}
    for line in LINES:
        visits = []
        for _ in range(VISITS):
            pair = {mode: trial(next(rows)) for mode in MODES}
            pair["visible_minus_blank"] = compare(pair["blank"], pair["visible"])
            visits.append(pair)
        phases[line] = visits
    return dict(failed=h[3], tv=h[4], attempted=h[5], complete=h[6], warm_complete=h[7],
                start=h[8], end=h[9], texture=h[10], color=h[11], depth=h[12], scanout=h[13],
                vi=dict(zip(VI_NAMES, h[23:37], strict=True)), command_hash=h[37],
                warmup=warm, phases=phases)


def quiet(state):
    return (state["sp_status"] & 0xd == 1 and not state["ai_len"]
            and not state["ai_status"] & 0xc0000000
            and not (state["pi_status"] | state["si_status"]) & 3)


def functional(data, expected=16, *, allow_missing_cursor=False, measured_control=NTSC_RGBA16,
               mode_windows=None):
    if mode_windows is None:
        mode_windows = {"blank": 0, "visible": VISIBLE_H}
    failures = []
    if (data["failed"], data["tv"], data["attempted"], data["complete"], data["warm_complete"]) != (
            0, 1, expected, expected, 2):
        failures.append(f"setup {data['failed']:#x}, {data['complete']}/{expected} completed")
    vi = data["vi"]
    if (vi["control"], vi["origin"], vi["width"], vi["h_start"], vi["v_start"],
            vi["v_sync"], vi["h_sync"], vi["leap"]) != (
            NTSC_RGBA16, data["scanout"], 320, 0, 0x002501ff, 525, 3093, 0x0c150c15):
        failures.append("NTSC scanout setup")
    start, end = data["start"], data["end"]
    ends = [start + 40] + [start + 40 + n * 744 for n in range(1, 25)] + [end]
    if ends[-2] + 8 != end:
        failures.append("command range size")
    frame = data["warmup"][next(iter(mode_windows))]
    groups = [(192, "warmup", data["warmup"])]
    groups += [(line, number, pair) for line, visits in data["phases"].items()
               for number, pair in enumerate(visits, 1)]
    for line, visit, pair in groups:
        for mode, horizontal in mode_windows.items():
            row = pair[mode]
            label = f"VI {line} visit {visit} {mode}"
            if row["failed"] or row["guard_errors"] or row["pixels"] != PIXELS or any(
                row[name] != frame[name] for name in ("color_hash", "depth_hash", "depth")
            ):
                failures.append(f"{label} result {row['failed']:#x} or surfaces")
            control = NTSC_RGBA16 if visit == "warmup" else measured_control
            if (row["control"] != control or row["h_start"] != horizontal
                    or row["mode_write_beam"] & 0x3fe != 522 or row["line"] != line
                    or [x & 0x3fe for x in row["beam_edge_lines"]] != [line - 2, line]
                    or not quiet(row["devices_before"]) or not quiet(row["devices_after"])):
                failures.append(f"{label} launch or quiet devices")
            if any(o["end"] != address or not target <= o["count"][0] <= o["count"][1] <= target + 192
                   for n, (o, address) in enumerate(zip(row["offers"], ends, strict=True))
                   for target in (FIRST + STEP * n,)):
                failures.append(f"{label} paced END schedule")
            snapshots = row["snapshots"]
            pre, terminal = snapshots["pre_final"], snapshots["terminal"]
            if (pre["end"] != ends[-2] or pre["mi"] & MI_DP
                    or not terminal["mi"] & MI_DP or row["ack"] & MI_DP
                    or terminal["status"] & (FREEZE | 0x740) or terminal["current"] != end
                    or not all(0 <= row[name][0] <= row[name][1] and row[name][1]
                               for name in ("current_at_end", "raw_dp")
                               if not (allow_missing_cursor and name == "current_at_end" and row[name] is None))):
                failures.append(f"{label} completion or ACK")
            last_current = start
            for name, s in snapshots.items():
                expected = ends[-2] if name == "pre_final" else end
                if (s["end"] != expected or not last_current <= s["current"] <= expected
                        or s["current"] & 7 or s["status"] & FREEZE or s["count"][0] > s["count"][1]):
                    failures.append(f"{label} {name} cursor or FREEZE")
                last_current = s["current"]
    return failures



def scanout(data):
    failures = []
    for line, visits in data["phases"].items():
        for number, pair in enumerate(visits, 1):
            label = f"VI {line} visit {number}"
            delta = pair["visible_minus_blank"]
            for name in CUTS[1:]:
                cut = delta["cuts"][name]
                if not cut["both_dp_clear"]:
                    failures.append(f"{label} {name}: raw DP asserted before a delayed cut")
                if cut["unread"] <= 0:
                    failures.append(f"{label} {name}: visible unread bytes did not increase")
            if delta["current_at_end_from_final_end"][0] <= 0:
                failures.append(f"{label}: terminal CURRENT did not move later")
            if delta["raw_dp_from_final_end"][0] <= 0:
                failures.append(f"{label}: raw DP did not move later")
    return failures


def span(values):
    return [min(values), max(values)]


def union(brackets):
    return [min(lo for lo, _ in brackets), max(hi for _, hi in brackets)]


def summarize(data, expected=16):
    phases = {}
    for line, visits in data["phases"].items():
        arms = {}
        for mode in MODES:
            rows = [pair[mode] for pair in visits]
            arms[mode] = dict(
                cuts={name: dict(unread=span([r["snapshots"][name]["unread"] for r in rows]),
                                 status=sorted({r["snapshots"][name]["status"] for r in rows}),
                                 dp_clear=sum(not r["snapshots"][name]["mi"] & MI_DP for r in rows),
                                 sample_from_final_end=union([r["snapshots"][name]["from_final_end"]
                                                              for r in rows]))
                      for name in CUTS},
                **{event: union([r[event] for r in rows]) for event in (
                    "current_at_end_from_final_end", "raw_dp_from_final_end", "raw_dp_from_current_at_end")})
        matched = [pair["visible_minus_blank"] for pair in visits]
        phases[line] = dict(**arms, visible_minus_blank=dict(
            cuts={name: dict(unread=span([d["cuts"][name]["unread"] for d in matched]),
                             current=span([d["cuts"][name]["current"] for d in matched]),
                             sample_from_final_end=union([d["cuts"][name]["sample_from_final_end"]
                                                          for d in matched]),
                             both_dp_clear=sum(d["cuts"][name]["both_dp_clear"] for d in matched))
                  for name in CUTS},
            **{event: union([d[event] for d in matched]) for event in (
                "current_at_end_from_final_end", "raw_dp_from_final_end", "raw_dp_from_current_at_end")},
            offer_count=union([bracket for d in matched for bracket in d["offer_count"]])))
    problems = functional(data, expected)
    return dict(failed=data["failed"], complete=data["complete"], functional_issues=problems,
                scanout_issues=scanout(data) if not problems else None, phases=phases)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify completion, output, guards and matching")
    parser.add_argument("--check-scanout", action="store_true",
                        help="verify the hardware-qualified signed fetch and IRQ contrasts")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_scanout:
            failures = functional(data)
            if args.check_scanout and not failures:
                failures = scanout(data)
            if failures:
                raise ValueError("\n".join(failures))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
