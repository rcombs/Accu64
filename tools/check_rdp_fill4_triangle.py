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
RASTER_VARIANTS = ("moving-short", "moving-long", "step-long")
VARIANTS = ("nop-long", "rgba16-long", "rgba4-short", "rgba4-long", "rgba4-write") + RASTER_VARIANTS
SCOUT_VARIANTS = dict(zip((6, 7, 13), RASTER_VARIANTS, strict=True))
MOVING_EDGES = [0x08800044, 0x01F03D00, 0x00260000, 0, 0x00030000, 0x00000600, 0x00290000, 0xFFFFFE00]
STEP_EDGES = [0x088001B8, 0x0080000C, 0x00280000, 0, 0x002A0000, 0, 0x002F0000, 0]
STATES = ("target", "successor")
IMAGE_KEYS = ("changed_words", "hash", "first_word", "last_word")
UNCHANGED = dict(zip(IMAGE_KEYS, (0, 0x185FDDC5, 0xFFFFFFFF, 0xFFFFFFFF), strict=True))
MARKERS = {0x296B296B: "clear", 0x07C107C1: "painted"}
STATUS_BITS = {"pipe_busy": 0x20, "command_busy": 0x40, "dma_busy": 0x100,
               "end_pending": 0x200, "start_pending": 0x400}
STAGE_WORDS = 7 + len(CHECKPOINTS) * 18
RASTER_KEYS = ("color_before_successor", "color_after_successor", "first_color_word", "changed_prefix_words")


def decode(raw):
    if len(raw) not in (1220, 1240):
        raise ValueError("Wrong FILL triangle packet size")
    a = struct.unpack(f">{len(raw) // 4}I", raw)
    scout = len(raw) == 1220
    variants = SCOUT_VARIANTS if scout else dict(enumerate(VARIANTS))
    if a[:3] != (MAGIC, 1, 1) or a[4] not in variants or a[5] != HOLD:
        raise ValueError("Invalid FILL triangle packet header")
    header_words = 30 if scout else 38
    image_words = 5 if scout else 4
    image_offset = header_words + len(STATES) * STAGE_WORDS
    guard_offset = image_offset + 3 * image_words
    triangles = [list(a[i:i + 8]) for i in range(22, header_words, 8)]

    stages = {}
    images = {}
    for n, key in enumerate(("color_before_successor", "color_after_successor", "depth")):
        i = image_offset + n * image_words
        images[key] = dict(zip(IMAGE_KEYS, a[i:i + 4], strict=True))
    for name, offset in zip(STATES, (header_words, header_words + STAGE_WORDS), strict=True):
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
        variant=variants[a[4]], failed=a[3], hold=a[5], tv=a[6], sp=a[7], vi=a[8],
        ai=a[9], modes=a[10], color_address=a[11], depth_address=a[12],
        primer_color_address=a[13], marker_color_address=a[14], target_range=list(a[15:17]),
        successor_range=list(a[17:19]), primer_irq=a[19], primer_ack=a[20],
        primer_color_errors=a[21], triangles=triangles,
        stages=stages, **images,
        marker_errors=a[guard_offset], guard_errors=a[guard_offset + 1],
        color_prefix=list(a[guard_offset + 2:]))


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
    variant = data["variant"]
    target_bytes = (10 if variant in RASTER_VARIANTS else 17) * 8
    if variant not in ("rgba4-short", "moving-short"):
        target_bytes += (2048 + 2) * 8
    if data["target_range"][1] - data["target_range"][0] != target_bytes:
        errors.append("target command extent")
    if variant in RASTER_VARIANTS:
        edges, *other = data["triangles"]
        if edges != (STEP_EDGES if variant == "step-long" else MOVING_EDGES) or any(any(e) for e in other):
            errors.append("single-triangle edge words")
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
        if data["variant"] in RASTER_VARIANTS:
            results[f"{name}_status"] = last["status"]
    results["successor_marker"] = MARKERS.get(
        data["stages"]["successor"]["samples"][-1]["marker"], "unexpected")
    for key in ("color_before_successor", "color_after_successor"):
        results[key] = data[key]
    results["changed_prefix_words"] = {
        str(i): word for i, word in enumerate(data["color_prefix"]) if word != seed(i)
    }
    if data["variant"] in RASTER_VARIANTS:
        results["first_color_word"] = data["color_prefix"][0]
    return results


def compare(observed, expected):
    differences = {key: dict(observed=value, expected=expected[key])
                   for key, value in observed.items() if value != expected[key]}
    scores = dict(raster=[key for key in differences if key in RASTER_KEYS],
                  fifo_irq=[key for key in differences if key not in RASTER_KEYS])
    return differences, scores


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["functional_issues"] = functional(data)
    data["outcome"] = outcome(data)
    data["differences"], data["score_failures"] = {}, None
    if args.reference and not data["failed"]:
        expected = json.loads(args.reference.read_text())[data["variant"]]
        data["differences"], data["score_failures"] = compare(data["outcome"], expected)
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    print(json.dumps({key: data[key] for key in
                      ("variant", "outcome", "functional_issues", "differences", "score_failures")}))
    return bool(data["functional_issues"] or data["differences"])


if __name__ == "__main__":
    raise SystemExit(main())
