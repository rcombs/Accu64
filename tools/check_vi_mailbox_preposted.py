#!/usr/bin/env python3
"""Compare preposted graphics completion and the second VI mailbox post."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

if __package__:
    from . import check_vi_mailbox_deadline as mailbox
else:
    import check_vi_mailbox_deadline as mailbox

HEADER = struct.Struct(">23I")
EXTRA = struct.Struct(">16I")
STRIDE = mailbox.TRIAL.size + EXTRA.size
SIZE = HEADER.size + mailbox.VISITS * mailbox.SLOTS ** 2 * STRIDE
ARMS = ("preposted", "before_second", "after_second")
WORK = (545000, 577000, 608000)
RELEASE = 240000
PUBLICATION = (0, 775000, 789000)
DIFFERENCE = mailbox.difference
ORDERED = mailbox.ordered


def decode(raw):
    if len(raw) != SIZE or raw[:4] != b"VMQ1":
        raise ValueError(f"Expected a {SIZE}-byte preposted mailbox report")
    start = HEADER.size
    blocks = [raw[at:at + STRIDE] for at in range(start, len(raw), STRIDE)]
    core = b"VMD1" + raw[4:mailbox.HEADER.size] + b"".join(b[:mailbox.TRIAL.size] for b in blocks)
    result = mailbox.decode(core)
    result["sha256"] = sha256(raw).hexdigest()
    result["publication_offsets"] = list(HEADER.unpack_from(raw)[20:23])
    for (_, _, arm, r), block in zip(mailbox.each(result), blocks, strict=True):
        w = EXTRA.unpack_from(block, mailbox.TRIAL.size)
        graphics, beam = list(w[:2]), list(w[6:8])
        posts = [list(w[i:i + 2]) for i in range(8, 14, 2)]
        fields = r["fields"]
        for event, post in zip(fields, posts, strict=True):
            event["post"] = post
        r.update(arm=ARMS[arm], graphics_post=graphics, launch=beam, previous_beam=w[14],
                 second_steps=w[15], graphics_at_second=dict(zip(
                     ("waiting", "owner", "depth", "dp_acked"), w[2:6], strict=True)))
        second = posts[1]
        work_finish = [r["work"][1]] * 2
        r["timing"].update(
            launch_to_first_raw_vi=DIFFERENCE(fields[0]["raw"], beam),
            launch_to_second_raw_vi=DIFFERENCE(fields[1]["raw"], beam),
            launch_to_second_post=DIFFERENCE(second, beam),
            raw_vi_period=DIFFERENCE(fields[1]["raw"], fields[0]["raw"]),
            second_raw_to_post=DIFFERENCE(second, fields[1]["raw"]),
            cpu_minus_second_post=DIFFERENCE(work_finish, second),
            dp_minus_second_post=DIFFERENCE(r["dp"]["raw"], second),
            graphics_post_minus_second_post=DIFFERENCE(graphics, second),
            dp_ack_to_graphics_post=DIFFERENCE(graphics, r["dp"]["handler"]),
            receive_minus_second_post=DIFFERENCE(r["first"], second))
    return result


def functional(report):
    errors = []
    if ((report["failed"], report["tv"], report["complete"], report["checksum"], report["steps"],
         report["visit_count"], report["width"], report["rows"]) !=
            (0, 1, 27, mailbox.CHECKSUM, 8192, mailbox.VISITS, 320, 64)):
        errors.append(f"Setup {report['failed']:#x}, {report['complete']}/27 completed")
    if (report["end"] - report["start"] != 56 or report["walk"] & 8191 or report["start"] & 15
            or report["work_offsets"] != list(WORK) or report["gfx_offsets"] != [RELEASE] * 3
            or report["publication_offsets"] != list(PUBLICATION)):
        errors.append("Command range, walker alignment or schedule")
    for visit, phase, arm, r in mailbox.each(report):
        label = f"visit {visit + 1} phase {phase + 1} {ARMS[arm]}"
        post = r["graphics_post"]
        errors.extend(mailbox.trial_issues(r, visit, phase, arm, WORK[phase], RELEASE, report["end"],
                                          [mailbox.COLOR, mailbox.COLOR, mailbox.GUARD], graphics_post=post))
        first, second, third = r["fields"]
        launch = r["launch"]
        if (r["previous_beam"] & 0x3fe != 190 or not 0 <= launch[0] <= launch[1] < first["raw"][0]):
            errors.append(f"{label}: incoming VI beam bracket")
        for e in (first, second, third):
            post_lo, post_hi = e["post"]
            if e["raw"][1]:
                valid = 0 < e["handler"][0] <= post_lo <= post_hi <= e["handler"][1]
            else:
                valid = post_lo == post_hi == 0
            if not valid:
                errors.append(f"{label}: software post cut")
        if (not ORDERED(r["dp"]["handler"], r["work"]) or
                not ORDERED(r["dp"]["handler"], post) or not ORDERED(r["sp"]["handler"], post)
                or post[0] - r["anchor"] < PUBLICATION[arm]):
            errors.append(f"{label}: early real DP or controlled graphics publication")
        during = second["handler"]
        published = ORDERED(post, during)
        consumed = ORDERED(r["graphics_receive"], during)
        waiting = ORDERED(r["graphics_entry"], during) and not published
        expected = dict(owner=int(not published), depth=int(published and not consumed),
                        waiting=int(waiting), dp_acked=1)
        steps = r["second_steps"]
        if (r["graphics_at_second"] != expected or second["mi"] & mailbox.MI_DP
                or not 0 <= steps <= report["steps"] or steps % 64
                or (steps == report["steps"]) != ORDERED(r["work"], during)):
            errors.append(f"{label}: CPU, graphics and ACK state at the second VI")
    return errors


def controls(report):
    """Check which scheduled delivery paths were actually exercised."""
    errors = []
    for visit, phase, arm, r in mailbox.each(report):
        label = f"visit {visit + 1} phase {phase + 1} {ARMS[arm]}"
        post = r["graphics_post"]
        second = r["fields"][1]["post"]
        if arm == 0:
            if not r["graphics_ready"] or not ORDERED(post, r["work"]):
                errors.append(f"{label}: graphics was not already queued")
        elif not (ORDERED(post, second) if arm == 1 else ORDERED(second, post)):
            errors.append(f"{label}: graphics publication missed its side of the VI post")
    for visit, phases in enumerate(report["visits"], 1):
        if phases[0][0]["taken"] != [1, 2] or phases[-1][0]["taken"] != [1, 3]:
            errors.append(f"visit {visit}: preposted graphics did not exercise both CPU deadline outcomes")
        if phases[0][1]["taken"] != [1, 2] or phases[0][2]["taken"] != [1, 3]:
            errors.append(f"visit {visit}: held graphics controls did not exercise both post outcomes")
    return errors


def comparisons(report, refs):
    physical, observed = mailbox.ranges(refs), mailbox.ranges([report])
    residuals = {
        arm: {key: DIFFERENCE(span, physical[arm]["timing"][key])
              for key, span in row["timing"].items()}
        for arm, row in observed.items()
    }
    metrics = {
        "workload": ("cpu_active", "cpu_wall", "cpu_minus_second_post"),
        "incoming_vi": ("launch_to_first_raw_vi", "launch_to_second_raw_vi", "launch_to_second_post", "raw_vi_period"),
        "publication": ("release_to_dp", "graphics_post_minus_second_post", "second_raw_to_post", "graphics_wait"),
        "deadline": ("receive_minus_second_post",),
    }
    scores = {category: [f"{arm}/{metric}" for arm, row in residuals.items() for metric in keys
                         if not row[metric][0] <= 0 <= row[metric][1]]
              for category, keys in metrics.items()}
    scores["deadline"].extend(f"{arm}/second_field" for arm, row in observed.items()
                              if set(row["second_fields"]) - set(physical[arm]["second_fields"]))
    return dict(physical=physical, signed_residuals=residuals, timing_issues=scores)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--check-reference", action="store_true")
    cli.add_argument("--summary", action="store_true")
    args = cli.parse_args()
    if args.check_reference and len(args.reference) < 2:
        cli.error("--check-reference requires two independent console packets")
    try:
        report = decode(args.packet.read_bytes())
        report["functional_issues"] = functional(report)
        report["control_issues"] = controls(report)
        report["ranges"] = mailbox.ranges([report])
        if args.reference:
            refs = [decode(path.read_bytes()) for path in args.reference]
            if (len({r["sha256"] for r in refs}) != len(refs)
                    or any(functional(r) or controls(r) or
                           any(r[k] != report[k] for k in ("walk", "start", "end")) for r in refs)):
                raise ValueError("References must be distinct, valid console packets of the same layout")
            report.update(comparisons(report, refs))
    except (OSError, ValueError) as error:
        cli.exit(1, f"{error}\n")
    print(json.dumps({k: v for k, v in report.items() if not args.summary or k != "visits"}, indent=2))
    return bool(report["functional_issues"] or (args.check_reference and
                (report["control_issues"] or any(report["timing_issues"].values()))))


if __name__ == "__main__":
    raise SystemExit(main())
