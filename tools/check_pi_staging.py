#!/usr/bin/env python3
"""Decode PIB1 fixed-page PI DMA timing and one-shot RDRAM publication."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s35I")
ROW = Struct(">49I")
ROW_WITH_REFRESH = Struct(">51I")
HEAD = """magic version count complete flags stride per_visit asset page_base destination page_bytes break_at
lat pwd pgs rls code bytes issue_pc poll_pc tap_pc live epoch step first
sp dp ai_len ai_status si ri_before ri_after vi_control h_start current unexpected""".split()
FIELDS = """visit page shift bytes probe failed dram_before cart_before status_before mi_before
gate length tap_age tap_address phase0 phase1 issue_lo issue_hi busy raw_lo raw_hi raw_mi
tap_before mi_before_tap tap_issue tap_data tap_return mi_after_tap tap_after
expected status_irq cause_irq dram_irq cart_irq enable callback posted taken callbacks callback_status callback_mi
status_after mi_after cause_after dram_after cart_after mismatches guards hash""".split()


def decode(raw):
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1599, 0, 0, "PIB1"):
            raise ValueError("expected a PIB1 scope mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PIB1 header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    layouts = {1: (ROW, FIELDS), 2: (ROW_WITH_REFRESH, FIELDS + ["refresh_lo", "refresh_hi"])}
    if p["magic"] != b"PIB1" or p["version"] not in layouts:
        raise ValueError("unexpected PIB1 layout")
    row, fields = layouts[p["version"]]
    if p["stride"] != row.size:
        raise ValueError("unexpected PIB1 row stride")
    if (not p["per_visit"] or p["count"] != 2 * p["per_visit"] or p["complete"] > p["count"]
            or len(raw) != HEADER.size + row.size * p["complete"]):
        raise ValueError("incorrect PIB1 row count or size")
    if p["version"] == 2:
        p["refresh_lead"] = p.pop("step")
        p.pop("first")
    p["magic"] = "PIB1"
    p["rows"] = rows = []
    for i, vals in enumerate(row.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(fields, vals, strict=True))
        if (r["visit"] != i // p["per_visit"] or r["page"] not in (0, 1) or r["shift"] not in (0, 8)
                or r["bytes"] not in (120, 128, 136) or (r["tap_age"] and r["probe"] >= r["bytes"] - 3)):
            raise ValueError(f"incorrect PIB1 schedule at row {i}")
        r["sequence"] = i
        if r["issue_hi"]:
            r["opening"] = interval(r["issue_lo"], r["issue_hi"], r["gate"], r["gate"])
            r["issue_mod3"] = r["opening"][0] % 3
            r["count_phase"] = [signed(r["phase1"], r["phase0"]), signed(r["issue_lo"], r["phase1"])]
            if p["version"] == 2:
                r["issue_from_refresh"] = interval(r["issue_lo"], r["issue_hi"], r["refresh_lo"], r["refresh_hi"])
        if r["raw_mi"] & 0x10:
            r["irq_age"] = interval(r["raw_lo"], r["raw_hi"], r["issue_lo"], r["issue_hi"])
        if r["posted"]:
            r["software_age"] = interval(r["callback"], r["taken"], r["enable"], r["enable"])
        if r["tap_return"]:
            r["tap_interval"] = interval(r["tap_issue"], r["tap_return"], r["issue_lo"], r["issue_hi"])
            word = r["tap_data"]
            r["publication"] = "new" if word == r["expected"] else "old" if word == 0x2D7E2D7E else "mixed"
        rows.append(r)
    return p


def compare(p):
    raw = {(r["visit"], r["page"], r["shift"], r["bytes"]): r for r in p["rows"]
           if not r["failed"] and not r["tap_age"] and "irq_age" in r}
    for (visit, page, shift, length), r in raw.items():
        partners = ((page, shift, length - 8, "additional_8_bytes"),
                    (page, 0, length, "shift_minus_aligned") if shift else None,
                    (0, shift, length, "crossing_minus_single_page") if page else None)
        for item in partners:
            if item is None:
                continue
            other_page, other_shift, other_length, kind = item
            q = raw.get((visit, other_page, other_shift, other_length))
            if q is not None:
                yield dict(kind=kind, visit=visit, page=page, shift=shift, length=length,
                           witnesses=[r["sequence"], q["sequence"]], launch=shared(r["opening"], q["opening"]),
                           same_issue_mod3=r["issue_mod3"] == q["issue_mod3"],
                           same_count_phase=r["count_phase"] == q["count_phase"],
                           difference=delta(r["irq_age"], q["irq_age"]))
        if length == 136 and all((visit, page, shift, n) in raw for n in (120, 128)):
            low, mid = (raw[visit, page, shift, n] for n in (120, 128))
            a, b, c = r["irq_age"], mid["irq_age"], low["irq_age"]
            yield dict(kind="change_in_increment", visit=visit, page=page, shift=shift, length=length,
                       witnesses=[low["sequence"], mid["sequence"], r["sequence"]],
                       launch=shared(low["opening"], mid["opening"], r["opening"]),
                       difference=[a[0] + c[0] - 2 * b[1], a[1] + c[1] - 2 * b[0]])


def publication_windows(p):
    groups = defaultdict(list)
    for r in p["rows"]:
        if not r["failed"] and "publication" in r:
            groups[r["visit"], r["page"], r["shift"], r["probe"]].append(r)
    for (visit, page, shift, probe), rows in groups.items():
        clear = max((r for r in rows if r["publication"] == "old"), key=lambda r: r["tap_interval"][0], default=None)
        visible = min((r for r in rows if r["publication"] == "new"), key=lambda r: r["tap_interval"][1], default=None)
        yield dict(visit=visit, page=page, shift=shift, probe=probe,
                   address=p["destination"] + shift + probe,
                   publication=[clear["tap_interval"][0] if clear else None, visible["tap_interval"][1] if visible else None],
                   witnesses=[r["sequence"] if r else None for r in (clear, visible)],
                   launch=shared(*(r["opening"] for r in (clear, visible) if r)) if clear or visible else None,
                   partial=[r["sequence"] for r in rows if r["publication"] == "mixed"])


def compare_publication(windows):
    lookup = {(w["visit"], w["page"], w["shift"], w["probe"]): w for w in windows}
    for w in windows:
        if not w["shift"]:
            continue
        same_offset = w["probe"] == 128
        reference_probe = w["probe"] if same_offset else w["probe"] + w["shift"]
        other = lookup.get((w["visit"], w["page"], 0, reference_probe))
        if other is not None:
            a, b = w["publication"], other["publication"]
            launch = shared(w["launch"], other["launch"]) if w["launch"] and other["launch"] else None
            yield dict(kind="same_transfer_offset" if same_offset else "same_physical_word", visit=w["visit"],
                       page=w["page"], address=w["address"], reference_address=other["address"], launch=launch,
                       difference=[a[0] - b[1] if a[0] is not None and b[1] is not None else None,
                                   a[1] - b[0] if a[1] is not None and b[0] is not None else None])


def check(p):
    if p["flags"] or p["complete"] != p["count"]:
        bad = [(r["sequence"], hex(r["failed"])) for r in p["rows"] if r["failed"]]
        raise ValueError(f"guest flags {p['flags']:#x}, {p['complete']}/{p['count']} complete, rows {bad[:20]}")
    if ([p[n] for n in ("lat", "pwd", "pgs", "rls")] != [0x40, 0x12, 7, 3] or p["page_bytes"] != 512
            or p["page_base"] % 512 or p["destination"] % 512 or p["vi_control"] & 3 or p["h_start"]):
        raise ValueError("unexpected PI domain, geometry or VI setup")

    def identity(r):
        return r["page"], r["shift"], r["bytes"], r["probe"], r["tap_age"]

    first, last = p["rows"][:p["per_visit"]], p["rows"][p["per_visit"]:]
    if [identity(r) for r in first] != [identity(r) for r in reversed(last)]:
        raise ValueError("nonreciprocal PIB1 visit order")
    for r in p["rows"]:
        cart = p["page_base"] + (p["page_bytes"] - p["break_at"] if r["page"] else 0)
        pages = (cart + r["bytes"] - 1) // p["page_bytes"] - cart // p["page_bytes"] + 1
        if (pages, cart, p["destination"] + r["shift"]) != (r["page"] + 1, r["cart_before"], r["dram_before"]):
            raise ValueError(f"incorrect PI geometry at row {r['sequence']}")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    output = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check:
            check(p)
        p["windows"] = list(publication_windows(p))
        p["contrasts"] = list(compare(p))
        p["publication_contrasts"] = list(compare_publication(p["windows"]))
        if not args.rows:
            del p["rows"]
        output[str(path)] = p
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
