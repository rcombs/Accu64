#!/usr/bin/env python3
"""Decode SRA1 destination races and one-shot color publication cuts."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import interval, shared, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s31I")
ROW = Struct(">40I")
FOLLOW_ROW = Struct(">43I")
HEAD = """magic version count complete flags stride per_visit command end color depth texture scan
code bytes offer_pc store_pc live pitch height x first_row vi_control vi_origin vi_width vi_vsync
h_start v_start x_scale y_scale narrow wide""".split()
FIELDS = """visit shape marker kind gate flags ri_pre ri_post vi_post sp_pre sp_post pc_pre pc_post
beam_prior beam edge_lo edge_hi offer_lo offer_hi prior_lo prior_value prior_hi
sample_lo sample_value sample_hi post_sync done start end current status pending ack
value neighbor command_hash color_hash stable_hash depth_hash painted""".split()
FOLLOW_FIELDS = [*FIELDS[:25], "follow_lo", "follow_value", "follow_hi", *FIELDS[25:]]
KINDS = ("dry", "early", "late", "terminal", "irq", "store", "read", "store-read")
BACKGROUND = 0x296B296B
REPLACEMENT = 0x03FF03FF


def decode(raw):
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if (info["id"], info["raw_magic"], info["status"]) != (1598, "SRA1", 0):
            raise ValueError("expected an SRA1 scope mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated SRA1 header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if p["magic"] != b"SRA1" or p["version"] not in (1, 2):
        raise ValueError("unexpected SRA1 layout")
    row, fields = (FOLLOW_ROW, FOLLOW_FIELDS) if p["version"] == 2 else (ROW, FIELDS)
    if (not p["per_visit"] or not p["per_visit"] <= p["count"] <= 2 * p["per_visit"]
            or p["complete"] > p["count"] or p["stride"] != row.size
            or len(raw) != HEADER.size + row.size * p["complete"]):
        raise ValueError("unexpected SRA1 packet length")
    p["magic"] = "SRA1"
    p["rows"] = rows = []
    for i, words in enumerate(row.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(fields, words, strict=True))
        if (r["visit"] != i // p["per_visit"] or r["shape"] > 1 or r["marker"] > 2 or r["kind"] >= len(KINDS)):
            raise ValueError(f"incorrect SRA1 schedule at row {i}")
        r["sequence"] = i
        r["observer"] = KINDS[r["kind"]]
        r["width"] = p["wide" if r["shape"] else "narrow"]
        r["line"] = p["first_row"] + r["marker"]
        r["address"] = p["color"] + 2 * (p["pitch"] * r["line"] + p["x"])
        if r["beam"]:
            r["launch_age"] = interval(r["offer_lo"], r["offer_hi"], r["edge_lo"], r["edge_hi"])
        if r["sample_hi"]:
            r["sample_age"] = interval(r["sample_lo"], r["sample_hi"], r["offer_lo"], r["offer_hi"])
            if r["post_sync"]:
                r["post_sync_age"] = interval(r["post_sync"], r["post_sync"], r["offer_lo"], r["offer_hi"])
            if r.get("follow_hi"):
                r["readback_age"] = interval(r["follow_lo"], r["follow_hi"], r["offer_lo"], r["offer_hi"])
            if r["observer"] in ("terminal", "irq"):
                before = r["prior_lo"] if r["prior_hi"] else r["offer_lo"]
                r["event_age"] = [max(0, signed(before, r["offer_hi"])), r["sample_age"][1]]
                r["left_censored"] = not r["prior_hi"]
        rows.append(r)
    return p


def transition(rows, left, right, bracket):
    before = [r for r in rows if r.get("class") == left and bracket in r]
    after = [r for r in rows if r.get("class") == right and bracket in r]
    lower = max(before, key=lambda r: r[bracket][0], default=None)
    upper = min(after, key=lambda r: r[bracket][1], default=None)
    limits = [lower[bracket][0] if lower else None, upper[bracket][1] if upper else None]
    matching = shared(*(r["launch_age"] for r in (lower, upper) if r)) if lower or upper else None
    return dict(interval=limits, witnesses=[r["sequence"] if r else None for r in (lower, upper)],
                launch_overlap=matching, inverted=bool(lower and upper and limits[0] > limits[1]))


def compare(packet):
    groups = defaultdict(list)
    for r in packet["rows"]:
        if not r["flags"] and "launch_age" in r and r["observer"] not in ("terminal", "irq"):
            groups[r["visit"], r["width"], r["line"]].append(r)
    for (visit, width, line), rows in groups.items():
        reference = {r["observer"]: r["value"] for r in rows if r["observer"] in ("dry", "early", "late")}
        if packet["count"] == packet["per_visit"]:
            reference.update(("dry", r["value"]) for r in rows if r["observer"] == "read")
        if not {"early", "dry"} <= reference.keys() or reference["early"] == reference["dry"]:
            yield dict(visit=visit, width=width, line=line, reference=reference)
            continue
        late_control = reference.get("late")
        reference["late"] = REPLACEMENT
        stores = [r for r in rows if r["observer"] in ("store", "late") or
                  r["observer"] == "early" and r["post_sync"]]
        reads = [r for r in rows if r["observer"] == "read"]
        for r in stores:
            r["class"] = next((name for name, value in reference.items() if r["value"] == value), "other")
        for r in reads:
            r["class"] = {BACKGROUND: "background", reference["dry"]: "published"}.get(r["sample_value"], "other")
        # These crossovers are in the CPU issue/return coordinate.
        # The independent read bounds publication in its own aperture.
        fetch = transition(stores, "early", "dry", "sample_age")
        writeback = transition(stores, "dry", "late", "sample_age")
        publication = transition(reads, "background", "published", "sample_age")
        yield dict(visit=visit, width=width, line=line, reference=reference, late_control=late_control, effective_fetch=fetch,
                   effective_writeback=writeback, publication=publication,
                   readbacks=[dict(sequence=r["sequence"], store=r["sample_age"], read=r.get("readback_age"),
                                   value=r.get("follow_value"), final=r["value"],
                                   plain=[s["sequence"] for s in stores if s["gate"] == r["gate"]])
                              for r in rows if r["observer"] == "store-read"],
                   other=[r["sequence"] for r in stores + reads if r["class"] == "other"])


def check(p):
    if p["flags"] or p["complete"] != p["count"]:
        failures = [(r["sequence"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise ValueError(f"guest flags {p['flags']:#x}, {p['complete']}/{p['count']} complete, rows {failures}")
    if p["count"] == 2 * p["per_visit"]:
        def identity(r):
            return r["shape"], r["marker"], r["observer"], r["gate"]

        first, last = p["rows"][:p["per_visit"]], p["rows"][p["per_visit"]:]
        if [identity(r) for r in first] != [identity(r) for r in reversed(last)]:
            raise ValueError("nonreciprocal SRA1 visit order")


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
        p["windows"] = list(compare(p))
        p["devices"] = [dict(visit=r["visit"], width=r["width"], observer=r["observer"],
                             age=r.get("event_age"), left_censored=r.get("left_censored"))
                        for r in p["rows"] if r["observer"] in ("terminal", "irq")]
        if not args.rows:
            del p["rows"]
        output[str(path)] = p
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
