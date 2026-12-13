#!/usr/bin/env python3
"""Decode the DLX1 CPU DPC read and incumbent launch cross-check."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

import check_rdram_incumbent as inc
from check_rdram_post_grant_row import decode as decode_reference, difference, intersection, qualification, signed


HEADER = Struct(">18I")
ROW = Struct(">62I")
HEAD = ("magic version count completed flags stride code read_pc rsp_offer_pc demand_pc "
        "line h v control owner owner_end anchor delay").split()
KEY = "family visit swap background gate mode observer probe flags".split()
STAMPS = "beam read owner_offer release start end sp_done dp_done demand fullsync irq".split()
TAIL = ("read_value settled_value local_slot local_status local_current local_end local_before_end "
        "local_sp local_value queue sp_status sp_dram sp_len dp_status dp_current dp_end mi ack "
        "tag_hi tag_lo source_word sham_word errors").split()
FIELDS = KEY + "source follower owner target ri_before ri_after entry epoch".split() + [
    f"{name}_{b}" for name in STAMPS for b in ("lo", "hi")
] + TAIL
GATES = ((188, 190, 192), (190, 192, 194))
FAMILIES = ("INC", "DIP")
MODES = ("free_dry", "free_read", "anchored_dry", "anchored_read")
OBSERVERS = (("sp_page", "dpc_page", "rsp_slot_9", "rsp_slot_25"),
             ("sp_page", "dpc_page", "rsp_status_9", "rsp_tag_9"))
CASE_KEY = ("family", "visit", "swap", "background", "gate", "mode", "observer")
EXPECTED = {
    (f, v, s, b, g, m, o)
    for f, v, s, b in product(range(2), range(2), range(2), range(2))
    for g, m, o in product(GATES[f], range(4), range(4))
}


def decode(raw, *, magic=0x444C5831, observers=OBSERVERS):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DLX1 header")
    report = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if (report["magic"], report["version"], report["stride"]) != (magic, 1, ROW.size):
        raise ValueError("Unsupported DLX1 header")
    if report["completed"] > report["count"] or len(raw) != HEADER.size + report["count"] * ROW.size:
        raise ValueError("Incorrect DLX1 size")
    report.update(rows=[], sha256=sha256(raw).hexdigest())
    for i, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if i >= report["completed"]:
            break
        row = dict(zip(FIELDS, values, strict=True), sequence=i + 1)
        if (row["family"] >= len(FAMILIES) or row["mode"] >= len(MODES)
                or row["observer"] >= len(observers[row["family"]])):
            raise ValueError(f"Invalid key at visit {i + 1}")
        epoch = row["epoch"]
        aperture = {name: [signed(row[f"{name}_{b}"] - epoch) for b in ("lo", "hi")] for name in STAMPS}
        row.update(aperture=aperture, family_name=FAMILIES[row["family"]], mode_name=MODES[row["mode"]],
                   observer_name=observers[row["family"]][row["observer"]],
                   read_count=aperture["read"][1] - aperture["read"][0],
                   duration=aperture["demand"][1] - aperture["demand"][0],
                   settled_age=aperture["demand"][0] - max(aperture["sp_done"][1], aperture["dp_done"][1]),
                   read_open_from_entry=signed(row["read_lo"] - row["entry"]),
                   launch_from_entry=signed(epoch - row["entry"]),
                   read_open_from_beam=difference([aperture["read"][0]] * 2, aperture["beam"]),
                   release_from_beam=difference(aperture["release"], aperture["beam"]),
                   release_from_read=difference(aperture["release"], [aperture["read"][0]] * 2),
                   start_from_read=difference(aperture["start"], [aperture["read"][0]] * 2),
                   end_from_read=difference(aperture["end"], [aperture["read"][0]] * 2))
        report["rows"].append(row)
    return report


def functional(report, *, expected=EXPECTED, local_slot=None):
    problems = []
    if (report["flags"] or report["completed"] != report["count"] or report["count"] != len(expected)
            or {tuple(r[k] for k in CASE_KEY) for r in report["rows"]} != expected):
        problems.append(("guest or matrix", report["flags"], report["completed"], report["count"]))
    if (report["line"], report["h"], report["v"], report["code"], report["read_pc"],
            report["demand_pc"], report["rsp_offer_pc"], report["anchor"], report["delay"]) != (
            192, 0, 0x03FF0000, 0x80216000, 0x80216434, 0x802161C0, 0x1B4, 48, 28):
        problems.append(("layout",))
    for r in report["rows"]:
        a = r["aperture"]
        stamps = [t for name in ("read", "owner_offer", "release", "start", "end") for t in a[name]]
        ph = r["family"]
        cpu_address = 0xA4100008 if ph == 0 else 0xA410000C
        found = r["read_value"]
        expected_read = 0x400 if ph else report["owner"]
        read_value = found & 0x740 if ph and r["mode"] & 1 else found
        if not r["mode"] & 1:
            expected_read = cpu_address
        swap, observer = r["swap"], r["observer"]
        probe = swap ^ (observer == 1)
        sp_page = 0x1D0000 + swap * 0x800
        dp_page = 0x1D0000 + (swap ^ 1) * 0x800
        target = 0x1D0280 + probe * 0x800
        owner = sp_page if not ph and r["background"] else 0
        slot = 0 if observer < 2 else (25 if not ph and observer == 3 else 9)
        if local_slot is not None:
            slot = local_slot(r)
        layout = (r["source"], r["follower"], r["owner"], r["target"], r["probe"], r["local_slot"])
        if layout != (sp_page + 0x2C0, dp_page + 0x100, owner, target, probe, slot):
            problems.append((r["sequence"], "placement or observer slot", layout))
        if (r["flags"] or r["errors"] or stamps != sorted(stamps) or a["read"][1] > 0
                or read_value != expected_read or r["settled_value"] != 0xAB421CD3 or r["settled_age"] < 0
                or a["demand"][0] < 340 or r["mi"] & 0x21 != 1 or r["ack"] & 0x21
                or r["dp_current"] != r["follower"] + 8 or r["sp_dram"] != r["source"] + 8
                or not r["irq_hi"] or not r["ri_before"] & r["ri_after"] & 0x20000):
            problems.append((r["sequence"], "clock, data or device guards", r["flags"]))
    return problems


def matched_launch(a, b):
    return {name: intersection(a["aperture"][name], b["aperture"][name])
            for name in ("owner_offer", "release", "start", "end")}


def comparisons(report, references):
    rows = report["rows"]
    keyed = {tuple(r[k] for k in CASE_KEY): r for r in rows}
    pairs = []
    directions = next((p["directions"] for p in qualification(references)
                       if p["pair"] == 0 and p["age"] == 340 and p["qualified"]), [])
    for r in rows:
        if not r["mode"] & 1:
            key = [r[k] for k in CASE_KEY]
            key[5] += 1
            read = keyed.get(tuple(key))
            if read:
                pairs.append(dict(rows=[r["sequence"], read["sequence"]], cohort=key,
                                  read_minus_dry=read["read_count"] - r["read_count"],
                                  opening_shift=read["read_open_from_entry"] - r["read_open_from_entry"],
                                  launch_shift=read["launch_from_entry"] - r["launch_from_entry"],
                                  release_from_read_shift=difference(read["release_from_read"], r["release_from_read"]),
                                  end_from_read_shift=difference(read["end_from_read"], r["end_from_read"]),
                                  post_launch_intersection=matched_launch(r, read),
                                  beam_read_intersection=intersection(r["read_open_from_beam"], read["read_open_from_beam"]),
                                  beam_release_intersection=intersection(r["release_from_beam"], read["release_from_beam"]),
                                  settled_age=[r["settled_age"], read["settled_age"]],
                                  local_values=[r["local_value"], read["local_value"]],
                                  local_status=[r["local_status"], read["local_status"]],
                                  local_current=[r["local_current"], read["local_current"]]))
    pages = []
    for r in rows:
        if r["observer"] != 0:
            continue
        key = [r[k] for k in CASE_KEY]
        key[-1] = 1
        peer = keyed.get(tuple(key))
        if peer:
            delta = r["duration"] - peer["duration"]
            bands = [inc.match_calibration(x, directions)[1] for x in (r, peer)]
            layout = matched_launch(r, peer)
            candidate, _ = inc.reciprocal_signature(
                {"compatible_bands": bands[0]}, {"compatible_bands": bands[1]}, delta)
            pages.append(dict(rows=[r["sequence"], peer["sequence"]], cohort=key[:-1], sp_minus_dpc=delta,
                              age_from_observed_close=[r["settled_age"], peer["settled_age"]],
                              launch_intersection=layout, compatible_calibration=bands,
                              calibrated_signature=candidate if all(v is not None for v in layout.values()) else None,
                              first_grant="unresolved"))
    return dict(read_pairs=pairs, reciprocal_pages=pages)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("raw", type=Path)
    p.add_argument("--json", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    args = p.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        reference = [decode_reference(path.read_bytes()) for path in args.reference]
    except (OSError, ValueError) as error:
        p.error(str(error))
    issues = functional(report)
    print(f"DLX1 {report['completed']}/{report['count']} visits, {len(issues)} guard problems")
    for issue in issues[:8]:
        print(issue)
    if args.json:
        report.update(comparisons(report, reference), problems=issues)
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    return bool(issues)


if __name__ == "__main__":
    raise SystemExit(main())
