#!/usr/bin/env python3
"""Decode the raw #420 AI continuity trace from the optical or USB export."""

import argparse
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">4s4I")
TRIAL = Struct(">88I")
TRIAL_FIELDS = ("arm", "failure", "start", "cpu_status", "mi_mask", "work",
                "offer_lo", "offer_hi", "compare", "saved_count", "restored_count")
SAMPLE_FIELDS = ("lo", "hi", "status_before", "length", "status_after", "mi", "cause")
CHECKPOINTS = (20000, 140000, 260000, 540000, 720000, 880000, 1060000)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Incomplete AI continuity header")
    magic, version, tv, count, verdict = HEADER.unpack_from(raw)
    if (magic != b"AIC1" or version != 1 or tv not in (0, 1, 2) or not 1 <= count <= 6
            or len(raw) != HEADER.size + count * TRIAL.size):
        raise ValueError("Invalid AI continuity capture")
    trials = []
    for words in TRIAL.iter_unpack(raw[HEADER.size:]):
        trial = dict(zip(TRIAL_FIELDS, words[:len(TRIAL_FIELDS)], strict=True))
        sample_words = words[len(TRIAL_FIELDS):]
        samples = [dict(zip(SAMPLE_FIELDS, sample_words[i:i + len(SAMPLE_FIELDS)], strict=True))
                   for i in range(0, len(sample_words), len(SAMPLE_FIELDS))]
        # The pre-check runs on the original Count timeline even in a
        # rollover arm. Blank slots remain visible after an early failure.
        for sample in samples[1:]:
            if any(sample.values()):
                for edge in ("lo", "hi"):
                    sample[f"relative_{edge}"] = (sample[edge] - trial["start"]) & 0xffffffff
        trial["pre"], trial["offer"], trial["ack"] = samples[:3]
        trial["checkpoints"] = [dict(sample, target=target)
                                for target, sample in zip(CHECKPOINTS, samples[3:-1], strict=True)]
        trial["final_ack"] = samples[-1]
        trials.append(trial)
    return {"version": version, "tv": tv, "verdict": verdict, "trials": trials}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(2, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
