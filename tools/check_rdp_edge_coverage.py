#!/usr/bin/env python3
"""Decode TEW2 coverage witnesses and compare matched shaded-edge apertures."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import HEAD, HEADER, difference, intersection
from check_rdp_edge_words import EDGE
from check_rdp_narrow_spans import decode_run

ARMS = 36
LINES = 32
LINE_WORDS = 8
ROW = Struct(f">{73 + LINES * LINE_WORDS}I")
MODES = ("original", "aa-off", "image-read-off")
STAMPS = ("terminal", "raw_dp")
WIDTH = 4
X = 16
BG = 0x296B


def common(windows):
    first, *rest = windows
    for window in rest:
        first = intersection(first, window)
        if first is None:
            break
    return first


def lanes(words):
    return [pixel for word in words for pixel in (word >> 16, word & 0xffff)]


def changed(words, old):
    return sum(1 << lane for lane, pixel in enumerate(lanes(words)) if pixel != old)


def decode(data):
    p = dict(zip(HEAD, HEADER.unpack_from(data), strict=True))
    if ((p["magic"], p["version"], p["count"], p["stride"]) != (0x54455732, 1, 2 * ARMS, ROW.size)
            or len(data) != HEADER.size + 2 * ARMS * ROW.size or p["completed"] > 2 * ARMS):
        raise ValueError("Unexpected TEW2 size or header")
    p.update(sha256=sha256(data).hexdigest(), rows=[])
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        if not w[0]:
            continue
        r = decode_run(w[:66])
        r.update(zip(EDGE, w[66:73], strict=True))
        _, index = divmod(i, ARMS)
        shape, condition = divmod(index, 6)
        mode, accepted = divmod(condition, 2)
        r.update(index=i, shape=shape, shift=shape % 2, inset=shape // 2,
                 mode_index=mode, render_mode=MODES[mode], depth_case="pass" if accepted else "reject")
        words = w[73:]
        r["lines"] = [
            dict(color=words[j:j + 4], depth=words[j + 4:j + 8],
                 color_mask=changed(words[j:j + 4], BG),
                 depth_mask=changed(words[j + 4:j + 8], r["clear"]))
            for j in range(0, len(words), LINE_WORDS)
        ]
        p["rows"].append(r)
    return p


def functional(report):
    issues = []
    if report["completed"] != report["count"] or len(report["rows"]) != report["count"] or report["errors"] & 0x3f:
        issues.append(("guest", report["completed"], report["errors"]))
    if tuple(report[k] for k in ("command", "scan", "texture", "sampler", "phase", "age", "step", "cut1", "cut2")) != (
            0x227800, 0x1fe800, 0x57f000, 0x801a8000, 192, 224, 384, 768, 3072):
        issues.append(("fixed phase and placement",))
    by_index = {r["index"]: r for r in report["rows"]}
    for r in report["rows"]:
        visit, i = divmod(r["index"], ARMS)
        shift = r["shift"]
        accepted = r["depth_case"] == "pass"
        left = X + shift
        clear = 0xfffc if accepted else 0
        mode = (0x00552078, 0x00552070, 0x00552038)[r["mode_index"]]
        s = r["sample"]
        if ((r["sequence"], r["visit"], r["arm"]) != (
                visit * ARMS + (ARMS - i if visit else i + 1), visit, r["shape"] << 8 | (0 if accepted else 4))
                or (r["color"], r["depth"], r["mode"], r["clear"], r["width"], r["rows"], r["groups"]) != (
                    0x580020, 0x590820, mode, clear, 4, LINES, 32)
                or (r["left"], r["right"], r["words"]) != (
                    left << 16, ((left + WIDTH) << 16) - r["inset"] * 0x2000, 1 + shift)):
            issues.append((r["sequence"], "mode or geometry"))
        totals = [0, 0]
        expected = 15 << shift if accepted else 0
        for line in r["lines"]:
            for j, field in enumerate(("color_mask", "depth_mask")):
                mask = line[field]
                totals[j] += mask.bit_count()
                if mask != expected:
                    issues.append((r["sequence"], "edge words", field, mask))
        guard = BG << 16 | clear
        if (r["left_guard"], r["right_guard"]) != (guard, guard) or totals != [r["color_touched"], r["depth_touched"]]:
            issues.append((r["sequence"], "guards or coverage totals"))
        if (r["guards"] or r["errors"] & 0x3f
                or (s["previous"] & 0x3fe, r["line"], s["beam"] & 0x3fe) != (190, 192, 192)
                or (r["h_start"], r["final_h_start"], r["final_v_start"], r["vi_control"], r["vi_origin"]) !=
                    (0, 0, 0x002501ff, 0x13016, report["scan"])
                or s["start"] != report["command"] or s["end"] != s["start"] + 32 * 216 + 8
                or (r["final_start"], r["final_end"], r["final_current"]) != (s["start"], s["end"], s["end"])
                or not s["mi"] & 0x20 or r["mi_after_ack"] & 0x20 or r["sp"] & 0xd != 1
                or r["ai_len"] or r["ai_status"] & 0xc0000000 or (r["pi"] | r["si"]) & 3
                or not r["ri_before"] & r["ri_after"] & 0x20000):
            issues.append((r["sequence"], "timing aperture or terminal state"))
        for age, c in zip((768, 3072), r["cuts"], strict=True):
            if not (age <= c["opening"][0] < age + 64 and c["cursor"] in range(0, 32 * 216 + 9, 8)):
                issues.append((r["sequence"], "early cut", age))
        for key, fields in (
                (r["shape"] * 6, ("command_hash", "prefix_hash", "texture_hash")),
                (shift * 6 + (i & 1), ("color_hash", "depth_hash", "lines"))):
            other = by_index.get(key)
            if other and any(r[field] != other[field] for field in fields):
                issues.append((r["sequence"], "paired witnesses"))
    return issues


def pair(before, after):
    p = dict(sequences=[before["sequence"], after["sequence"]],
             launch=common((before["launch"], after["launch"])),
             color_touched=after["color_touched"] - before["color_touched"],
             depth_touched=after["depth_touched"] - before["depth_touched"])
    p.update((key, difference(after[key], before[key])) for key in STAMPS)
    p["early"] = [dict(opening=intersection(x["opening"], y["opening"]), cursor=y["cursor"] - x["cursor"])
                  for x, y in zip(before["cuts"], after["cuts"], strict=True)]
    return p


def comparisons(report):
    rows = {(r["visit"], r["shift"], r["inset"], r["mode_index"], r["depth_case"]): r for r in report["rows"]}
    for (visit, shift, inset, mode, depth), r in rows.items():
        same = dict(visit=visit, shift=shift, inset=inset, mode=mode, depth=depth)
        before = rows.get((visit, shift, 0, mode, depth))
        if inset and before:
            yield dict(kind="inset-minus-integer", **same, **pair(before, r))
            mode_integer = rows.get((visit, shift, 0, 0, depth))
            mode_inset = rows.get((visit, shift, inset, 0, depth))
            if mode and mode_integer and mode_inset:
                old, new = pair(mode_integer, mode_inset), pair(before, r)
                yield dict(kind="changed-inset-cost", **same,
                           sequences=[mode_integer["sequence"], mode_inset["sequence"], before["sequence"], r["sequence"]],
                           launch=common([x["launch"] for x in (mode_integer, mode_inset, before, r)]),
                           early=[dict(opening=common([x["cuts"][j]["opening"]
                                                      for x in (mode_integer, mode_inset, before, r)]),
                                       cursor=new["early"][j]["cursor"] - old["early"][j]["cursor"])
                                  for j in range(2)],
                           **{key: difference(new[key], old[key]) for key in STAMPS})
        if inset == 2 and (eighth := rows.get((visit, shift, 1, mode, depth))):
            yield dict(kind="quarter-minus-eighth", **same, **pair(eighth, r))
        if shift and (aligned := rows.get((visit, 0, inset, mode, depth))):
            yield dict(kind="translated-minus-aligned", **same, **pair(aligned, r))
        if mode and (enabled := rows.get((visit, shift, inset, 0, depth))):
            yield dict(kind="mode-minus-original", **same, **pair(enabled, r))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    p = decode(args.packet.read_bytes())
    p["issues"] = functional(p)
    p["paired"] = list(comparisons(p))
    print(f'TEW2 {p["completed"]}/{p["count"]} visits, flags {p["errors"]:#x}, {len(p["issues"])} functional issues')
    for issue in p["issues"][:12]:
        print(issue)
    if args.json:
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    return bool(args.check and (p["errors"] or p["issues"]))


if __name__ == "__main__":
    raise SystemExit(main())
