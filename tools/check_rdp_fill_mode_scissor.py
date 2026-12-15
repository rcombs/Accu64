#!/usr/bin/env python3
"""Decode FMS1 and retain the signed, phase-paired fill service observations."""

import argparse
from functools import cache
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct, error

from check_rdp_fill_end_pacing import MODES, decode_row, signed
from check_rdp_fill_service_geometry import hash_words
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s15I")
ROW = Struct(">74I")
SHAPES = ("empty", "clear-first", "clear-second", "edge-bands", "train")
OTHER_MODES = {"plain": (0xEF300000, 0), "title": (0xEFB82C3F, 0x0F0A4000)}
SCISSORS = {"full": (0xED000000, 0x005003C0), "inset": (0xED000020, 0x005003A0)}
INKS = (0xFFFCFFFC, 0x00010001)
OBSERVERS = ("current", "raw_dp")
WIDTH, HEIGHT = 320, 240
GUARD, BASELINE, IMAGE = 0x19A719A7, 0x56AB56AB, 0xFF10013F
WITNESS_ROWS = (0, 7, 8, 231, 239)


def matrix():
    keys = [(video, ink, mode, scissor, shape, observer) for video in MODES
            for ink in INKS[:2 if video == "closed" else 1]
            for mode in OTHER_MODES for scissor in SCISSORS
            for shape in SHAPES for observer in OBSERVERS]
    return [(0, *key) for key in keys] + [(1, *key) for key in reversed(keys)]


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if (mail["id"], mail["parameter"], mail["status"]) != (378, 4, 0):
            raise ValueError("Expected the #378 fill mode and scissor mailbox")
    (magic, version, count, complete, failed, stride, start, end, color, distant, scanout, code, write,
     read, field_lo, field_hi) = HEADER.unpack_from(raw)
    if (magic, version, count, stride) != (b"FMS1", 1, len(matrix()), ROW.size):
        raise ValueError("Unexpected FMS1 header")
    if complete > count or len(raw) != HEADER.size + complete * stride:
        raise ValueError("Unexpected FMS1 packet size")
    field = [field_lo, field_hi]
    rows = []
    for i, packed in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        words = list(packed)
        row = decode_row(words, field, start, end)
        mode = next((k for k, v in OTHER_MODES.items() if tuple(words[59:61]) == v), None)
        scissor = next((k for k, v in SCISSORS.items() if tuple(words[61:63]) == v), None)
        row.update(sequence=i + 1, shape=SHAPES[words[58]], other_mode=mode, scissor=scissor,
                   other_words=words[59:61], scissor_words=words[61:63], ink=words[63],
                   color_hashes=words[64:66], bad_words=words[66], distant_colors=words[67:72],
                   distant_guards=words[72:74])
        if row["edge_left_censored"]:
            row["from_first_end"][0] = 0
            row["from_final_end"][0] = 0
        rows.append(row)
    return dict(magic="FMS1", sha256=sha256(raw).hexdigest(), complete=complete, count=count, failed=failed,
                commands=[start, end], color=color, distant_color=distant, scanout=scanout,
                layout=dict(code=code, write=write, read=read), field=field, rows=rows)


def painted(shape, y, distant):
    inset = 8 <= y < 232
    if distant:
        return shape == "train" or shape == ("clear-second" if inset else "edge-bands")
    return inset and shape in ("clear-first", "train")


@cache
def surface_hash(shape, ink, distant):
    return hash_words(ink if painted(shape, y, distant) else BASELINE
                      for y in range(HEIGHT) for _ in range(WIDTH // 2))


@cache
def command_hash(shape, color, distant, mode, scissor, ink):
    words = [0] * 58
    words[:10] = [IMAGE, color, *SCISSORS[scissor], *OTHER_MODES[mode], 0xE7000000, 0, 0xF7000000, ink]
    for slot, y, height, active in (
            (10, 8, 224, shape in ("clear-first", "train")),
            (16, 8, 224, shape in ("clear-second", "train")),
            (22, 0, 8, shape in ("edge-bands", "train")),
            (26, 232, 8, shape in ("edge-bands", "train"))):
        if active:
            words[slot:slot + 2] = [0xF6000000 | ((WIDTH - 1) << 14) | ((y + height - 1) << 2), y << 2]
        words[slot + 2] = 0xE7000000
    words[14:16] = [IMAGE, distant]
    words[20:22] = SCISSORS["full"]
    words[-2] = 0xE9000000
    return hash_words(words)


KEYS = ("repeat", "mode", "ink", "other_mode", "scissor", "shape", "observer")


def check(report):
    if report["complete"] != report["count"] or report["failed"]:
        failures = [(r["sequence"], r["failed"], r["bad_words"]) for r in report["rows"] if r["failed"]]
        raise ValueError(f"FMS1 incomplete or flagged ({report['complete']}, {report['failed']:#x}) {failures[:24]}")
    layout, field = report["layout"], report["field"]
    start, end = report["commands"]
    color, distant, scan = (report[key] for key in ("color", "distant_color", "scanout"))
    if ((start, end, color, distant, scan) != (0x219D80, 0x219E68, 0x1F4580, 0x5F4580, 0x1CED80)
            or layout["code"] != 0x801AB600
            or not layout["code"] < layout["write"] < layout["read"] < layout["code"] + 0x400
            or not 770000 <= field[0] <= field[1] <= 800000):
        raise ValueError("Unexpected FMS1 layout or field length")
    for row, key in zip(report["rows"], matrix(), strict=True):
        if tuple(row[k] for k in KEYS) != key or row["failed"] or row["submission"] != "single":
            raise ValueError(f"Unexpected FMS1 order at visit {row['sequence']}")
        _, video, ink, mode, scissor, shape, _ = key
        vi, dev, tail = row["vi"], row["devices"], row["terminal"]
        if ([vi[k] for k in ("control", "h_start", "v_start", "origin", "width", "x_scale", "y_scale")] !=
                [0x13016, 0x006C02EC if video == "visible" else 0, 0x002501FF, scan, WIDTH, 512, 1024]
                or row["anchor_vi"] & 0x3FE != 192 or not 0 <= signed(row["beam"][1], row["beam"][0]) <= 128):
            raise ValueError(f"Unexpected FMS1 video setup at visit {row['sequence']}")
        if video == "stopped":
            stop = row["stop"]
            if (row["launch_control"] != 0x13014 or not stop[1] or
                    not field[1] <= signed(row["epoch"], stop[1]) <= field[1] + 128):
                raise ValueError(f"Unexpected FMS1 stopped dwell at visit {row['sequence']}")
        elif row["launch_vi"] & 0x3FE != 192 or row["launch_control"] != 0x13016 or any(row["stop"]):
            raise ValueError(f"Unexpected active FMS1 beam at visit {row['sequence']}")
        if (dev["sp"] & 15 != 1 or dev["ai_len"] or dev["ai_status"] & 0xC0000000
                or (dev["pi"] | dev["si"]) & 3 or dev["ri_before"] & dev["ri_after"] & 0x20000 == 0
                or not row["cause"] & 0x400 or not row["edge"] or not row["cause_irq"]
                or (tail["start"], tail["end"], tail["current"]) != (start, end, end)
                or tail["status"] & 0x760 or not tail["raw_mi"] & 0x20 or tail["after_ack"] & 0x20):
            raise ValueError(f"Unexpected FMS1 device state at visit {row['sequence']}")
        if any(not 2048 * k <= lo < hi <= 2048 * k + 128 for k, (lo, hi) in enumerate(row["slots"])):
            raise ValueError(f"Unexpected FMS1 END aperture at visit {row['sequence']}")
        surfaces = zip([row["colors"], row["distant_colors"]], row["color_hashes"], strict=True)
        for upper, (witnesses, digest) in enumerate(surfaces):
            want = [ink if painted(shape, y, upper) else BASELINE for y in WITNESS_ROWS]
            if witnesses != want or digest != surface_hash(shape, ink, upper):
                raise ValueError(f"FMS1 color mismatch at visit {row['sequence']}")
        if (row["bad_words"] or row["guards"] != [GUARD, IMAGE] or row["distant_guards"] != [GUARD, GUARD] or
                row["command_hash"] != command_hash(shape, color, distant, mode, scissor, ink)):
            raise ValueError(f"FMS1 list or backing guard mismatch at visit {row['sequence']}")


def contrast(terms, **labels):
    rows = [r for r, _ in terms]
    phases = [r["first_offer_phase"] for r in rows]
    shared = [max(p[0] for p in phases), min(p[1] for p in phases)] if all(phases) else None
    if shared and shared[0] > shared[1]:
        shared = None
    values = [r["from_first_end"] for r in rows]
    return dict(labels, sequences=[r["sequence"] for r in rows], phases=phases, shared=shared,
                same_ri_before=len({r["devices"]["ri_before"] for r in rows}) == 1,
                left_censored=any(r["edge_left_censored"] for r in rows),
                count=[sum(coef * val[i if coef > 0 else 1 - i]
                           for val, (_, coef) in zip(values, terms, strict=True)) for i in (0, 1)]
                if shared and all(values) else None)


def compare(report):
    if report["complete"] != report["count"]:
        return
    arms = {tuple(r[k] for k in KEYS): r for r in report["rows"]}
    axes = {
        "other_mode": (("title", "plain"),),
        "scissor": (("inset", "full"),),
        "ink": ((INKS[1], INKS[0]),),
        "mode": (("visible", "closed"), ("closed", "stopped")),
        "shape": (("clear-second", "clear-first"),) + tuple((s, "empty") for s in SHAPES[1:]),
    }
    for axis, pairs in axes.items():
        field = KEYS.index(axis)
        for a, b in pairs:
            for key, row in arms.items():
                if key[field] == a:
                    peer = arms.get(key[:field] + (b,) + key[field + 1:])
                    if peer:
                        fixed = {k: row[k] for k in KEYS if k != axis}
                        yield contrast(((row, 1), (peer, -1)), axis=axis, left=a, right=b, **fixed)
    for repeat, video, ink, mode, scissor, shape, observer in arms:
        if shape != "train":
            continue
        terms = [(arms[repeat, video, ink, mode, scissor, shape, observer], coef)
                 for shape, coef in (("train", 1), ("clear-first", -1), ("clear-second", -1),
                                     ("edge-bands", -1), ("empty", 2))]
        yield contrast(terms, axis="additivity", repeat=repeat, mode=video, ink=ink,
                       other_mode=mode, scissor=scissor, observer=observer)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        report["comparisons"] = list(compare(report))
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (IndexError, ValueError, OSError, error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
