#!/usr/bin/env python3
"""Decode and pair the RGBA16 blender memory-color maps."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">18I")
TRIAL = struct.Struct(">18I56H")
VISITS, MODES, ROWS, WIDTH = 2, 32, 6, 96
PREFIX_ROWS = (0, 2, 16, 64)
AXES = ("seed", "destination", "predecessor_read", "same_target", "fullsync")
DRAW_START = ((8, 66), (16, 80))
MI_DP = 0x20
SIZE = HEADER.size + VISITS * len(PREFIX_ROWS) * MODES * TRIAL.size


def rgb(pixel):
    return pixel & 0xfffe


def trial(words, visit, prefix, mode):
    axes = dict(zip(AXES, (bool(mode & (1 << bit)) for bit in range(5)), strict=True))
    draws = []
    at = 26
    for n, (x, y) in enumerate(DRAW_START):
        edges = []
        for row in range(ROWS):
            pixels = list(words[at:at + 4])
            at += 4
            edges.append(dict(y=y + row, x=[x, x + 1, x + WIDTH - 2, x + WIDTH - 1],
                              rgba16=pixels, rgb=[rgb(p) for p in pixels],
                              coverage_high=[p & 1 for p in pixels]))
        start_y = y if n else y - prefix
        extent = WIDTH * (ROWS + (0 if n else prefix))
        found = words[14 + n]
        change = None if found == 0xffffffff else dict(
            rank=found, x=x + found % WIDTH, y=start_y + found // WIDTH,
            rgba16=words[24 + n], rgb=rgb(words[24 + n]))
        draws.append(dict(first_row=start_y, covered_pixels=extent, edges=edges,
                          first_rgb_change_vs_first_draw=change,
                          rgb_hash=words[12 + n], coverage_high_clear=words[16 + n]))
    return dict(visit=visit, prefix_rows=prefix, mode=axes, failed=words[0], guard_errors=words[11],
                first_rgba16=list(words[22:24]), conditioner=list(words[18:20]),
                predecessor=list(words[20:22]),
                middle=dict(end=words[1], current=words[3], status=words[4], mi=words[5], ack=words[6]),
                final=dict(end=words[2], current=words[7], status=words[8], mi=words[9], ack=words[10]),
                draws=draws)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x424d5031, 1, 1) or h[6:8] != (128, 104) or h[11:15] != PREFIX_ROWS or h[17] != 88:
        raise ValueError("Invalid blender map header")
    trials = iter(TRIAL.iter_unpack(raw[HEADER.size:]))
    rows = {(v, p, m): trial(next(trials), v, p, m)
            for v, p, m in product(range(VISITS), PREFIX_ROWS, range(MODES))}
    return dict(failed=h[3], completed=h[4], tv=h[5], width=h[6], height=h[7],
                from_address=h[8], scratch=h[9], destination=h[10], blend_mode=h[15],
                conditioner=h[16], seed_band=h[17], rows=rows)


def functional(data):
    errors = []
    if data["failed"] or data["completed"] != len(data["rows"]):
        errors.append(f"Guest flags {data['failed']:#x}, {data['completed']} trials completed")
    images = {data[k] for k in ("scratch", "destination", "conditioner")}
    if (data["blend_mode"] != 0x00504588 or not data["from_address"]
            or len(images) != 3 or any(not address or address & 63 for address in images)):
        errors.append("Layout or blender mode")
    for key, row in data["rows"].items():
        if row["failed"] or row["guard_errors"] or not row["final"]["end"]:
            errors.append(f"{key}: flags {row['failed']:#x}, guards {row['guard_errors']}, or incomplete")
            continue
        middle, final = row["middle"], row["final"]
        if (not data["from_address"] < middle["end"] < final["end"]
                or middle["current"] != middle["end"] or middle["status"] & 2
                or bool(middle["mi"] & MI_DP) != row["mode"]["fullsync"] or middle["ack"] & MI_DP):
            errors.append(f"{key}: midpoint fetch or IRQ")
        if (final["current"] != final["end"] or final["status"] & 0x742
                or not final["mi"] & MI_DP or final["ack"] & MI_DP):
            errors.append(f"{key}: final fetch or IRQ")
        if not all(draw["rgb_hash"] and 0 <= draw["coverage_high_clear"] <= draw["covered_pixels"]
                   for draw in row["draws"]):
            errors.append(f"{key}: missing pixel map")
    return errors


def coverage_errors(data):
    return [f"{key}: draw {i + 1} has {d['coverage_high_clear']} clear high coverage bits"
            for key, row in data["rows"].items() for i, d in enumerate(row["draws"])
            if d["coverage_high_clear"]]


def color_errors(data):
    errors = []
    red_transitions = {prefix: [False, False] for prefix in PREFIX_ROWS}
    for key, row in data["rows"].items():
        mode = row["mode"]
        red_control = mode["predecessor_read"] and not any(
            mode[k] for k in ("seed", "destination", "same_target", "fullsync"))
        first, later = (0x035e, 0x050e) if mode["seed"] else (0x7b40, 0x3d00)
        if not mode["predecessor_read"]:
            first, later = 0x5414, 0x2d4a
        if [rgb(p) for p in row["first_rgba16"]] != [first] * 2 or (
                [rgb(p) for p in row["conditioner"]] != [0x5414] * 2
                or mode["predecessor_read"] and [rgb(p) for p in row["predecessor"]] != [first] * 2):
            errors.append(f"{key}: initial or predecessor RGB")
        for i, draw in enumerate(row["draws"], 1):
            change = draw["first_rgb_change_vs_first_draw"]
            if red_control and change:
                red_transitions[key[1]][i - 1] = True
            if change and (change["rank"], change["rgb"]) != (4, later):
                errors.append(f"{key}: draw {i} first RGB change")
            right = later if change else first
            if any(line["rgb"] != [first, first, right, right] for line in draw["edges"]):
                errors.append(f"{key}: draw {i} sampled edge RGB")
    for prefix, observed in red_transitions.items():
        if not all(observed):
            errors.append(f"prefix {prefix}: missing red-control transition across visits")
    return errors


def edge_changes(before, after):
    changes = []
    for a, b in zip(before["edges"], after["edges"], strict=True):
        indices = [x for x, a_rgb, b_rgb in zip(a["x"], a["rgb"], b["rgb"], strict=True) if a_rgb != b_rgb]
        if indices:
            changes.append(dict(y=a["y"], x=indices))
    return changes


def paired(data):
    pairs = []
    for (visit, prefix, m), low in data["rows"].items():
        if not low["final"]["end"]:
            continue
        for bit, axis in enumerate(AXES):
            difference = 1 << bit
            if m & difference:
                continue
            high = data["rows"][(visit, prefix, m | difference)]
            if not high["final"]["end"]:
                continue
            draws = []
            for a, b in zip(low["draws"], high["draws"], strict=True):
                draws.append(dict(rgb_changed=a["rgb_hash"] != b["rgb_hash"],
                                  rgb_edge_changes=edge_changes(a, b),
                                  coverage_high_clear_delta=b["coverage_high_clear"] - a["coverage_high_clear"]))
            pairs.append(dict(visit=visit, prefix_rows=prefix, changed=axis,
                              fixed={k: v for k, v in low["mode"].items() if k != axis}, draws=draws))
    return pairs


def prefix_pairs(data):
    result = []
    for (visit, prefix, mode), row in data["rows"].items():
        if not prefix or not row["final"]["end"]:
            continue
        control = data["rows"][(visit, 0, mode)]
        if not control["final"]["end"]:
            continue
        result.append(dict(visit=visit, prefix_rows=prefix, mode=row["mode"],
                           rgb_edge_changes=[edge_changes(a, b) for a, b in
                                             zip(control["draws"], row["draws"], strict=True)]))
    return result


def summarize(data, pairs, prefixes):
    issues = functional(data)
    return dict(failed=data["failed"], completed=data["completed"], functional_errors=issues,
                coverage_errors=coverage_errors(data) if not issues else None,
                rgb_errors=color_errors(data) if not issues else None,
                axes={name: dict(pairs=sum(r["changed"] == name for r in pairs),
                                 first_draw_changes=sum(r["changed"] == name and r["draws"][0]["rgb_changed"]
                                                        for r in pairs),
                                 second_draw_changes=sum(r["changed"] == name and r["draws"][1]["rgb_changed"]
                                                         for r in pairs))
                      for name in AXES},
                prefix_edge_changes=[dict(prefix_rows=n,
                                          first_draw=sum(bool(r["rgb_edge_changes"][0]) for r in prefixes
                                                         if r["prefix_rows"] == n),
                                          second_draw=sum(bool(r["rgb_edge_changes"][1]) for r in prefixes
                                                          if r["prefix_rows"] == n))
                                     for n in PREFIX_ROWS[1:]],
                transitions=[dict(visit=r["visit"], prefix_rows=r["prefix_rows"], mode=r["mode"],
                                  first_rgb=[rgb(p) for p in r["first_rgba16"]],
                                  sampled_first_rgb=r["draws"][0]["edges"][0]["rgb"][:2],
                                  sampled_second_rgb=r["draws"][1]["edges"][0]["rgb"][:2],
                                  first_changes=[d["first_rgb_change_vs_first_draw"] for d in r["draws"]],
                                  coverage_high_clear=[d["coverage_high_clear"] for d in r["draws"]])
                             for r in data["rows"].values() if r["final"]["end"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true", help="summarize paired RGB and first changes")
    parser.add_argument("--check", action="store_true", help="check completion, predecessor and guards")
    parser.add_argument("--check-rgb", action="store_true", help="check the qualified RGB landmarks")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_rgb:
            errors = functional(data)
            if not errors:
                errors = coverage_errors(data)
                if args.check_rgb:
                    errors += color_errors(data)
            if errors:
                raise ValueError("\n".join(errors))
        pairs = paired(data)
        prefixes = prefix_pairs(data)
        result = (summarize(data, pairs, prefixes) if args.summary else
                  dict(data, rows=list(data["rows"].values()), paired=pairs, prefix_pairs=prefixes))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
