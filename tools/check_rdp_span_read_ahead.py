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
HORIZONTAL_ROW = Struct(">48I")
HORIZONTAL_REFERENCES = Struct(">6913I")
HEAD = """magic version count complete flags stride per_visit command end color depth texture scan
code bytes offer_pc store_pc live pitch height x first_row vi_control vi_origin vi_width vi_vsync
h_start v_start x_scale y_scale narrow wide""".split()
FIELDS = """visit shape marker kind gate flags ri_pre ri_post vi_post sp_pre sp_post pc_pre pc_post
beam_prior beam edge_lo edge_hi offer_lo offer_hi prior_lo prior_value prior_hi
sample_lo sample_value sample_hi post_sync done start end current status pending ack
value neighbor command_hash color_hash stable_hash depth_hash painted""".split()
FOLLOW_FIELDS = [*FIELDS[:25], "follow_lo", "follow_value", "follow_hi", *FIELDS[25:]]
HORIZONTAL_FIELDS = [*FOLLOW_FIELDS, "left_neighbor", "guard_color_before", "guard_color_after",
                     "guard_depth_before", "guard_depth_after"]
KINDS = ("dry", "early", "late", "terminal", "irq", "store", "read", "store-read")
BACKGROUND = 0x296B296B
REPLACEMENT = 0x03FF03FF


def decode(raw):
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if info["id"] != 1598 or info["raw_magic"] not in ("SRA1", "SRA2") or info["status"]:
            raise ValueError("expected an SRA1 or SRA2 scope mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated SRA1 header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    horizontal = p["magic"] == b"SRA2"
    if p["magic"] not in (b"SRA1", b"SRA2") or p["version"] not in (1, 2):
        raise ValueError("unexpected SRA layout")
    row, fields = (FOLLOW_ROW, FOLLOW_FIELDS) if p["version"] == 2 else (ROW, FIELDS)
    preamble = 3 if horizontal else 0
    if horizontal:
        row, fields = HORIZONTAL_ROW, HORIZONTAL_FIELDS
    end = HEADER.size + row.size * p["complete"]
    footer = HORIZONTAL_REFERENCES.size if horizontal and p["complete"] else 0
    if (not p["per_visit"] or not p["per_visit"] <= p["count"] - preamble <= 2 * p["per_visit"]
            or p["complete"] > p["count"] or p["stride"] != row.size
            or len(raw) != end + footer):
        raise ValueError("unexpected SRA packet length")
    p["magic"] = p["magic"].decode()
    if footer:
        profile, *words = HORIZONTAL_REFERENCES.unpack_from(raw, end)
        if profile not in (2, 3):
            raise ValueError("unexpected SRA2 profile")
        p["profile"] = profile
        p["dry_surfaces"] = [words[:1152], words[2304:4608], words[4608:]]
    p["rows"] = rows = []
    for i, words in enumerate(row.iter_unpack(raw[HEADER.size:end])):
        r = dict(zip(fields, words, strict=True))
        visit = (i - preamble) // p["per_visit"] if i >= preamble else 0xffffffff
        if r["visit"] != visit or r["shape"] > 1 or r["kind"] >= len(KINDS):
            raise ValueError(f"incorrect SRA schedule at row {i}")
        r["sequence"] = i
        r["observer"] = KINDS[r["kind"]]
        r["width"] = p["wide" if r["shape"] else "narrow"]
        if horizontal:
            layout, x = divmod(r["marker"], 256)
            if layout > 2 or r["shape"] != (layout != 0) or x & 1 or not 18 <= x < 16 + r["width"] - 2:
                raise ValueError(f"incorrect SRA2 location at row {i}")
            r.update(layout=layout, x=x, line=p["first_row"], base_shift=8 if layout == 2 else 0)
        else:
            if r["marker"] > 2:
                raise ValueError(f"incorrect SRA1 marker at row {i}")
            r.update(x=p["x"], line=p["first_row"] + r["marker"], base_shift=0)
        r["address"] = p["color"] + r["base_shift"] + 2 * (p["pitch"] * r["line"] + r["x"])
        if r["beam"]:
            r["launch_age"] = interval(r["offer_lo"], r["offer_hi"], r["edge_lo"], r["edge_hi"])
        if horizontal and r["prior_hi"]:
            r["refresh_age"] = interval(r["prior_lo"], r["prior_hi"], r["edge_lo"], r["edge_hi"])
            r["refresh_to_end"] = interval(r["offer_lo"], r["offer_hi"], r["prior_lo"], r["prior_hi"])
        if r["sample_hi"]:
            r["sample_age"] = interval(r["sample_lo"], r["sample_hi"], r["offer_lo"], r["offer_hi"])
            r["opening_age"] = interval(r["sample_lo"], r["sample_lo"], r["offer_lo"], r["offer_hi"])
            r["return_age"] = interval(r["sample_hi"], r["sample_hi"], r["offer_lo"], r["offer_hi"])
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
    report = dict(interval=limits, witnesses=[r["sequence"] if r else None for r in (lower, upper)],
                  launch_overlap=matching, inverted=bool(lower and upper and limits[0] > limits[1]))
    if lower and upper and "refresh_to_end" in lower and "refresh_to_end" in upper:
        report["refresh_overlap"] = shared(lower["refresh_to_end"], upper["refresh_to_end"])
    return report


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


def lanes(word):
    return word >> 16, word & 0xffff


def horizontal_stratum(r):
    return (r["beam_prior"] & ~1, r["beam"] & ~1, r["vi_post"] & ~1,
            r["prior_value"] if r["prior_hi"] else r["ri_pre"], r["ri_post"])


def horizontal_windows(packet):
    groups = defaultdict(list)
    references = defaultdict(dict)
    for r in packet["rows"][3:]:
        if not r["flags"] and "launch_age" in r:
            key = (r["visit"], r["layout"], r["x"])
            groups[*key, horizontal_stratum(r)].append(r)
            if r["observer"] in ("dry", "early", "late"):
                references[key][r["observer"]] = r["value"]
    for (visit, layout, x, stratum), rows in sorted(groups.items()):
        controls = references[visit, layout, x]
        for r in rows:
            if r["observer"] in ("store", "store-read", "late", "early", "dry"):
                labels = {**controls, "late": REPLACEMENT}
                word = r["value"]
            else:
                labels = {"background": BACKGROUND, **({"published": controls["dry"]} if "dry" in controls else {})}
                word = r["sample_value"]
            result = []
            for lane, color in enumerate(lanes(word)):
                matches = [name for name, value in labels.items() if lanes(value)[lane] == color]
                result.append(matches[0] if len(matches) == 1 else "ambiguous" if matches else "other")
            r["lane_classes"] = result
        stores = [r for r in rows if r["observer"] in ("store", "late")]
        reads = [r for r in rows if r["observer"] == "read"]
        bounds = []
        for lane in range(2):
            store_lane = [dict(r, **{"class": r["lane_classes"][lane]}) for r in stores]
            read_lane = [dict(r, **{"class": r["lane_classes"][lane]}) for r in reads]
            bounds.append(dict(
                input=transition(store_lane, "early", "dry", "sample_age"),
                overwrite=transition(store_lane, "dry", "late", "sample_age"),
                publication=transition(read_lane, "background", "published", "sample_age"),
            ))
        yield dict(visit=visit, layout=layout, x=x, stratum=stratum, controls=controls,
                   launch_overlap=shared(*(r["launch_age"] for r in rows)), lanes=bounds,
                   mixed=[r["sequence"] for r in stores + reads if r["lane_classes"][0] != r["lane_classes"][1]],
                   readbacks=[dict(sequence=r["sequence"], issue=r["opening_age"], returned=r["return_age"],
                                   sync=r.get("post_sync_age"), read=r.get("readback_age"),
                                   value=r.get("follow_value"), final=r["value"],
                                   plain=[s["sequence"] for s in stores if s["gate"] == r["gate"]])
                              for r in rows if r["observer"] == "store-read"])


def check(p):
    if p["flags"] or p["complete"] != p["count"]:
        failures = [(r["sequence"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise ValueError(f"guest flags {p['flags']:#x}, {p['complete']}/{p['count']} complete, rows {failures}")
    preamble = 3 if p["magic"] == "SRA2" else 0
    if p["count"] - preamble == 2 * p["per_visit"]:
        def identity(r):
            return r["shape"], r["marker"], r["observer"], r["gate"]

        first, last = p["rows"][preamble:preamble + p["per_visit"]], p["rows"][preamble + p["per_visit"]:]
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
        p["windows"] = list(horizontal_windows(p) if p["magic"] == "SRA2" else compare(p))
        p["devices"] = [dict(visit=r["visit"], width=r["width"], observer=r["observer"],
                             age=r.get("event_age"), left_censored=r.get("left_censored"))
                        for r in p["rows"] if r["observer"] in ("terminal", "irq")]
        if not args.rows:
            del p["rows"]
        output[str(path)] = p
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
