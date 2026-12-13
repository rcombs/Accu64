#!/usr/bin/env python3
"""Decode #797 mixed COP1 packets and give signed, within-visit Count ranges."""
import argparse
import json
import struct
from collections import defaultdict
from pathlib import Path

MAGIC = 0x434D5831
STATE_NAMES = ("hot", "clean", "dirty")
PATH_NAMES = ("integer", "direct", "bridge")
HEADER = (
    "magic mode visits arms iterations rows bad code code_bytes count_pc load_pc store_pc "
    "demand output donor scanout vi_origin vi_width vi_h_start vi_v_start vi_x_scale vi_y_scale"
).split()
DEVICE = "status cause mi mi_mask busy ai_status vi_control vi_current ri".split()
ROW = (
    "visit state path dependent gap bad beam_open beam_close beam open issue ordered "
    "loaded_integer loaded_cop1 sum product fcsr first_output last_output donor_first donor_last "
    "guard_before guard_after"
).split()


def fields(names, words):
    return dict(zip(names, words, strict=True))


def delta(after, before):
    return (after - before) & 0xFFFFFFFF


def beam_age(row):
    return delta(row["open"], row["beam_close"]), delta(row["open"], row["beam_open"])


def decode(path):
    data = path.read_bytes()
    if len(data) % 4:
        raise ValueError("truncated word")
    words = struct.unpack(f">{len(data) // 4}I", data)
    head_size = len(HEADER) + 2 * len(DEVICE)
    if len(words) < head_size:
        raise ValueError("truncated header")
    header = fields(HEADER, words[:len(HEADER)])
    if header["magic"] != MAGIC or header["mode"] not in (0, 1):
        raise ValueError("expected CMX1 quiet or visible packet")
    if len(words) != head_size + header["rows"] * len(ROW):
        raise ValueError("record count does not match packet size")
    before = fields(DEVICE, words[len(HEADER):len(HEADER) + len(DEVICE)])
    after = fields(DEVICE, words[len(HEADER) + len(DEVICE):head_size])
    rows = [fields(ROW, words[i:i + len(ROW)]) for i in range(head_size, len(words), len(ROW))]
    return header, before, after, rows


def validate(header, before, after, rows):
    if (header["visits"], header["arms"], header["iterations"], len(rows)) != (8, 36, 64, 288):
        raise ValueError("incomplete visit matrix")
    if header["bad"]:
        raise ValueError(f"guest reported bad=0x{header['bad']:x}")
    visible = header["mode"] == 1
    if header["code"] % 32 or not 0 < header["code_bytes"] <= 1024:
        raise ValueError("invalid worker image placement")
    if (header["load_pc"] - header["count_pc"], header["store_pc"] - header["load_pc"]) != (16, 20):
        raise ValueError("invalid timed instruction placement")
    if (header["output"] - header["demand"], header["donor"] - header["demand"]) != (1024, 8192):
        raise ValueError("invalid data placement")
    if visible and (header["vi_origin"], header["vi_width"], header["vi_h_start"],
                    header["vi_v_start"], header["vi_x_scale"], header["vi_y_scale"]) != (
                        header["scanout"], 320, 0x6C02EC, 0x2501FF, 0x200, 0x400):
        raise ValueError("visible VI setup differs")
    for state in (before, after):
        if (state["status"] & 0x24000007 != 0x24000000 or state["mi_mask"] or
                state["cause"] & 0x400 or state["busy"] & ~8 or state["ai_status"] & 0x80000000 or
                state["vi_control"] != (0x13016 if visible else 0)):
            raise ValueError(f"non-matching device guard {state}")

    for i, row in enumerate(rows):
        visit, step = divmod(i, 36)
        arm = 35 - step if visit & 1 else step
        actual = tuple(row[name] for name in ("visit", "state", "path", "dependent", "gap"))
        if actual != (visit, 1 + arm // 12, arm // 4 % 3, arm // 2 % 2, arm % 2):
            raise ValueError(f"row {i} is out of order")
        if row["bad"] or row["open"] == row["issue"]:
            raise ValueError(f"row {i} failed guest checks")
        if visible:
            lo, hi = beam_age(row)
            if row["beam"] != 192 or not 0 <= lo <= hi <= 1024:
                raise ValueError(f"row {i} missed beam aperture")
        elif row["beam"] or row["beam_open"] or row["beam_close"]:
            raise ValueError(f"row {i} has unexpected beam samples")
        loaded = (0x3FC00000, 0xDEAD0000)
        if (row["loaded_integer"], row["loaded_cop1"]) != (loaded if row["path"] == 0 else loaded[::-1]):
            raise ValueError(f"row {i} failed load witness")
        dirty = 0xFFFF if row["state"] == 3 else 0
        expected = (0x40100000, 0xC0400000, 0, 0x40300000, 0x40300000,
                    0x81E3D624 ^ dirty, 0x81E3D624 ^ (508 * 0x010203) ^ dirty, 0x17C2834B, 0xB7294D6E)
        keys = ("sum", "product", "fcsr", "first_output", "last_output",
                "donor_first", "donor_last", "guard_before", "guard_after")
        if tuple(row[name] for name in keys) != expected:
            raise ValueError(f"row {i} failed result or backing witness")


def summarize(rows, visible):
    absolute, signed, matched = (defaultdict(list) for _ in range(3))
    keyed = {(r["visit"], r["state"], r["path"], r["dependent"], r["gap"]): r for r in rows}
    for (visit, state, path, dependent, gap), row in keyed.items():
        s, p = STATE_NAMES[state - 1], PATH_NAMES[path]
        candidates = []
        if dependent:
            candidates.append((f"connected-independent/{s}/{p}/gap{gap}", state, path, 0, gap))
        if gap:
            candidates.append((f"gap1-gap0/{s}/{p}/dependent{dependent}", state, path, dependent, 0))
        if path:
            candidates.append((f"{p}-integer/{s}/dependent{dependent}/gap{gap}", state, 0, dependent, gap))
        if path == 2:
            candidates.append((f"bridge-direct/{s}/dependent{dependent}/gap{gap}", state, 1, dependent, gap))
        if state > 1:
            prior = STATE_NAMES[state - 2]
            candidates.append((f"{s}-{prior}/{p}/dependent{dependent}/gap{gap}", state - 1, path, dependent, gap))
        for end in ("issue", "ordered"):
            duration = delta(row[end], row["open"])
            absolute[f"{s}/{p}/dependent{dependent}/gap{gap}/{end}"].append(duration)
            for name, *key in candidates:
                control = keyed[(visit, *key)]
                contrast = duration - delta(control[end], control["open"])
                signed[f"{name}/{end}"].append(contrast)
                if visible:
                    low, high = beam_age(row)
                    control_low, control_high = beam_age(control)
                    if max(low, control_low) <= min(high, control_high):
                        matched[f"{name}/{end}"].append(contrast)
    return absolute, signed, matched


def band(values):
    return {"n": len(values), "min": min(values), "max": max(values)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reports = {}
    for path in args.packets:
        try:
            header, before, after, rows = decode(path)
            validate(header, before, after, rows)
        except (OSError, ValueError) as exc:
            parser.exit(1, f"{path}: {exc}\n")
        absolute, signed, matched = summarize(rows, header["mode"] == 1)
        reports[str(path)] = {
            "header": header,
            "before": before,
            "after": after,
            "absolute": {key: band(value) for key, value in sorted(absolute.items())},
            "signed": {key: band(value) for key, value in sorted(signed.items())},
            "beam_matched_signed": {key: band(value) for key, value in sorted(matched.items())},
            "rows": rows,
        }
        if not args.json:
            print(f"{path} {len(rows)} valid visits, {sum(map(len, matched.values()))} matched visible timing contrasts")
            for key, values in sorted(signed.items()):
                if key.endswith("/issue"):
                    print(f"{key:<53} {min(values):+d}…{max(values):+d} Count")
    if args.json:
        print(json.dumps(reports, indent=2))


if __name__ == "__main__":
    main()
