#!/usr/bin/env python3
"""Compare RDP fetch progress and natural FullSync across a one-slot VI deadline."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

if __package__:
    from . import check_vi_mailbox_deadline as mailbox
else:
    import check_vi_mailbox_deadline as mailbox

ARMS = ("short_noop", "short_draw", "padded_noop", "padded_draw")
RELEASES = (740000, 754000, 768000)
WORK = 420000
COLOR = 0xd20bd20b
RANGE_BYTES = (568, 33080)
SNAPSHOT = ("mi_before", "start", "end", "current", "status", "mi_after", "beam")
CURRENT_STEP = 512
TRIAL = struct.Struct(">108I")
SIZE = mailbox.HEADER.size + mailbox.VISITS * len(RELEASES) * len(ARMS) * TRIAL.size
PENDING, FREEZE, DMA_BUSY = 0x600, 2, 0x100


def snapshot(words):
    return dict(count=list(words[:2]), **dict(zip(SNAPSHOT, words[2:], strict=True)))


def cursor(words):
    return dict(count=list(words[:2]), current=words[2])


def row(words, start):
    r = mailbox.row(words[:mailbox.TRIAL.size // 4])
    end, mask, waiting, owner, depth = words[79:84]
    before = snapshot(words[84:93])
    deadline = snapshot(words[93:102])
    last, terminal = cursor(words[102:105]), cursor(words[105:108])
    r.update(offer_end=end, mi_mask=mask, before_release=before, deadline=deadline,
             graphics_at_vi=dict(waiting=waiting, owner=owner, depth=depth),
             last_unfetched=last, first_terminal=terminal)
    r["at_vi"] = dict(accepted=deadline["start"] == start and deadline["end"] == end,
                      waiting=waiting, dma_busy=bool(deadline["status"] & DMA_BUSY),
                      pending=deadline["status"] & PENDING,
                      unread=end - deadline["current"] if start <= deadline["current"] <= end else None,
                      raw_dp=[int(bool(deadline[k] & mailbox.MI_DP)) for k in ("mi_before", "mi_after")])
    if terminal["count"][1]:
        # The sampled Count endpoints also cover the unobserved cursor transition.
        lower = last["count"][0] if last["count"][1] else r["release"][0]
        # A confirmed DP read with CURRENT at END also bounds terminal fetch.
        fetch = [lower, min(terminal["count"][1], r["dp"]["handler"][1])]
        r["terminal_current"] = fetch
        r["timing"].update(release_to_terminal=mailbox.difference(fetch, r["release"]),
                           terminal_minus_second_post=mailbox.difference(fetch, r["fields"][1]["handler"]),
                           terminal_to_dp=mailbox.difference(r["dp"]["raw"], fetch))
    return r


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = mailbox.HEADER.unpack_from(raw)
    if h[:3] != (0x56445031, 1, 1):
        raise ValueError("Missing completed VI DPC progress report")
    rows = iter(TRIAL.iter_unpack(raw[mailbox.HEADER.size:]))
    return dict(sha256=sha256(raw).hexdigest(), failed=h[3], tv=h[4], complete=h[5],
                walk=h[6], start=h[7], end=h[8], checksum=h[9], steps=h[10], visit_count=h[11],
                width=h[12], rows=h[13], work_offsets=list(h[14:17]), gfx_offsets=list(h[17:20]),
                visits=[[[row(next(rows), h[7]) for _ in ARMS] for _ in RELEASES]
                        for _ in range(mailbox.VISITS)])


def functional(report):
    issues = []
    if (report["failed"], report["tv"], report["complete"], report["checksum"], report["steps"],
            report["visit_count"], report["width"], report["rows"]) != (
            0, 1, 36, mailbox.CHECKSUM, 8192, mailbox.VISITS, 320, 64):
        issues.append(f"Setup {report['failed']:#x}, {report['complete']}/36 completed")
    start = report["start"]
    if (report["end"] - start != RANGE_BYTES[1] or start & 2047 or report["walk"] & 8191
            or report["gfx_offsets"] != list(RELEASES) or report["work_offsets"] != [WORK] * len(RELEASES)):
        issues.append("Command range, walker alignment or schedule")
    for visit, phase, arm, r in mailbox.each(report):
        label = f"visit {visit + 1} phase {phase + 1} {ARMS[arm]}"
        end = start + RANGE_BYTES[arm // 2]
        pixels = [COLOR if arm & 1 else 0, COLOR, mailbox.GUARD]
        issues.extend(mailbox.trial_issues(r, visit, phase, arm, WORK, RELEASES[phase], end, pixels))
        before, cut = r["before_release"], r["deadline"]
        bit = mailbox.MI_DP
        if (r["offer_end"] != end or r["mi_mask"] & (bit | mailbox.MI_VI) != bit | mailbox.MI_VI
                or not mailbox.ordered(before["count"], r["release"])
                or before["status"] & (PENDING | FREEZE | DMA_BUSY)
                or (before["mi_before"] | before["mi_after"]) & bit):
            issues.append(f"{label}: idle pre-release DPC, IRQ mask or offer")
        if (not mailbox.ordered(r["fields"][1]["raw"], cut["count"])
                or not mailbox.ordered(cut["count"], r["fields"][1]["handler"])
                or not cut["mi_before"] & mailbox.MI_VI or not cut["mi_after"] & mailbox.MI_VI
                or cut["mi_before"] & bit and not cut["mi_after"] & bit):
            issues.append(f"{label}: second VI aperture or asynchronous MI sequence")
        first, last = r["first_terminal"], r["last_unfetched"]
        if (first["current"] != end or not mailbox.ordered(r["sp"]["raw"], first["count"])
                or last["count"][1] and not mailbox.ordered(last["count"], first["count"])):
            issues.append(f"{label}: terminal CURRENT sample")
    return issues


def span(values):
    return [min(values), max(values)]


def timing_span(rows):
    return {key: [min(r["timing"][key][0] for r in rows), max(r["timing"][key][1] for r in rows)]
            for key in rows[0]["timing"] if all(key in r["timing"] for r in rows)}


def ranges(reports):
    result = {}
    for phase in range(len(RELEASES)):
        for arm, name in enumerate(ARMS):
            rows = [visit[phase][arm] for report in reports for visit in report["visits"]]
            unread = [r["at_vi"]["unread"] for r in rows if r["at_vi"]["unread"] is not None]
            result[f"{phase + 1}/{name}"] = dict(
                timing=timing_span(rows), second_fields=sorted({r["taken"][1] for r in rows}),
                unread=span(unread) if unread else None,
                status=sorted({r["deadline"]["status"] for r in rows}),
                waiting=sorted({r["at_vi"]["waiting"] for r in rows}),
                dma_busy=sorted({r["at_vi"]["dma_busy"] for r in rows}),
                accepted=sorted({r["at_vi"]["accepted"] for r in rows}),
                owner=sorted({r["graphics_at_vi"]["owner"] for r in rows}),
                queue_depth=sorted({r["graphics_at_vi"]["depth"] for r in rows}),
                pending=sorted({r["at_vi"]["pending"] for r in rows}),
                raw_dp=sorted({tuple(r["at_vi"]["raw_dp"]) for r in rows}),
            )
    return result


def contrasts(report):
    pairs = ((1, 0), (3, 2), (2, 0), (3, 1))
    metrics = ("release_to_terminal", "release_to_dp", "terminal_to_dp", "dp_minus_second_post")
    result = []
    for visit, phases in enumerate(report["visits"], 1):
        for phase, arms in enumerate(phases, 1):
            for late, early in pairs:
                a, b = arms[late], arms[early]
                ticks = {key: mailbox.difference(a["timing"][key], b["timing"][key])
                         for key in metrics if key in a["timing"] and key in b["timing"]}
                left, right = a["at_vi"]["unread"], b["at_vi"]["unread"]
                result.append(dict(visit=visit, phase=phase, difference=f"{ARMS[late]} - {ARMS[early]}",
                                   unread=None if left is None or right is None else left - right,
                                   timing=ticks))
    return result


def compare(report, references):
    if any(functional(ref) or any(ref[k] != report[k] for k in ("walk", "start", "end"))
           for ref in references):
        raise ValueError("Physical references must pass the functional checks and match the layout")
    reference = ranges(references)
    result = dict(progress_issues=[], queue_issues=[], timing_issues=[], signed_deviations={})
    for arm, actual in ranges([report]).items():
        expected = reference[arm]
        for key in ("accepted", "dma_busy", "pending", "raw_dp"):
            if not set(actual[key]) <= set(expected[key]):
                result["progress_issues"].append(f"{arm}: {key} {actual[key]}, expected {expected[key]}")
        for key in ("second_fields", "owner", "waiting", "queue_depth"):
            if not set(actual[key]) <= set(expected[key]):
                result["queue_issues"].append(f"{arm}: {key} {actual[key]}, expected {expected[key]}")
        for key in ("release_to_terminal", "release_to_dp", "terminal_to_dp"):
            interval = actual["timing"].get(key)
            wanted = expected["timing"].get(key)
            if interval and wanted and (interval[1] < wanted[0] or interval[0] > wanted[1]):
                result["timing_issues"].append(f"{arm}: {key} {interval}, physical {wanted}")
        result["signed_deviations"][arm] = {
            key: mailbox.difference(interval, expected["timing"][key])
            for key, interval in actual["timing"].items() if key in expected["timing"]}
        if actual["unread"] is not None and expected["unread"] is not None:
            result["signed_deviations"][arm]["unread"] = mailbox.difference(actual["unread"], expected["unread"])
            if actual["unread"][1] < expected["unread"][0] or actual["unread"][0] > expected["unread"][1]:
                result["progress_issues"].append(f"{arm}: unread {actual['unread']}, physical {expected['unread']}")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-reference", action="store_true")
    args = parser.parse_args()
    if args.check_reference and not args.reference:
        parser.error("--check-reference needs measured console packets")
    try:
        report = decode(args.packet.read_bytes())
        refs = [decode(p.read_bytes()) for p in args.reference]
        result = dict(**report, functional_issues=functional(report), ranges=ranges([report]),
                      paired=contrasts(report))
        if refs:
            result.update(compare(report, refs))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(result, indent=2))
    return bool(result["functional_issues"] or args.check_reference and any(
        result[key] for key in ("progress_issues", "queue_issues", "timing_issues")))


if __name__ == "__main__":
    raise SystemExit(main())
