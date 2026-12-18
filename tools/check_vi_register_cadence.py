#!/usr/bin/env python3
"""Decode VRC1 and compare VI/MI read return and counted poll cadence."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from statistics import median
import struct

from scope_mailbox import decode as mailbox

HEADER = struct.Struct(">4s15I")
ROW = struct.Struct(">39I")
MASK = (1 << 32) - 1
PORTS = ("VI_CURRENT", "MI_INTR")
SHAPES = ("dependent", "independent", "adjacent")
META = ("id", "profile", "expected", "complete", "flags", "elapsed", "code", "pc", "origin",
        "vertical", "control", "saved_mask", "restored_mask")
LABELS = ("visit", "port", "shape", "shift", "tap", "age", "compare", "width", "fields", "flags",
          "before_mi", "after_mi", "after_cause", "after_vi", "ack")


def elapsed(a, b):
    return (b - a) & MASK


def read(words):
    lo, value, hi = words
    return dict(lo=lo, value=value, hi=hi, duration=elapsed(lo, hi))


def decode(raw):
    selection = None
    if raw[:4] == b"ASMB":
        selection, raw = mailbox(raw)
    magic, version, stride, *meta = HEADER.unpack_from(raw)
    if (magic, version, stride) != (b"VRC1", 1, ROW.size):
        raise ValueError("Unsupported VRC1 packet layout")
    p = dict(zip(META, meta, strict=True))
    if p["complete"] > p["expected"] or len(raw) != HEADER.size + p["complete"] * ROW.size:
        raise ValueError("Unexpected VRC1 packet length")
    if selection is not None:
        param = p["profile"] if p["id"] == 1584 else 0
        if (selection["id"], selection["parameter"], selection["status"]) != (p["id"], param, 0):
            raise ValueError("Unexpected VRC1 mailbox selection")
    rows = []
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        row = dict(zip(LABELS, words[:15], strict=True))
        row["port"] = PORTS[row["port"]]
        row["shape"] = SHAPES[row["shape"]]
        lo, hi = read(words[15:18]), read(words[18:21])
        last, first = read(words[22:25]), read(words[25:28])
        poll_count, positive, completed, mask, expected, single, shift, old = words[28:36]
        if shift != row["shift"]:
            raise ValueError("Unexpected VRC1 worker shift")
        row.update(anchor_last=lo, anchor_first=hi, gate=words[21], last=last, first=first,
                   poll_count=poll_count, positive=positive, completed=completed, mask=mask,
                   expected=expected, single=single, old=old,
                   issue_age=[elapsed(hi["hi"], first["lo"]), elapsed(lo["lo"], first["lo"])])
        if poll_count >= 2:
            row["final_cadence"] = elapsed(last["lo"], first["lo"])
        if p["profile"] == 2 and completed:
            initial = read(words[36:39])
            row["initial"] = initial
            row["elapsed"] = elapsed(initial["lo"], first["lo"])
            row["residual_18"] = row["elapsed"] - 18 * (poll_count - 1)
            period = 72 if row["port"] == "VI_CURRENT" else 51
            row["residual_quarter_count"] = 4 * row["elapsed"] - period * (poll_count - 1)
            row["initial_age"] = [elapsed(hi["hi"], initial["lo"]), elapsed(lo["lo"], initial["lo"])]
        rows.append(row)
    return p | {"rows": rows}


def distribution(values):
    return dict(sorted(Counter(values).items()))


def summaries(packet):
    groups = defaultdict(list)
    for r in packet["rows"]:
        if not r["completed"]:
            continue
        key = (r["port"], r["width"], r["age"]) if packet["profile"] == 2 else (
            r["port"], r["compare"], r["shape"], r["tap"])
        groups[key].append(r)
    return groups


def contrast(packet):
    """Compare each visit with the same phase and the same starting aperture."""
    axes = ("shape", "compare") if packet["profile"] == 1 else ("width",)
    keys = ("port", "age", "visit", "shape", "shift", "tap", "compare", "width")
    rows = [r for r in packet["rows"] if r["completed"] and not r["flags"]]
    for axis in axes:
        others = [k for k in keys if k != axis]
        base_value = {"shape": "adjacent", "compare": 192, "width": 0}[axis]
        base = {tuple(r[k] for k in others): r for r in rows if r[axis] == base_value}
        for r in rows:
            if r[axis] == base_value:
                continue
            b = base.get(tuple(r[k] for k in others))
            if b is None:
                continue
            aperture = "initial_age" if packet["profile"] == 2 else "issue_age"
            if max(r[aperture][0], b[aperture][0]) > min(r[aperture][1], b[aperture][1]):
                continue
            delta = dict(axis=axis, arm=r[axis], key={k: r[k] for k in others},
                         duration=r["first"]["duration"] - b["first"]["duration"])
            if packet["profile"] == 2:
                delta.update(polls=r["poll_count"] - b["poll_count"],
                             elapsed=r["elapsed"] - b["elapsed"],
                             residual_quarter_count=r["residual_quarter_count"] - b["residual_quarter_count"])
            yield delta


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packets:
        p = decode(path.read_bytes())
        bad = [(i, r["flags"]) for i, r in enumerate(p["rows"]) if r["flags"]]
        if args.check and (p["complete"] != p["expected"] or p["flags"] or bad):
            raise SystemExit(f"{path}: {p['complete']}/{p['expected']}, flags {p['flags']:#x}, rows {bad[:12]}")
        if args.json:
            print(json.dumps(dict(path=str(path), **p, contrasts=list(contrast(p)))))
            continue
        print(f"{path}: {p['complete']}/{p['expected']} visits, flags {p['flags']:#x}, "
              f"elapsed {p['elapsed']} Count, {len(bad)} invalid rows")
        for key, rows in summaries(p).items():
            close = distribution(r["first"]["duration"] for r in rows)
            cadence = distribution(r["final_cadence"] for r in rows if "final_cadence" in r)
            if p["profile"] == 2:
                residual = [r["residual_quarter_count"] / 4 for r in rows]
                print(key, "polls", distribution(r["poll_count"] for r in rows),
                      "elapsed", distribution(r["elapsed"] for r in rows), "cadence", cadence,
                      "cadence residual (Count)", [min(residual), median(residual), max(residual)])
            else:
                print(key, "first", close, "last",
                      distribution(r["last"]["duration"] for r in rows if not r["tap"]), "cadence", cadence)


if __name__ == "__main__":
    main()
