#!/usr/bin/env python3
"""Decode the #1362 RAP1 predecessor-age sweep and its signed row contrasts."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">24I")
TRIAL = Struct(">57I")
GAPS = (24, 64, 90, 105, 160, 192)
CASES = (("uncached", "same"), ("uncached", "other"), ("clean", "same"), ("clean", "other"),
         ("dirty", "same"), ("dirty", "other"), ("dirty", "old"))
AXES = tuple(product(range(2), (False, True), GAPS, CASES))
NAMES = ("predecessor", "demand", "trigger", "spacing", "pre_tag", "demand_tag",
         "pre_open", "pre_close", "demand_open", "demand_close", "pre_value", "demand_value",
         "pre_tag_after", "demand_tag_after", "pre_adjacent", "demand_adjacent", "pre_closing",
         "demand_closing", "edge_lo", "edge_hi", "previous", "current")
SOUND = ("lo", "hi", "status", "len", "confirmed", "beam", "mi")
GATE = ("pause", "resume", "vi_stop_lo", "vi_stop_hi", "vi_control", "ri_before", "ri_during", "ri_leave", "ri_after",
        "backing_before", "backing_after")
RI_ENABLE, RI_BANK = 0x20000, 0x10000
GUARD, OLD_WORD = 0x2784b6d1, 0x76438be0
OFFSETS = {"old": 0x300, "same": 0x2300, "other": 0x4300}
VI_MASK = 0x3fe
METRICS = ("pre_count", "demand_count", "pre_clocks", "demand_clocks")


def elapsed(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def quiet(devices, sample):
    sp, dp, pi, si = devices
    return (sp & 0xd == 1 and not dp & 0x742 and not (pi | si) & 3 and not sample["len"]
            and not (sample["status"] | sample["confirmed"]) & 0xc0000000 and not sample["mi"] & 0x37)


def tag(address):
    return ((address & 0x1ffff000) >> 4) | 0x80


def pair(left, right):
    common = {}
    for k in ("pre_open_age", "demand_open_age"):
        a, b = left[k], right[k]
        cut = [max(a[0], b[0]), min(a[1], b[1])]
        common[k] = cut if cut[0] <= cut[1] else None
    return dict(actual_ages=[left["age"], right["age"]], exact_age_clocks=[left["age_clocks"], right["age_clocks"]],
                common=common, matched=all(v is not None for v in common.values()) and abs(left["age"] - right["age"]) <= 2,
                **{f"{k}_delta": left[k] - right[k] for k in METRICS})


def verify(r, arena):
    uncached = r["type"] == "uncached"
    dirty = r["type"] == "dirty"
    primary = arena + 0x2180
    demand = arena + OFFSETS[r["placement"]]
    if (r["predecessor"], r["demand"]) != ((0xa0000000 if uncached else 0x80000000) | primary,
                                         0x80000000 | demand):
        return "Physical address or cached alias"
    if r["spacing"] != r["request"] or not -2 <= r["age"] - r["request"] <= 4:
        return "Requested and actual age"
    if (not 0 <= elapsed(r["pre_open"], r["trigger"]) < 16 or not 0 < r["pre_count"] < 256
            or not 0 < r["demand_count"] < 256 or elapsed(r["trigger"], r["edge_hi"]) != 768
            or not 0 < elapsed(r["edge_hi"], r["edge_lo"]) < 160
            or any(r[k] not in (0, 1) for k in ("pre_open_difference", "pre_stop_difference",
                                                "demand_open_difference", "demand_stop_difference"))):
        return "Count aperture or adjacent stamp"
    if ((r["previous"] & VI_MASK, r["current"] & VI_MASK) != (102, 104)
            or r["vi_control"] or not 0 <= elapsed(r["pre_open"], r["vi_stop_hi"]) < 784
            or not 0 <= elapsed(r["vi_stop_hi"], r["vi_stop_lo"]) < 160
            or elapsed(r["pre_open"], r["pause"]) < 0 or elapsed(r["resume"], r["demand_close"]) < 0):
        return "Beam or refresh aperture"
    if (not r["ri_before"] & r["ri_after"] & RI_ENABLE or
            bool(r["ri_during"] & RI_ENABLE) != r["refresh_enabled"] or
            (r["ri_before"] ^ r["ri_during"]) & ~(RI_ENABLE | RI_BANK) or
            (r["ri_during"] ^ r["ri_leave"]) & ~RI_BANK or (r["ri_before"] ^ r["ri_after"]) & ~RI_BANK or
            not 0 < elapsed(r["resume"], r["pause"]) < 5859):
        return "Refresh guard"
    if not quiet(r["devices_before"], r["before"]) or not quiet(r["devices_after"], r["after"]):
        return "Quiet-device guard"
    if ((r["pre_tag"] & 0xffffff80 != tag(arena + 0x180) if dirty else r["pre_tag"] & 0x80) or
            (r["pre_tag_after"] & 0x80 if uncached else r["pre_tag_after"] & 0xffffff80 != tag(primary)) or
            r["demand_tag"] & 0x80 or r["demand_tag_after"] & 0xffffff80 != tag(demand)):
        return "Cache tag state"
    if (r["pre_value"], r["demand_value"], r["backing_before"], r["backing_after"]) != (
            GUARD ^ primary ^ 0x5e37, GUARD ^ demand ^ 0x5e37,
            GUARD ^ (arena + 0x180) ^ 0x02020202,
            OLD_WORD if dirty else GUARD ^ (arena + 0x180) ^ 0x02020202):
        return "Consumed data or victim backing"
    return None


def decode(raw):
    if len(raw) != HEADER.size + len(AXES) * TRIAL.size:
        raise ValueError("RAP1 packet length")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52415031, 1, 1):
        raise ValueError("RAP1 magic, version or ready flag")
    failed, completed, arena, code, stack = h[3:8]
    vi, ri_initial, ri_final = h[8:22], h[22], h[23]
    errors = []
    # Older captures used the original beam-code cache slot.
    if (arena, stack) != (0x1d0000, 0x801dac00) or code not in (0x801da000, 0x801de200):
        errors.append("Scratch placement")
    if (vi[0], vi[1], vi[2], vi[3], *vi[5:]) != (
            0, 0x1a6800, 320, 1023, 0x03e52239, 525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024):
        errors.append("Stopped VI geometry and windows")
    if not ri_initial & ri_final & RI_ENABLE or (ri_initial ^ ri_final) & ~RI_BANK:
        errors.append("Initial and final RI")
    rows = []
    for (visit, enabled, request, (kind, placement)), words in zip(
            AXES, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True):
        sequence, flags = words[-2:]
        r = dict(visit=visit, refresh_enabled=enabled, request=request, type=kind, placement=placement,
                 **dict(zip(NAMES, words[:22], strict=True)), **dict(zip(GATE, words[36:47], strict=True)),
                 before=dict(zip(SOUND, words[22:29], strict=True)), after=dict(zip(SOUND, words[29:36], strict=True)),
                 devices_before=words[47:51], devices_after=words[51:55], sequence=sequence, flags=flags)
        rows.append(r)
        if not sequence:
            continue
        r["age"] = elapsed(r["demand_open"], r["pre_close"])
        for k in ("pre", "demand"):
            r[k + "_open_age"] = [elapsed(r[k + "_open"], r[i]) for i in ("edge_hi", "edge_lo")]
            r[k + "_open_difference"] = elapsed(r[k + "_open"], r[k + "_adjacent"])
            r[k + "_stop_difference"] = elapsed(r[k + "_closing"], r[k + "_close"])
            r[k + "_open_half"] = int(not r[k + "_open_difference"])
            r[k + "_close_half"] = r[k + "_stop_difference"]
            r[k + "_count"] = elapsed(r[k + "_close"], r[k + "_open"])
            r[k + "_clocks"] = 2 * r[k + "_count"] + r[k + "_close_half"] - r[k + "_open_half"]
        r["age_clocks"] = 2 * r["age"] + r["demand_open_half"] - r["pre_close_half"]
        error = verify(r, arena)
        if error or flags & ~64:
            errors.append(f"{visit}/{enabled}/{request}/{kind}/{placement}: {error or 'guest flags'} ({flags:#x})")
    if completed != len(AXES) or sorted(r["sequence"] for r in rows if r["sequence"]) != list(range(1, completed + 1)):
        errors.append(f"Sequence incomplete at {completed} visits")
    index = {key: row for key, row in zip(AXES, rows, strict=True) if row["sequence"]}
    pairs = []
    for visit, enabled, request, kind in product(range(2), (False, True), GAPS, ("uncached", "clean", "dirty")):
        for left, right in (("same", "other"), ("old", "same"), ("old", "other")) if kind == "dirty" else (("same", "other"),):
            a = index.get((visit, enabled, request, (kind, left)))
            b = index.get((visit, enabled, request, (kind, right)))
            if a is not None and b is not None:
                pairs.append(dict(visit=visit, refresh_enabled=enabled, request=request, type=kind, left=left, right=right,
                                  **pair(a, b)))
    grade = []
    for request in (GAPS[0], GAPS[-1]):
        for kind, left, right in (("uncached", "same", "other"), ("clean", "same", "other"),
                                  ("dirty", "old", "same"), ("dirty", "old", "other")):
            values = [-p["demand_count_delta"] for p in pairs if p["matched"] and not p["refresh_enabled"]
                      and (p["request"], p["type"], p["left"], p["right"]) == (request, kind, left, right)]
            grade.append(min(values) if values else None)
    timing_count = min(grade) if all(v is not None for v in grade) else None
    return dict(timing_count=timing_count, timing_pass=timing_count is not None and timing_count >= 2,
                sha256=sha256(raw).hexdigest(), failed=failed, completed=completed, complete=not errors,
                errors=errors, arena=arena, code=code, stack=stack, vi=vi, ri_initial=ri_initial, ri_final=ri_final,
                rows=rows, contrasts=pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["minus_reference"] = []
    for source in args.reference:
        ref = decode(source.read_bytes())
        results = []
        for a, b in zip(data["rows"], ref["rows"], strict=True):
            if a["sequence"] and b["sequence"]:
                results.append({k: a[k] for k in ("visit", "refresh_enabled", "request", "type", "placement")} |
                               pair(a, b))
        data["minus_reference"].append(dict(sha256=ref["sha256"], pairs=results))
    print(json.dumps(data, indent=2))
    return bool(args.check and (data["failed"] or data["errors"] or not data["timing_pass"]))


if __name__ == "__main__":
    raise SystemExit(main())
