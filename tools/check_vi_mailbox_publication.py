#!/usr/bin/env python3
"""Grade VI mailbox loss before raw DP versus after DP and before posting."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

if __package__:
    from . import check_vi_mailbox_deadline as mailbox
else:
    import check_vi_mailbox_deadline as mailbox

EXTRA = struct.Struct(">6I")
STRIDE = mailbox.TRIAL.size + EXTRA.size
SIZE = mailbox.HEADER.size + mailbox.VISITS * mailbox.SLOTS ** 2 * STRIDE
SCHEDULES = ("early", "held_post", "late_dp")
CPU = (420000, 440000, 460000)
GRAPHICS = (749000, 749000, 779000)
POST = (788000, 794000, 800000)


def decode(raw):
    if len(raw) != SIZE or raw[:4] != b"VMP1":
        raise ValueError("Expected the graphics-publication companion packet")
    start = mailbox.HEADER.size
    blocks = [raw[at:at + STRIDE] for at in range(start, len(raw), STRIDE)]
    # Decode the shared guest fields with the existing mailbox decoder.
    core = b"VMD1" + raw[4:start] + b"".join(b[:mailbox.TRIAL.size] for b in blocks)
    result = mailbox.decode(core)
    result["sha256"] = sha256(raw).hexdigest()
    for (_, _, schedule, row), block in zip(mailbox.each(result), blocks, strict=True):
        a, b, waiting, owner, depth, acked = EXTRA.unpack_from(block, mailbox.TRIAL.size)
        row.update(schedule=SCHEDULES[schedule], graphics_post=[a, b],
                   second_vi_graphics=dict(waiting=waiting, owner=owner, depth=depth, dp_acked=acked))
        second = row["fields"][1]["handler"]
        row["timing"].update(dp_ack_minus_second_post=mailbox.difference(row["dp"]["handler"], second),
                             graphics_post_minus_second_post=mailbox.difference([a, b], second),
                             ack_to_publication=mailbox.difference([a, b], row["dp"]["handler"]))
    return result


def causal(report):
    errors = []
    if report["work_offsets"] != list(CPU) or report["gfx_offsets"] != list(GRAPHICS):
        return ["Unexpected companion schedule"]
    for visit, phase, arm, r in mailbox.each(report):
        name = f"visit {visit + 1} phase {phase + 1} {r['schedule']}"
        second = r["fields"][1]
        post = r["graphics_post"]
        raw_dp, ack = (r["dp"][k] for k in ("raw", "handler"))
        state = r["second_vi_graphics"]
        ordered = mailbox.ordered
        if (not ordered(ack, post) or not ordered(r["sp"]["handler"], post)
                or not ordered(post, r["graphics_receive"])
                or not ordered(r["release"], second["raw"])):
            errors.append(f"{name}: graphics owner, ACK, publication or receive order")
        if arm == 0:
            good = (state == dict(waiting=0, owner=0, depth=0, dp_acked=1)
                    and r["taken"] == [1, 2] and ordered(r["first"], second["raw"]))
        else:
            good = (state == dict(waiting=1, owner=1, depth=0, dp_acked=int(arm == 1))
                    and r["taken"] == [1, 3] and ordered(r["graphics_entry"], second["handler"])
                    and ordered(second["handler"], post))
            if arm == 1:
                good &= (ordered(raw_dp, second["raw"]) and ordered(ack, second["handler"])
                         and not second["mi"] & mailbox.MI_DP
                         and POST[phase] <= post[0] - r["anchor"] <= POST[phase] + 1024)
            else:
                good &= ordered(second["handler"], raw_dp)
        if not good:
            errors.append(f"{name}: VI loss or raw DP versus software publication")
    return errors


def early_pairs(report):
    pairs = []
    for visit, phases in enumerate(report["visits"], 1):
        for phase, arms in enumerate(phases, 1):
            early, held = arms[:2]
            metrics = ("release_to_dp", "dp_minus_second_post", "receive_minus_second_post")
            pairs.append(dict(visit=visit, phase=phase, held_minus_early={
                k: mailbox.difference(held["timing"][k], early["timing"][k]) for k in metrics}))
    return pairs


def compare(report, references):
    if any(mailbox.functional(r) or causal(r) for r in references):
        raise ValueError("Physical reference failed the mailbox or graphics sequence checks")
    wanted = mailbox.ranges(references)
    actual = mailbox.ranges([report])
    return {arm: {metric: mailbox.difference(interval, wanted[arm]["timing"][metric])
                  for metric, interval in data["timing"].items()}
            for arm, data in actual.items()}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--report-only", action="store_true")
    args = cli.parse_args()
    report = decode(args.packet.read_bytes())
    result = dict(**report, paired=early_pairs(report), ranges=mailbox.ranges([report]),
                  functional_issues=mailbox.functional(report), causal_issues=causal(report))
    if args.reference:
        refs = [decode(r.read_bytes()) for r in args.reference]
        result["signed_deviations"] = compare(report, refs)
    print(json.dumps(result, indent=2))
    return bool(not args.report_only and (result["functional_issues"] or result["causal_issues"]))


if __name__ == "__main__":
    raise SystemExit(main())
