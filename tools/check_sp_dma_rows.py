#!/usr/bin/env python3
"""Decode the fixed-address RSP IMEM DMA row-geometry comparison."""

import argparse
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">20I")
TRIAL = struct.Struct(">53I")
VISITS = 4
SHAPES = ("256x8", "32x64", "4x512", "1x2048")
LENGTHS = (0xff000, 0x1f038, 0x31f8, 0x7f8)
SAMPLERS = ("cause-only", "status-and-cause")
QUEUES = ("read-only", "queued-write")
BUSY, FULL, IP2, MI_SP = 4, 8, 0x400, 1
FIFO = BUSY | FULL
OWNER = ("status", "mem", "dram", "rd_len", "wr_len")
EDGES = ("last_idle", "first_busy", "first_full", "last_busy", "clear")
STANDALONE_ARENA = (0x22000, 0x21008, 0x21808)
ACCU64_ARENA = (0x222000, 0x221008, 0x221808)
SIZE = HEADER.size + VISITS * len(SHAPES) * len(SAMPLERS) * len(QUEUES) * TRIAL.size


def stamp(words):
    return dict(lo=words[0], value=words[1], hi=words[2]) if words[2] else None


def owner(words):
    return dict(zip(OWNER, words, strict=True))


def interval(lo, hi, release):
    return [max(0, lo - release), hi]


def row(words):
    failed, release, initial_cause, pc, mi, ack, polls, done = words[:8]
    irq = stamp(words[8:11])
    edges = {label: stamp(words[i:i + 3]) for label, i in zip(EDGES, range(11, 26, 3), strict=True)}
    before, after, at_irq, terminal = (owner(words[i:i + 5]) for i in (26, 31, 36, 41))
    onset, clear = None, None
    if edges["first_busy"]:
        preceding = edges["last_idle"]["lo"] if edges["last_idle"] else 0
        onset = interval(preceding, edges["first_busy"]["hi"], release)
    if edges["clear"]:
        clear = interval(edges["last_busy"]["lo"], edges["clear"]["hi"], release)
    return dict(failed=failed, release=[0, release], cause_initial=initial_cause,
                cause_ip2=irq, release_to_ip2=interval(irq["lo"], irq["hi"], release) if irq else None,
                release_to_busy=onset, release_to_clear=clear, status_edges=edges,
                rsp=dict(before_offer=before, after_offer=after, polls=polls, done=done),
                at_irq=at_irq, terminal=terminal, pc=pc, mi=mi, ack=ack,
                destination_words=[list(words[46:48]), list(words[48:50])],
                errors=dict(zip(("destinations", "imem", "local_guards"), words[50:], strict=True)))


def check_row(r, queued, poll_status, pc, source, dest):
    if r["failed"] or not r["cause_ip2"]:
        return ["incomplete"]
    problems = []
    irq = r["cause_ip2"]
    if (not 0 < r["release"][1] < irq["hi"] or not 0 <= irq["lo"] < irq["hi"]
            or r["cause_initial"] & IP2 or not irq["value"] & IP2
            or not r["mi"] & MI_SP or r["ack"] & MI_SP or r["pc"] != pc
            or r["at_irq"]["status"] & (FIFO | 3) != 3 or r["rsp"]["done"] != 0x57a1):
        problems.append("BREAK and ACK")
    owners = [r["rsp"]["before_offer"], r["rsp"]["after_offer"]]
    if [o["status"] & FIFO for o in owners] != [BUSY, FIFO if queued else BUSY]:
        problems.append("RSP BUSY/FULL")
    if any(not 0x1000 <= o["mem"] < 0x1800 or not source <= o["dram"] < source + 2048
           or (o["mem"] | o["dram"]) & 7 for o in owners):
        problems.append("active primary cursors")
    terminal = r["terminal"]
    expected = (8, dest + 8) if queued else (0x1800, source + 2048)
    if (terminal["status"] & FIFO or (terminal["mem"], terminal["dram"]) != expected
            or (terminal["rd_len"], terminal["wr_len"]) != (0xff8, 0xff8)):
        problems.append("terminal cursors")
    first = [0xd0234567, 0xd089abcd] if queued else [0x371cccca, 0x371dc8eb]
    if r["destination_words"] != [first, [0x361cccca, 0x361dc8eb]] or any(r["errors"].values()):
        problems.append("DMA data and guards")
    if poll_status != bool(r["release_to_busy"]):
        problems.append("CPU BUSY sample")
    return problems


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    (magic, version, ready, failed, tv, completed, source, dest, guard, pc, sp, dp, ai,
     ai_len, pi, si, *lengths) = HEADER.unpack_from(raw)
    if ((magic, ready, tuple(lengths)) != (0x53445231, 1, LENGTHS) or version not in (1, 2)
            or (source, dest, guard) not in (STANDALONE_ARENA, ACCU64_ARENA)):
        raise ValueError("SP row geometry packet or fixed addresses differ")
    offset = HEADER.size
    visits = []
    for _ in range(VISITS):
        rows = {}
        for shape in SHAPES:
            rows[shape] = {}
            for sampler in SAMPLERS:
                rows[shape][sampler] = {}
                for queue in QUEUES:
                    sample = row(TRIAL.unpack_from(raw, offset))
                    sample["mismatches"] = check_row(sample, queue == QUEUES[1], sampler == SAMPLERS[1], pc, source, dest)
                    rows[shape][sampler][queue] = sample
                    offset += TRIAL.size
        visits.append(rows)
    return dict(version=version, failed=failed, completed=completed, tv=tv, addresses=[source, dest, guard],
                lengths=dict(zip(SHAPES, lengths, strict=True)), expected_break_pc=pc,
                setup=dict(sp=sp, dp=dp, ai=ai, ai_len=ai_len, pi=pi, si=si), visits=visits)


def difference(left, right):
    return [left[0] - right[1], left[1] - right[0]] if left and right else None


def pool(intervals):
    observed = [i for i in intervals if i is not None]
    return [min(i[0] for i in observed), max(i[1] for i in observed)] if observed else None


def summarize(data):
    arms = []
    timing = "release_to_ip2"
    for shape in SHAPES:
        for sampler in SAMPLERS:
            for queue in QUEUES:
                rows = [v[shape][sampler][queue] for v in data["visits"]]
                reference = [v["1x2048"][sampler][queue][timing] for v in data["visits"]]
                arms.append(dict(
                    shape=shape, sampler=sampler, queue=queue,
                    ip2=pool(r[timing] for r in rows),
                    busy=pool(r["release_to_busy"] for r in rows),
                    clear=pool(r["release_to_clear"] for r in rows),
                    clear_observed=sum(r["release_to_clear"] is not None for r in rows),
                    full_observed=sum(r["status_edges"]["first_full"] is not None for r in rows),
                    polls=[r["rsp"]["polls"] for r in rows],
                    mismatches=[r["mismatches"] for r in rows],
                    minus_one_row=pool(difference(r[timing], ref) for r, ref in zip(rows, reference, strict=True))
                    if shape != "1x2048" else None,
                ))
    contrasts = {
        "queued_minus_read_only": {shape: {sampler: pool(
            difference(v[shape][sampler][QUEUES[1]][timing], v[shape][sampler][QUEUES[0]][timing])
            for v in data["visits"]) for sampler in SAMPLERS} for shape in SHAPES},
        "status_minus_cause_only": {shape: {queue: pool(
            difference(v[shape][SAMPLERS[1]][queue][timing], v[shape][SAMPLERS[0]][queue][timing])
            for v in data["visits"]) for queue in QUEUES} for shape in SHAPES},
    }
    return dict(failed=data["failed"], completed=data["completed"], arms=arms, contrasts=contrasts)


def check(data):
    if data["failed"] or data["completed"] != VISITS * len(SHAPES) * len(SAMPLERS) * len(QUEUES):
        raise ValueError(f"Setup or timeout bits {data['failed']:#x}, completed {data['completed']}")
    failures = []
    for number, visit in enumerate(data["visits"], 1):
        for shape, observers in visit.items():
            for sampler, arms in observers.items():
                for queue, r in arms.items():
                    if r["mismatches"]:
                        failures.append(f"Visit {number}, {shape}, {sampler}, {queue}: "
                                        + ", ".join(r["mismatches"]))
    if failures:
        raise ValueError("\n".join(failures))


def overlaps(measured, expected):
    return measured is not None and measured[0] <= expected[1] and measured[1] >= expected[0]


def check_timing(data):
    failures = []
    status_min = 2380 if data["addresses"][0] == ACCU64_ARENA[0] else 2425
    for number, visit in enumerate(data["visits"], 1):
        for sampler, expected in zip(SAMPLERS, ((2300, 2550), (status_min, 2700)), strict=True):
            for queue in QUEUES:
                many = visit["256x8"][sampler][queue]["release_to_ip2"]
                single = visit["1x2048"][sampler][queue]["release_to_ip2"]
                contrast = difference(many, single)
                if not overlaps(many, expected) or not overlaps(contrast, (1950, 2400)):
                    failures.append(f"Visit {number}, {sampler}, {queue}: "
                                    f"256x8 {many}, 256x8 minus 1x2048 {contrast}")
    if failures:
        raise ValueError("\n".join(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify FIFO and payload without timing bounds")
    parser.add_argument("--check-timing", action="store_true",
                        help="check the qualified 256x8 timing and its contrast with 1x2048")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check:
            check(data)
        if args.check_timing:
            check_timing(data)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
