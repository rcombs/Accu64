#!/usr/bin/env python3
"""Decode PDT1's PI offer, Cause, exception, ACK and restart intervals."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_dcache_paired_store import intersection, signed, ticks


MAGIC = 0x50445431
HEADER = Struct(">41I")
ARM = Struct(">170I")
MODES = ("held", "warm", "i-conflict", "dirty-frame-victim")
HEADER_FIELDS = """
magic version full expected complete flags stride elapsed asset source dest vector handler runner offer spin
spin_end resume frame
""".split()
ARM_FIELDS = """
visit mode flags elapsed payload_errors guard_errors victim_errors data_hash sp_before dp_before ai_before
si_before ri_before sp_after dp_after ai_after si_after ri_after source line pre_beam beam edge_lo edge_hi stop
complete i_pre_first i_pre_last d_pre_first d_pre_last i_post_first i_post_last d_post_first d_post_last
victim_pre_first victim_pre_last victim_post_first victim_post_last raw
""".split()
BLOCK_FIELDS = """
issue_lo issue_hi beam_before beam_after start_mi start_pi entry context epc cause entry_sr raw_lo raw_hi
raw_cause recognition_lo recognition_hi mi irq_pi ack_lo ack_hi clear_lo clear_hi clear_mi eret resume
exit_sr reg_errors end_dram end_cart end_pi end_mi bytes
""".split()


def interval(lo, hi, origin_lo, origin_hi):
    return [signed(ticks(lo, origin_hi)), signed(ticks(hi, origin_lo))]


def decode_arm(words):
    a = dict(zip(ARM_FIELDS, words[:39], strict=True))
    if a["visit"] > 1 or a["mode"] >= len(MODES) or a["complete"] > 4:
        raise ValueError("invalid PDT1 arm")
    a["blocks"] = []
    for i in range(4):
        j = 42 + 32 * i
        a["blocks"].append(dict(zip(BLOCK_FIELDS, words[j:j + 32], strict=True)))
    return a


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("truncated PDT1 header")
    words = HEADER.unpack_from(data)
    p = dict(zip(HEADER_FIELDS, words[:19], strict=True))
    if ((p["magic"], p["version"], p["stride"]) != (MAGIC, 1, ARM.size)
            or p["full"] not in (0, 1) or p["complete"] > p["expected"]
            or p["expected"] != (8 if p["full"] else 4)
            or len(data) != HEADER.size + p["complete"] * ARM.size):
        raise ValueError("invalid PDT1 header or size")
    p["domain"] = words[19:23]
    p["vi"] = words[23:37]
    p["grade"] = dict(zip(("kind", "value", "lower", "upper"), words[37:], strict=True))
    if p["grade"]["kind"] in (3, 8):
        for name in ("value", "lower", "upper"):
            p["grade"][name] = signed(p["grade"][name])
    p["arms"] = [decode_arm(words) for words in ARM.iter_unpack(data[HEADER.size:])]
    return p


def times(arm, block, i):
    if arm["mode"]:
        start, end = block["entry"], block["entry"]
    else:
        start, end = block["raw_lo"], block["raw_hi"]
    s = dict(
        bytes=block["bytes"], beam=[block["beam_before"], block["beam_after"]],
        offer_from_anchor=interval(block["issue_lo"], block["issue_hi"], arm["edge_lo"], arm["edge_hi"]),
        publication_or_vector=interval(start, end, block["issue_lo"], block["issue_hi"]),
        raw_mi=block["mi"], co_pending=block["mi"] & ~0x10,
        recognition=interval(block["recognition_lo"], block["recognition_hi"], start, end),
        recognition_to_ack=interval(block["ack_lo"], block["ack_hi"], block["recognition_lo"], block["recognition_hi"]),
        ack_to_clear=interval(block["clear_lo"], block["clear_hi"], block["ack_lo"], block["ack_hi"]),
        ack_to_resume=interval(block["resume"], block["resume"], block["ack_lo"], block["ack_hi"]),
        clear_to_resume=interval(block["resume"], block["resume"], block["clear_lo"], block["clear_hi"]),
    )
    if arm["mode"]:
        s.update(context=ticks(block["context"], block["entry"]), eret_to_resume=ticks(block["resume"], block["eret"]))
    if i + 1 < arm["complete"]:
        next_block = arm["blocks"][i + 1]
        resume = block["resume"]
        s["resume_to_next"] = interval(next_block["issue_lo"], next_block["issue_hi"], resume, resume)
    return s


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def summarize(packet, reference=None):
    result = {k: v for k, v in packet.items() if k != "arms"}
    summary = {}
    for a in packet["arms"]:
        name = f"{a['visit']}/{MODES[a['mode']]}"
        summary[name] = dict(flags=a["flags"], phase_source_line=a["beam"], complete=a["complete"],
                             blocks=[times(a, b, i) for i, b in enumerate(a["blocks"][:a["complete"]])])
    result["trains"] = summary
    result["first_vector_minus_held"] = {}
    for visit in range(2 if packet["full"] else 1):
        for mode in MODES[1:]:
            key, control = f"{visit}/{mode}", f"{visit}/held"
            if key not in summary or control not in summary:
                continue
            a, b = summary[key], summary[control]
            if a["flags"] or b["flags"] or not a["complete"] or not b["complete"]:
                continue
            x, y = a["blocks"][0], b["blocks"][0]
            phase = intersection(x["offer_from_anchor"], y["offer_from_anchor"])
            result["first_vector_minus_held"][key] = dict(
                phase=phase, delta=subtract(x["publication_or_vector"], y["publication_or_vector"]),
            )
    if reference is not None:
        refs = summarize(reference)["trains"]
        result["packet_minus_reference"] = {}
        for key, arm in summary.items():
            if key not in refs or arm["flags"] or refs[key]["flags"]:
                continue
            comparisons = []
            for a, b in zip(arm["blocks"], refs[key]["blocks"], strict=True):
                phase = intersection(a["offer_from_anchor"], b["offer_from_anchor"])
                matched = phase is not None and a["beam"] == b["beam"]
                comparisons.append(dict(
                    phase=phase, matched=matched,
                    publication_or_vector=subtract(a["publication_or_vector"], b["publication_or_vector"])
                    if matched else None,
                    ack_to_resume=subtract(a["ack_to_resume"], b["ack_to_resume"]) if matched else None,
                ))
            result["packet_minus_reference"][key] = comparisons
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        other = decode(args.reference.read_bytes()) if args.reference else None
        output = summarize(packet, other) if args.summary or other else packet
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(output, indent=2))
    if (args.check or args.check_timing) and (packet["flags"] or packet["complete"] != packet["expected"]):
        parser.exit(1, f"PDT1 flags {packet['flags']:#x}, completed {packet['complete']}/{packet['expected']}\n")
    if args.check_timing:
        g = packet["grade"]
        if g["kind"] != 8 or not g["lower"] <= g["value"] <= g["upper"]:
            parser.exit(1, f"PDT1 timing result {g}\n")


if __name__ == "__main__":
    main()
