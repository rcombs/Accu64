#!/usr/bin/env python3
"""Decode the queued SP DMA address rewrite cartridge."""

import argparse
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">16I")
TRIAL = struct.Struct(">70I")
VISITS = 2
BANKS = ("DMEM", "IMEM")
MODES = ("unchanged", "MEM only", "DRAM only", "both")
OWNER_FIELDS = ("status", "mem", "dram", "rd_len", "wr_len")
SIZE = HEADER.size + VISITS * len(BANKS) * len(MODES) * TRIAL.size
HALT_BROKE, BUSY, FULL, INTR_BREAK, SIG0, SIG1 = 3, 4, 8, 0x40, 0x80, 0x100
FIFO = BUSY | FULL
GATE_STATUS = HALT_BROKE | FIFO | INTR_BREAK | SIG0 | SIG1
MI_SP = 1
SOURCE_TAGS = {
    0x0000: [0xd0234567, 0xd089abcd],
    0x0ff8: [0xdf234567, 0xdf89abcd],
    0x1000: [0x10234567, 0x1089abcd],
    0x1ff8: [0x1f234567, 0x1f89abcd],
}
LOCAL = (0x0000, 0x1ff8)
SENTINEL = 0x371ec488
PRIMARY_BYTES = 2048
RETIRED_PC = 0x910


def seed(side, i):
    return SENTINEL ^ (side << 24) ^ (i * 0x00010421)


def owner(words):
    return dict(zip(OWNER_FIELDS, words, strict=True))


def sample(words):
    return dict(count=list(words[:2]), owner=owner(words[2:7]), mi=words[7], status_after=words[8])


def row(words, bank, mode, dest):
    failed, release, pc, ack = words[:4]
    before, queued, rewritten = (owner(words[i:i + 5]) for i in (4, 9, 14))
    pending, drained, broke = (sample(words[i:i + 9]) for i in (19, 28, 37))
    pending_pairs = [list(words[46:48]), list(words[48:50])]
    destination_words = [list(words[50:58]), list(words[58:66])]
    tail_errors, imem_errors, local_errors, done = words[66:]
    output_pairs = [data[2:4] for data in destination_words]
    changed = [side for side, pair in enumerate(output_pairs)
               if pair != [seed(side, 2), seed(side, 3)]]
    selected_dest = changed[0] if len(changed) == 1 else None
    selected_source = next((addr for addr, tag in SOURCE_TAGS.items()
                            if selected_dest is not None and tag == output_pairs[selected_dest]), None)
    return dict(failed=failed, bank=BANKS[bank], mode=MODES[mode],
                programmed=dict(issue_mem=LOCAL[bank], rewrite_mem=LOCAL[1 - bank] if mode & 1 else None,
                                issue_dram=dest[0], rewrite_dram=dest[1] if mode & 2 else None),
                release=[0, release], rsp=dict(before=before, queued=queued, rewritten=rewritten),
                pending=pending, drained=drained, broke=broke, retired_pc=pc, ack=ack,
                pending_pairs=pending_pairs, destination_words=destination_words,
                changed_destinations=changed, selected_dest=selected_dest, selected_source=selected_source,
                guard_errors=dict(destination=tail_errors, primary_imem=imem_errors, local=local_errors),
                done=done)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    (magic, version, ready, failed, tv, completed, primary, d0, d1, sp, dp, ai_status,
     ai_len, pi, si, spare) = HEADER.unpack_from(raw)
    if (magic, version, ready, spare) != (0x53464131, 1, 1, 0):
        raise ValueError("Invalid SP FIFO address packet header")
    offset = HEADER.size
    dest = [d0, d1]
    visits = []
    for _ in range(VISITS):
        rows = []
        for bank in range(len(BANKS)):
            for mode in range(len(MODES)):
                words = TRIAL.unpack_from(raw, offset)
                trial = row(words, bank, mode, dest)
                trial["mismatches"] = regressions(trial, primary, dest)
                rows.append(trial)
                offset += TRIAL.size
        visits.append(rows)
    return dict(failed=failed, completed=completed, tv=tv, primary=primary, dest=dest,
                setup=dict(sp=sp, dp=dp, ai_status=ai_status, ai_len=ai_len, pi=pi, si=si),
                visits=visits)


def stable_full(pending):
    return bool(pending["count"][1]) and (
        pending["owner"]["status"] & pending["status_after"] & FIFO) == FIFO


def regressions(r, primary, dest):
    if r["failed"] or not r["drained"]["count"][1]:
        return ["incomplete"]

    failures = []
    owners = list(r["rsp"].values())
    if [o["status"] & FIFO for o in owners] != [BUSY, FIFO, FIFO]:
        failures.append("RSP BUSY/FULL")
    if any(not 0x1000 <= o["mem"] < 0x1000 + PRIMARY_BYTES or
           not primary <= o["dram"] < primary + PRIMARY_BYTES or
           (o["mem"] | o["dram"]) & 7 for o in owners):
        failures.append("primary owner")
    if stable_full(r["pending"]):
        if r["pending_pairs"] != [[seed(side, 2), seed(side, 3)] for side in range(2)]:
            failures.append("waiting destination words")
        if r["pending"]["mi"] & MI_SP:
            failures.append("premature MI.SP")

    # Determine the transferred addresses from actual data before checking
    # the cursors. A correct cursor cannot hide a wrong source or destination.
    old_mem = r["programmed"]["issue_mem"]
    if r["selected_source"] != old_mem:
        failures.append("outgoing source")
    if r["selected_dest"] != 0:
        failures.append("outgoing destination")
    if any(r["guard_errors"].values()) or any(
            value != seed(side, i)
            for side, data in enumerate(r["destination_words"])
            for i, value in enumerate(data) if i not in (2, 3)):
        failures.append("guards")

    drained, broke = r["drained"], r["broke"]
    expected_cursors = [(old_mem & 0x1000) | ((old_mem + 8) & 0xfff), dest[0] + 8, 0xff8, 0xff8]
    for stamp in (drained, broke):
        if [stamp["owner"][key] for key in OWNER_FIELDS[1:]] != expected_cursors:
            failures.append("terminal cursors")
            break
    if (r["done"] != 0x516e or drained["mi"] & MI_SP or
            any((status & GATE_STATUS) != (INTR_BREAK | SIG1)
                for status in (drained["owner"]["status"], drained["status_after"]))):
        failures.append("drain before BREAK")
    if (not broke["count"][1] or not broke["mi"] & MI_SP or r["ack"] & MI_SP or
            r["retired_pc"] != RETIRED_PC or
            any((status & GATE_STATUS) != (HALT_BROKE | INTR_BREAK | SIG0 | SIG1)
                for status in (broke["owner"]["status"], broke["status_after"]))):
        failures.append("BREAK and ACK")
    if not (0 < r["release"][1] <= drained["count"][0] < drained["count"][1] <=
            broke["count"][0] < broke["count"][1]):
        failures.append("Count ordering")
    return failures


def check(data):
    if data["failed"] or data["completed"] != VISITS * len(BANKS) * len(MODES):
        raise ValueError(f"Setup or timeout bits {data['failed']:#x}, completed {data['completed']}")
    failures = []
    for number, visit in enumerate(data["visits"], 1):
        for r in visit:
            if r["mismatches"]:
                failures.append(f"Visit {number} {r['bank']} {r['mode']}: " + ", ".join(r["mismatches"]))
    if failures:
        raise ValueError("\n".join(failures))


def summary(data):
    arms = []
    for i in range(len(BANKS) * len(MODES)):
        rows = [visit[i] for visit in data["visits"] if visit[i]["drained"]["count"][1]]
        if not rows:
            continue
        arms.append(dict(
            bank=rows[0]["bank"], mode=rows[0]["mode"], samples=len(rows),
            rsp_fifo=[[o["status"] & FIFO for o in r["rsp"].values()] for r in rows],
            cpu_full_samples=sum(stable_full(r["pending"]) for r in rows),
            mismatches=[r["mismatches"] for r in rows],
            observed_source=[r["selected_source"] for r in rows],
            observed_destination=[r["selected_dest"] for r in rows],
            drain_apertures=[r["drained"]["count"] for r in rows],
        ))
    return dict(failed=data["failed"], completed=data["completed"], arms=arms)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="apply the console-qualified checks")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check:
            check(data)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summary(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
