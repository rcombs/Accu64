#!/usr/bin/env python3
"""Decode VYR1 (#1158 parameter 1) and retain signed CMD_BUSY/IRQ bounds."""

import argparse
import json
import struct
from pathlib import Path

HEADER = struct.Struct(">4s9I")
ROW = struct.Struct(">126I")
ARMS = ("live", "no-yield", "drained")
SAMPLES = ("yield", "before_resume", "after_resume", "middle_end", "final_sp", "before_audio", "settled")
SP_EVENTS = ("first", "final", "audio")
PIXELS = [0x9C679C67] * 2 + [0xBDE7BDE7] * 2 + [0x6B9D6B9D] * 2
MI_DP = 0x20
CMD_BUSY = 0x40


def stamps(words, epoch):
    return [(word - epoch) & 0xFFFFFFFF for word in words]


def difference(after, before):
    return [after[0] - before[1], after[1] - before[0]]


def triplet(words, epoch):
    a, b, c, d = stamps(words[::2], epoch)
    return {
        "status_before": {"count": [a, b], "value": words[1]},
        "mi": {"count": [b, c], "value": words[3]},
        "status_after": {"count": [c, d], "value": words[5]},
    }


def decode_run(words):
    return dict(
        dpc={name: dict(zip(
            ("count", "start", "end", "current", "status", "mi", "vi"),
            (words[i:i + 2], *words[i + 2:i + 7], words[81 + i // 7]),
            strict=True,
        )) for name, i in zip(SAMPLES, range(0, 49, 7), strict=True)},
        sp={name: dict(zip(
            ("release", "irq", "pc", "status", "mi", "after_ack"),
            (words[i:i + 2], words[i + 2:i + 4], *words[i + 4:i + 8]),
            strict=True,
        )) for name, i in zip(SP_EVENTS, range(49, 73, 8), strict=True)},
        request=words[73:75], prefix=words[75:77], terminal_current=words[77:79],
        raw_dp=words[79:81], launch_vi=words[88], h_start=words[89], origin=words[90],
        ai_len=words[91:93], segments=words[93], pixels=words[94:100],
        after_dp_ack=words[100], failed=words[101],
    )


def decode(payload):
    magic, stride, count, complete, failed, phases, code, work, base, version = HEADER.unpack_from(payload)
    if (magic, version, stride, phases, count) != (b"VYR1", 1, ROW.size, 8, 24):
        raise ValueError("Unexpected VYR1 header")
    if len(payload) != HEADER.size + count * stride or complete > count:
        raise ValueError("Unexpected VYR1 size")
    visits = []
    for i in range(complete):
        words = list(ROW.unpack_from(payload, HEADER.size + i * stride))
        visit, arm, phase, epoch, flags = words[:5]
        poll, busy, idle = stamps(words[5:8], epoch)
        negative = triplet(words[8:15], epoch) if words[12] else None
        positive = triplet(words[15:22], epoch) if words[18] & MI_DP else None
        run = decode_run(words[24:])
        clear = [busy, idle] if all(words[6:8]) else None
        order = None
        if positive:
            if positive["status_after"]["value"] & CMD_BUSY:
                order = "busy-after-positive-mi"
            elif positive["status_before"]["value"] & CMD_BUSY:
                order = "busy-before-and-idle-after-positive-mi"
            else:
                order = "idle-on-both-sides-of-positive-mi"
        visits.append(dict(
            visit=visit, arm=ARMS[arm], phase=phase, epoch=epoch, failed=flags,
            poll_open=poll, negative=negative, positive=positive, sampled_order=order,
            busy_clear=clear, ack=words[22:24], run=run,
            busy_clear_minus_raw_dp=difference(clear, run["raw_dp"]) if clear and positive else None,
            raw_dp_after_audio_release=difference(run["raw_dp"], run["sp"]["audio"]["release"]),
        ))
    return dict(magic="VYR1", complete=complete, failed=failed, code=code, work=work, command_base=base,
                visits=visits)


def check(report):
    if report["complete"] != 24 or report["failed"]:
        raise ValueError(f"VYR1 incomplete or flagged ({report['complete']}, {report['failed']:#x})")
    if (report["code"], report["work"]) != (0x801FC200, 0x801FC600):
        raise ValueError("Unexpected fixed observer placement")
    for i, row in enumerate(report["visits"]):
        repeat, slot = divmod(i, len(ARMS))
        arm = ARMS[-1 - slot if repeat & 1 else slot]
        if (row["visit"], row["phase"], row["arm"], row["failed"]) != (repeat, repeat * 6, arm, 0):
            raise ValueError(f"Invalid layout or flags at row {i}")
        run, neg, pos = row["run"], row["negative"], row["positive"]
        if neg is None or pos is None or row["busy_clear"] is None:
            raise ValueError(f"Missing edge bounds at row {i}")
        samples = [probe[key] for probe in (neg, pos) for key in ("status_before", "mi", "status_after")]
        if any(not 0 <= b - a <= 128 for a, b in [sample["count"] for sample in samples] + [row["ack"]]):
            raise ValueError(f"Read aperture out of bounds at row {i}")
        if not (row["poll_open"] <= samples[0]["count"][0] <= samples[2]["count"][1] <= samples[3]["count"][0]
                and max(samples[-1]["count"][1], row["busy_clear"][1]) <= row["ack"][0]
                and row["busy_clear"][0] <= row["busy_clear"][1]
                and run["raw_dp"] == [neg["mi"]["count"][0], pos["mi"]["count"][1]]
                and not neg["mi"]["value"] & MI_DP):
            raise ValueError(f"Invalid edge chronology at row {i}")
        settled = run["dpc"]["settled"]
        if (run["failed"] or not (settled["mi"] & MI_DP) or run["after_dp_ack"] & MI_DP
                or settled["current"] != settled["end"] or settled["status"] & 0x740
                or run["pixels"] != PIXELS or run["segments"] != 3 or not run["ai_len"][0]
                or run["h_start"] != 0x006C02EC or run["launch_vi"] & 0x3FE != 192
                or any(not (event["mi"] & 1) or event["after_ack"] & 1 for event in run["sp"].values())):
            raise ValueError(f"Workload, surface or acknowledge guard failed at row {i}")
        audio = row["raw_dp_after_audio_release"]
        if (arm == "drained" and audio[1] >= 0) or (arm != "drained" and audio[0] <= 0):
            raise ValueError(f"Unexpected IRQ order relative to the audio release at row {i}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (IndexError, OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
