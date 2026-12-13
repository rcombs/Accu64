#!/usr/bin/env python3
"""Decode the DSE1 pre-release START and empty-END crossover."""

import argparse
from collections import Counter
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

import check_rdram_dpc_ready as ready
from check_rdram_post_grant_row import difference, intersection, signed
import check_sp_cursor_aperture as cursor


MAGIC = 0x44534531
DSA1 = 0x44534131
EXTRA = Struct(">8I")
OFFERS = ("neither", "start", "end", "start+end")
CPU_CUTS = (196, 198, 200, 252)
MARKER_CUTS = (184, 198, 216)
SLOTS = (1, 2, 7)
KEY = ("visit", "swap", "placement", "cut", "observe", "direction")
EXPECTED = {
    (v, s, p, c, observe, slot)
    for v, s, p in product(range(2), range(2), ("separate", "shared"))
    for c, observe, slot in (
        *product(CPU_CUTS, ("cpu_dependent", "cpu_dry"), (0,)),
        *product(MARKER_CUTS, ("rsp_dram", "rsp_dry"), SLOTS),
    )
}


def decode(raw):
    if len(raw) < ready.HEADER.size:
        raise ValueError("Missing DSE1 header")
    header = list(ready.HEADER.unpack_from(raw))
    stride = ready.ROW.size + EXTRA.size
    count, completed = header[2:4]
    if ((header[0], header[1], header[5]) != (MAGIC, 1, stride)
            or completed > count or len(raw) != ready.HEADER.size + count * stride):
        raise ValueError("Unexpected DSE1 format or length")
    header[0] = DSA1
    header[5] = ready.ROW.size
    prefix = ready.HEADER.pack(*header)
    offsets = range(ready.HEADER.size, len(raw), stride)
    report = cursor.decode(prefix + b"".join(raw[i:i + ready.ROW.size] for i in offsets))
    report.update(magic=MAGIC, stride=stride, sha256=sha256(raw).hexdigest())
    for row, offset in zip(report["rows"], offsets):
        a, b, c, d, e, f, offers, status = EXTRA.unpack_from(raw, offset + ready.ROW.size)
        if offers >= len(OFFERS):
            raise ValueError(f"Unknown early offer mask {offers}")
        row.update(offers=OFFERS[offers], offers_mask=offers, setup_status=status,
                   setup_lo=a, setup_hi=b, pre_release_slot_lo=c, pre_release_slot_hi=d,
                   safe_drain_lo=e, safe_drain_hi=f)
        stamps = row["aperture"]
        for label, lo, hi in (("setup", a, b), ("pre_release_slot", c, d), ("safe_drain", e, f)):
            stamps[label] = [signed(t - row["epoch"]) for t in (lo, hi)]
        row["setup_start"] = stamps["setup"] if offers & 1 else None
        row["empty_end"] = stamps["pre_release_slot"] if offers & 2 else None
        row["release_from_beam"] = difference(stamps["release"], stamps["beam"])
        row["opening_from_release"] = difference([stamps["tap"][0]] * 2, stamps["release"])
        row["closing_from_release"] = difference([stamps["tap"][1]] * 2, stamps["release"])
        row["start_after_tap"] = stamps["start"][0] - stamps["tap"][1]
        row["end_after_tap"] = stamps["end"][0] - stamps["tap"][1]
    return report


def functional(report):
    problems = []
    if report["count"] != len(OFFERS) * len(EXPECTED):
        problems.append(("unexpected visit count", report["count"]))
    for offer in OFFERS:
        rows = [r for r in report["rows"] if r["offers"] == offer]
        keys = Counter(tuple(r[k] for k in KEY) for r in rows)
        if keys.keys() != EXPECTED or any(n != 1 for n in keys.values()):
            problems.append((offer, "incomplete or duplicate cohort"))
        problems.extend(cursor.functional(dict(report, rows=rows, count=len(EXPECTED), completed=len(rows))))
    for row in report["rows"]:
        a = row["aperture"]
        stamps = [t for name in ("setup", "pre_release_slot", "release", "tap", "safe_drain", "start", "end")
                  for t in a[name]]
        if (stamps != sorted(stamps)
                or row["setup_status"] & 0x740 != (0x400 if row["offers_mask"] & 1 else 0)):
            problems.append((row["sequence"], "setup, read or safe later-offer ordering"))
    return problems


def comparisons(report):
    grouped = ready.group(report["rows"], KEY)
    fields = ("release_from_beam", "opening_from_release", "closing_from_release")
    out = []
    for key, rows in sorted(grouped.items()):
        treatments = {r["offers"]: r for r in rows}
        for control, measured in ((0, 1), (0, 2), (1, 3), (2, 3), (0, 3)):
            a, b = treatments.get(OFFERS[control]), treatments.get(OFFERS[measured])
            if a is None or b is None:
                continue
            out.append(dict(zip(KEY, key, strict=True),
                            treatment=[a["offers"], b["offers"]],
                            rows=[a["sequence"], b["sequence"]],
                            outcomes=[a.get("rsp_cursor", a["state"]), b.get("rsp_cursor", b["state"])],
                            markers=[a["state"], b["state"]] if a["direction"] else None,
                            width_delta=b["tap_width"] - a["tap_width"],
                            shifts={f: difference(b[f], a[f]) for f in fields},
                            intersect={f: intersection(a[f], b[f]) for f in fields},
                            same_ri=a["ri_before"] == b["ri_before"]))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path, help="write raw decoded visits and signed paired comparisons")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    problems = functional(result)
    if args.json:
        args.json.write_text(json.dumps(dict(result, comparisons=comparisons(result), problems=problems), indent=2) + "\n")
    print(f"DSE1 {result['completed']}/{result['count']} visits, {len(problems)} guard problems")
    for problem in problems[:10]:
        print(problem)
    return bool(problems)


if __name__ == "__main__":
    raise SystemExit(main())
