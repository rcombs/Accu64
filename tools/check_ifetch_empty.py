#!/usr/bin/env python3
"""Decode the empty AI queue's beam-anchored branch demands."""
import argparse
import json
from pathlib import Path
import struct

MAGIC = 0x49464531
SIZE = 33720
LINES = (116, 120, 168)
PHASES = range(-168, 169, 12)
HISTORIES = ("no-playback", "after-silence")
LINE_COUNT = 2978
DEVICES = ("sp", "dp", "dp_start", "dp_end", "dp_current", "pi", "si", "mi",
           "ai_status", "ai_len", "vi_control", "h_start")
VI_MODE = (0x13016, 0x340000, 320, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15,
           0, 0x002501ff, 0x000e0204, 512, 1024)


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def check_state(words):
    s = dict(zip(DEVICES, words, strict=True))
    if (s["sp"] & 0xd != 1 or s["dp"] & 0x740 or s["pi"] & 3 or s["si"] & 3
            or s["mi"] & ~8 or s["ai_len"] or s["ai_status"] & 0xc0000000
            or s["vi_control"] != VI_MODE[0] or s["h_start"]):
        raise ValueError(f"Device guard failed: {s}")
    return s


def sample(words, line, phase):
    (start, end, tag, anchor, delay, anchor_lo, anchor_hi, beam_before, beam_after,
     post_lo, post_hi, length_or) = words
    count = delta(end, start)
    if ((anchor, delay, tag, length_or) != (line - 2, LINE_COUNT + phase, 0x6104, 0)
            or not 0 < count < 512 or not 0 < delta(anchor_hi, anchor_lo) < 256
            or not delay <= delta(start, anchor_hi) < delay + 128
            or not 0 <= delta(post_lo, end) <= delta(post_hi, end) < 512
            or any(beam & 0x3fe not in (line - 2, line) for beam in (beam_before, beam_after))):
        raise ValueError(f"Invalid branch witness at VI {line}, phase {phase:+d}: {words}")

    return dict(count=count, demand=[start, end], anchor=[anchor_lo, anchor_hi],
                start_from_anchor_read=delta(start, anchor_hi),
                start_from_projected_edge=[delta(start, anchor_hi + LINE_COUNT),
                                           delta(start, anchor_lo + LINE_COUNT)],
                beam=[beam_before, beam_after], beam_after_read=[post_lo, post_hi],
                beam_after_from_end=[delta(post_lo, end), delta(post_hi, end)],
                ai_length_or=length_or, tag=f"{tag:04x}")


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")

    (magic, version, ready, failed, tv, completed, target, caller, line_count,
     lines, phases, sweeps, entry_ai, prime_len, prime_begin, prime_end) = struct.unpack_from(">16I", raw)
    if (magic, version, ready, failed, tv, completed) != (MAGIC, 1, 1, 0, 1, 2):
        raise ValueError(f"Invalid or incomplete guest header (setup error {failed:#x}, completed {completed})")
    if (target not in (0x80380020, 0x80240020)
            or (line_count, lines, phases, sweeps) != (LINE_COUNT, len(LINES), len(PHASES), 2)
            or not 0 < prime_len <= 64 or prime_len & 7
            or not 0 < delta(prime_end, prime_begin) < 0x200000 or caller & 31):
        raise ValueError("Invalid layout or AI history")
    vi = struct.unpack_from(">14I", raw, 64)
    origin = 0x340000 if target == 0x80380020 else 0x200000
    if vi[:4] != (VI_MODE[0], origin, *VI_MODE[2:4]) or vi[5:] != VI_MODE[5:]:
        raise ValueError(f"Unexpected VI geometry: {vi}")

    traces = {}
    at = 120
    for history in HISTORIES:
        before = check_state(struct.unpack_from(">12I", raw, at))
        after = check_state(struct.unpack_from(">12I", raw, at + 48))
        if any(before[k] != after[k] for k in DEVICES[:7]):
            raise ValueError(f"SP/DPC/PI/SI state drift in {history}")
        at += 96
        records = []
        for sweep in range(2):
            chronological = []
            for line in LINES:
                pairs = []
                for phase in PHASES:
                    warm = sample(struct.unpack_from(">12I", raw, at), line, phase)
                    cold = sample(struct.unpack_from(">12I", raw, at + 48), line, phase)
                    at += 96
                    pairs.append(dict(phase=phase, warm=warm, cold=cold, cold_minus_warm=cold["count"] - warm["count"]))
                first, last = pairs[0]["cold"]["count"], pairs[-1]["cold"]["count"]
                for pair in pairs:
                    pair["cold_minus_early"] = pair["cold"]["count"] - first
                    pair["cold_minus_late"] = pair["cold"]["count"] - last
                records.append(dict(sweep=sweep, line=line, pairs=pairs))
            for i in (range(len(LINES)) if not sweep else reversed(range(len(LINES)))):
                pairs = records[sweep * len(LINES) + i]["pairs"]
                indices = range(len(PHASES)) if not sweep else reversed(range(len(PHASES)))
                for j in indices:
                    arms = ("warm", "cold") if (j + i + sweep) % 2 == 0 else ("cold", "warm")
                    chronological.extend(pairs[j][arm]["demand"][0] for arm in arms)
            if any(delta(b, a) <= 0 for a, b in zip(chronological, chronological[1:])):
                raise ValueError(f"Wrong visit order in {history}, sweep {sweep}")
        traces[history] = dict(before=before, after=after, records=records)

    for old, primed in zip(traces[HISTORIES[0]]["records"], traces[HISTORIES[1]]["records"], strict=True):
        for a, b in zip(old["pairs"], primed["pairs"], strict=True):
            b["cold_minus_no_playback"] = b["cold"]["count"] - a["cold"]["count"]

    return dict(target=f"{target:08x}", caller=f"{caller:08x}", vi=list(vi), entry_ai=entry_ai,
                silence=dict(bracket=[prime_begin, prime_end], first_length=prime_len), traces=traces)


def span(values):
    return [min(values), max(values)]


def summarize(data):
    summary = {}
    for history, trace in data["traces"].items():
        rows = []
        for record in trace["records"]:
            pairs = record["pairs"]
            near = [p for p in pairs if -60 <= p["phase"] <= -12]
            best = max(near, key=lambda p: p["cold"]["count"])
            rows.append(dict(sweep=record["sweep"], line=record["line"],
                             warm=span([p["warm"]["count"] for p in pairs]),
                             cold=span([p["cold"]["count"] for p in pairs]),
                             cold_minus_warm=span([p["cold_minus_warm"] for p in pairs]),
                             flank_cold=[pairs[0]["cold"]["count"], pairs[-1]["cold"]["count"]],
                             peak_near_edge=best))
        summary[history] = rows
    return summary


def check_tail(summary):
    for history, rows in summary.items():
        for row in rows:
            best = row["peak_near_edge"]
            if min(best["cold_minus_early"], best["cold_minus_late"]) < 40:
                raise ValueError(f"{history}, sweep {row['sweep']}, VI {row['line']}: "
                                 "missing cold slowdown against both phase flanks")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check-tail", action="store_true",
                        help="require the console-qualified near-edge slowdown")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        summary = summarize(result)
        if args.check_tail:
            check_tail(summary)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summary if args.summary else result, indent=2))


if __name__ == "__main__":
    main()
