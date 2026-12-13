#!/usr/bin/env python3
"""Decode the INC1 incumbent-grant sweep and compare against RHG1 controls."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdram_post_grant_row import (
    decode as decode_rhg, difference, intersection, qualification, signed,
)

HEADER = Struct(">16I")
ROW = Struct(">63I")
HEAD = ("magic version count completed flags stride vi_control vi_origin h v line old_start old_end "
        "demand_pc rsp_offer_pc prime").split()
FIELDS = (
    "sequence flags visit kind placement swap probe delay gate tap age owner source list target "
    "beam_before beam_at beam_lo beam_hi ri_before ri_after "
    "epoch sp_release sp_done dp_offer dp_done current sp_polled dp_polled "
    "demand_lo demand_hi value prime timeout owner_offer owner_offer_hi scheduled_gate "
    "dp_offer_hi dp_negative sp_negative "
    "queue_at_offer pre_end tap_sp tap_dp tap_current tap_end tail follower "
    "sp_status sp_dram sp_len dp_current dp_end dp_status mi ack tag_hi tag_lo errors "
    "fullsync_lo fullsync_hi irq_lo irq_hi"
).split()
KINDS = ("sp_on_sp", "sp_on_dpc", "sp_third", "mapped_dpc", "no_owner", "sp_owner_only")
OLD = 0x69784219
TAIL = 0x573F11FF
DP_PENDING_PAIR = 0x600
SP_BUSY_FULL = 0xC


def relative(row, *fields):
    return [signed(row[k] - row["epoch"]) for k in fields]


def apertures(row):
    return dict(
        owner=relative(row, "owner_offer", "owner_offer_hi"),
        release=relative(row, "sp_release")[0],
        end=relative(row, "dp_offer", "dp_offer_hi"),
        dpc_done=relative(row, "dp_negative", "dp_done"),
        sp_done=relative(row, "sp_negative", "sp_done"),
        demand=relative(row, "demand_lo", "demand_hi"),
    )


def witness(row, report):
    old_start, old_end = report["old_start"], report["old_end"]
    tap = row["tap"]
    kind = row["kind"]
    terminal = row["list"] + 8
    if not tap:
        return "quiet", "unobserved"
    if kind == "sp_owner_only":
        return ("old_tail" if row["tail"] == OLD else "new_tail"), "owner_only"
    if report["version"] == 2 and kind == "mapped_dpc":
        pre = row["pre_status"]
        post = row["post_status"]
        if row["pre_end"] == terminal or pre & DP_PENDING_PAIR == DP_PENDING_PAIR:
            readiness = "dpc_ahead"
        elif row["pre_end"] == old_end and not (pre | post) & 0x200 and (
                row["tap_dp"] & DP_PENDING_PAIR == DP_PENDING_PAIR):
            readiness = "sp_ahead"
        else:
            readiness = "near_or_unresolved"
    elif row["pre_end"] == terminal:
        readiness = "dpc_ahead"
    elif row["tap_end"] == (old_end if kind == "mapped_dpc" else old_start) and (
            kind != "mapped_dpc" or row["tap_dp"] & DP_PENDING_PAIR != DP_PENDING_PAIR):
        readiness = "sp_ahead"
    else:
        readiness = "near_or_unresolved"
    if row["owner"]:
        pending = (row["queue_at_offer"] & SP_BUSY_FULL == SP_BUSY_FULL
                   and row["tap_sp"] & SP_BUSY_FULL == SP_BUSY_FULL
                   and row["tail"] == OLD and row["tap_current"] != terminal
                   and row["tap_end"] == terminal)
        return ("both_pending" if pending else "other"), readiness
    if kind == "mapped_dpc":
        pending = (old_start <= row["tap_current"] < old_end
                   and row["tap_dp"] & DP_PENDING_PAIR == DP_PENDING_PAIR
                   and row["tap_end"] in (old_end, terminal)
                   and row["tap_sp"] & 4 and row["follower"] == OLD)
        return ("both_pending" if pending else "other"), readiness
    return "no_owner", readiness


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing incumbent header")
    report = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if (report["magic"], report["version"]) not in ((0x494E4331, 1), (0x494E4332, 2)) or (
            report["stride"] != ROW.size):
        raise ValueError("Unexpected incumbent header")
    if len(raw) != HEADER.size + report["count"] * ROW.size or report["completed"] > report["count"]:
        raise ValueError("Unexpected incumbent packet length")
    report["sha256"] = sha256(raw).hexdigest()
    report["rows"] = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if index >= report["completed"]:
            break
        row = dict(zip(FIELDS, words, strict=True))
        if report["version"] == 2:
            queue = row["queue_at_offer"]
            row["pre_status"] = (queue >> 10) & 0x7ff
            row["post_status"] = queue >> 21
            row["queue_at_offer"] = queue & 0x3ff
        row["kind"] = KINDS[row["kind"]]
        row["aperture"] = apertures(row)
        row["witness"], row["readiness"] = witness(row, report)
        row["duration"] = signed(row["demand_hi"] - row["demand_lo"])
        rel = row["aperture"]
        row["settled_age"] = rel["demand"][0] - max(rel["dpc_done"][1], rel["sp_done"][1])
        row["sp_minus_dpc_public"] = difference(rel["sp_done"], rel["dpc_done"])
        report["rows"].append(row)
    return report


def functional(report):
    issues = []
    if report["flags"] or report["completed"] != report["count"]:
        issues.append(["guest", report["flags"], report["completed"], report["count"]])
    if (report["line"], report["h"], report["v"]) != (192, 0, 0x03FF0000):
        issues.append(["video"])
    for sequence, r in enumerate(report["rows"], 1):
        solo = r["kind"] == "sp_owner_only"
        end = r["list"] + (0 if solo else 8)
        offsets = (r["source"] & 2047, r["list"] & 2047, r["target"] & 2047)
        if (r["sequence"] != sequence or r["flags"] or r["errors"] or r["timeout"] or r["ack"] & 0x21
                or r["settled_age"] < 0 or r["duration"] < 0 or offsets != (0x2C0, 0x100, 0x280)
                or r["dp_current"] != end or r["dp_end"] != end or r["dp_status"] & 0x740
                or (r["sp_status"] & 0xD) != 1 or r["mi"] & 0x21 != 1
                or not r["ri_before"] & r["ri_after"] & 0x20000
                or [r[k] & 0x3FE for k in ("beam_before", "beam_at")] != [190, 192]):
            issues.append(["row", sequence])
    if report["version"] == 2:
        expected = {
            (kind, visit, placement, swap, delay, gate, tap, probe)
            for placement, kind in enumerate(KINDS[:5])
            for delay, gate, tap in next_schedule(kind)
            for visit in range(2) for swap in range(2) for probe in range(2)
        }
        observed = {cohort(r) + (r["tap"], r["probe"]) for r in report["rows"]}
        if len(report["rows"]) != len(expected) or expected != observed:
            issues.append(["matrix", len(expected - observed), len(observed - expected)])
    return issues


def next_schedule(kind):
    if kind != "mapped_dpc":
        return [(36, gate, 4) for gate in (168, 182, 190, 198, 224)]
    return [(delay, 188 + 6 * i + skew, 4)
            for i, delay in enumerate((32, 34, 36, 38, 40))
            for skew in (-14, *range(-8, 9), 14)] + [(36, gate, 12) for gate in range(196, 209, 2)]


def cohort(r):
    return (r["kind"], r["visit"], r["placement"], r["swap"], r["delay"], r["gate"])


def matched_offers(a, b):
    a, b = a["aperture"], b["aperture"]
    # sp_release is the opening stamp for the release write, recorded
    # with Count quantization. Preserve any offset in the raw rows.
    return (intersection(a["owner"], b["owner"]) and intersection(a["end"], b["end"])
            and abs(a["release"] - b["release"]) <= 1)


def match_calibration(r, directions):
    phase = (r["aperture"]["demand"][0], r["settled_age"])
    bands = []
    for d in directions:
        if (d["swap"], d["probe"]) != (r["swap"], r["probe"]):
            continue
        for kind in ("same", "other"):
            cell = d[kind]
            if cell["epoch_age"][0] <= phase[0] <= cell["epoch_age"][1] and (
                    cell["observed_age"][0] <= phase[1] <= cell["observed_age"][1]):
                bands.append((kind, cell["duration"], phase in cell["phase_keys"]))
    hits = {kind for kind, (lo, hi), _ in bands if lo <= r["duration"] <= hi}
    if {kind for kind, _, _ in bands} != {"same", "other"} or len(hits) != 1:
        return None, bands
    return (r["probe"] if "same" in hits else 1 - r["probe"]), bands



def reciprocal_signature(sp, dpc, delta):
    sp_bands, dpc_bands = sp["compatible_bands"], dpc["compatible_bands"]
    if ({b[0] for b in sp_bands} != {"same", "other"}
            or {b[0] for b in dpc_bands} != {"same", "other"}):
        return None, {}
    ranges = {}
    for label, relative in (("SP", ("same", "other")), ("DPC", ("other", "same"))):
        ranges[label] = sorted({tuple(difference(a[1], b[1])) for a in sp_bands for b in dpc_bands
                                if (a[0], b[0]) == relative})
    fits = [label for label, bands in ranges.items() if any(lo <= delta <= hi for lo, hi in bands)]
    return (fits[0] if len(fits) == 1 else None), ranges

def summarize(report, refs):
    reference = qualification(refs)
    known = {q["age"]: q["directions"] for q in reference if q["pair"] == 0 and q["qualified"]}
    groups = defaultdict(list)
    for r in report["rows"]:
        key = cohort(r) + ((r["tap"],) if report["version"] == 2 else ())
        groups[key].append(r)
    if report["version"] == 2:
        return summarize_next(report, known, groups)
    result = []
    for key, rows in groups.items():
        observers = [r for r in rows if r["tap"]]
        probes = [r for r in rows if not r["tap"]]
        info = dict(key=key, observers=[dict(sequence=r["sequence"], tap=r["tap"], witness=r["witness"],
                    readiness=r["readiness"], cursor=r["tap_current"], end=r["tap_end"],
                    old_tail=r["tail"], follower=r["follower"], offer=r["aperture"]["end"])
                    for r in observers], probes=[])
        if len(probes) == 2:
            same = next(r for r in probes if r["probe"] == r["swap"])
            other = next(r for r in probes if r["probe"] != r["swap"])
            info["sp_page_minus_dpc_page"] = same["duration"] - other["duration"]
            info["matched_probe_offers"] = bool(matched_offers(same, other))
        for r in probes:
            page, bands = match_calibration(r, known.get(r["age"], ()))
            matched = [s for s in observers if matched_offers(r, s)]
            pending = any(s["witness"] == "both_pending" for s in matched)
            phases = sorted({s["readiness"] for s in matched})
            info["probes"].append(dict(sequence=r["sequence"], probe=r["probe"], duration=r["duration"],
                 timing_page=page, last_page=page if pending else None, compatible_bands=bands,
                 matched_observers=[s["sequence"] for s in matched], readiness=phases,
                 public_sp_minus_dpc=r["sp_minus_dpc_public"], phase=r["aperture"]["demand"][0],
                 age_from_last_observation=r["settled_age"]))
        if info.get("matched_probe_offers"):
            sp, dpc = sorted(info["probes"], key=lambda p: p["probe"] != rows[0]["swap"])
            label, ranges = reciprocal_signature(sp, dpc, info["sp_page_minus_dpc_page"])
            matching_pending = {r["sequence"] for r in observers if r["witness"] == "both_pending"}
            shared_pending = matching_pending & set(sp["matched_observers"]) & set(dpc["matched_observers"])
            info["pair_timing_signature"] = label
            info["pair_calibration_ranges"] = ranges
            info["pair_classified_last"] = label if shared_pending else None
            info["pair_pending_observers"] = sorted(shared_pending)
        result.append(info)
    return dict(**{k: v for k, v in report.items() if k != "rows"}, issues=functional(report),
                qualified_ages=sorted(known), cohorts=result)


def summarize_next(report, known, groups):
    result = []
    for key, rows in groups.items():
        if sorted(row["probe"] for row in rows) != [0, 1]:
            continue
        sp, dpc = sorted(rows, key=lambda row: row["probe"] != row["swap"])
        delta = sp["duration"] - dpc["duration"]
        matched = bool(matched_offers(sp, dpc))
        probes = []
        for row in (sp, dpc):
            page, bands = match_calibration(row, known.get(row["age"], ()))
            probes.append(dict(sequence=row["sequence"], duration=row["duration"],
                               compatible_bands=bands, timing_page=page,
                               aperture=row["aperture"], settled_age=row["settled_age"],
                               witness=row["witness"], readiness=row["readiness"],
                               pre_end=row["pre_end"], pre_status=row["pre_status"], post_status=row["post_status"],
                               tap_current=row["tap_current"], tap_end=row["tap_end"], tap_dp=row["tap_dp"],
                               tap_sp=row["tap_sp"], follower=row["follower"], ri_before=row["ri_before"]))
        timing_label, calibration = reciprocal_signature(*probes, delta)
        both_pending = all(row["witness"] == "both_pending" for row in rows)
        readiness = sp["readiness"] if sp["readiness"] == dpc["readiness"] else "mixed"
        last = timing_label if matched and both_pending else None
        result.append(dict(key=key, sp_page_minus_dpc_page=delta, matched_probe_offers=matched,
                           same_ri=sp["ri_before"] == dpc["ri_before"],
                           same_visit_pending_in_both_probes=both_pending, readiness=readiness,
                           pair_timing_signature=timing_label, pair_calibration_ranges=calibration,
                           pair_classified_last=last, probes=probes))
    return dict(**{k: v for k, v in report.items() if k != "rows"}, issues=functional(report),
                qualified_ages=sorted(known), cohorts=result)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    refs = [decode_rhg(path.read_bytes()) for path in args.reference]
    print(json.dumps(summarize(data, refs) if args.summary else data, indent=2))
    return bool(args.check and functional(data))


if __name__ == "__main__":
    raise SystemExit(main())
