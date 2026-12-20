#!/usr/bin/env python3
"""Decode phased Hit Writeback Invalidate D and uncached-store timing."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct

from check_dcache_index_vi import DEVICES, elapsed, quiet
from check_rdp_vi_fetch import VI_NAMES

MAGIC, VERSION = 0x44485631, 2
VISITS = 2
MODES = ("blank", "visible")
LINES = (4, 114)
SHIFTS = (0, 16)
BODIES = ("short", "full")
PHASES = tuple(range(6))
MASKS = ("clean", "left", "right", "both")
SHAPE = tuple(product(range(VISITS), MODES, LINES, SHIFTS, BODIES, PHASES, MASKS))
HEADER, TRIAL = struct.Struct(">54I"), struct.Struct(">36I")
SIZE = HEADER.size + len(SHAPE) * TRIAL.size
BEAM_DELAY, H_VISIBLE = 2048, 0x006c02ec

LEFT = (0x2145a973, 0xb83467c0, 0x031ad099, 0x9107d449, 0x7434602a, 0x1473f92c)
RIGHT = (0xa45d19bc, 0x753cb129, 0x2967ac17, 0xc76a705c, 0x79a4b3dc, 0x937326be)

# Each tuple is the observed Count at opening halves 0 and 1.
# Both cold calibration boots gave these exact values in all phase bins.
CONSOLE_COUNTS = {
    "short": {"clean": (10, 9), "left": (12, 11), "right": (12, 11), "both": (14, 13)},
    "full": {"clean": (11, 11), "left": (13, 13), "right": (13, 13), "both": (15, 15)},
}

SHORT_COUNTS = {
    "cache-sync": CONSOLE_COUNTS["short"],
    "empty": dict.fromkeys(MASKS, (4, 3)),
    "cache-pair": CONSOLE_COUNTS["short"],
}


def phase(stamp, half, origin):
    if half not in (0, 1):
        return None
    return (2 * (stamp + (stamp < origin)) + half) % 6


def decode(raw):
    if len(raw) not in (SIZE, SIZE + 4):
        raise ValueError(f"Expected {SIZE} or {SIZE + 4} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    version = VERSION if len(raw) == SIZE + 4 else 1
    if h[:3] != (MAGIC, version, 1):
        raise ValueError("Missing completed Hit Writeback Invalidate D report")
    origin = struct.unpack_from(">I", raw, SIZE)[0] if version == VERSION else 0
    rows = []
    for key, w in zip(SHAPE, TRIAL.iter_unpack(raw[HEADER.size:SIZE]), strict=True):
        if not w[1]:
            continue
        visit, mode, line, shift, body, requested, mask = key
        opened, forwarded, half, closed = w[13:17]
        opening = phase(opened, half, origin)
        rows.append(dict(
            visit=visit, mode=mode, line=line, shift=shift, body=body, requested=requested, mask=mask,
            failed=w[0], sequence=w[1], anchor=[w[2], w[3]], anchor_beam=w[4], guard_errors=w[5],
            control=w[6], h_start=w[7], target=w[8], deadline=w[9], selector_count=w[10],
            selector_tag=w[11], attempts=w[12], open=opened, forwarded=forwarded,
            half=half, close=closed, count=elapsed(closed, opened),
            opening_phase=opening, selector_phase=phase(w[10], w[11] >> 8, origin),
            opening_cycle_mod3=opening % 3 if opening is not None else None,
            cached=list(w[17:21]), backing=list(w[21:25]), published=list(w[25:29]), refill=list(w[29:33]),
            post_beam=w[33], post_beam_count=list(w[34:36]),
        ))
    return dict(version=version, origin=origin, failed=h[3], tv=h[4], complete=h[5], arena=h[6], code=h[7], left=h[8], right=h[9],
                screen=h[10], short_bytes=h[11], full_bytes=h[12], beam_delay=h[13],
                vi=dict(zip(VI_NAMES, h[14:28], strict=True)),
                before=dict(zip(DEVICES, h[28:41], strict=True)), after=dict(zip(DEVICES, h[41:54], strict=True)),
                rows=rows)


def expect_words(mask, body):
    dirty = MASKS.index(mask)
    readings = dict(cached=[], backing=[], published=[], refill=[])
    for side, values in enumerate((LEFT, RIGHT)):
        old, changed, tail, external, store, refill = values
        is_dirty = dirty & (1 << side)
        readings["cached"] += [changed if is_dirty else old, tail]
        readings["backing"] += [old, external]
        readings["published"] += [store if body == "full" else changed if is_dirty else old,
                                  tail if is_dirty else external]
        readings["refill"] += [refill, refill]
    return readings


def check(data):
    if (data["failed"], data["tv"], data["complete"], len(data["rows"])) != (0, 1, len(SHAPE), len(SHAPE)):
        raise ValueError(f"Guest flags {data['failed']:#x}, {data['complete']}/{len(SHAPE)} completed")
    if (data["arena"] & 8191 or data["left"] != data["arena"] + 0x4caf0 or
            data["right"] != data["arena"] + 0xbf0 or data["code"] >> 29 != 4 or data["code"] & 63 or
            (data["short_bytes"], data["full_bytes"], data["beam_delay"]) != (44, 56, BEAM_DELAY)):
        raise ValueError("Cache geometry or timed body changed")
    vi = data["vi"]
    keys = ("control", "origin", "width", "v_sync", "h_sync", "leap", "h_start", "v_start", "x_scale", "y_scale")
    if tuple(vi[k] for k in keys) != (0x13016, data["screen"], 320, 525, 3093, 0xc150c15, 0, 0x2501ff, 512, 1024):
        raise ValueError("VI geometry")
    before, after = data["before"], data["after"]
    if not quiet(before) or not quiet(after) or any(before[k] != after[k] for k in ("start", "end", "current")):
        raise ValueError("Non-VI device activity")
    per_visit = len(SHAPE) // VISITS
    for i, r in enumerate(data["rows"]):
        visit, phase = r["visit"], r["requested"]
        seq = (visit + 1) * per_visit - i % per_visit if visit else i + 1
        tag = f"row {i}, sequence {r['sequence']}"
        if (r["failed"] or r["guard_errors"] or r["sequence"] != seq or
                r["target"] != ((phase // 2) | ((phase & 1) << 8)) or
                any(r[k] != expected for k, expected in expect_words(r["mask"], r["body"]).items())):
            raise ValueError(f"{tag}: cached/backing data, publication or refill")
        if data["version"] == VERSION and (r["attempts"] != 1 or r["selector_phase"] != phase or
                r["opening_phase"] != (phase + 2) % 6 or elapsed(r["open"], r["selector_count"]) != 4):
            raise ValueError(f"{tag}: missed one-shot selector or eight-clock opening")
        lo, hi = r["anchor"]
        post_lo, post_hi = r["post_beam_count"]
        line = r["line"]
        if (r["control"] != 0x13016 or r["h_start"] != (H_VISIBLE if r["mode"] == "visible" else 0)
                or r["anchor_beam"] & 0x3fe != line or elapsed(hi, lo) > 256
                or elapsed(r["deadline"], hi) != BEAM_DELAY
                or elapsed(r["selector_count"], r["deadline"]) > 10000 or not 1 <= r["attempts"] <= 96
                or r["selector_tag"] & 255 != r["selector_count"] % 3 or r["selector_tag"] >> 8 not in (0, 1)
                or elapsed(r["open"], r["selector_count"]) > 128
                or elapsed(r["open"], r["forwarded"]) != r["half"] or r["opening_phase"] is None
                or not 0 < r["count"] < 1024 or elapsed(post_lo, r["close"]) > 128
                or elapsed(post_hi, post_lo) > 512 or not line <= r["post_beam"] & 0x3fe <= line + 16):
            raise ValueError(f"{tag}: invalid beam, phase or Count observation")


def paired_groups(rows):
    cells = {(r["visit"], r["mode"], r["line"], r["shift"], r["body"], r["requested"], r["mask"]): r
             for r in rows}
    for (visit, mode, line, shift, body, phase, mask), r in cells.items():
        # Only compare trials that actually opened in the same measured phase.
        if mask != "clean":
            clean = cells.get((visit, mode, line, shift, body, phase, "clean"))
            if clean and clean["opening_phase"] == r["opening_phase"]:
                yield "dirty_minus_clean", r, clean
        if body == "full":
            short = cells.get((visit, mode, line, shift, "short", phase, mask))
            if short and short["opening_phase"] == r["opening_phase"]:
                yield "full_minus_short", r, short
        if mode == "visible":
            blank = cells.get((visit, "blank", line, shift, body, phase, mask))
            if blank and blank["opening_phase"] == r["opening_phase"]:
                yield "visible_minus_blank", r, blank
        if shift:
            unshifted = cells.get((visit, mode, line, 0, body, phase, mask))
            if unshifted and unshifted["opening_phase"] == r["opening_phase"]:
                yield "shifted_minus_unshifted", r, unshifted


def span(values):
    return [min(values), max(values)]


def pooled(samples):
    phases = defaultdict(list)
    for phase, value in samples:
        phases[phase].append(value)
    return dict(samples=len(samples), range=span([value for _, value in samples]),
                by_opening_phase={key: span(values) for key, values in phases.items()})


def phase_map(data):
    phases = defaultdict(set)
    for r in data["rows"]:
        if r["requested"] == r["selector_phase"] and r["opening_phase"] is not None:
            phases[r["requested"]].add(r["opening_phase"])
    return {k: sorted(v) for k, v in sorted(phases.items())}


def phase_issues(data, _phases):
    problems = []
    misses = sum(r["requested"] != r["selector_phase"] for r in data["rows"])
    if misses:
        problems.append(f"{misses} selector phases missed their targets")
    coverage = defaultdict(set)
    for row in data["rows"]:
        if row["opening_phase"] is not None and row["requested"] == row["selector_phase"]:
            coverage[row["mode"], row["body"], row["mask"]].add(row["opening_phase"])
    for key, phases in coverage.items():
        if phases != set(PHASES):
            problems.append(f"{key}: measured opening phases {sorted(phases)}")
    return problems


def deviation(r, short_body="cache-sync"):
    counts = SHORT_COUNTS[short_body] if r["body"] == "short" else CONSOLE_COUNTS["full"]
    return r["count"] - counts[r["mask"]][r["half"]]


def timing_issues(data, short_body="cache-sync"):
    return [f"Sequence {r['sequence']}, {r['body']} {r['mask']}, phase {r['opening_phase']}: "
            f"Count {r['count']}, signed deviation {deviation(r, short_body):+d}"
            for r in data["rows"] if r["opening_phase"] is not None and deviation(r, short_body)]


def summarize(data, short_body="cache-sync"):
    absolute, contrast, deviations = defaultdict(list), defaultdict(list), defaultdict(list)
    measured = [r for r in data["rows"] if r["attempts"] and r["opening_phase"] is not None]
    for r in measured:
        key = f"{r['mode']}/{r['line']}/{r['shift']}/{r['body']}/{r['mask']}"
        absolute[key].append((r["opening_phase"], r["count"]))
        deviations[key].append((r["opening_phase"], deviation(r, short_body)))
    for kind, r, baseline in paired_groups(measured):
        key = f"{kind}/{r['mode']}/{r['line']}/{r['shift']}/{r['body']}/{r['mask']}"
        contrast[key].append((r["opening_phase"], r["count"] - baseline["count"]))
    phases = phase_map(data)
    return dict(failed=data["failed"], complete=data["complete"],
                selector_misses=sum(r["requested"] != r["selector_phase"] for r in data["rows"]),
                matched_request_to_opening=phases, phase_issues=phase_issues(data, phases),
                console_counts=dict(short=SHORT_COUNTS[short_body], full=CONSOLE_COUNTS["full"]),
                timing_misses=len(timing_issues(data, short_body)) if not data["failed"] else None,
                absolute={k: pooled(v) for k, v in sorted(absolute.items())},
                signed={k: pooled(v) for k, v in sorted(contrast.items())},
                deviation_from_console={k: pooled(v) for k, v in sorted(deviations.items())})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--short-body", choices=SHORT_COUNTS, default="cache-sync",
                        help="short template used by the captured ROM")
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify the data, geometry and raw witnesses")
    parser.add_argument("--check-timing", action="store_true", help="also verify six phases and the console counts")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_timing:
            check(data)
        if args.check_timing and (problems := phase_issues(data, phase_map(data)) or timing_issues(data, args.short_body)):
            raise ValueError("\n".join(problems))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    result = summarize(data, args.short_body) if args.summary else data
    if args.short_body != "cache-sync":
        result["short_body"] = args.short_body
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
