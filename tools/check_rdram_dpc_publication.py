#!/usr/bin/env python3
"""Decode DIP1 and keep local slots, public register samples and source tags distinct."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdram_incumbent import match_calibration, reciprocal_signature
from check_rdram_post_grant_row import decode as decode_calibration, intersection, qualification, signed

HEADER = Struct(">18I")
ROW = Struct(">IIBBBBHHHH46I")
HEAD = ("magic version count complete flags stride owner end scan line h v control code "
        "offer_pc tap_pc cpu_tap_pc demand_pc").split()
KEYS = "sequence flags visit live swap observer delay gate cut probe".split()
FIELDS = (
    "beam_before beam_at beam_lo beam_hi ri_before ri_after "
    "epoch sp_release sp_done dp_offer dp_done idle_current idle_sp idle_dp "
    "demand_lo demand_hi result prime timeout owner_offer retouch checkpoint "
    "dp_offer_hi dp_negative sp_negative tap_lo tap_hi tap_value "
    "local_value dp_current dp_end dp_status sp_status sp_dram sp_len mi ack "
    "tag_hi tag_lo source_word sham_word errors fullsync_lo fullsync_hi irq_lo irq_hi"
).split()
OBSERVERS = (
    "page", "local_tag", "local_busy", "local_dram", "local_current", "local_end", "local_status",
    "cpu_status", "cpu_dram", "cpu_tag", "source", "sham", "cpu_current", "cpu_end", "cpu_dpc_status",
)
PAGES = (0x1D0000, 0x1D0800)
OLD = 0x69784219
TAG = 0xB921AF64
REWRITE = 0xF3A92E80
MI_SP = 1
MI_DP = 0x20


def relative(r, *fields):
    return [signed(r[k] - r["epoch"]) for k in fields]


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing DIP1 header")
    d = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True), sha256=sha256(raw).hexdigest(), rows=[])
    if (d["magic"], d["version"], d["stride"]) != (0x44495031, 1, ROW.size):
        raise ValueError("Unexpected DIP1 header")
    if d["complete"] > d["count"] or len(raw) != HEADER.size + d["count"] * ROW.size:
        raise ValueError("Unexpected DIP1 length or row count")
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if i == d["complete"]:
            break
        r = dict(zip(KEYS + FIELDS, words, strict=True))
        r["observer"] = OBSERVERS[r["observer"]]
        r.update(source=PAGES[r["swap"]] + 0x2C0, follower=PAGES[1 - r["swap"]] + 0x100,
                 target=PAGES[r["probe"]] + 0x280)
        r["aperture"] = dict(
            owner=relative(r, "owner_offer", "retouch"),
            release=relative(r, "sp_release")[0],
            end=relative(r, "dp_offer", "dp_offer_hi"),
            dpc_done=relative(r, "dp_negative", "dp_done"),
            sp_done=relative(r, "sp_negative", "sp_done"),
            demand=relative(r, "demand_lo", "demand_hi"),
            beam=relative(r, "beam_lo", "beam_hi"),
            cpu_tap=relative(r, "tap_lo", "tap_hi") if r["observer"].startswith("cpu_") or
            r["observer"] in ("source", "sham") else None,
        )
        r["local_slots_from_offer"] = r["cut"] + 5 if r["observer"].startswith("local_") else None
        r["duration"] = signed(r["demand_hi"] - r["demand_lo"])
        rel = r["aperture"]
        r["settled_age"] = rel["demand"][0] - max(rel["dpc_done"][1], rel["sp_done"][1])
        d["rows"].append(r)
    return d


def functional(d):
    bad = []
    if d["flags"] or d["complete"] != d["count"]:
        bad.append(["guest", d["flags"], d["complete"], d["count"]])
    if (d["owner"], d["end"], d["scan"], d["line"], d["h"], d["v"], d["offer_pc"], d["demand_pc"]) != (
        0x1D1080, 0x1D1400, 0x1E0000, 192, 0, 0x03FF0000, 0x1B4, 0x802161C0
    ):
        bad.append(["layout"])
    for i, r in enumerate(d["rows"], 1):
        a = r["aperture"]
        end = r["follower"] + 8
        tag = TAG | r["swap"]
        fresh = REWRITE | r["swap"]
        if (r["sequence"] != i or r["flags"] or r["errors"] or r["timeout"] or r["settled_age"] < 0
                or r["duration"] < 0 or r["dp_current"] != end or r["dp_end"] != end
                or r["dp_status"] & 0x740 or r["sp_status"] & 0xD != 1
                or r["sp_dram"] != r["source"] + 8 or r["mi"] & 0x21 != 1 or r["ack"] & 0x21
                or not r["ri_before"] & r["ri_after"] & 0x20000 or not r["irq_hi"]
                or (r["beam_before"] & 0x3FE, r["beam_at"] & 0x3FE) != (190, 192)
                or r["tag_hi"] not in ((tag, fresh) if r["observer"] == "source" else (tag,))
                or r["tag_lo"] != 0x392ED5C8 | r["swap"]
                or r["source_word"] != (fresh if r["observer"] == "source" else tag)
                or r["sham_word"] != (fresh if r["observer"] == "sham" else OLD)
                or a["cpu_tap"] and (a["cpu_tap"][0] < r["cut"] or a["cpu_tap"][1] < a["cpu_tap"][0])):
            bad.append([i, "guards"])
    return bad


def matched(a, b):
    a, b = a["aperture"], b["aperture"]
    return bool(intersection(a["owner"], b["owner"]) and intersection(a["end"], b["end"])
                and abs(a["release"] - b["release"]) <= 1)


def offer_labels(rows):
    before, near, after = [], [], []
    for r in rows:
        if r["observer"] != "cpu_status":
            continue
        stamp = r["aperture"]["cpu_tap"]
        sigs = r["tap_value"] & 0x180
        if sigs & 0x100:
            after.append((stamp, r["sequence"]))
        elif sigs & 0x80:
            near.append((stamp, r["sequence"]))
        else:
            before.append((stamp, r["sequence"]))
    low = max((s[0] for s, _ in before), default=None)
    high = min((s[1] for s, _ in after), default=None)
    return dict(bracket=[low, high], before=before, between_signals=near, after=after,
                consistent=low is None or high is None or low <= high)


def group(rows, field):
    out = defaultdict(list)
    for r in rows:
        out[tuple(r[k] for k in field)].append(r)
    return out


def summarize(d, references):
    rows = d["rows"]
    cells = group(rows, ("visit", "swap", "delay", "gate", "cut", "live"))
    pairs = []
    for key, batch in sorted(group(rows, ("visit", "swap", "delay", "gate", "cut", "observer")).items()):
        if len(batch) != 2 or {r["live"] for r in batch} != {0, 1}:
            continue
        a, b = sorted(batch, key=lambda r: r["live"])
        aa, bb = [r["aperture"]["cpu_tap"] for r in (a, b)]
        companions = []
        for r in (a, b):
            cell = (r["visit"], r["swap"], r["delay"], r["gate"], r["cut"], r["live"])
            for c in cells[cell]:
                if c["observer"] == r["observer"] or not matched(r, c):
                    continue
                ca = c["aperture"]["cpu_tap"]
                ra = r["aperture"]["cpu_tap"]
                if ca is not None and ra is not None and not intersection(ca, ra):
                    continue
                value = c["local_value"] if c["observer"].startswith("local_") else c["tap_value"]
                companions.append([r["live"], c["observer"], c["sequence"], value])
        pairs.append(dict(key=key, quiet=a["sequence"], live=b["sequence"], matched=matched(a, b),
                          cpu_overlap=intersection(aa, bb) if aa and bb else None,
                          beam_overlap=intersection(a["aperture"]["beam"], b["aperture"]["beam"]),
                          initial_refresh_equal=a["ri_before"] == b["ri_before"],
                          values=[r["local_value"] if key[-1].startswith("local_") else r["tap_value"]
                                  for r in (a, b)],
                          captured=[a["tag_hi"], b["tag_hi"]], companions=companions))

    known = [item["directions"] for item in qualification(references) if item["qualified"]
             and item["pair"] == 0 and item["age"] == 340]
    local_cells = group([r for r in rows if r["observer"].startswith("local_")],
                        ("visit", "swap", "delay", "gate", "live"))
    pages = []
    for key, pair in group([r for r in rows if r["observer"] == "page"],
                           ("visit", "swap", "delay", "gate", "live")).items():
        if len(pair) != 2:
            continue
        p, q = sorted(pair, key=lambda r: r["probe"] != r["swap"])
        delta = p["duration"] - q["duration"]
        a, b = [dict(compatible_bands=match_calibration(r, known[0] if known else ())[1])
                for r in (p, q)]
        sig, limits = reciprocal_signature(a, b, delta)
        witnessed = []
        for slot_key, cuts in group(local_cells.get(key, ()), ("cut",)).items():
            applicable = {r["observer"]: r for r in cuts if matched(p, r) and matched(q, r)}
            needed = {"local_tag", "local_busy", "local_current", "local_status", "local_end"}
            if not needed <= applicable.keys():
                continue
            values = {k: applicable[k]["local_value"] for k in needed}
            if (key[-1] and values["local_busy"] == 1 and values["local_tag"] == OLD
                    and d["owner"] <= values["local_current"] < d["end"]
                    and values["local_status"] & 0x600 == 0x600
                    and values["local_end"] in (d["end"], p["follower"] + 8)):
                witnessed.append(dict(cut=slot_key[0], sequences={k: applicable[k]["sequence"]
                                                                 for k in sorted(needed)}, values=values))
        pages.append(dict(key=key, sequences=[p["sequence"], q["sequence"]], matched=matched(p, q),
                          sp_page_minus_dpc_page=delta, timing_signature=sig, bands=limits, pending_witness=witnessed,
                          age_from_last_observation=[p["settled_age"], q["settled_age"]]))
    write_controls = []
    for k, pair in group([r for r in rows if r["observer"] in ("source", "sham")],
                         ("visit", "swap", "delay", "gate", "cut", "live")).items():
        if len(pair) != 2:
            continue
        write, sham = sorted(pair, key=lambda r: r["observer"] != "source")
        write_controls.append(dict(key=k, rows=[write["sequence"], sham["sequence"]],
                                   matched=matched(write, sham), cpu_overlap=intersection(
                                       write["aperture"]["cpu_tap"], sham["aperture"]["cpu_tap"]),
                                   captured=[write["tag_hi"], sham["tag_hi"]]))
    offers = [dict(key=k, **offer_labels(r)) for k, r in
              group([r for r in rows if r["observer"] == "cpu_status"],
                    ("visit", "swap", "delay", "gate", "live")).items()]
    return dict(d, comparisons=pairs, page_pairs=pages, offer_witnesses=offers,
                source_controls=write_controls)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    d = decode(args.packet.read_bytes())
    errors = functional(d)
    refs = [decode_calibration(p.read_bytes()) for p in args.reference]
    print(json.dumps(dict(summarize(d, refs) if args.summary else d, issues=errors), indent=2))
    return bool(args.check and errors)


if __name__ == "__main__":
    raise SystemExit(main())
