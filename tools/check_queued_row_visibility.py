#!/usr/bin/env python3
"""Decode QRV1 and compare independently sampled row visibility intervals."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s40I")
ROW = Struct(">44I")
HEAD = """
magic version count completed flags stride per_visit command end color depth texture scan
code bytes offer_pc marker_pc live pitch x_offset top width height phase end_age stop_age
poll_step address0 address1 address2 address3 address4 address5
vi_control vi_origin vi_width vi_vsync h_start v_start x_scale y_scale
""".split()
FIELDS = """
visit mode sync observer age flags ri_before ri_after vi_after sp_before sp_after pc_before pc_after
command_hash color_hash depth_hash first_pixels second_pixels guards
settled0 settled1 settled2 settled3 settled4 settled5 start end current status pending ack
before_beam beam edge_lo edge_hi offer_lo offer_hi prior_lo prior_value prior_hi first_lo first_value first_hi done
""".split()
OBSERVERS = ("pre_first", "pre_middle", "pre_last", "succ_first", "succ_middle", "succ_last", "terminal", "irq")
MODES = ("005041c8", "00552048")
BG = 0x296b
COLOR_POINTS = ((0, 4), (0, 48), (0, 88), (12, 4), (24, 4), (24, 48), (24, 88),
                (36, 4), (47, 4), (47, 48), (47, 88))
HORIZONTAL_MARKERS = len(COLOR_POINTS)
EXTRA_MARKERS = HORIZONTAL_MARKERS - 6
HORIZONTAL_HEAD = [*HEAD[:33], *(f"address{i}" for i in range(6, HORIZONTAL_MARKERS)), *HEAD[33:]]
HORIZONTAL_FIELDS = [*FIELDS[:25], *(f"settled{i}" for i in range(6, HORIZONTAL_MARKERS)), *FIELDS[25:]]
HORIZONTAL_HEADER = Struct(f">4s{40 + EXTRA_MARKERS}I")
HORIZONTAL_ROW = Struct(f">{44 + EXTRA_MARKERS}I")
HORIZONTAL_OBSERVERS = (*(f"r{row}_x{x}" for row, x in COLOR_POINTS), "terminal", "irq")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    horizontal = raw.startswith(b"QRV2")
    header, layout = (HORIZONTAL_HEADER, HORIZONTAL_ROW) if horizontal else (HEADER, ROW)
    names, fields = (HORIZONTAL_HEAD, HORIZONTAL_FIELDS) if horizontal else (HEAD, FIELDS)
    observers = HORIZONTAL_OBSERVERS if horizontal else OBSERVERS
    markers = len(observers) - 2
    magic = b"QRV2" if horizontal else b"QRV1"
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (
            1551 if horizontal else 1547, 0, 0):
        raise ValueError("unexpected QRV mailbox selector")
    if len(raw) < header.size:
        raise ValueError("truncated QRV header")
    p = dict(zip(names, header.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"]) != (magic, 1, layout.size):
        raise ValueError("unsupported QRV packet")
    if (p["count"] != 2 * p["per_visit"] or p["completed"] > p["count"]
            or len(raw) != header.size + p["completed"] * layout.size):
        raise ValueError("QRV count or packet size mismatch")
    p["magic"] = magic.decode()
    rows = p["rows"] = []
    for index, words in enumerate(layout.iter_unpack(raw[header.size:])):
        r = dict(zip(fields, words, strict=True))
        mode, sync, observer = r["mode"], r["sync"], r["observer"]
        if (r["visit"] != index // p["per_visit"] or mode >= len(MODES) or sync not in (0, 1)
                or observer >= len(observers) or (horizontal and (mode or sync))):
            raise ValueError("invalid QRV visit selector")
        r["render_mode"] = MODES[mode]
        r["observation"] = observers[observer]
        r["aperture"] = interval(r["offer_lo"], r["offer_hi"], r["edge_lo"], r["edge_hi"])
        if r["first_hi"]:
            if observer < markers:
                r["sample_count"] = interval(r["first_lo"], r["first_hi"], r["offer_lo"], r["offer_hi"])
                r["painted"] = r["first_value"] != BG
            else:
                r["event_count"] = interval(r["prior_lo"] if r["prior_hi"] else r["offer_lo"],
                                            r["first_hi"], r["offer_lo"], r["offer_hi"])
                r["left_censored"] = not r["prior_hi"]
        rows.append(r)
    return p


def check(p):
    horizontal = p["magic"] == "QRV2"
    observers = HORIZONTAL_OBSERVERS if horizontal else OBSERVERS
    markers = len(observers) - 2
    if p["flags"] or p["completed"] != p["count"]:
        raise ValueError(f"QRV incomplete or failed, {p['completed']}/{p['count']}, flags {p['flags']:#x}")
    rows = p["rows"]
    keys = ("mode", "sync", "observer", "age")
    n = p["per_visit"]
    if any(tuple(a[k] for k in keys) != tuple(b[k] for k in keys)
           for a, b in zip(rows[:n], reversed(rows[n:]), strict=True)):
        raise ValueError("QRV reciprocal ages differ")
    plan = defaultdict(list)
    for r in rows[:n]:
        plan[r["mode"], r["sync"], r["observer"]].append(r["age"])
    modes = 1 if horizontal else len(MODES)
    syncs = 1 if horizontal else 2
    for observer in range(len(observers)):
        ages = plan[0, 0, observer]
        if not ages or sorted(set(ages)) != ages or any(
            plan[mode, sync, observer] != ages for mode in range(modes) for sync in range(syncs)
        ):
            raise ValueError("QRV age gates differ across mode or PipeSync")
    if horizontal:
        for i, (row, x) in enumerate(COLOR_POINTS):
            address = p["color"] + 2 * ((p["top"] + row) * p["pitch"] + 16 + x)
            if p[f"address{i}"] != address:
                raise ValueError("QRV2 marker is outside its intended pixel")
        for i in (0, 4, 8):
            if any(plan[0, 0, i] != plan[0, 0, i + j] for j in (1, 2)):
                raise ValueError("QRV2 same-row columns use different ages")
    for r in rows:
        observer = r["observer"]
        if (r["flags"] or r["guards"] or not r["first_hi"] or r["start"] != p["command"] or
                r["current"] != p["end"] or r["pending"] & 0x20 == 0 or r["ack"] & 0x20 or
                r["sp_before"] != r["sp_after"] or r["pc_before"] != r["pc_after"]):
            raise ValueError("QRV per-visit witness failure")
        if observer < markers and r["first_value"] not in (BG, r[f"settled{observer}"]):
            raise ValueError("QRV unexpected pixel in the observation bracket")


def visibility(rows):
    if not rows:
        return {}
    old = [r for r in rows if "sample_count" in r and not r["painted"]]
    new = [r for r in rows if "sample_count" in r and r["painted"]]
    a = max(old, key=lambda r: r["sample_count"][0], default=None)
    b = min(new, key=lambda r: r["sample_count"][1], default=None)
    lo = a["sample_count"][0] if a else None
    hi = b["sample_count"][1] if b else None
    return {
        "interval": [lo, hi], "nonmonotone": lo is not None and hi is not None and lo > hi,
        "age_gates": [r["age"] if r else None for r in (a, b)],
        "ri_words": [r["ri_before"] if r else None for r in (a, b)],
    }


def bound(value):
    raw = value.get("interval")
    return raw if raw and None not in raw and not value.get("nonmonotone") else None


def interpolation_residual(sample, first, last, position, distance):
    """Signed reading time relative to a straight line between two markers."""
    lo = distance * sample[0] - (distance - position) * first[1] - position * last[1]
    hi = distance * sample[1] - (distance - position) * first[0] - position * last[0]
    return [lo // distance, -(-hi // distance)]


def horizontal_cohort(cohort):
    by_observer = defaultdict(list)
    for r in cohort:
        by_observer[r["observation"]].append(r)
    aperture = shared(*(r["aperture"] for r in cohort))
    timing = {name: visibility(by_observer[name]) for name in HORIZONTAL_OBSERVERS[:-2]
              if by_observer[name]}
    ends = {
        name: [{"interval": r["event_count"], "left_censored": r["left_censored"], "visit": r["visit"]}
               for r in by_observer[name] if "event_count" in r]
        for name in ("terminal", "irq")
    }
    result = {"aperture": aperture, "samples": len(cohort), "timing": timing, "device": ends}
    if not aperture:
        return result
    points = {name: bound(v) for name, v in timing.items()}
    rows = result["horizontal"] = {}
    for y in (0, 24, 47):
        left, middle, right = (points.get(f"r{y}_x{x}") for x in (4, 48, 88))
        pairs = ((middle, left, "middle_minus_left"), (right, middle, "right_minus_middle"),
                 (right, left, "right_minus_left"))
        row = {name: delta(a, b) for a, b, name in pairs if a is not None and b is not None}
        if left is not None and middle is not None and right is not None:
            row["middle_minus_linear"] = interpolation_residual(middle, left, right, 48 - 4, 88 - 4)
        rows[str(y)] = row
    left = {y: points.get(f"r{y}_x4") for y in (0, 12, 24, 36, 47)}
    result["left_row_steps"] = {f"{a}-{b}": delta(left[b], left[a])
                                for a, b in zip(left, list(left)[1:]) if left[a] is not None and left[b] is not None}
    if left[0] is not None and left[47] is not None:
        result["left_minus_linear"] = {
            str(y): interpolation_residual(left[y], left[0], left[47], y, 47)
            for y in (12, 24, 36) if left[y] is not None
        }
    return result


def analyze_horizontal(p):
    cohorts = defaultdict(list)
    for r in p["rows"]:
        if r["flags"]:
            continue
        cohorts[f"visit-{r['visit']}/beam-{r['beam']}"].append(r)
        if r["observer"] < HORIZONTAL_MARKERS:
            cohorts[f"beam-{r['beam']}/ri-{r['ri_before']:08x}"].append(r)
    return {"profiles": {key: horizontal_cohort(rows) for key, rows in sorted(cohorts.items())}}


def analyze(p):
    if p["magic"] == "QRV2":
        return analyze_horizontal(p)
    rows = defaultdict(list)
    for r in p["rows"]:
        if not r["flags"]:
            rows[r["visit"], r["mode"], r["sync"]].append(r)
    data, contrasts = {}, {}
    pairs = {
        "pre_first_to_middle": ("pre_middle", "pre_first"),
        "pre_middle_to_last": ("pre_last", "pre_middle"),
        "pre_first_to_last": ("pre_last", "pre_first"),
        "last_pre_to_first_succ": ("succ_first", "pre_last"),
        "succ_first_to_middle": ("succ_middle", "succ_first"),
        "succ_middle_to_last": ("succ_last", "succ_middle"),
        "succ_first_to_last": ("succ_last", "succ_first"),
    }
    for key, cohort in rows.items():
        by_observer = {name: [r for r in cohort if r["observation"] == name] for name in OBSERVERS}
        ends = {}
        for name, obs in by_observer.items():
            if name in ("terminal", "irq"):
                if obs and "event_count" in obs[0]:
                    ends[name] = {"interval": obs[0]["event_count"], "left_censored": obs[0]["left_censored"]}
            elif obs:
                ends[name] = visibility(obs)
        aperture = shared(*(r["aperture"] for r in cohort))
        windows = {}
        for label, (later, earlier) in pairs.items():
            a, b = bound(ends.get(later, {})), bound(ends.get(earlier, {}))
            if aperture and a is not None and b is not None:
                windows[label] = delta(a, b)
        data[key] = {"aperture": aperture, "timing": ends, "differences": windows}
    for (visit, mode, sync), a in data.items():
        choices = {}
        if mode:
            choices["mode_00552048_minus_005041c8"] = data.get((visit, 0, sync))
        if sync:
            choices["pipesync_minus_nop"] = data.get((visit, mode, 0))
        for name, b in choices.items():
            if not b or not a["aperture"] or not b["aperture"]:
                continue
            aperture = shared(a["aperture"], b["aperture"])
            if not aperture:
                continue
            change = {}
            for marker in a["timing"].keys() & b["timing"].keys():
                x, y = a["timing"][marker], b["timing"][marker]
                if bound(x) is not None and bound(y) is not None:
                    change[marker] = {
                        "count": delta(x["interval"], y["interval"]),
                        "left_censored": bool(x.get("left_censored") or y.get("left_censored")),
                    }
            duration = {k: delta(v, b["differences"][k]) for k, v in a["differences"].items()
                        if k in b["differences"]}
            contrasts[f"{visit}/{mode}/{sync}/{name}"] = {
                "aperture": aperture, "publication": change, "duration": duration,
            }
    return {"profiles": {"/".join(map(str, k)): v for k, v in data.items()}, "contrasts": contrasts}


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    cli.add_argument("--rows", action="store_true")
    args = cli.parse_args()
    p = decode(args.packet.read_bytes())
    if args.check:
        check(p)
    p.update(analyze(p))
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
