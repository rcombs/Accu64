#!/usr/bin/env python3
"""Compare matched VI apertures for authored RDP work across a range wrap."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">30I")
TRIAL = struct.Struct(">127I")
MAGIC = 0x56575231
VISITS = 4
ORIGINAL = ("short", "nop", "draw")
WORKLOADS = (*ORIGINAL, "0e_wide", "0e_short", "0f_wide", "0f_short", "fill_wide", "fill_short")
LAYOUTS = ("linear", "wrap")
TEXTURE_WIDTH_PAIRS = (("0e_wide", "0e_short"), ("0f_wide", "0f_short"))
WRITES = {"old_start": 128, "old_end": 512, "next_start": 2560, "next_end": 3072}
POINTS = ("before_next", "after_start", "after_next", "settled")
EVENTS = ("pending_clear", "successor", "terminal", "raw_dp")
METRICS = (*EVENTS, "successor_to_terminal", "terminal_to_dp")
PENDING, FREEZE, MI_DP = 0x600, 2, 0x20
H_VISIBLE, LINE = 0x006c02ec, 240
SETUP_VI = {0: 0x13016, 2: 320, 3: 1023, 6: 525, 7: 3093, 8: 0x0c150c15,
            9: 0, 10: 0x002501ff, 12: 512, 13: 1024}


def diff(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def band(values):
    return [min(v[0] for v in values), max(v[1] for v in values)]


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def median_bracket(values):
    lows, highs = (sorted(ends) for ends in zip(*values, strict=True))
    return [lows[(len(lows) - 1) // 2], highs[len(highs) // 2]]


def predicates(s, successor, end, layout):
    return (not s["status"] & PENDING,
            successor + (8 if layout == "linear" else 0) <= s["current"] <= end,
            s["current"] == end, bool(s["mi"] & MI_DP))


def modes(version):
    recipes = ORIGINAL if version == 1 else WORKLOADS
    return tuple((w, layout, v) for w in recipes for layout in LAYOUTS for v in (False, True))


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VI-wrap report header")
    h = HEADER.unpack_from(raw)
    if h[0] != MAGIC or h[1] not in (1, 2) or h[2] != 1 or h[6:8] != (VISITS, TRIAL.size):
        raise ValueError("Invalid VI-wrap report header")
    recipe_modes = modes(h[1])
    size = HEADER.size + VISITS * len(recipe_modes) * TRIAL.size
    if len(raw) != size:
        raise ValueError(f"Expected {size} bytes, got {len(raw)}")
    data = dict(zip(("setup", "tv", "attempted", "visits", "stride", "upper", "lower", "upper_bytes",
                     "lower_bytes", "color", "depth", "texture", "scan"), h[3:16], strict=True))
    data["version"] = h[1]
    data["vi"] = list(h[16:])
    rows = []
    for visit in range(VISITS):
        for slot, (work, layout, visible) in enumerate(recipe_modes):
            r = TRIAL.unpack_from(raw, HEADER.size + (visit * len(recipe_modes) + slot) * TRIAL.size)
            row = dict(zip(("sequence", "errors", "epoch", "before_line", "launch_line", "align_lo",
                            "h_start", "mode_line", "upper_hash", "lower_hash", "texture_hash",
                            "color_hash", "depth_hash", "guards", "old_color", "next_color",
                            "background", "old_z", "next_z", "background_z", "ack", "sp_before",
                            "sp_after"), r[:23], strict=True))
            row.update(visit=visit + 1, workload=work, layout=layout, visible=visible)
            tail = iter(r[23:])

            def take(n):
                return [next(tail) for _ in range(n)]

            def state():
                return dict(count=take(2), **dict(zip(
                    ("start", "end", "current", "status", "mi", "beam"), take(6), strict=True)))

            writes = row["writes"] = {name: take(2) for name in WRITES}
            row["states"] = {name: state() for name in POINTS}
            old_end = data["upper"] + (8 if work == "short" else data["upper_bytes"])
            successor = old_end if layout == "linear" else data["lower"]
            end = successor + (8 if work == "short" else data["lower_bytes"])
            row.update(old_end=old_end, successor=successor, end=end)
            row["events"] = {}
            for index, name in enumerate(EVENTS):
                before, after = state(), state()
                interval = None
                if after["count"][1] and predicates(after, successor, end, layout)[index]:
                    # DPC has no pending bits before an immediately accepted END. In
                    # that case no pending-clear edge is observable.
                    if not predicates(before, successor, end, layout)[index]:
                        interval = [max(before["count"][0], writes["next_end"][0]), after["count"][1]]
                row["events"][name] = dict(before=before, after=after, bracket=interval,
                                          from_old_end=diff(interval, writes["old_end"]) if interval else None,
                                          from_next_end=diff(interval, writes["next_end"]) if interval else None)
            after_next = row["states"]["after_next"]
            row["unread_after_offer"] = (old_end - after_next["current"]
                                         if data["upper"] <= after_next["current"] <= old_end else None)
            times = {name: e["from_old_end"] for name, e in row["events"].items()}
            for name, later, earlier in (("successor_to_terminal", "terminal", "successor"),
                                         ("terminal_to_dp", "raw_dp", "terminal")):
                a, b = (row["events"][edge]["bracket"] for edge in (later, earlier))
                times[name] = diff(a, b) if a and b else None
            row["timing"] = times
            rows.append(row)
    data["trials"] = rows
    return data


def witnesses(row):
    return tuple(row[key] for key in ("upper_hash", "lower_hash", "texture_hash", "color_hash",
                                     "depth_hash", "old_color", "next_color", "old_z", "next_z"))


def functional(data):
    recipe_modes = modes(data["version"])
    if (data["setup"], data["tv"], data["attempted"]) != (0, 1, VISITS * len(recipe_modes)):
        return [f"Incomplete or skipped capture (setup {data['setup']}, {data['attempted']} attempts)"]
    errors = []
    if any(data["vi"][i] != v for i, v in SETUP_VI.items()) or data["vi"][1] != data["scan"]:
        errors.append("NTSC scanout configuration")
    if data["lower"] + data["lower_bytes"] > data["upper"]:
        errors.append("Overlapping or reversed mapped command buffers")
    recipes = {}
    clear_depth = next(row["depth_hash"] for row in data["trials"] if row["workload"] == "nop")
    for row in data["trials"]:
        visit, work, layout, visible = (row[k] for k in ("visit", "workload", "layout", "visible"))
        prefix = f"{visit} {work} {layout} {'visible' if visible else 'blank'}"
        index = recipe_modes.index((work, layout, visible))
        if not visit & 1:
            index = len(recipe_modes) - 1 - index
        launch = (row["epoch"] - row["align_lo"]) & 0xffffffff
        if (row["sequence"] != (visit - 1) * len(recipe_modes) + index + 1 or row["errors"]
                or row["h_start"] != (H_VISIBLE if visible else 0)
                or row["mode_line"] & 0x3fe != 522 or row["before_line"] & 0x3fe != LINE - 2
                or row["launch_line"] & 0x3fe != LINE or not 0 < launch <= 256):
            errors.append(f"{prefix}: order, setup or beam")
        for name, (lo, hi) in row["writes"].items():
            if not WRITES[name] <= lo <= hi <= WRITES[name] + 256:
                errors.append(f"{prefix}: {name} offer outside fixed aperture [{lo}, {hi}]")
        before, just_start, cut, settled = (row["states"][key] for key in POINTS)
        if (before["end"] != row["old_end"] or before["start"] != data["upper"]
                or cut["end"] != row["end"]
                or settled["start"] != (row["successor"] if layout == "wrap" else data["upper"])
                or (settled["end"], settled["current"]) != (row["end"], row["end"])
                or settled["status"] & (PENDING | FREEZE | 0x140) or settled["mi"] & (MI_DP | 1)
                or (before["mi"] | just_start["mi"] | row["ack"]) & (MI_DP | 1)
                or (before["status"] | just_start["status"] | cut["status"]) & FREEZE
                or (row["sp_before"] & 0xd, row["sp_after"] & 0xd) != (1, 1)
                or not all(row["timing"][n] for n in ("successor", "terminal", "raw_dp"))):
            errors.append(f"{prefix}: latched registers, raw IRQ/ACK, halt or missing edge")
        if work == "short" and (before["current"] != row["old_end"] or cut["status"] & PENDING):
            errors.append(f"{prefix}: short predecessor did not drain")
        if row["guards"] or (row["background"], row["background_z"]) != (0x2a53, 0xfffc):
            errors.append(f"{prefix}: surface guards")
        anchors = (row["old_color"], row["next_color"], row["old_z"], row["next_z"])
        if work in ("short", "nop"):
            if anchors != (0x2a53, 0x2a53, 0xfffc, 0xfffc):
                errors.append(f"{prefix}: inert controls changed the surface")
        else:
            if 0x2a53 in anchors[:2] or anchors[0] == anchors[1]:
                errors.append(f"{prefix}: both color markers")
            if work == "draw":
                if 0xfffc in anchors[2:]:
                    errors.append(f"{prefix}: both depth markers")
            elif anchors[2:] != (0xfffc, 0xfffc) or row["depth_hash"] != clear_depth:
                errors.append(f"{prefix}: Z-disabled control changed depth")
        actual = witnesses(row)
        if recipes.setdefault(work, actual) != actual:
            errors.append(f"{prefix}: matched command/texture/surface witness differs")
    if data["version"] == 2:
        for shape in ("wide", "short"):
            if recipes[f"0e_{shape}"][3:] != recipes[f"0f_{shape}"][3:]:
                errors.append(f"{shape}: matched 0E/0F color or depth differs")
    return errors


def ownership(data):
    errors = []
    for row in data["trials"]:
        if row["workload"] in ("short", "nop") or row["layout"] != "wrap":
            continue
        start = row["states"]["after_start"]
        cut = row["states"]["after_next"]
        if (start["status"] & PENDING != 0x400 or cut["status"] & PENDING != PENDING
                or cut["start"] != row["successor"] or cut["mi"] & MI_DP
                or not row["unread_after_offer"] or not row["timing"]["pending_clear"]):
            errors.append(f"visit {row['visit']} {row['workload']} visible={row['visible']}: "
                          "missing live wrapped ownership")
    return errors


def contrasts(data):
    rows = iter(data["trials"])
    pairs = []
    for blank, visible in zip(rows, rows, strict=True):
        times = {metric: diff(visible["timing"][metric], blank["timing"][metric])
                 if visible["timing"][metric] and blank["timing"][metric] else None for metric in METRICS}
        pairs.append(dict(visit=blank["visit"], workload=blank["workload"], layout=blank["layout"],
                          visible_minus_blank=times,
                          old_end_offer_delta=diff(visible["writes"]["old_end"], blank["writes"]["old_end"]),
                          next_end_offer_delta=diff(visible["writes"]["next_end"], blank["writes"]["next_end"]),
                          unread_after_offer=[blank["unread_after_offer"], visible["unread_after_offer"]]))
    return pairs


def intervals_minus(left, right):
    return {name: diff(left[name], right[name]) if left[name] and right[name] else None for name in METRICS}


def opcode_contrasts(data, paired):
    if data["version"] == 1:
        return []
    trials = {(r["visit"], r["layout"], r["visible"], r["workload"]): r["timing"] for r in data["trials"]}
    video = {(p["visit"], p["layout"], p["workload"]): p["visible_minus_blank"] for p in paired}
    recipes = [(f"{op}_wide", f"{op}_short") for op in ("0e", "0f", "fill")]
    recipes += [(f"0e_{shape}", f"0f_{shape}") for shape in ("wide", "short")]
    return [
        dict(visit=visit, layout=layout, left=left, right=right,
             blank=intervals_minus(trials[visit, layout, False, left], trials[visit, layout, False, right]),
             visible=intervals_minus(trials[visit, layout, True, left], trials[visit, layout, True, right]),
             visibility_interaction=intervals_minus(video[visit, layout, left], video[visit, layout, right]))
        for visit in range(1, VISITS + 1) for layout in LAYOUTS for left, right in recipes
    ]


def references(data):
    for boot in data:
        if problems := functional(boot) + ownership(boot):
            raise ValueError(f"Invalid physical reference: {problems}")
    version = data[0]["version"]
    if any(boot["version"] != version for boot in data):
        raise ValueError("Physical references use different packet versions")
    expected = {row["workload"]: witnesses(row) for row in data[0]["trials"]}
    if any(witnesses(row) != expected[row["workload"]] for boot in data for row in boot["trials"]):
        raise ValueError("Physical references differ in generated commands or rendered data")
    pairs = {}
    for boot in data:
        for pair in contrasts(boot):
            if pair["workload"] not in ("short", "nop"):
                pairs.setdefault((pair["workload"], pair["layout"]), []).append(pair["visible_minus_blank"])
    envelopes = {}
    for (work, layout), measured in pairs.items():
        metrics = METRICS if layout == "wrap" else METRICS[1:]
        envelopes.setdefault(work, {})[layout] = {
            metric: band([p[metric] for p in measured]) for metric in metrics
        }
    return dict(version=version, boots=len(data), envelopes=envelopes, witnesses=expected)


def compare(data, reference, paired):
    if data["version"] != reference["version"]:
        raise ValueError("Physical references must use the same packet version")
    errors = []
    for work, layouts in reference["envelopes"].items():
        for layout, metrics in layouts.items():
            visits = [p for p in paired if (p["workload"], p["layout"]) == (work, layout)]
            for metric, expected in metrics.items():
                observed = [p["visible_minus_blank"][metric] for p in visits]
                if any(v is None for v in observed) and metric != "pending_clear":
                    errors.append(f"{work} {layout} {metric}: missing timing bracket")
                    continue
                for n, interval in enumerate(observed):
                    if interval is not None and not overlaps(interval, expected):
                        errors.append(f"{work} {layout} {metric}: visit {n} {interval} outside {expected}")
    return errors


def blank_terminal_samples(data):
    samples = {}
    for row in data["trials"]:
        if row["visible"] or not any(row["workload"] in pair for pair in TEXTURE_WIDTH_PAIRS):
            continue
        # The beam transition can have occurred between align_lo and
        # epoch. The retained offer stamps are relative to epoch.
        edge_width = (row["epoch"] - row["align_lo"]) & 0xffffffff
        offers = {name: [lo, hi + edge_width] for name, (lo, hi) in row["writes"].items()}
        samples[row["visit"], row["layout"], row["workload"]] = {
            "offer_from_beam": offers,
            "terminal_from_first_end": row["timing"]["terminal"],
        }
    return samples


def common_offer_aperture(samples):
    apertures = {}
    for name in WRITES:
        windows = [s["offer_from_beam"][name] for s in samples]
        earliest = max(w[0] for w in windows)
        latest = min(w[1] for w in windows)
        if earliest > latest:
            return None
        apertures[name] = [earliest, latest]
    return apertures


def terminal_measurement(samples):
    values = [s["terminal_from_first_end"] for s in samples]
    return diff(*values) if len(values) == 2 else values[0]


def blank_terminal_comparison(data, physical):
    if any(packet["version"] != 2 for packet in (data, *physical)):
        raise ValueError("Blank terminal checks require version 2 packets")
    fixture = ("upper", "lower", "upper_bytes", "lower_bytes", "color", "depth", "texture", "vi")
    if any(any(data[k] != boot[k] for k in fixture) for boot in physical):
        raise ValueError("Blank terminal checks require the same command, surface and VI placement")
    measured = blank_terminal_samples(data)
    references = [blank_terminal_samples(boot) for boot in physical]
    checks, errors = [], []
    for layout in LAYOUTS:
        for wide, half in TEXTURE_WIDTH_PAIRS:
            for workloads in ((wide,), (half,), (wide, half)):
                label = f"{layout} {' minus '.join(workloads)} blank terminal"
                visits = []
                for n in range(1, VISITS + 1):
                    keys = [(n, layout, work) for work in workloads]
                    arms = [measured[key] for key in keys]
                    interval = terminal_measurement(arms)
                    matched = []
                    for boot, source in enumerate(references, 1):
                        controls = [source[key] for key in keys]
                        aperture = common_offer_aperture(arms + controls)
                        if aperture is None:
                            continue
                        expected = terminal_measurement(controls)
                        matched.append(dict(boot=boot, offer_intersection=aperture, interval=expected,
                                            signed_count=diff(interval, expected)))
                    if not matched:
                        errors.append(f"{label}: visit {n} has no phase-matched reference")
                    visits.append(dict(visit=n, measured=interval, reference_matches=matched))
                reference_intervals = [m["interval"] for v in visits for m in v["reference_matches"]]
                expected = band(reference_intervals) if reference_intervals else None
                median = median_bracket([v["measured"] for v in visits])
                for v in visits:
                    if v["reference_matches"]:
                        bounds = band([m["interval"] for m in v["reference_matches"]])
                        if not overlaps(v["measured"], bounds):
                            errors.append(f"{label}: visit {v['visit']} {v['measured']} outside {bounds}")
                checks.append(dict(layout=layout, workloads=workloads, visits=visits, median=median,
                                   reference_band=expected, signed_count=diff(median, expected) if expected else None))
    return checks, errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-blank-terminal", action="store_true",
                        help="compare version 2 blank terminal intervals and width contrasts to physical packets")
    parser.add_argument("--report-only", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    if args.check_blank_terminal and not args.reference:
        parser.error("--check-blank-terminal requires --reference")
    physical = [decode(p.read_bytes()) for p in args.reference]
    reference = references(physical) if physical else None
    paired = contrasts(data)
    errors = dict(functional=functional(data), ownership=ownership(data),
                  timing=compare(data, reference, paired) if reference else None)
    if reference and not errors["functional"]:
        for row in data["trials"]:
            if witnesses(row) != reference["witnesses"][row["workload"]]:
                errors["functional"].append(f"visit {row['visit']} {row['workload']}: physical witness differs")
                break
    report = dict(**data, contrasts=paired, opcode_contrasts=opcode_contrasts(data, paired),
                  reference=reference, errors=errors)
    if args.check_blank_terminal and not errors["functional"]:
        report["blank_terminal"], errors["blank_terminal"] = blank_terminal_comparison(data, physical)
    print(json.dumps(report, indent=2))
    return bool(not args.report_only and any(errors.values()))


if __name__ == "__main__":
    raise SystemExit(main())
