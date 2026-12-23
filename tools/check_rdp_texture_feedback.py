#!/usr/bin/env python3
"""Decode RTF1 framebuffer-to-TMEM feedback and independent COPY readback."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import interval, shared
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s29I")
ROW = Struct(">58I70H")
HEAD = """magic version count complete flags stride per_visit profile command end source pitch height dest
dest_pitch dest_height tag sampler offer_pc vi_control vi_origin vi_width vi_vsync h_start v_start
strip_x early_y late_y tile_width tile_rows""".split()
META = """visit arm strip gap observer age flags upload command_hash tmem_before beam_before beam edge_lo edge_hi
offer_lo offer_hi beam_after ri_after done""".split()
DP = "lo hi start end current status mi ack tmem".split()
ARMS = ("noop", "pipe", "load", "both", "drained", "preseeded", "no-upload", "old-source")
OBSERVERS = ("quiet", "source", "current", "tmem", "irq")
EARLY_NEW, LATE_NEW = 0xf801, 0x07c1


def pair(color):
    return color >> 16, color & 0xffff


def cut(words):
    return dict(zip(("lo", "value", "hi"), words, strict=True))


def tag(index):
    return 0x3f | (index << 6)


def old(index):
    return 0x801 | (index << 1)


def texel_classes(r, tile_width):
    first = 2 * tile_width
    new = (EARLY_NEW, LATE_NEW)[r["strip"]]
    return [
        "new" if v == new else "old" if v == old(i) else "tag" if v == tag(first + i) else "other"
        for i, v in enumerate(r["copied"][first:first + 2 * tile_width])
    ]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["raw_magic"], mailbox["status"]) != (2839, "RTF1", 0):
            raise ValueError("expected a #2839 RTF1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated RTF1 header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["tile_width"], p["tile_rows"], p["stride"]) != (b"RTF1", 1, 8, 6, ROW.size):
        raise ValueError("invalid RTF1 layout")
    if (p["profile"] not in (0, 1, 2) or not p["per_visit"]
            or p["count"] != (2 if p["profile"] else 1) * p["per_visit"] or p["complete"] > p["count"]
            or len(raw) != HEADER.size + ROW.size * p["complete"]
            or (mailbox and mailbox["parameter"] != p["profile"])):
        raise ValueError("invalid RTF1 packet dimensions")
    p["magic"] = "RTF1"
    p["mailbox"] = mailbox
    rows = p["rows"] = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(META, w[:19], strict=True))
        if r["visit"] != i // p["per_visit"] or r["arm"] >= len(ARMS) or r["strip"] > 1 or r["observer"] >= len(OBSERVERS):
            raise ValueError(f"invalid RTF1 visit {i}")
        r.update(sequence=i, treatment=ARMS[r["arm"]], observer=OBSERVERS[r["observer"]],
                 diagnostic=r["arm"] < 3, y=p[("early_y", "late_y")[r["strip"]]],
                 ri_before=cut(w[19:22]), previous=cut(w[22:25]), sample=cut(w[25:28]),
                 drained=dict(zip(DP, w[28:37], strict=True)), main=dict(zip(DP, w[37:46], strict=True)),
                 copy=dict(zip(DP, w[46:55], strict=True)), source_hash=w[55], dest_hash=w[56], guard_errors=w[57],
                 source=w[58:74], copied=w[74:122], outer_guards=w[122:])
        r["classes"] = texel_classes(r, p["tile_width"])
        r["mixed"] = len(set(r["classes"])) > 1
        if r["offer_hi"]:
            lo, hi = r["offer_lo"], r["offer_hi"]
            r["launch_age"] = interval(lo, hi, r["edge_lo"], r["edge_hi"])
            refresh = r["ri_before"]
            r["refresh_to_end"] = interval(lo, hi, refresh["lo"], refresh["hi"])
            if sample := r["sample"]["hi"]:
                start = r["sample"]["lo"]
                r["sample_age"] = interval(start, sample, lo, hi)
                if r["observer"] == "irq":
                    prev = r["previous"]["lo"] if r["previous"]["hi"] else r["offer_lo"]
                    r["irq_age"] = interval(prev, sample, lo, hi)
                elif r["observer"] == "tmem":
                    r["tmem_delta"] = (r["sample"]["value"] - r["tmem_before"]) & 0xffffff
                elif r["observer"] == "source":
                    r["live_source_texels"] = pair(r["sample"]["value"])
        rows.append(r)
    return p


def stratum(r):
    return (r["beam_before"] & ~1, r["beam"] & ~1, r["beam_after"] & ~1, r["ri_before"]["value"], r["ri_after"])


def matches(rows):
    return (len({stratum(r) for r in rows}) == 1
            and shared(*(r["launch_age"] for r in rows)) is not None
            and shared(*(r["refresh_to_end"] for r in rows)) is not None)


def source_bounds(rows):
    """Each interval uses matched last-old and first-new CPU LW visits."""
    result = []
    for lane in range(2):
        finished = (EARLY_NEW, LATE_NEW)[rows[0]["strip"]]
        before = [r for r in rows if r["live_source_texels"][lane] == old(lane)]
        after = [r for r in rows if r["live_source_texels"][lane] == finished]
        candidates = [(a, b) for a in before for b in after if matches((a, b))]
        if not candidates:
            result.append(dict(interval=None, last_old=max((r["sample_age"][0] for r in before), default=None),
                               first_new=min((r["sample_age"][1] for r in after), default=None)))
            continue
        a, b = min(candidates, key=lambda bounds: bounds[1]["sample_age"][1] - bounds[0]["sample_age"][0])
        lo, hi = a["sample_age"][0], b["sample_age"][1]
        result.append(dict(interval=[lo, hi], inverted=lo > hi, witnesses=[a["sequence"], b["sequence"]]))
    return result


def summarize(packet):
    groups = defaultdict(list)
    for r in packet["rows"]:
        if "launch_age" in r and not r["flags"]:
            groups[r["visit"], r["strip"], r["treatment"], stratum(r)].append(r)
    for (visit, strip, treatment, phase), rows in sorted(groups.items()):
        sweeps = {r["gap"]: dict(classes=r["classes"], mixed=r["mixed"], sequence=r["sequence"])
                  for r in rows if r["observer"] == "quiet"}
        first_new = [min((g for g, s in sweeps.items() if s["classes"][lane] == "new"), default=None)
                     for lane in range(16)]
        live = [r for r in rows if r["observer"] == "source" and "live_source_texels" in r]
        yield dict(visit=visit, strip=strip, treatment=treatment, phase=phase, sweep=sweeps,
                   first_new=first_new, source_bounds=source_bounds(live) if live else None,
                   observations=[{k: r[k] for k in ("observer", "age", "sample_age", "irq_age", "sample",
                                                     "tmem_delta", "sequence") if k in r}
                                 for r in rows if r["observer"] in ("irq", "current", "tmem")])


def check(p):
    if p["flags"] or p["complete"] != p["count"]:
        failed = [(r["sequence"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise ValueError(f"RTF1 {p['complete']}/{p['count']}, flags {p['flags']:#x}, failed rows {failed}")
    if p["profile"]:
        def plan(r):
            return r["arm"], r["strip"], r["gap"], r["observer"], r["age"]

        first = p["rows"][:p["per_visit"]]
        second = p["rows"][p["per_visit"]:]
        if [plan(r) for r in first] != [plan(r) for r in reversed(second)]:
            raise ValueError("RTF1 second order does not reverse the first")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    reports = {}
    for path in args.packets:
        packet = decode(path.read_bytes())
        if args.check:
            check(packet)
        packet["windows"] = list(summarize(packet))
        reports[str(path)] = packet
    print(json.dumps(reports, indent=2))


if __name__ == "__main__":
    main()
