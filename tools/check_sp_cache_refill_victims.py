#!/usr/bin/env python3
"""Compare matched CPU evictions with and without the fixed SP refill."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_sp_cache_conflict import bracket, delta, difference
from check_sp_cache_refill import NEW, OLD, SP, STAGES, VISITS, WORDS, WORDS_PER_LINE, decode_trial
from check_sp_cache_refill_aperture import compare_loads

PHASES = (64, 96, 120, 136, 152, 160, 168, 176, 184, 192, 200, 208, 216, 232, 256, 288, 320, 384, 480)
MODES = tuple(product(("source", "other"), ("clean", "dirty"), ("off", "on")))
V_WORDS = STAGES * WORDS_PER_LINE
OTHER_OLD, OTHER_NEW, GUARD = 0x36d40070, 0xbe310080, 0xfc39a715
RD_LEN = 0x408b1000
HEADER, ROW = struct.Struct(">21I"), struct.Struct(">444I")
TRIALS = VISITS * len(PHASES) * len(MODES)
SIZE = HEADER.size + TRIALS * ROW.size


def expected_words(old, new, written=0):
    return [(new if i < written else old) + i for i in range(WORDS)]


def issues(row, source, local, break_pc):
    problems = []
    release, issue, drain, raw, ack = (row[k] for k in ("release", "issue_signal", "drain_signal", "raw_sp", "ack"))
    loads = row["loads"]
    if (row["errors"] or row["guard_errors"] or row["loaded_xor"] != 4
            or not all(map(bracket, (release, issue, drain, raw, ack, *loads)))
            or delta(loads[0][0], release[1]) < row["cpu_delay"]
            or delta(row["quiet_end"], release[1]) < 1024
            or delta(row["quiet_end"], loads[-1][1]) < 0
            or delta(raw[1], row["quiet_end"]) < 0
            or row["first_status"] & 0x1cf != 0x1c3
            or any(delta(b[0], a[1]) < 0 for a, b in zip(loads, loads[1:]))
            or delta(issue[1], release[0]) < 0 or delta(drain[1], issue[0]) < 0
            or delta(raw[1], drain[0]) < 0 or delta(ack[0], raw[1]) < 0
            or not row["raw_mi"] & SP or row["after_ack"] & SP
            or not issue[1] or not drain[1]):
        problems.append("CPU loads, guards or SP signal/ACK ordering")
    enabled = row["dma"] == "on"
    if (row["terminal_status"] & 0x1cf != 0x1c3 or row["pc"] & 0xffc != break_pc
            or row["rdlen_instruction"] != (RD_LEN if enabled else 0)
            or row["busy_first"] not in (0, 1) or row["busy_first"] != bool(row["busy_reads"])):
        problems.append("RSP instruction, terminal status, BREAK or BUSY witness")
    writes = V_WORDS if row["state"] == "dirty" else 0
    near = writes if row["victim"] == "source" else 0
    far = writes if row["victim"] == "other" else 0
    old = expected_words(OLD, NEW)
    if (row["backing_before"] != old or row["backing_after"] != expected_words(OLD, NEW, near)
            or row["other_before"] != expected_words(OTHER_OLD, OTHER_NEW)
            or row["other_after"] != expected_words(OTHER_OLD, OTHER_NEW, far)):
        problems.append("prefill or final writeback at the two victim rows")

    if enabled:
        terminal = [local + WORDS * 4, source + WORDS * 4, 0xff8]
        if row["rsp_cursors"] != terminal or row["cpu_cursors"] != terminal:
            problems.append("terminal DMA cursors")
        if any(word != OLD + i and (i >= near or word != NEW + i) for i, word in enumerate(row["copied"])):
            problems.append("DMA data outside the staged source writeback")
    elif row["busy_reads"] or row["copied"] != [GUARD] * WORDS:
        problems.append("DMA-off BUSY or DMEM changed")
    return problems


def compare(a, b):
    return dict(**compare_loads(a, b),
                burst=difference(a["cpu_burst_duration"], b["cpu_burst_duration"]),
                raw_sp=difference(a["release_to_raw_sp"], b["release_to_raw_sp"]))


def interaction(a, b):
    return dict(duration=[x - y for x, y in zip(a["duration"], b["duration"], strict=True)],
                close_stamp=[difference(x, y) for x, y in zip(a["close_stamp"], b["close_stamp"], strict=True)],
                burst=difference(a["burst"], b["burst"]))


def matched(rows):
    result = []
    for visit, phase in product(range(VISITS), range(len(PHASES))):
        by_key = {(r["victim"], r["state"], r["dma"]): r for r in rows
                  if (r["visit"], r["phase"]) == (visit, phase)}
        controls = {}
        for site in ("source", "other"):
            clean, dirty = (compare(by_key[site, state, "on"], by_key[site, state, "off"])
                            for state in ("clean", "dirty"))
            controls[site] = dict(
                dma_minus_sham=dict(clean=clean, dirty=dirty),
                dirty_minus_clean={dma: compare(by_key[site, "dirty", dma], by_key[site, "clean", dma])
                                   for dma in ("off", "on")},
                dirty_dma_interaction=interaction(dirty, clean),
            )
        result.append(dict(visit=visit, cpu_delay=PHASES[phase], controls=controls,
                           source_minus_other_interaction=interaction(
                               controls["source"]["dirty_dma_interaction"],
                               controls["other"]["dirty_dma_interaction"])))
    return result


def decode(data):
    if len(data) != SIZE:
        raise ValueError(f"Unexpected victim matrix packet size {len(data)}, wanted {SIZE}")
    h = HEADER.unpack_from(data)
    magic, version, ready, error, complete, source, conflict, other, local, stages, phases, visits, modes, words, pc, tv = h[:16]
    fixed_delay, control, horizontal, vertical, memory = h[16:]
    if (source, conflict, other) not in ((0x3e000, 0x40000, 0x42000), (0x1ae000, 0x1b0000, 0x1b2000)):
        raise ValueError("Unexpected refill or victim address")
    if (magic, version, ready, local, stages, phases, visits, modes, words, pc, tv,
            fixed_delay) != (0x53524631, 4, 1, 0x380, STAGES,
                            len(PHASES), VISITS, len(MODES), WORDS, 0x80, 1, 88):
        raise ValueError("Invalid SP refill victim matrix header")
    problems = []
    if error or complete != TRIALS or (control, horizontal, vertical, memory) != (0, 0, 0x03ff0000, 0x800000):
        problems.append(f"guest setup {error:#x}, {complete}/{TRIALS} completed, or video/RAM state")
    records = iter(ROW.iter_unpack(data[HEADER.size:]))
    rows = []
    for visit, p, m in product(range(VISITS), range(len(PHASES)), range(len(MODES))):
        phase = len(PHASES) - 1 - p if visit else p
        mode = len(MODES) - 1 - m if visit else m
        expected = (visit, phase, PHASES[phase], mode)
        victim, state, dma = MODES[mode]
        label = f"visit {visit} +{PHASES[phase]} {victim} {state} DMA {dma}"
        w = next(records)
        if w[:4] != expected:
            problems.append(f"{label}: missing or misordered arm")
            continue
        row = decode_trial(w[:20] + w[21:283], modes=MODES)
        row.pop("mode")
        row["cpu_delay"] = row.pop("delay_iterations")
        row.update(victim=victim, state=state, dma=dma, quiet_end=w[20], other_before=list(w[283:363]),
                   other_after=list(w[363:443]), rdlen_instruction=w[-1],
                   longest_loads=[i + 1 for i, n in enumerate(row["load_duration"]) if n == max(row["load_duration"])],
                   new_bytes=4 * sum(line.count("N") for line in row["line_pattern"]) if dma == "on" else None)
        problems.extend(f"{label}: {problem}" for problem in issues(row, source, local, pc))
        rows.append(row)
    return dict(sha256=sha256(data).hexdigest(), source=source, conflict=conflict, other=other, local=local,
                fixed_rsp_delay=fixed_delay, vi=[control, horizontal, vertical], memory=memory, complete=complete,
                issues=problems, rows=rows, comparisons=matched(rows) if not problems else [])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.json:
            args.json.write_text(json.dumps(data, indent=2) + "\n")
        print(f"{data['complete']}/{TRIALS} trials, {len(data['issues'])} functional differences")
        for problem in data["issues"]:
            print(problem)
        return bool(data["issues"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
