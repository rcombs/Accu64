#!/usr/bin/env python3
"""Decode PRD1 refresh-edge PI DMA and isolated final-word apertures."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s28I")
ROW = Struct(">39I2i9I")
HEAD = """magic version stride expected complete flags profile elapsed
asset page_base destination page_bytes break_at lat pwd pgs rls code code_bytes offer_pc poll_pc tap_pc
vi_control h_start current ri_before ri_after entry_status entry_mi""".split()
FIELDS = """visit bank page bytes lead tap_age flags cart dram status_before mi_before
clock_lead length clock_bank tap_address clock_age
prior_lo prior_hi prior_ri anchor_lo anchor_hi anchor_ri phase0 phase1 issue_lo issue_hi
irq_lo irq_hi irq_mi post_lo post_hi post_ri follow_lo follow_hi follow_ri tap_lo tap_hi tap_data done
edge_lo edge_hi expected_word cart_after dram_after status_after mi_after mi_acked mismatches guards hash""".split()
LEADS = (560, 1520, 1584, 1616, 1640, 1664, 1688, 1720, 1800)
COMPACT = (560, 1616, 1664, 1720)
TAPS = (1296, 1312, 1328, 1344, 1360, 1392)
BANK_COUNT = 2979
RELEASE_LEADS = (1616, 1640, 1664)
RELEASE_TAPS = (1268, *range(1280, 1353, 4), 1392)
POISON = 0x2D7E2D7E


def schedule(profile):
    if profile in (5, 6):
        cells = []
        for lead in RELEASE_LEADS:
            cells.extend((1, size, lead, 0, 0) for size in (128, 136))
            cells.extend((1, size, lead, tap, offset) for tap in RELEASE_TAPS
                         for size, offset in ((128, 132), (136, 132), (136, 140)))
    elif profile in (3, 4):
        cells = [(1, 136, lead, tap, 132) for lead in LEADS[3:6] for tap in TAPS]
    elif profile in (0, 1, 2):
        cells = [(page, size, lead, 0, 0) for page in (0, 1) for size in (128, 136)
                 for lead in (LEADS if profile else COMPACT)]
    else:
        raise ValueError(f"unknown PRD1 parameter {profile}")
    banked = [(bank, *cell) for bank in (0, 1) for cell in cells]
    for visit in (0, 1):
        reverse = (visit != 0) ^ (profile in (2, 4, 6))
        yield from ((visit, *cell) for cell in (reversed(banked) if reverse else banked))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["raw_magic"]) != (2513, "PRD1"):
            raise ValueError("expected a PRD1 scope mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PRD1 header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"]) != (b"PRD1", 1, ROW.size):
        raise ValueError("unexpected PRD1 layout")
    expected = list(schedule(p["profile"]))
    if (p["expected"] != len(expected) or p["complete"] > p["expected"]
            or len(raw) != HEADER.size + p["complete"] * ROW.size
            or mailbox is not None and mailbox["parameter"] != p["profile"]):
        raise ValueError("incorrect PRD1 row count or size")
    p["magic"] = "PRD1"
    p["mailbox"] = mailbox
    p["rows"] = rows = []
    keys = ("visit", "bank", "page", "bytes", "lead", "tap_age")
    for i, vals in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(FIELDS, vals, strict=True))
        if tuple(r[k] for k in keys) != expected[i][:-1]:
            raise ValueError(f"incorrect PRD1 schedule at row {i}")
        r["sequence"] = i
        r["reverse"] = bool(r["visit"]) ^ (p["profile"] in (2, 4, 6))
        r["tap_offset"] = expected[i][-1]
        if r["irq_mi"] & 0x10:
            r["count_phase"] = [signed(r["phase1"], r["phase0"]), signed(r["issue_lo"], r["phase1"])]
            r["prior_periods"] = (signed(r["anchor_hi"], r["prior_hi"]) + BANK_COUNT // 2) // BANK_COUNT
            r["follow_periods"] = (signed(r["follow_hi"], r["anchor_hi"]) + BANK_COUNT // 2) // BANK_COUNT
            r["edge_observation"] = "direct" if r["follow_periods"] == 1 else "projected"
            r["irq_age"] = interval(r["irq_lo"], r["irq_hi"], r["issue_lo"], r["issue_hi"])
            r["launch_from_anchor"] = interval(r["issue_lo"], r["issue_hi"], r["anchor_lo"], r["anchor_hi"])
            r["edge_age"] = [r["edge_lo"] - ((r["issue_hi"] - r["issue_lo"]) & 0xFFFFFFFF), r["edge_hi"]]
            r["irq_minus_edge"] = delta(
                interval(r["irq_lo"], r["irq_hi"], r["issue_lo"], r["issue_lo"]),
                [r["edge_lo"], r["edge_hi"]],
            )
            # +1318 is a native trace projection, not a measured PI grant.
            r["projected_drain_minus_edge"] = delta([1318, 1318], r["edge_age"])
        if r["tap_age"] and r["tap_hi"]:
            r["tap_interval"] = interval(r["tap_lo"], r["tap_hi"], r["issue_lo"], r["issue_hi"])
            r["tap_duration"] = signed(r["tap_hi"], r["tap_lo"])
            r["publication"] = ("old" if r["tap_data"] == POISON else
                                "new" if r["tap_data"] == r["expected_word"] else "mixed")
            if r["irq_mi"] & 0x10:
                r["mi_sample_after_tap"] = signed(r["irq_hi"], r["tap_hi"])
        rows.append(r)
    return p


def comparisons(p):
    raw = {(r["visit"], r["bank"], r["page"], r["bytes"], r["lead"]): r
           for r in p["rows"] if not r["flags"] and not r["tap_age"] and "irq_age" in r}
    for (visit, bank, page, size, lead), r in raw.items():
        partners = []
        if size == 136:
            partners.append(("last_eight_bytes", page, 128, lead))
        if page:
            partners.append(("cartridge_page_crossing", 0, size, lead))
        if lead != 560:
            partners.append(("relative_to_far_edge", page, size, 560))
        for kind, other_page, other_size, other_lead in partners:
            q = raw.get((visit, bank, other_page, other_size, other_lead))
            if q is not None:
                yield dict(kind=kind, witnesses=[r["sequence"], q["sequence"]],
                           next_edges=[r["edge_age"], q["edge_age"]],
                           difference=delta(r["irq_age"], q["irq_age"]))


def publication(p):
    groups = defaultdict(list)
    for r in p["rows"]:
        if not r["flags"] and "publication" in r and r["tap_offset"] == r["bytes"] - 4:
            groups[r["visit"], r["bank"], r["lead"]].append(r)
    for (visit, bank, lead), rows in groups.items():
        old = max((r for r in rows if r["publication"] == "old"),
                  key=lambda r: r["tap_interval"][0], default=None)
        new = min((r for r in rows if r["publication"] == "new"),
                  key=lambda r: r["tap_interval"][1], default=None)
        yield dict(visit=visit, bank=bank, lead=lead,
                   lower=old["tap_interval"][0] if old else None,
                   upper=new["tap_interval"][1] if new else None,
                   witnesses=[r["sequence"] if r else None for r in (old, new)],
                   mixed=[r["sequence"] for r in rows if r["publication"] == "mixed"])


def release_pairs(p):
    if p["profile"] not in (5, 6):
        return
    groups = defaultdict(dict)
    for r in p["rows"]:
        if "irq_age" in r and (not r["tap_age"] or "tap_duration" in r):
            key = (r["visit"], r["bank"], r["lead"], r["tap_age"])
            groups[key][r["bytes"], r["tap_offset"]] = r
    for (visit, bank, lead, age), rows in groups.items():
        short, long, clean = ((128, 132), (136, 132), (136, 140)) if age else ((128, 0), (136, 0), None)
        if short not in rows or long not in rows or (clean and clean not in rows):
            continue
        pair = [rows[short], rows[long]]
        if clean:
            pair.append(rows[clean])
        apertures = [r["edge_age"] for r in pair]
        lower, upper = max(lo for lo, _ in apertures), min(hi for _, hi in apertures)
        yield dict(visit=visit, bank=bank, lead=lead, age=age, witnesses=[r["sequence"] for r in pair],
                   edge_intersection=[lower, upper] if lower <= upper else None,
                   count_phases=[r["count_phase"] for r in pair],
                   durations=[r["tap_duration"] for r in pair] if age else [],
                   publication=pair[1].get("publication"))


def first_release_reads(p):
    groups = defaultdict(list)
    for sample in release_pairs(p):
        if sample["age"]:
            key = (sample["visit"], sample["bank"], sample["lead"])
            groups[key].append([p["rows"][i] for i in sample["witnesses"]])
    for (visit, bank, lead), samples in groups.items():
        ordered = sorted(samples, key=lambda rows: rows[0]["tap_age"])
        first_delayed = [next((rows[arm]["sequence"] for rows in ordered if rows[arm]["tap_duration"] > 18), None)
                         for arm in range(3)]
        first_long = [next((rows[arm]["sequence"] for rows in ordered if rows[arm]["tap_duration"] >= 30), None)
                      for arm in range(3)]
        first_new = next((rows[1]["sequence"] for rows in ordered if rows[1]["publication"] == "new"), None)
        yield dict(visit=visit, bank=bank, lead=lead, first_delayed=first_delayed,
                   first_at_least_30_count=first_long, first_new=first_new)


def check(p):
    if (p["flags"] or p["complete"] != p["expected"] or p["mailbox"] and p["mailbox"]["status"]):
        bad = [(r["sequence"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise ValueError(f"guest flags {p['flags']:#x}, {p['complete']}/{p['expected']} complete, rows {bad[:20]}")
    if ([p[n] for n in ("lat", "pwd", "pgs", "rls")] != [0x40, 0x12, 7, 3]
            or (p["page_bytes"], p["break_at"]) != (512, 64) or p["vi_control"] & 3 or p["h_start"]
            or p["page_base"] % 512 or p["destination"] % 512 or p["poll_pc"] % 32
            or not all(p["code"] <= p[name] < p["code"] + p["code_bytes"]
                       for name in ("offer_pc", "poll_pc", "tap_pc"))
            or not all(p[name] & 0x20000 for name in ("ri_before", "ri_after"))):
        raise ValueError("incorrect PRD1 PI domain, geometry, VI or RI setup")
    for r in p["rows"]:
        if (r["cart"] != p["page_base"] + (448 if r["page"] else 0) or r["dram"] != p["destination"]
                or r["cart_after"] != r["cart"] + r["bytes"] or r["dram_after"] != r["dram"] + r["bytes"]
                or r["mismatches"] or r["guards"] or r["mi_acked"] & 0x10 or "irq_age" not in r
                or not r["done"] or r["clock_bank"] != r["bank"] << 16 or r["edge_lo"] > r["edge_hi"]
                or r["tap_age"] and ("tap_duration" not in r
                                     or r["tap_address"] != 0xA0000000 + r["dram"] + r["tap_offset"])):
            raise ValueError(f"unexpected physical witnesses in PRD1 row {r['sequence']}")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    if args.check:
        check(result)
    result["comparisons"] = list(comparisons(result))
    result["publication"] = list(publication(result))
    if result["profile"] in (5, 6):
        result["release_pairs"] = list(release_pairs(result))
        result["release_onsets"] = list(first_release_reads(result))
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
