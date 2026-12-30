#!/usr/bin/env python3
"""Decode #4062 SDT1 and compare issue, recovery and later-read cuts."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_read_admission import passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_read_admission import passing_result
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">34I")
ROWS = {1: Struct(">6BH19I"), 2: Struct(">6BH21I")}
ARMS = ("alu", "mi", "sp", "fill", "alloc")
CUTS = ("issue", "recovery", "later")
PROFILES = (0x13, 0x14, 0x15, 0x16)


def elapsed(end, start):
    return (end - start) & 0xffffffff


def half(stamps):
    return elapsed(stamps[1], stamps[0]) - 1


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SDT1 packet")
    (magic, version, stride, expected, count, flags, profile, origin, code, demand, ticks,
     pending_before, pending_after, status, *_) = HEADER.unpack_from(data)
    layout = ROWS.get(version)
    if (layout is None or (stride, code, demand) != (layout.size, 0x801a6000, 0x801a63c0)
            or magic not in (0x53445431, 0x53445231)
            or profile not in PROFILES or count > expected or len(data) != HEADER.size + count * layout.size
            or mailbox and (mailbox["id"], mailbox["status"], mailbox["parameter"]) != (4062, 0, profile)):
        raise ValueError("invalid SDT1 layout or selection")
    previous = None
    rows = []
    for v in layout.iter_unpack(data[HEADER.size:]):
        post, gap, arm, cut, phase, errors, tags = v[:7]
        cell = (gap, post, arm, cut, phase)
        if (post not in (0, 1) or arm >= len(ARMS) or cut >= len(CUTS) or phase >= 6 or gap > 48
                or cut == 0 and arm != 0 or previous is not None and
                (cell <= previous if profile & 1 else cell >= previous)):
            raise ValueError(f"unexpected SDT1 visit {cell}")
        previous = cell
        bank, stamps = v[7:11], v[11:17]
        value, later = v[17:19]
        clocks = 2 * elapsed(stamps[3], stamps[0]) + half(stamps[3:]) - half(stamps)
        actual_phase = (2 * (elapsed(stamps[0], origin) % 3) + half(stamps)) % 6
        rows.append(dict(post=post, gap=gap, arm=ARMS[arm], cut=CUTS[cut], phase=phase, clocks=clocks,
                         actual_phase=actual_phase, errors=errors, tags=tags, bank=bank, stamps=stamps,
                         age=[elapsed(stamps[0], bank[1]), elapsed(stamps[0], bank[0])], value=value, later=later,
                         primers=v[19:21], tag_before=v[21], tag_after=v[22], cached=v[23], bad_words=v[24],
                         posted=v[25], backing=v[26] if version >= 2 else None,
                         backing_after=v[27] if version >= 2 else None))
    return dict(mailbox=mailbox, magic=magic.to_bytes(4, "big").decode(), version=version, profile=profile,
                sink="ram" if profile >= 0x15 else "dmem", code=code,
                demand=demand, origin=origin, ticks=ticks, expected=expected, count=count, flags=flags,
                pending_before=pending_before, pending_after=pending_after, sp_status=status, rows=rows)


def match(*rows):
    return (len({r["bank"][2] for r in rows}) == 1 and
            max(r["age"][0] for r in rows) <= min(r["age"][1] for r in rows))


def contrasts(packet):
    cells = {(r["gap"], r["post"], r["arm"], r["cut"], r["phase"]): r for r in packet["rows"]}
    issues, arrivals, followers = {}, {}, {}
    for (gap, post, arm, cut, phase), row in cells.items():
        if cut == "issue":
            issues[gap, post, phase] = row
        if not post and arm == "alu" and cut == "recovery":
            later_phase = (phase + row["clocks"] + 2) % 6
            later = cells.get((gap, post, arm, "later", phase))
            if later:
                followers[gap, later_phase] = row, later
    for (gap, post, phase), issue in issues.items():
        if not post:
            arrivals[gap, (phase + issue["clocks"]) % 6] = phase
    results = []
    for (gap, post, arm, cut, phase), row in cells.items():
        if not post or cut != "recovery":
            continue
        issue = issues.get((gap, post, phase))
        if not issue:
            continue
        actual_issue = (phase + issue["clocks"]) % 6
        empty_phase = arrivals.get((gap, actual_issue))
        if empty_phase is None:
            continue
        sham = cells.get((gap, 0, arm, cut, empty_phase))
        empty = issues[gap, 0, empty_phase]
        if not sham:
            continue
        recovery = row["clocks"] - issue["clocks"]
        isolated = sham["clocks"] - empty["clocks"]
        result = dict(gap=gap, arm=arm, opening_phase=phase, issue_phase=actual_issue,
                      issue_clocks=issue["clocks"], issue_excess=issue["clocks"] - empty["clocks"],
                      recovery=recovery, isolated_recovery=isolated, excess=recovery - isolated,
                      matched=match(row, issue, sham, empty), value=row["value"], tag_after=row["tag_after"])
        later = cells.get((gap, post, arm, "later", phase))
        later_phase = (phase + row["clocks"] + 2) % 6
        if later and (gap, later_phase) in followers:
            first, follower = followers[gap, later_phase]
            result.update(later_phase=later_phase, later_span=later["clocks"] - row["clocks"] - 2,
                          later_isolated=follower["clocks"] - first["clocks"] - 2,
                          later_value=later["later"], later_matched=match(row, later, first, follower))
            result["later_excess"] = result["later_span"] - result["later_isolated"]
        results.append(result)
    return sorted(results, key=lambda r: (r["arm"], r["gap"], r["opening_phase"]))


def boundaries(rows):
    by_phase = defaultdict(list)
    for r in rows:
        by_phase[r["arm"], (r["opening_phase"] - r["gap"]) % 6].append(r)
    for (arm, rotation), curve in sorted(by_phase.items()):
        curve.sort(key=lambda r: r["gap"])
        zero = next((i for i, r in enumerate(curve) if r["excess"] == 0), None)
        previous = curve[zero - 1] if zero else None
        yield dict(arm=arm, rotation=rotation, gap_zero_excess=curve[0]["excess"],
                   first_zero=curve[zero]["gap"] if zero is not None else None,
                   last_delayed=previous["gap"] if previous and previous["excess"] > 0 else None)


def check_reciprocal(a, b):
    if (a["profile"], b["profile"]) not in ((0x13, 0x14), (0x15, 0x16)):
        raise ValueError("expected a matched SDT1 selector pair")
    keys = ("post", "gap", "arm", "cut", "phase", "clocks", "value", "later", "primers", "cached", "posted",
            "backing", "backing_after")
    for left, right in zip(a["rows"], reversed(b["rows"]), strict=True):
        if any(left[k] != right[k] for k in keys) or not match(left, right):
            raise ValueError(f"SDT1 reciprocal mismatch at {tuple(left[k] for k in keys[:5])}")


def require_pass(packet):
    n = sum(r["post"] and r["cut"] == "recovery" for r in packet["rows"])
    if (packet["flags"] or packet["count"] != packet["expected"] or not passing_result(packet["mailbox"])
            or packet["pending_before"] != packet["pending_after"] or len(packet["contrasts"]) != n
            or any(r["actual_phase"] != r["phase"] or r["errors"] for r in packet["rows"])
            or any(not r["matched"] or not r.get("later_matched") for r in packet["contrasts"])):
        raise ValueError("SDT1 did not pass")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = contrasts(packet)
        packet["boundaries"] = list(boundaries(packet["contrasts"]))
        print(f'{packet["magic"]} /{packet["profile"]:02x} {packet["sink"]}: {packet["count"]}/{packet["expected"]}, '
              f'flags {packet["flags"]:#x}, {len(packet["contrasts"])} reindexed comparisons')
        for boundary in packet["boundaries"]:
            print(boundary)
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        if args.check:
            require_pass(packet)
        if args.reciprocal:
            reverse = decode(args.reciprocal.read_bytes())
            reverse["contrasts"] = contrasts(reverse)
            if args.check:
                require_pass(reverse)
            check_reciprocal(packet, reverse)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
