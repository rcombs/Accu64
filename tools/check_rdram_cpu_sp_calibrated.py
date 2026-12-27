#!/usr/bin/env python3
"""Decode CSC1 and retain visibility, marker calibration, and ordered page probes."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdram_post_grant_row import difference, intersection, signed
from scope_mailbox import decode as mailbox

HEAD = """
magic version profile count expected flags stride origin elapsed code release_pc load_pc probe_pc
rsp_offer rsp_slots rsp_retire owner owner_bytes prime h v control mask
""".split()
KEY = "cpu_age probe_age geometry swap phase mode offer_wait tap_wait sample_type marker probe".split()
CLOCK = """
epoch epoch_b epoch_c primed owner_lo owner_hi release_lo release_hi pre_lo pre_cause issue return value
post_lo post_cause post_hi neg_lo neg_hi pos_lo pos_hi probe_lo probe_hi probe_value ri_lo ri_hi ri
""".split()
EXTRA = "cpu source witness".split()
END = "sample beam ri_after status cursor length mi ack flags".split()
HEADER = Struct(f">{len(HEAD)}I")
ROW = Struct(f">HH9B3x{len(EXTRA) + len(CLOCK) + len(END)}I")
MODES = ("parked", "owner-only", "cpu-only", "live", "cpu-first", "sp-first")
TAPS = ("full", "tail", "tag", "retire", "offer")
MARKERS = ("free", "before", "after")
OLD = 0x69784219


def relative(c, lo, hi, origin):
    return [signed(c[lo] - origin), signed(c[hi] - origin)]


def decode(data):
    envelope = None
    if data.startswith(b"ASMB"):
        envelope, data = mailbox(data)
        if (envelope["id"], envelope["raw_magic"]) != (4039, "CSC1"):
            raise ValueError("Expected the #4039 CSC1 mailbox")
    header = dict(zip(HEAD, HEADER.unpack_from(data), strict=True))
    if header["magic"] != 0x43534331 or header["version"] not in (1, 2) or header["stride"] != ROW.size:
        raise ValueError("Invalid CSC1 layout")
    if len(data) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("Incomplete CSC1 packet")
    rows = []
    for index, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        r = dict(zip(KEY + EXTRA + CLOCK + END, words, strict=True))
        r["index"] = index
        r["treatment"] = MODES[r["mode"]]
        r["tap"] = TAPS[r["sample_type"]]
        r["marker_kind"] = MARKERS[r["marker"]]
        opened = r["release_hi"]
        r["release_ri"] = [signed(r["release_lo"] - r["ri_hi"]), signed(opened - r["ri_lo"])]
        r["release"] = relative(r, "release_lo", "release_hi", opened)
        r["owner_offer"] = relative(r, "owner_lo", "owner_hi", opened)
        r["use"] = relative(r, "issue", "return", opened)
        r["use_duration"] = signed(r["return"] - r["issue"])
        r["pre"] = relative(r, "pre_lo", "issue", opened)
        r["post"] = relative(r, "post_lo", "post_hi", opened)
        r["cause_edge"] = None
        r["sp_visibility"] = None
        r["offer_floor"] = r["release"][0] + ((10 + 3 * r["offer_wait"]) * 3) // 4
        if r["pos_hi"]:
            last_clear = signed(r["neg_lo"] - opened) if r["neg_lo"] or r["neg_hi"] else None
            first_set = signed(r["pos_hi"] - opened)
            r["cause_edge"] = [last_clear, first_set]
            if r["marker_kind"] == "after":
                # A post-sample marker supplies an upper bound. The
                # earliest scalar issue supplies the independent lower
                # bound, even when MI/Cause publication lag is unknown.
                slots = {"retire": 12, "offer": 10}.get(r["tap"], 14 + r["sample_type"] + 3 * r["tap_wait"])
                floor = r["release"][0] + (3 * (slots + 3 * r["offer_wait"])) // 4
                r["sp_visibility"] = [floor, first_set]
        if r["probe"]:
            r["probe_aperture"] = relative(r, "probe_lo", "probe_hi", opened)
            stamp = r["probe_aperture"][0]
            r["absolute_probe_open"] = [stamp, stamp - r["release"][0]]
            r["probe_duration"] = signed(r["probe_hi"] - r["probe_lo"])
            r["probe_since_both"] = None
            r["probe_since_both_visible"] = None
            if r["tap"] == "retire" and r["sp_visibility"]:
                lo, hi = r["sp_visibility"]
                lower = max(lo, r["use"][0])
                upper = max(hi, r["use"][1])
                if lo <= hi and upper <= r["probe_aperture"][0]:
                    r["probe_since_both"] = difference([stamp, stamp], [lower, upper])
                # Compare with the CPU-visible retire marker as a
                # separate age axis. It is not the actual RDRAM grant.
                cause_lo, cause_hi = r["cause_edge"]
                if upper <= stamp and cause_hi <= r["use"][1]:
                    r["probe_since_both_visible"] = [stamp - r["use"][1]] * 2
                elif cause_lo is not None and upper <= stamp:
                    r["probe_since_both_visible"] = difference(
                        [stamp, stamp], [max(cause_lo, r["use"][1]), max(cause_hi, r["use"][1])])
        rows.append(r)
    return header, rows, envelope


def visit_key(r):
    return tuple(r[k] for k in KEY if k != "marker")


def marker_pairs(rows):
    cohorts = defaultdict(dict)
    for r in rows:
        if not r["flags"]:
            cohorts[visit_key(r)][r["marker_kind"]] = r
    pairs = []
    for cohort in cohorts.values():
        after = cohort.get("after")
        if after is None:
            continue
        for arm in ("before", "free"):
            other = cohort.get(arm)
            if other is None:
                continue
            a, b = after["cause_edge"], other["cause_edge"]
            pairs.append(dict(
                after=after["index"], control=other["index"], control_kind=arm,
                common_ri=intersection(other["release_ri"], after["release_ri"]),
                same_bank=other["ri"] == after["ri"],
                after_sample=after["sample"], control_sample=other["sample"],
                after_minus_control_cpu=after["use_duration"] - other["use_duration"],
                after_minus_control_marker=difference(a, b) if a and b and None not in a + b else None,
            ))
    return pairs


def page_key(r):
    return tuple(r[k] for k in ("geometry", "swap", "phase", "probe", "witness", "probe_age"))


def probe_matches(rows):
    controls = defaultdict(list)
    for r in rows:
        if not r["flags"] and r["probe"] and r["treatment"] in ("cpu-first", "sp-first"):
            controls[page_key(r)].append(r)
    comparisons = []
    for r in rows:
        if r["flags"] or not r["probe"] or r["treatment"] != "live":
            continue
        result = dict(index=r["index"], controls=[], absolute_relative_candidates=[], signature=None)
        matched = defaultdict(list)
        for k in controls[page_key(r)]:
            absolute = intersection(r["absolute_probe_open"], k["absolute_probe_open"])
            relative_age = intersection(r["probe_since_both"], k["probe_since_both"])
            visible = intersection(r["probe_since_both_visible"], k["probe_since_both_visible"])
            ri = intersection(r["release_ri"], k["release_ri"])
            result["controls"].append(dict(index=k["index"], treatment=k["treatment"],
                                           absolute=absolute, relative=relative_age, visible=visible,
                                           ri=ri, same_bank=r["ri"] == k["ri"],
                                           opening_delta=r["probe_aperture"][0] - k["probe_aperture"][0],
                                           signed_latency=r["probe_duration"] - k["probe_duration"]))
            if absolute and relative_age and ri and r["ri"] == k["ri"]:
                matched[k["treatment"]].append(k["probe_duration"])
        bins = {name: [min(values), max(values)] for name, values in matched.items()}
        result["absolute_relative_candidates"] = bins
        if len(bins) == 2 and intersection(bins["cpu-first"], bins["sp-first"]) is None:
            hits = [name for name, (lo, hi) in bins.items() if lo <= r["probe_duration"] <= hi]
            if len(hits) == 1:
                result["signature"] = hits[0]
        comparisons.append(result)
    return comparisons


def visibility(rows):
    facts = []
    offered = {}
    for r in rows:
        if r["treatment"] == "live" and r["tap"] == "offer" and r["sp_visibility"] and not r["flags"]:
            offered[r["geometry"], r["swap"], r["phase"], r["cpu_age"], r["offer_wait"]] = r
    for r in rows:
        if r["flags"] or r["treatment"] != "live" or r["tap"] in ("retire", "offer"):
            continue
        lower, upper = r["sp_visibility"] or (None, None)
        if lower is None or lower > upper:
            continue
        # SP observations and the CPU's dependent return are sufficient
        # for these statements. Neither timestamps CPU ingress.
        if r["tap"] == "full" and r["sample"] == 1 and upper <= r["use"][0]:
            facts.append(dict(index=r["index"], fact="follower-queued-before-lw"))
        if lower > r["use"][1] and (
                (r["tap"] == "full" and r["sample"] == 1) or
                (r["tap"] == "tag" and r["sample"] == OLD)):
            facts.append(dict(index=r["index"], fact="cpu-return-before-queued-or-unpublished-follower",
                              margin=lower - r["use"][1]))
            k = offered.get((r["geometry"], r["swap"], r["phase"], r["cpu_age"], r["offer_wait"]))
            if (r["tap"] == "full" and k and k["sp_visibility"][1] <= r["use"][0] and
                    k["use"] == r["use"] and k["ri"] == r["ri"] and intersection(k["release_ri"], r["release_ri"])):
                facts.append(dict(index=r["index"], offer_visit=k["index"],
                                  fact="offer-before-lw-and-queued-after-use-in-matched-visits"))
    return facts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    header, rows, envelope = decode(args.packet.read_bytes())
    print(json.dumps(dict(header=header, rows=rows, marker_pairs=marker_pairs(rows),
                          probes=probe_matches(rows), visibility=visibility(rows)), indent=2))
    if args.check and (not rows or header["flags"] or header["count"] != header["expected"] or
                       any(r["flags"] for r in rows) or (envelope and envelope["result"] != [1, 0, 0, 0])):
        parser.exit(1, "CSC1 guest checks did not all pass\n")


if __name__ == "__main__":
    main()
