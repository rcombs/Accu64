#!/usr/bin/env python3
"""Decode PDI1 first-transfer prefixes and compare actual VI and RI openings."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_delivery_origin import FIELDS, ORIGINS, WINDOWS, common, separation
from check_pi_delivery_train import HEADER_FIELDS, decode_arm, interval, signed, subtract
from scope_mailbox import decode as decode_mailbox

TEST_ID = 2451
COMPACT_ID = 2861
PARAMETER = 3
EDGE_PARAMETER = 4
COMPACT_PROFILE = 5
MAGIC = 0x50444931
HEADER = Struct(">45I")
ROW = Struct(">202I")
PREFIXES = (22, 23, 24, 32)
SKEWS = (-24, -12, 0, 12, 24)
LADDER = (*range(1, 13), 16, 21)
LATE_SKEWS = (36, 48, 60, 72, 84)
RI_FIELDS = ("lo", "hi", "before", "after", "beam")
EDGE_SKEWS = tuple(range(32, 53, 2))
TAP_AGES = (2288, 2328, 2352, 2376, 2520)
TAP_ADJACENT = (2344, 2360)
WORD_FLAGS = 0x7000


def schedule(version):
    cells = []
    for window in range(2):
        choices = [(n, 0) for n in (LADDER if version == 2 else range(1, 22))]
        skews = SKEWS[::2] if window else SKEWS
        choices += [(n, skew) for n in PREFIXES for skew in skews]
        if version == 2:
            choices += [(n, skew) for n in (23, 32) for skew in LATE_SKEWS]
        cells.extend((placement, window, buffers, skew)
                     for buffers, skew in choices for placement in range(2))
    return [(visit, *cell) for visit in range(2) for cell in (reversed(cells) if visit else cells)]


def edge_schedule(version):
    lengths = [(n, skew) for n in range(1, 4) for skew in EDGE_SKEWS] + [(32, 36), (32, 48)]
    cells = [(placement, window, n, skew, 0) for n, skew in lengths
             for window in range(2) for placement in range(2)]
    ages = (*TAP_AGES[:-1], 2424) if version == 3 else TAP_AGES
    cells.extend((0, window, 3, skew, age) for skew in (36, 48) for age in ages for window in range(2))
    if version == 5:
        cells.extend((0, 0, 3, 48, age) for age in TAP_ADJACENT)
    return [(visit, *cell) for visit in range(2) for cell in (reversed(cells) if visit else cells)]


def profile_schedule(profile, version):
    if profile == COMPACT_PROFILE:
        return [(0, 0, 0, 3, 48, age) for age in (2328, 2376)]
    if profile == EDGE_PARAMETER:
        return edge_schedule(version)
    return [(*visit, 0) for visit in schedule(version)]


def tap_state(p, word):
    index = (p["source"] - p["asset"] + 252) // 2
    first, second = ((i * 0x9e37 ^ (i >> 3) ^ 0x4567) & 0xffff for i in (index, index + 1))
    upper, lower = word >> 16, word & 0xffff
    if upper == first and lower == second:
        return "new"
    sentinel = 0x2d7e
    if upper == lower == sentinel:
        return "old"
    if upper in (first, sentinel) and lower in (second, sentinel):
        return "partial"
    return "invalid"


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        selector = (mailbox["id"], mailbox["parameter"])
        profile = {(TEST_ID, PARAMETER): PARAMETER, (TEST_ID, EDGE_PARAMETER): EDGE_PARAMETER,
                   (COMPACT_ID, 0): COMPACT_PROFILE}.get(selector)
        if profile is None or mailbox["status"]:
            raise ValueError("expected a #2451 PDI1/PDE1 or #2861 compact mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PDI1 header")
    h = HEADER.unpack_from(raw)
    p = dict(zip(HEADER_FIELDS, h[:19], strict=True))
    edge = p["full"] in (EDGE_PARAMETER, COMPACT_PROFILE)
    visits = profile_schedule(p["full"], p["version"])
    if (p["magic"] != MAGIC or p["stride"] != ROW.size or
            (p["full"], p["version"]) not in ((PARAMETER, 1), (PARAMETER, 2), (EDGE_PARAMETER, 3),
                                              (EDGE_PARAMETER, 4), (EDGE_PARAMETER, 5), (COMPACT_PROFILE, 5))
            or (mailbox and profile != p["full"])
            or p["expected"] != len(visits) or p["complete"] > p["expected"]
            or len(raw) != HEADER.size + p["complete"] * ROW.size):
        raise ValueError("invalid PDI1 packet size or version")
    p.update(mailbox=mailbox, domain=h[19:23], vi=h[23:37], origins=h[41:43], screen_hashes=h[43:45],
             grade=dict(zip(("kind", "value", "lower", "upper"), (signed(v) for v in h[37:41]), strict=True)),
             rows=[])
    if edge and p["version"] >= 5:
        p["publication_flags"] = p["flags"] & WORD_FLAGS
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(FIELDS, w[:16], strict=True))
        a = decode_arm(w[16:186])
        *cell, tap_age = visits[i]
        if [a["visit"], r["placement"], r["window"], w[200], signed(w[201])] != cell or a["mode"]:
            raise ValueError(f"unexpected PDI1 visit at row {i}")
        r.update(sequence=i, train=a, fall=dict(zip(RI_FIELDS, w[186:191], strict=True)),
                 rise=dict(zip(RI_FIELDS, w[191:196], strict=True)),
                 post=dict(zip(("lo", "hi", "word", "beam"), w[196:200], strict=True)),
                 buffers=w[200], skew=signed(w[201]))
        if edge:
            r["tap_age"] = tap_age
            if p["version"] >= 5:
                r["word_flags"] = a["flags"] & WORD_FLAGS
        if a["complete"] == 1 and not (a["flags"] & ~(WORD_FLAGS if p["version"] >= 5 else 0)):
            b = a["blocks"][0]
            issue = (b["issue_lo"], b["issue_hi"])
            vi = (a["edge_lo"], a["edge_hi"])
            ri = (r["rise"]["lo"], r["rise"]["hi"])
            r.update(open_vi=interval(*issue, *vi), open_ri=interval(*issue, *ri),
                     ri_to_vi=interval(*vi, *ri), beam=(b["beam_before"] & 0x3fe, b["beam_after"] & 0x3fe),
                     duration=interval(b["raw_lo"], b["raw_hi"], *issue),
                     setup_dwell=interval(*issue, r["setup_lo"], r["setup_hi"]),
                     neutral_dwell=interval(r["setup_lo"], r["setup_hi"], r["neutral_lo"], r["neutral_hi"]))
            if edge:
                r["cause_from_vi"] = interval(b["raw_lo"], b["raw_hi"], *vi)
                if tap_age:
                    lo, hi, word = w[55:58]
                    r["tap"] = dict(lo=lo, hi=hi, word=word, state=tap_state(p, word),
                                    from_issue=interval(lo, hi, *issue), from_vi=interval(lo, hi, *vi),
                                    return_from_issue=interval(hi, hi, *issue),
                                    bracket_width=(hi - lo) & 0xffffffff)
        p["rows"].append(r)
    if edge:
        classify_tap_returns(p)
    return p


def compare(test, control):
    rows = (test, control)
    if not all("duration" in r for r in rows):
        return None
    phase = {name: common([r[name] for r in rows]) for name in ("open_vi", "open_ri", "ri_to_vi")}
    dwell_gap = max(separation([r[name] for r in rows]) for name in ("setup_dwell", "neutral_dwell"))
    same_beam = test["beam"] == control["beam"]
    same_bank = test["rise"]["after"] == control["rise"]["after"]
    vi_match = same_beam and dwell_gap <= 32 and phase["open_vi"] is not None
    ri_match = vi_match and same_bank and all(value is not None for value in phase.values())
    return dict(rows=[r["sequence"] for r in rows], phase=phase, dwell_gap=dwell_gap,
                same_beam=same_beam, same_bank=same_bank, vi_match=vi_match, ri_match=ri_match,
                duration=[r["duration"] for r in rows],
                delta=subtract(test["duration"], control["duration"]) if vi_match else None)


def classify_tap_returns(p):
    """Keep read latency and an independent two-buffer Cause reference visible."""
    prefixes = {(r["train"]["visit"], r["placement"], r["window"], r["skew"]): r
                for r in p["rows"] if r["buffers"] == 2}
    for row in p["rows"]:
        if "tap" not in row:
            continue
        tap = row["tap"]
        width = tap["bracket_width"]
        tap["return_path"] = "short" if width <= 22 else "delayed" if width >= 28 else "intermediate"
        ref = prefixes.get((row["train"]["visit"], row["placement"], row["window"], row["skew"]))
        match = compare(row, ref) if ref else None
        if match and match["vi_match"]:
            lo, hi = tap["return_from_issue"]
            cause_lo, cause_hi = ref["duration"]
            relation = "before" if hi < cause_lo else "after" if lo >= cause_hi else "overlap"
            tap["prefix_cause"] = dict(bracket=ref["duration"], relation=relation, ri_match=match["ri_match"])


def comparisons(packet):
    index = {(r["train"]["visit"], r["placement"], r["window"], r["buffers"], r["skew"]): r
             for r in packet["rows"] if not r.get("tap_age")}
    results = {"near_minus_far": [], "passing_minus_empty": [], "adjacent_prefix": []}
    for (visit, placement, window, buffers, skew), row in index.items():
        partners = (("near_minus_far", (visit, 1, window, buffers, skew) if not placement else None),
                    ("passing_minus_empty", (visit, placement, 1, buffers, skew) if not window else None),
                    ("adjacent_prefix", (visit, placement, window, buffers - 1, skew)))
        for name, key in partners:
            if key not in index:
                continue
            pair = compare(row, index[key])
            if pair:
                results[name].append(dict(visit=visit, placement=placement, window=window,
                                          buffers=buffers, skew=skew, **pair))
    return results


def skew_steps(p):
    """Successive programmed cuts. Compare realized openings independently."""
    rows = {(r["train"]["visit"], r["placement"], r["window"], r["buffers"], r["skew"]): r
            for r in p["rows"] if "duration" in r and not r.get("tap_age")}
    for (visit, placement, window, n, skew), late in rows.items():
        early = rows.get((visit, placement, window, n, skew - 2))
        if early is None:
            continue
        yield dict(visit=visit, placement=placement, window=window, buffers=n,
                   skews=[skew - 2, skew], rows=[early["sequence"], late["sequence"]],
                   open_vi=[early["open_vi"], late["open_vi"]],
                   open_shift=subtract(late["open_vi"], early["open_vi"]),
                   ri_to_vi_match=common((early["ri_to_vi"], late["ri_to_vi"])),
                   duration_shift=subtract(late["duration"], early["duration"]))


def check(p):
    if p["flags"] or p["complete"] != p["expected"] or any(r["train"]["flags"] for r in p["rows"]):
        raise ValueError(f"PDI1 flags {p['flags']:#x}, completed {p['complete']}/{p['expected']}")
    hash0, hash1 = p["screen_hashes"]
    screens_ok = hash0 and (hash1 == 0 if p["full"] == COMPACT_PROFILE else hash0 == hash1)
    if (p["origins"] != ORIGINS or p["domain"] != (0x40, 0x12, 7, 3) or p["dest"] != 0x1E8800
            or p["source"] % 512 != 384 or not screens_ok):
        raise ValueError("unexpected PDI1 origin, destination or domain")
    for r in p["rows"]:
        a = r["train"]
        if (a["complete"] != 1 or a["source"] != p["source"] or a["blocks"][0]["bytes"] != r["buffers"] * 128
                or r["beam"] != (208, 208) or r["origin_before"] != ORIGINS[r["placement"]]
                or r["vertical_before"] != WINDOWS[r["window"]] or r["origin_before"] != r["origin_after"]
                or r["vertical_before"] != r["vertical_after"]):
            raise ValueError(f"incorrect PDI1 visit {r['sequence']}")
        if r.get("tap_age") and r["tap"]["state"] == "invalid":
            raise ValueError(f"bad destination word in visit {r['sequence']}")
    g = p["grade"]
    if g["kind"] != 8 or not g["lower"] <= g["value"] <= g["upper"]:
        raise ValueError(f"PDI1 timing grade {g}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete and passing scope")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        report = dict(**p, comparisons=comparisons(p))
        if p["full"] == EDGE_PARAMETER:
            report["skew_steps"] = list(skew_steps(p))
        print(json.dumps(report))
        if args.check:
            check(p)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
