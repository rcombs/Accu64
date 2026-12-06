#!/usr/bin/env python3
"""Decode the closed-aperture weighted D-cache traversal."""

import argparse
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">42I")
ROW = struct.Struct(">36I")
VISITS = 4
KEYS = ("stride", "placement", "order", "audio")
OPTIONS = ((16, 32), ("warm", "conflicting"), ("alternating", "grouped"), ("empty", "active"))
ARMS = tuple((s, p, o, a) for s in OPTIONS[0] for p in OPTIONS[1] for o in OPTIONS[2] for a in OPTIONS[3])
SIZE = HEADER.size + VISITS * len(ARMS) * ROW.size
MASK = 0xffffffff
BUSY, FULL = 0x40000000, 0x80000000
CONTROL = 0x13016
VIDEO = (CONTROL, 0x340000, 320, 2, 0, 0x03e52239, 525, 3093,
         0x0c150c15, 0, 0x002501ff, 0x000e0204, 512, 1024)
DEVICES = ("sp", "dp", "pi", "si", "vi_control", "vi_h_start", "mi")


def delta(a, b):
    return ((a - b + (1 << 31)) & MASK) - (1 << 31)


def edge(words):
    return dict(count=list(words[:2]), previous=words[2], current=words[3])


def reading(words):
    return dict(lo=words[0], value=words[1], hi=words[2])


def walk(words):
    count, checksum, endpoint, start = words
    return dict(count=count, checksum=checksum, endpoint=endpoint, start=start, end=(start + count) & MASK)


def decode_trial(words, key, visit):
    launch, anchor = edge(words[3:7]), edge(words[7:11])
    before_beam, before_len, after_len, after_beam = (reading(words[i:i + 3]) for i in range(11, 23, 3))
    warm, measured = walk(words[27:31]), walk(words[31:35])
    start, end = measured["start"], measured["end"]
    return dict(zip(KEYS, key, strict=True), visit=visit, failed=words[0], data_errors=words[35],
                launch=launch, anchor=anchor, submit=list(words[1:3]),
                beam=dict(before=before_beam, after=after_beam),
                len=dict(before=before_len, after=after_len),
                len_decrement=before_len["value"] - after_len["value"],
                status=list(words[23:25]), mi=list(words[25:27]), warm=warm, measured=measured,
                start_from_anchor=[delta(start, t) for t in reversed(anchor["count"])],
                len_aperture=[delta(before_len["lo"], start), delta(after_len["hi"], end)])


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    header = HEADER.unpack_from(raw)
    (magic, version, ready, failed, tv, completed, base, pcm, entry_ai, pcm_errors, drained,
     rate, code, steps) = header[:14]
    if (magic, version, ready) != (0x43574131, 1, 1):
        raise ValueError("Invalid closed-aperture walk packet")
    offset = HEADER.size
    rows = []
    for visit in range(VISITS):
        for key in ARMS:
            rows.append(decode_trial(ROW.unpack_from(raw, offset), key, visit))
            offset += ROW.size
    return dict(failed=failed, completed=completed, tv=tv, base=base, pcm=pcm, entry_ai=entry_ai,
                pcm_errors=pcm_errors, drained=drained, rate=rate, code=code, steps=steps,
                video=list(header[14:28]), devices_before=dict(zip(DEVICES, header[28:35], strict=True)),
                devices_after=dict(zip(DEVICES, header[35:42], strict=True)), rows=rows)


def expected_checksum(grouped):
    order = list(range(0, 128, 2)) + list(range(1, 128, 2)) if grouped else list(range(128))
    result = 0
    for n in order * 32:
        payload = (0x286af139 + 0x004d95b3 * n) << ((n * 5 + 1) & 7)
        payload ^= 0x47b1c2a8 ^ (0x00072359 * n)
        result = (((result << 3) | (result >> 29)) + payload) & MASK
    return result


CHECKSUMS = {order: expected_checksum(order == "grouped") for order in OPTIONS[2]}


def quiet(state):
    return (state["sp"] & 0xd == 1 and not state["dp"] & 0x740
            and not (state["pi"] | state["si"]) & 3
            and state["vi_control"] == CONTROL and state["vi_h_start"] == 0)


def check_row(r, base):
    prefix = f"Visit {r['visit'] + 1}, " + ", ".join(str(r[key]) for key in KEYS)
    if r["failed"] or r["data_errors"] or any(
            m["endpoint"] != base or m["checksum"] != CHECKSUMS[r["order"]] or
            not 0 < m["count"] < 500000 for m in (r["warm"], r["measured"])):
        raise ValueError(f"{prefix}: checksum, endpoint or backing data differs")

    expected = 116 if r["visit"] < 2 else 168
    for e, line in ((r["anchor"], expected), (r["launch"], expected - 12)):
        if (e["previous"] & 0x3fe != line - 2 or e["current"] & 0x3fe != line
                or not 0 < delta(e["count"][1], e["count"][0]) < 256):
            raise ValueError(f"{prefix}: incorrect beam anchor")
    if r["beam"]["before"]["value"] & 0x3fe != expected:
        raise ValueError(f"{prefix}: left the target VI line before the walk")
    before, after = r["len"]["before"], r["len"]["after"]
    beam_before, beam_after = r["beam"]["before"], r["beam"]["after"]
    sequence = [r["launch"]["count"][1], *r["submit"], *r["anchor"]["count"],
                beam_before["lo"], beam_before["hi"], before["lo"], before["hi"],
                r["measured"]["start"], r["measured"]["end"], after["lo"], after["hi"],
                beam_after["lo"], beam_after["hi"]]
    if any(delta(b, a) < 0 for a, b in zip(sequence, sequence[1:])):
        raise ValueError(f"{prefix}: incorrect Count aperture")

    active = r["audio"] == "active"
    expected_status = BUSY if active else 0
    a, b = before["value"], after["value"]
    valid_len = 0 < b <= a <= 4096 and not (a | b) & 7 if active else a == b == 0
    if not valid_len or any(s & (BUSY | FULL) != expected_status for s in r["status"]):
        raise ValueError(f"{prefix}: incorrect AI descriptor state")


def check(data):
    if (data["failed"] or data["completed"] != len(data["rows"]) or data["tv"] != 1
            or data["pcm_errors"] or data["drained"] != VISITS * len(ARMS) // 2
            or data["entry_ai"] & FULL or data["steps"] != 4096 or data["rate"] != 0x05f0
            or data["base"] & 8191 or data["pcm"] & 8191 != 64):
        raise ValueError(f"Setup or guard flags {data['failed']:#x}, completed {data['completed']}")
    vi = data["video"]
    if tuple(vi[:4] + [0] + vi[5:]) != VIDEO or any(
            not quiet(data[key]) for key in ("devices_before", "devices_after")):
        raise ValueError("VI geometry or quiet-device guard differs")
    for r in data["rows"]:
        check_row(r, data["base"])


def span(values):
    values = list(values)
    return [min(values), max(values)] if values else None


def paired(rows):
    contrasts = {}
    for dimension, choices in enumerate(OPTIONS):
        name = KEYS[dimension]
        records = []
        for key in ARMS:
            if key[dimension] != choices[0]:
                continue
            other = key[:dimension] + (choices[1],) + key[dimension + 1:]
            counts = []
            for visit in range(VISITS):
                left, right = rows.get((visit, key)), rows.get((visit, other))
                if left and right:
                    counts.append({"visit": visit, "delta": right["measured"]["count"] - left["measured"]["count"]})
            context = {k: v for k, v in zip(KEYS, key, strict=True) if k != name}
            records.append(dict(**context, range=span(p["delta"] for p in counts), pairs=counts))
        contrasts[f"{choices[1]}_minus_{choices[0]}"] = records
    return contrasts


def summarize(data):
    rows = {(r["visit"], tuple(r[k] for k in KEYS)): r for r in data["rows"] if r["measured"]["count"]}
    arms = []
    for key in ARMS:
        trials = [rows[v, key] for v in range(VISITS) if (v, key) in rows]
        if not trials:
            continue
        arms.append(dict(zip(KEYS, key, strict=True), count=span(r["measured"]["count"] for r in trials),
                         warmup_count=span(r["warm"]["count"] for r in trials),
                         len_decrement=span(r["len_decrement"] for r in trials),
                         samples=len(trials), len_progress_samples=sum(r["len_decrement"] > 0 for r in trials),
                         start_from_anchor=span(t for r in trials for t in r["start_from_anchor"]),
                         start_lines=sorted({r["beam"]["before"]["value"] for r in trials}),
                         end_lines=sorted({r["beam"]["after"]["value"] for r in trials})))
    return dict(failed=data["failed"], completed=data["completed"], arms=arms, contrasts=paired(rows))


def check_timing(data, check_locality, check_audio):
    contrasts = summarize(data)["contrasts"]
    failures = []
    if check_locality:
        for r in contrasts["grouped_minus_alternating"]:
            bound = (-16, 16) if r["placement"] == "warm" else (-13000, -11000)
            if not within(r["range"], bound):
                failures.append(f"{r['stride']} {r['placement']} {r['audio']} grouped-minus-alternating {r['range']}")
    if check_audio:
        for r in contrasts["active_minus_empty"]:
            if r["placement"] == "warm":
                bound = (-16, 16)
            else:
                bound = (64, 240) if r["order"] == "alternating" else (240, 520)
            if not within(r["range"], bound):
                failures.append(f"{r['stride']} {r['placement']} {r['order']} active-minus-empty {r['range']}")
        if any(r["audio"] == "active" and r["len_decrement"] <= 0 for r in data["rows"]):
            failures.append("Active AI_LEN did not advance across a measured bracket")
    if failures:
        raise ValueError("\n".join(failures))


def within(observed, expected):
    return observed is not None and expected[0] <= observed[0] <= observed[1] <= expected[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify phase, AI and data independently of timing")
    parser.add_argument("--check-locality", action="store_true", help="score the hardware grouping contrast")
    parser.add_argument("--check-audio-timing", action="store_true", help="score the separate active-minus-empty contrast")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_locality or args.check_audio_timing:
            check(data)
        if args.check_locality or args.check_audio_timing:
            check_timing(data, args.check_locality, args.check_audio_timing)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
