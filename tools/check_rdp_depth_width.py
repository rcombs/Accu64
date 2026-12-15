#!/usr/bin/env python3
"""Decode the #1510 depth span-width sweep and phase-matched order controls."""
import argparse
import json
from pathlib import Path

from check_rdp_short_depth import HEADER, ROW, compare, decode_row, row_words
from check_rdp_triangle_pipeline import delta, shared, words
from scope_mailbox import decode as decode_mailbox

WIDTHS = (12, 16, 20, 24, 32)
LAYOUTS = ("base", "both +0x800", "only Z +0x800", "only color +0x800")
HISTORIES = ("pass", "equal", "reject", "alternating rows")
KINDS = ("flat", "taper", "blocks", "interleave")
PROFILES = (
    *((0, width, z, layout) for width in WIDTHS for layout in range(3) for z in (0, 2)),
    (0, 20, 0, 3), (0, 20, 2, 3), (0, 20, 1, 0), (1, 16, 0, 0), (1, 16, 3, 0),
    (2, 12, 0, 0), (3, 12, 0, 0),
)
INDICES = {p: i for i, p in enumerate(PROFILES)}
ROWS = 9
DRAWS = 16
STRIDE = 1100
BASE_WORDS = 136
EXTRA = ("kind", "placement", "color_base", "canonical_hash")


def profile_name(kind, width, history, layout):
    if kind >= 2:
        return f"3/4-qword tiles {KINDS[kind]}"
    if kind == 1:
        return f"16-pixel taper, {HISTORIES[history]}"
    return f"{width // 4} qwords, {HISTORIES[history]}, {LAYOUTS[layout]}"


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1510, 28, 0):
            raise ValueError("expected a #1510 Depth span widths mailbox")
    header_bytes = len(HEADER) * 4
    if len(data) < header_bytes:
        raise ValueError("short DSW1 header")
    h = dict(zip(HEADER, words(data, 0, len(HEADER)), strict=True))
    if (h["magic"], h["version"], h["stride"], h["profiles"], h["count"]) != (
            0x44535731, 1, STRIDE, len(PROFILES), 4 * len(PROFILES)):
        raise ValueError("unsupported DSW1 header")
    if h["completed"] > h["count"] or len(data) != header_bytes + h["completed"] * STRIDE:
        raise ValueError("DSW1 size disagrees with visit count")
    rows = []
    arms = len(PROFILES) * 2
    for i in range(h["completed"]):
        raw = words(data, header_bytes + i * STRIDE, STRIDE // 4)
        r = dict(zip(ROW, raw[:len(ROW)], strict=True))
        r.update(zip(EXTRA, raw[BASE_WORDS:BASE_WORDS + len(EXTRA)], strict=True))
        arm = i if i < arms else 2 * arms - 1 - i
        if (r["profile"], r["observer"], r["visit"]) != (arm // 2, arm % 2, i // arms):
            raise ValueError(f"unexpected DSW1 arm {i}")
        p = r["kind"], r["width"], r["history"], r["placement"]
        if p != PROFILES[r["profile"]] or (r["draws"], r["height"]) != (DRAWS, ROWS):
            raise ValueError(f"unexpected DSW1 geometry {i}")
        r["name"] = profile_name(*p)
        decode_row(raw[:BASE_WORDS], r)
        tail = raw[BASE_WORDS + len(EXTRA):]
        r["tile_masks"] = [r["masks"][:ROWS]]
        if r["tiled"]:
            r["tile_masks"].extend(tail[j:j + ROWS] for j in range(0, len(tail), ROWS))
        r["tile_words"] = [
            [row_words(mask, r["x"] + tile % 4 * h["tile_x"]) for mask in masks]
            for tile, masks in enumerate(r["tile_masks"])
        ]
        if not r["errors"] and sum(map(sum, r["tile_words"])) != r["words"]:
            raise ValueError(f"decoded mask word count differs from the DSW1 witness at row {i}")
        r["submitted_spans"] = DRAWS * ROWS
        r["accepted_row_witnesses"] = sum(bool(m) for masks in r["tile_masks"] for m in masks)
        if r["kind"] in (2, 3):
            r["geometry_word_visits"] = ROWS * (DRAWS // 2) * (3 + 4)
            r["width_switches"] = 1 if r["kind"] == 2 else DRAWS - 1
        elif r["kind"] == 0:
            r["geometry_word_visits"] = r["width"] // 4 * r["submitted_spans"]
        else:
            r["geometry_word_visits"] = sum(r["tile_words"][0]) * DRAWS if r["history"] == 0 else None
        rows.append(r)
    return h, rows


def contrast_plan():
    result = []

    def add(arm, control, label):
        result.append((INDICES[arm], INDICES[control], label))

    for layout in range(3):
        for width, previous in zip(WIDTHS[1:], WIDTHS):
            for history in (0, 2):
                add((0, width, history, layout), (0, previous, history, layout),
                    f"{width // 4} minus {previous // 4} qwords, {HISTORIES[history]}, {LAYOUTS[layout]}")
    for _, width, history, layout in (p for p in PROFILES if p[0] == 0 and p[2] in (0, 2)):
        if history == 2:
            add((0, width, 0, layout), (0, width, 2, layout),
                f"pass minus reject, {width // 4} qwords, {LAYOUTS[layout]}")
        if layout:
            add((0, width, history, layout), (0, width, history, 0),
                f"{LAYOUTS[layout]} minus base, {width // 4} qwords, {HISTORIES[history]}")
    for width in WIDTHS:
        for history in (0, 2):
            add((0, width, history, 1), (0, width, history, 2),
                f"both pages minus Z-only page shift, {width // 4} qwords, {HISTORIES[history]}")
    add((0, 20, 1, 0), (0, 20, 0, 0), "equal minus passing depth ramp at 5 qwords")
    add((1, 16, 3, 0), (1, 16, 0, 0), "alternating depth rejects minus passing taper")
    add((1, 16, 0, 0), (0, 16, 0, 0), "passing taper minus 4-qword rectangle")
    add((3, 12, 0, 0), (2, 12, 0, 0), "interleave minus blocks, identical triangle multiset")
    return result


def compare_width(rows):
    result = compare(rows, contrast_plan())
    current = {(r["profile"], r["visit"]): r for r in rows if not r["observer"] and not r["errors"]}
    for d in result["contrasts"]:
        a, b = (current[d[key], d["visit"]] for key in ("profile", "control"))
        d["current_cuts"] = {
            name: delta(a["reads"][name]["interval"], b["reads"][name]["interval"])
            for name in ("first_qword", "half_triangle", "first_triangle", "mid_list", "fullsync_pc")
        }
    endpoints = {(e["profile"], e["visit"]): e for e in result["endpoints"]}
    result["placement_interaction"] = []
    for visit in range(2):
        for history in (0, 2):
            quartet = [endpoints.get((INDICES[0, 20, history, layout], visit)) for layout in range(4)]
            if not all(quartet):
                continue
            base, both, depth, color = quartet
            phases = [e["shared_launch"] for e in quartet]
            match = shared(*phases) if all(phases) else None
            result["placement_interaction"].append(dict(visit=visit, history=HISTORIES[history],
                shared_launch=match, **{key: delta(delta(both[key], depth[key]), delta(color[key], base[key]))
                                        for key in ("current", "irq", "drain")}))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--require-complete", action="store_true")
    args = parser.parse_args()
    reports = []
    failed = False
    for packet in args.packets:
        try:
            h, rows = decode(packet.read_bytes())
            result = compare_width(rows)
        except (OSError, ValueError) as exc:
            parser.error(f"{packet}: {exc}")
        good = sum(not r["errors"] for r in rows)
        failed |= good != h["count"] or bool(h["flags"])
        if args.json:
            reports.append(dict(path=str(packet), header=h, rows=rows, comparisons=result))
        else:
            pairs = result["endpoints"]
            print(f'{packet}  {good}/{h["count"]} clean visits, '
                  f'{sum(p["shared_launch"] is not None for p in pairs)}/{len(pairs)} '
                  f'launch-matched endpoints, flags {h["flags"]:#x}')
    if args.json:
        print(json.dumps(reports, indent=2))
    return int(args.require_complete and failed)


if __name__ == "__main__":
    raise SystemExit(main())
