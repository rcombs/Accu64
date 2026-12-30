#!/usr/bin/env python3
"""Decode the SRW1 dirty-demand follower sweep and its matched cuts."""

import argparse
from collections import defaultdict
import json
from pathlib import Path

try:
    from .check_sysad_demand_posts import CLOSE, DEMAND, DEMANDS, FOLLOWER, FOLLOWERS, OPENING, STATES, WITNESS
    from .check_sysad_read_write import HEADER, ROW, delta, half, matched, passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_sysad_demand_posts import CLOSE, DEMAND, DEMANDS, FOLLOWER, FOLLOWERS, OPENING, STATES, WITNESS
    from check_sysad_read_write import HEADER, ROW, delta, half, matched, passing_result
    from scope_mailbox import decode as decode_mailbox


PROFILES = (0x17, 0x18, 0x19, 0x1a)
DEMAND_SLOT = (DEMAND - OPENING) // 4
CLOSE_SLOT = (CLOSE - OPENING) // 4
MAX_ROWS = 1360
TIMING_MATCH = 8


def close_slot(gap):
    return max(CLOSE_SLOT, DEMAND_SLOT + 4 + gap)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SRW1 dirty-demand header")
    h = HEADER.unpack_from(data)
    magic, version, stride, expected, count, flags, profile, origin, code, demand, follower, close = h[:12]
    if ((magic, version, stride) != (0x53525731, 9, ROW.size) or profile not in PROFILES
            or not 0 <= count <= expected <= MAX_ROWS or expected % 6
            or (code, demand, follower, close) != (0x801a5f00, DEMAND, FOLLOWER, CLOSE) and (count or not flags)
            or mailbox and (mailbox["id"], mailbox["status"], mailbox["parameter"]) != (4062, 0, profile)
            or len(data) != HEADER.size + count * (ROW.size + WITNESS.size)):
        raise ValueError("invalid SRW1 dirty-demand header")

    tail = HEADER.size + count * stride
    previous = None
    rows = []
    for i, values in enumerate(ROW.iter_unpack(data[HEADER.size:tail])):
        state, gap, arm, posts, port, phase, errors = values[:7]
        key = (state, gap, arm, port, phase)
        if (state not in (1, 2) or gap > 48 or posts or arm >= len(DEMANDS) or port >= len(FOLLOWERS) or phase >= 6
                or arm == 0 and port != 0 or previous is not None and
                (key <= previous if profile & 1 else key >= previous)):
            raise ValueError(f"unexpected SRW1 dirty-demand visit at row {i}")
        previous = key
        stamps = values[11:17]
        elapsed = 2 * delta(stamps[3], stamps[0]) + half(stamps[3:]) - half(stamps)
        state_before = WITNESS.unpack_from(data, tail + i * WITNESS.size)
        rows.append(dict(index=i, state=STATES[state - 1], gap=gap, arm=DEMANDS[arm], follower=FOLLOWERS[port],
                         phase=phase, actual_phase=(2 * (delta(stamps[0], origin) % 3) + half(stamps)) % 6,
                         flags=errors, bank=values[7:11], stamps=stamps, words=values[17:19],
                         primes=values[19:21], bad_tags=values[21], victim_settled=values[22:],
                         tags=state_before[:2], first_high=state_before[2], victim_before=state_before[3:6],
                         dmem=state_before[6:12], demand_backing=state_before[12:18],
                         backing_before_flush=state_before[18], cached_before_flush=state_before[19],
                         clocks=elapsed, normalized=elapsed if not arm else elapsed - close_slot(gap) + CLOSE_SLOT))
    return dict(mailbox=mailbox, version=version, count=count, expected=expected, profile=profile, flags=flags,
                victim_row="own" if profile >= 0x19 else "sibling", origin=origin, demand_pc=demand,
                zero_gap_follower_pc=follower, zero_gap_close_pc=close, elapsed=h[12],
                pending=h[13:15], sp_status=h[15], rows=rows)


def contrasts(packet):
    rows = {(r["state"], r["gap"], r["arm"], r["follower"], r["phase"]): r for r in packet["rows"]}
    for (state, gap, arm, port, phase), row in sorted(rows.items()):
        if arm not in ("LW", "SW") or port == "none":
            continue
        recovery = rows.get((state, gap, arm, "none", phase))
        cut = rows.get((state, gap, "cut", "none", phase))
        if not recovery or not cut:
            continue
        slot = DEMAND_SLOT + 2 + gap
        offset = close_slot(gap) - slot
        ready = recovery["clocks"] - offset
        arrival = (phase + ready) % 6
        sham_phase = (arrival - slot) % 6
        empty = rows.get((state, gap, "ALU", "none", sham_phase))
        control = rows.get((state, gap, "ALU", port, sham_phase))
        if not empty or not control:
            continue
        isolated = control["clocks"] - empty["clocks"]
        yield dict(state=state, gap=gap, arm=arm, port=port, phase=phase, arrived_phase=arrival,
                   cut_clocks=cut["clocks"], recovery_clock=recovery["clocks"] - close_slot(gap) + DEMAND_SLOT + 2,
                   close_clocks=row["clocks"], normalized_close=row["normalized"],
                   follower_ready_clock=ready, follower_end_clock=row["clocks"] - offset + 2,
                   isolated_follower=isolated, excess=row["clocks"] - recovery["clocks"] - isolated,
                   matched=matched([cut, recovery, row, empty, control],
                                   [ready, ready, ready, slot, slot]))


def reciprocal(a, b):
    if (a["profile"], b["profile"]) not in ((0x17, 0x18), (0x19, 0x1a)):
        raise ValueError("expected a matched dirty-demand selector pair")
    keys = ("state", "gap", "arm", "follower", "phase", "clocks", "words", "primes", "tags", "first_high",
            "victim_before", "cached_before_flush", "backing_before_flush", "victim_settled", "demand_backing", "dmem")
    for left, right in zip(a["rows"], reversed(b["rows"]), strict=True):
        if any(left[k] != right[k] for k in keys) or not matched([left, right], [0, 0]):
            raise ValueError(f"reciprocal dirty-demand mismatch at {tuple(left[k] for k in keys[:5])}")


def summarize(packet):
    print(f'SRW1 /{packet["profile"]:02x} {packet["victim_row"]}: {packet["count"]}/{packet["expected"]} visits, '
          f'flags {packet["flags"]:#x}, {len(packet["contrasts"])} follower contrasts')
    by_phase = defaultdict(list)
    for r in packet["contrasts"]:
        if r["state"] == "dirty":
            by_phase[r["port"], r["arm"], r["phase"]].append(r)
    for key, rows in sorted(by_phase.items()):
        if key[-1] < 3:
            print(key, [(r["gap"], r["follower_end_clock"], r["excess"]) for r in rows])


def require_pass(packet):
    phases = defaultdict(set)
    for row in packet["rows"]:
        phases[(row["state"], row["gap"], row["arm"], row["follower"])].add(row["phase"])
    paired = sum(key[2] in ("LW", "SW") and key[3] != "none" for key in phases) * 6
    mailbox = packet["mailbox"]
    if (not packet["count"] or packet["flags"] or packet["count"] != packet["expected"]
            or not mailbox or mailbox["result"][0] != TIMING_MATCH or not passing_result(mailbox)
            or packet["pending"][0] != packet["pending"][1]
            or any(r["flags"] or r["actual_phase"] != r["phase"] for r in packet["rows"])
            or any(len(seen) != 6 for seen in phases.values()) or len(packet["contrasts"]) != paired
            or any(not r["matched"] for r in packet["contrasts"])):
        raise ValueError("SRW1 dirty-demand scope did not pass")


def load(path):
    packet = decode(path.read_bytes())
    packet["contrasts"] = list(contrasts(packet))
    return packet


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        packet = load(args.packet)
        summarize(packet)
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        if args.check:
            require_pass(packet)
        if args.reciprocal:
            reverse = load(args.reciprocal)
            if args.check:
                require_pass(reverse)
            reciprocal(packet, reverse)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
