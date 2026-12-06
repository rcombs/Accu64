#!/usr/bin/env python3
"""Decode actual resident and copied executions in the self-overwriting RSP loop."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">16I")
ROW = struct.Struct(">78I")
PHASES = (0, 24, 48, 64, 80, 96, 112, 128, 160, 192, 224, 272, 336, 448)
ARMS = (("resident", 0), *(("active", n) for n in PHASES), ("drained", 0))
MODES = ("resident", "active", "drained")
CONTROLS = ("idle", "outstanding")
REPEATS = 4
SIZE = HEADER.size + REPEATS * len(CONTROLS) * len(ARMS) * ROW.size
STRIDE, ROW_BYTES, ROWS = 8184, 4096, 256
SPAN = (ROWS - 1) * STRIDE + ROW_BYTES
COPIED = 0x80
EDGES = ("dp_offer", "release", "sp_irq", "drain", "dp_irq")
CPU_FIELDS = ("lo status_before dram_before local length dram_after status_after "
              "dpc_current dpc_end dpc_status raw_mi hi").split()
RSP_FIELDS = "busy_before dram_before local length dram_after busy_after".split()


def difference(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def subtract(later, earlier):
    return [difference(later[0], earlier[1]), difference(later[1], earlier[0])]


def progress(addr, source):
    row, offset = divmod(addr - source, STRIDE)
    if 0 <= row < ROWS and offset <= ROW_BYTES:
        return row * ROW_BYTES + offset
    return None


def decode_point(words, fields, source):
    point = dict(zip(fields, words, strict=True))
    point["payload"] = [progress(point[key], source) for key in ("dram_before", "dram_after")]
    return point


def witness(words, rank, source):
    if not rank:
        return None
    return dict(rank=rank, before=decode_point(words[:6], RSP_FIELDS, source),
                after=decode_point(words[6:], RSP_FIELDS, source))


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    (magic, version, ready, attempted, source, raw_source, span, raw_local, slot_offset, fingerprint,
     driver, slot, loop, vi_control, list_start, list_end) = HEADER.unpack_from(raw)
    if (magic, version, ready) != (0x49535731, 1, 1) or attempted > (SIZE - HEADER.size) // ROW.size:
        raise ValueError("Missing completed wait-loop packet")
    rows = []
    for words in list(ROW.iter_unpack(raw[HEADER.size:]))[:attempted]:
        repeat, dpc, mode, nops, failed, imem_errors, pc, sp_ack, dp_ack, paint_errors = words[:10]
        if dpc >= len(CONTROLS) or mode >= len(MODES):
            raise ValueError("Unknown DPC control or wait-loop arm")
        edges = {key: list(words[10+2*i:12+2*i]) for i, key in enumerate(EDGES)}
        visits, first, resident_rank, copy_rank, last = words[44:49]
        status, local, dram, rd_len, wr_len = words[73:]
        timings = {event: subtract(edges[event], edges["release"]) for event in ("sp_irq", "drain", "dp_irq")
                   if edges[event][1]}
        if edges["sp_irq"][1] and edges["dp_irq"][1]:
            timings["dp_minus_sp"] = subtract(edges["dp_irq"], edges["sp_irq"])
        rows.append(dict(visit=repeat, dpc=CONTROLS[dpc], mode=MODES[mode], nops=nops, failed=failed,
                         edges=edges, cpu_before=decode_point(words[20:32], CPU_FIELDS, source),
                         cpu_after=decode_point(words[32:44], CPU_FIELDS, source), signed_count=timings,
                         visits=visits, first_token=first, last_token=last,
                         last_resident=witness(words[49:61], resident_rank, source),
                         first_copy=witness(words[61:73], copy_rank, source),
                         final=dict(pc=pc, status=status, local=local, dram=dram, rd_len=rd_len, wr_len=wr_len,
                                    sp_ack=sp_ack, dp_ack=dp_ack, imem_errors=imem_errors, paint_errors=paint_errors)))
    return dict(packet_sha256=sha256(raw).hexdigest(), attempted=attempted, source=source,
                raw_source=raw_source, span=span, raw_local=raw_local, slot_offset=slot_offset,
                program_hash=fingerprint, layout=dict(driver=driver, slot=slot, loop=loop),
                vi_control=vi_control, dpc_range=[list_start, list_end], rows=rows)


def valid_bracket(bounds):
    lo, hi = bounds
    return hi != 0 and 0 <= difference(hi, lo) < 3000000


def dpc_fetch_pending(point, start, end):
    return (start <= point["dpc_current"] < end and point["dpc_status"] & 0x100
            and not point["raw_mi"] & 0x20)


def check(report):
    issues = {"setup": [], "execution": [], "dma_residency": [], "dma_end": [],
              "dpc_overlap": [], "dpc_control": []}
    source = report["source"]
    start, end = report["dpc_range"]
    if (source & 0x7ff != 0x7f8 or report["raw_source"] != (source | 5)
            or report["span"] != SPAN or report["slot_offset"] != 0x808 or report["raw_local"] != 0x1a3d
            or report["layout"] != dict(driver=0x520, slot=0x240, loop=0xf00)
            or report["vi_control"] != 0 or not start or end - start != 560):
        issues["setup"].append("DMA seam, fixed IMEM layout or quiet video setup")
    expected = [(visit, dpc, mode, nops) for visit in range(REPEATS)
                for dpc in (CONTROLS[::-1] if visit & 1 else CONTROLS)
                for mode, nops in (ARMS[::-1] if visit & 1 else ARMS)]
    if [(r["visit"], r["dpc"], r["mode"], r["nops"]) for r in report["rows"]] != expected:
        issues["setup"].append("Incomplete or out-of-order reciprocal visits")
    for row in report["rows"]:
        mode, final = row["mode"], row["final"]
        prefix = f"{row['dpc']} {mode} {row['nops']} NOPs visit {row['visit']}"
        pre, post = row["cpu_before"], row["cpu_after"]
        if (row["failed"] or pre["raw_mi"] & 1 or not post["raw_mi"] & 1 or final["sp_ack"] & 1
                or final["status"] & 0xf != 3 or not all(valid_bracket(row["edges"][event])
                                                         for event in ("release", "sp_irq", "drain"))
                or not all(valid_bracket([s["lo"], s["hi"]]) for s in (pre, post))):
            issues["setup"].append(f"{prefix}: CPU bracket, BREAK or SP ACK")
        if final["imem_errors"] or (mode != "resident" and
                (final["local"], final["dram"], final["rd_len"], final["wr_len"]) !=
                (0x1a38, source + SPAN, 0xff800ff8, 0xff800ff8)):
            issues["dma_end"].append(f"{prefix}: final DMA cursor/LEN or IMEM data")

        count, first, last = row["visits"], row["first_token"], row["last_token"]
        resident, copied = row["last_resident"], row["first_copy"]
        actual_ranks = (resident["rank"] if resident else 0, copied["rank"] if copied else 0)
        expected_ranks = (count - 1, count) if last == COPIED else (count, 0)
        expected_first = 1 if count > 1 else last
        if (not 1 <= count <= 1024 or actual_ranks != expected_ranks
                or last not in (0, COPIED) or first != expected_first
                or mode == "resident" and (count, last) != (1, 0)
                or mode == "drained" and (count, last) != (1, COPIED)):
            issues["execution"].append(f"{prefix}: invalid retired-token sequence")

        active = mode == "active"
        witnesses = [w for w in (resident, copied) if w]
        if (bool(post["status_before"] & 4) != active
                or bool(post["status_after"] & 4) != active
                or any(w[side][flag] != active for w in witnesses
                       for side in ("before", "after") for flag in ("busy_before", "busy_after"))):
            issues["dma_residency"].append(f"{prefix}: CPU or RSP did not observe the expected BUSY state")

        if row["dpc"] == "outstanding":
            if active and not all(dpc_fetch_pending(s, start, end) for s in (pre, post)):
                issues["dpc_overlap"].append(f"{prefix}: no outstanding mapped fetch on both sides of the RSP interval")
            if (final["paint_errors"] or final["dp_ack"] & 0x20
                    or not valid_bracket(row["edges"]["dp_offer"]) or not valid_bracket(row["edges"]["dp_irq"])
                    or pre["dpc_end"] != end or post["dpc_end"] != end):
                issues["dpc_control"].append(f"{prefix}: DPC range, raw DP/ACK or painted guards")
        elif (pre["raw_mi"] | post["raw_mi"]) & 0x20 or pre["dpc_status"] & 0x740:
            issues["dpc_control"].append(f"{prefix}: unexpected DPC traffic in idle arm")
    return issues


def summarize(report):
    start, end = report["dpc_range"]
    distribution = {}
    for dpc in CONTROLS:
        rows = [row for row in report["rows"] if row["dpc"] == dpc and row["mode"] == "active"]
        phases = {}
        for n in PHASES:
            samples = [r for r in rows if r["nops"] == n]
            phases[n] = dict(
                visits=dict(Counter(r["visits"] for r in samples)),
                first_tokens=dict(Counter(r["first_token"] for r in samples)),
                last_tokens=dict(Counter(r["last_token"] for r in samples)),
                during_dpc_fetch=sum(all(dpc_fetch_pending(r[key], start, end)
                                         for key in ("cpu_before", "cpu_after")) for r in samples))
        distribution[dpc] = phases
    return dict(packet_sha256=report["packet_sha256"], attempted=report["attempted"],
                issues=report["issues"], distribution=distribution)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require execution, residency, and endpoint controls")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    report["issues"] = check(report)
    print(json.dumps(summarize(report) if args.summary else report, indent=2))
    if args.check and any(report["issues"].values()):
        parser.exit(1)


if __name__ == "__main__":
    main()
