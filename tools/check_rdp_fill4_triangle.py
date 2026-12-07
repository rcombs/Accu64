#!/usr/bin/env python3
"""Decode the standalone RGBA4 FILL triangle witness."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import subtract

MAGIC = 0x46345431
HOLD = 3750000
MI_DP = 0x20
CHECKPOINTS = (0, 2048, 16384, 262144, HOLD)
VARIANTS = ("nop-long", "rgba16-long", "rgba4-short", "rgba4-long", "rgba4-write")
STATES = ("target", "successor")
IMAGE_KEYS = ("changed_words", "hash", "first_word", "last_word")
UNCHANGED = dict(zip(IMAGE_KEYS, (0, 0x185FDDC5, 0xFFFFFFFF, 0xFFFFFFFF), strict=True))
MARKERS = {0x296B296B: "clear", 0x07C107C1: "painted"}
STATUS_BITS = {"pipe_busy": 0x20, "command_busy": 0x40, "dma_busy": 0x100,
               "end_pending": 0x200, "start_pending": 0x400}
HEADER_WORDS = 38
STAGE_WORDS = 7 + len(CHECKPOINTS) * 18
IMAGE_OFFSET = HEADER_WORDS + len(STATES) * STAGE_WORDS


def decode(raw):
    if len(raw) != 1240:
        raise ValueError("Wrong FILL triangle packet size")
    a = struct.unpack(">310I", raw)
    if a[:3] != (MAGIC, 1, 1) or a[4] >= len(VARIANTS) or a[5] != HOLD:
        raise ValueError("Invalid FILL triangle packet header")

    stages = {}
    images = {}
    for n, key in enumerate(("color_before_successor", "color_after_successor", "depth")):
        i = IMAGE_OFFSET + n * 4
        images[key] = dict(zip(IMAGE_KEYS, a[i:i + 4], strict=True))
    for name, offset in zip(STATES, (HEADER_WORDS, HEADER_WORDS + STAGE_WORDS), strict=True):
        offer, fetch, irq = (list(a[offset + i:offset + i + 2]) for i in (0, 2, 4))
        samples = []
        for i, checkpoint in enumerate(CHECKPOINTS):
            j = offset + 7 + i * 18
            s = a[j:j + 18]
            samples.append(dict(
                nominal_after_end=checkpoint, count=list(s[:2]),
                start=s[2], end=s[3], current=s[4], status=s[5], mi=s[6],
                clock=s[7], flags={key: bool(s[5] & bit) for key, bit in STATUS_BITS.items()},
                buffer_busy=s[8], pipe_busy=s[9], tmem=s[10],
                ram_count=list(s[11:13]), prefix_changed_words=s[13],
                prefix_hash=s[14], prefix_first_word=s[15], prefix_last_word=s[16],
                marker=s[17]))
        stages[name] = dict(
            offer=offer, fetched=fetch, irq=irq, ack=a[offset + 6], samples=samples,
            offer_to_fetched=subtract(fetch, offer) if fetch[1] else None,
            offer_to_irq=subtract(irq, offer) if irq[1] else None,
            fetched_to_irq=subtract(irq, fetch) if fetch[1] and irq[1] else None)

    return dict(
        variant=VARIANTS[a[4]], failed=a[3], hold=a[5], tv=a[6], sp=a[7], vi=a[8],
        ai=a[9], modes=a[10], color_address=a[11], depth_address=a[12],
        primer_color_address=a[13], marker_color_address=a[14], target_range=list(a[15:17]),
        successor_range=list(a[17:19]), primer_irq=a[19], primer_ack=a[20],
        primer_color_errors=a[21], triangles=[list(a[22:30]), list(a[30:38])],
        stages=stages, **images,
        marker_errors=a[IMAGE_OFFSET + 12], guard_errors=a[IMAGE_OFFSET + 13],
        color_prefix=list(a[IMAGE_OFFSET + 14:]))


def functional(data):
    errors = []
    if (data["failed"] or data["tv"] != 1 or data["sp"] & 0xD != 1
            or not data["primer_irq"] & MI_DP or data["primer_ack"] & MI_DP
            or data["primer_color_errors"]):
        errors.append("quiet setup or acknowledged primer")
        return errors
    if data["depth"] != UNCHANGED:
        errors.append("depth changed")
    if data["guard_errors"] or data["marker_errors"]:
        errors.append("surface guards or marker footprint")
    target_bytes = 17 * 8
    if data["variant"] != "rgba4-short":
        target_bytes += (2048 + 2) * 8
    if data["target_range"][1] - data["target_range"][0] != target_bytes:
        errors.append("target command extent")
    if data["successor_range"][1] - data["successor_range"][0] != 56:
        errors.append("successor command extent")
    for name in STATES:
        stage = data["stages"][name]
        start, end = data[f"{name}_range"]
        if not 0 < start < end <= 0x400000 or (start | end) & 7:
            errors.append(f"{name} range alignment")
        if stage["ack"] & MI_DP:
            errors.append(f"{name} raw MI.DP after ACK")
        if not 0 <= stage["offer"][0] <= stage["offer"][1]:
            errors.append(f"{name} END write bracket")
        after = stage["offer"][1]
        for sample in stage["samples"]:
            if (sample["current"] & 7
                    or not max(after, stage["offer"][1] + sample["nominal_after_end"])
                    <= sample["count"][0] <= sample["count"][1]
                    <= sample["ram_count"][0] <= sample["ram_count"][1]):
                errors.append(f"{name} Count bracket or cursor alignment")
                break
            after = sample["ram_count"][1]
        for key, present in (("fetched", lambda s: s["current"] == end),
                             ("irq", lambda s: s["mi"] & MI_DP)):
            first = next((s for s in stage["samples"] if present(s)), None)
            if (first is None and stage[key][1]) or (first is not None and stage[key][1] != first["count"][1]):
                errors.append(f"{name} {key} bracket")
    if data["stages"]["successor"]["samples"][-1]["marker"] not in MARKERS:
        errors.append("successor marker value")
    return errors


def seed(index):
    word = index + 16
    return ((0xA74B32D5 + 0x63A78B * word) ^ (word << 9)) & 0xFFFFFFFF


def outcome(data):
    results = {}
    base = data["target_range"][0]
    for name in STATES:
        samples = data["stages"][name]["samples"]
        before, last = samples[-2:]
        results[f"{name}_accepted_range"] = [last["start"] - base, last["end"] - base]
        results[f"{name}_current_offsets"] = [sample["current"] - base for sample in (before, last)]
        for flag in STATUS_BITS:
            results[f"{name}_{flag}"] = last["flags"][flag]
        results[f"{name}_raw_dp"] = bool(last["mi"] & MI_DP)
    results["successor_marker"] = MARKERS.get(
        data["stages"]["successor"]["samples"][-1]["marker"], "unexpected")
    for key in ("color_before_successor", "color_after_successor"):
        results[key] = data[key]
    results["changed_prefix_words"] = {
        str(i): word for i, word in enumerate(data["color_prefix"]) if word != seed(i)
    }
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["functional_issues"] = functional(data)
    data["outcome"] = outcome(data)
    data["differences"] = {}
    if args.reference and not data["failed"]:
        expected = json.loads(args.reference.read_text())[data["variant"]]
        for key, observed in data["outcome"].items():
            if observed != expected[key]:
                data["differences"][key] = dict(observed=observed, expected=expected[key])
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    print(json.dumps({key: data[key] for key in
                      ("variant", "outcome", "functional_issues", "differences")}))
    return bool(data["functional_issues"] or data["differences"])


if __name__ == "__main__":
    raise SystemExit(main())
