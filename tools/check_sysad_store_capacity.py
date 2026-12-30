#!/usr/bin/env python3
"""Decode #4061 SWC1 independent store-train and successor cuts."""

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


HEADER = Struct(">42I")
ROW = Struct(">4B2H20I")
CUTS = ("train", "alu-issue", "alu-use", "mi-issue", "mi-use", "sp-issue", "sp-use", "hit-issue", "hit-use",
        "alu-late", "mi-late", "sp-late", "hit-late", "mi-setup", "sp-setup")
ISSUE_PCS = (0x801A6434, 0x801A647C)


def elapsed(end, start):
    return (end - start) & 0xffffffff


def half(stamps):
    return elapsed(stamps[1], stamps[0]) - 1


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SWC1 header")
    (magic, version, stride, expected, count, flags, profile, origin, code, successor, ticks,
     pending_before, pending_after, sp_status, *_) = HEADER.unpack_from(data)
    if ((magic, version, stride, code) != (0x53574331, 1, ROW.size, 0x801a6000)
            or successor not in ISSUE_PCS or profile not in (0xb, 0xc, 0xd, 0xe) or not 0 <= count <= expected <= 2800
            or len(data) != HEADER.size + count * ROW.size):
        raise ValueError("invalid SWC1 layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4061, profile, 0):
        raise ValueError("SWC1 mailbox selection differs from raw data")
    previous = None
    rows = []
    for words in ROW.iter_unpack(data[HEADER.size:]):
        depth, gap, cut, phase, errors, tags = words[:6]
        cell = (depth, gap, cut, phase)
        if (depth > 5 or gap > 80 or cut >= len(CUTS) or phase >= 6 or
                (previous is not None and (cell >= previous if not profile & 1 else cell <= previous))):
            raise ValueError("invalid SWC1 traversal")
        previous = cell
        bank = words[6:10]
        stamps = words[10:16]
        value, late = words[16:18]
        open_half, close_half = half(stamps), half(stamps[3:])
        clocks = 2 * elapsed(stamps[3], stamps[0]) + close_half - open_half
        age = [elapsed(stamps[0], bank[1]), elapsed(stamps[0], bank[0])]
        actual_phase = (2 * (elapsed(stamps[0], origin) % 3) + open_half) % 6
        rows.append(dict(depth=depth, gap=gap, cut=CUTS[cut], phase=phase, actual_phase=actual_phase,
                         errors=errors, tags=tags, bank=bank, stamps=stamps, age=age, clocks=clocks,
                         value=value, late=late, primers=words[18:20], bad_words=words[20], payload=words[21:]))
    return dict(mailbox=mailbox, profile=profile, sink="ram" if profile >= 0xd else "dmem", expected=expected,
                count=count, flags=flags, origin=origin, code=code, successor=successor, ticks=ticks,
                nominal_train=(successor - code - 0x300) // 4,
                pending_before=pending_before, pending_after=pending_after, sp_status=sp_status, rows=rows)


def contrasts(packet):
    cells = {(r["depth"], r["gap"], r["cut"], r["phase"]): r for r in packet["rows"]}
    isolated = {}
    for (depth, gap, cut, phase), row in cells.items():
        if depth == 0 and gap == 0 and cut != "train":
            train = cells.get((depth, gap, "train", phase))
            if train:
                isolated[cut, (phase + train["clocks"]) % 6] = row, train
    results = []
    for (depth, gap, cut, phase), row in cells.items():
        train = cells.get((depth, gap, "train", phase))
        if cut == "train" or not train:
            continue
        arrival = (phase + train["clocks"]) % 6
        setup = cut.endswith("-setup")
        baseline_cut = cut.replace("-setup", "-use")
        reference, empty = isolated.get((baseline_cut, arrival), (None, None))
        if not reference:
            continue
        matched_rows = [row, train, reference, empty]
        matched = (len({r["bank"][2] for r in matched_rows}) == 1 and
                   max(r["age"][0] for r in matched_rows) <= min(r["age"][1] for r in matched_rows))
        sample = row["clocks"] - train["clocks"]
        baseline = reference["clocks"] - empty["clocks"]
        pair = cells.get((depth, gap, baseline_cut, phase)) if setup else None
        results.append(dict(depth=depth, gap=gap, cut=cut, phase=phase, arrival=arrival, clocks=row["clocks"],
                            store_rotation=(phase - gap) % 6, train_clocks=train["clocks"],
                            train_excess=train["clocks"] - packet["nominal_train"],
                            read_span=sample, isolated=baseline, excess=sample - baseline, matched=matched,
                            setup_delta=row["clocks"] - pair["clocks"] if pair else None,
                            value=row["value"], late=row["late"]))
    return sorted(results, key=lambda r: (r["depth"], r["cut"], r["gap"], r["phase"]))


def first_zeros(contrasts):
    curves = defaultdict(list)
    for r in contrasts:
        if r["depth"] and r["cut"] in ("mi-use", "sp-use"):
            curves[r["depth"], r["cut"], r["store_rotation"]].append(r)
    for (depth, cut, rotation), points in sorted(curves.items()):
        points.sort(key=lambda r: r["gap"])
        zero = next((i for i, r in enumerate(points) if r["excess"] == 0), None)
        last_positive = points[zero - 1] if zero else points[-1] if zero is None else None
        yield dict(depth=depth, cut=cut, store_rotation=rotation, gap_zero_excess=points[0]["excess"],
                   last_positive=last_positive["gap"] if last_positive and last_positive["excess"] > 0 else None,
                   first_sampled_zero=points[zero]["gap"] if zero is not None else None)


def serialized_endpoints(packet):
    """Fit one service interval on depths one and three, then inspect four and five."""
    points = {(r["depth"], r["cut"], r["phase"]): r for r in packet["contrasts"] if not r["gap"]}
    for cut in ("mi-use", "sp-use"):
        for first_phase in range(6):
            rows = [points.get((depth, cut, (first_phase + depth - 1) % 6)) for depth in range(1, 6)]
            if not all(rows):
                continue
            # Add back store-only delay and the depth-dependent distance
            # from the first SW to the end of the nominal train.
            endpoints = [row["clocks"] - packet["nominal_train"] + i for i, row in enumerate(rows)]
            service_twice = endpoints[2] - endpoints[0]
            residuals = [2 * (clocks - endpoints[0]) - i * service_twice for i, clocks in enumerate(endpoints)]
            yield dict(cut=cut, first_phase=first_phase, endpoint_clocks=endpoints,
                       service_half_clocks=service_twice, residual_half_clocks=residuals)


def check_reciprocal(a, b):
    if (a["profile"], b["profile"]) not in ((0xb, 0xc), (0xd, 0xe)):
        raise ValueError("expected matching forward and reverse SWC1 selectors")
    fields = ("depth", "gap", "phase", "cut", "actual_phase", "clocks", "value", "late", "primers", "payload")
    for left, right in zip(a["rows"], reversed(b["rows"]), strict=True):
        if (any(left[field] != right[field] for field in fields) or left["bank"][2] != right["bank"][2] or
                max(left["age"][0], right["age"][0]) > min(left["age"][1], right["age"][1])):
            raise ValueError(f"reciprocal mismatch at {tuple(left[field] for field in fields[:4])}")


def require_pass(packet):
    non_train = sum(r["cut"] != "train" for r in packet["rows"])
    if (packet["flags"] or packet["count"] != packet["expected"] or
            len(packet["contrasts"]) != non_train or packet["pending_before"] != packet["pending_after"] or
            not passing_result(packet["mailbox"]) or any(not r["matched"] for r in packet["contrasts"]) or
            any(r["errors"] or r["actual_phase"] != r["phase"] for r in packet["rows"])):
        raise ValueError("SWC1 did not pass")


def summary(packet):
    print(f'SWC1 /{packet["profile"]:02x} {packet["sink"]}: {packet["count"]}/{packet["expected"]} visits, '
          f'flags {packet["flags"]:#x}, {len(packet["contrasts"])} reindexed contrasts')
    grouped = defaultdict(list)
    for row in packet["contrasts"]:
        grouped[row["depth"], row["cut"], row["gap"]].append(row)
    print("depth  cut        gap  store-only excess  successor excess by opening phase")
    for (depth, cut, gap), rows in grouped.items():
        print(f'{depth:5}  {cut:9} {gap:4}  {str([r["train_excess"] for r in rows]):18} '
              f'{[r["excess"] for r in rows]}')
    for edge in packet["first_zeros"]:
        print(edge)
    for fit in packet["serialized_endpoints"]:
        print(fit)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = contrasts(packet)
        packet["first_zeros"] = list(first_zeros(packet["contrasts"]))
        packet["serialized_endpoints"] = list(serialized_endpoints(packet))
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        summary(packet)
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
