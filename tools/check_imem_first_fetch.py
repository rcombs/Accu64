#!/usr/bin/env python3
"""Decode the fixed-layout RSP first-fetch phase sweep."""

import argparse
import json
from pathlib import Path
import struct

MAGIC = 0x49535048
HEADER = struct.Struct(">16I")
ROW = struct.Struct(">48I")
PHASES = (0, 48, 56, 64, 72, 80, 88, 96, 144, 192, 240, 272, 304, 336, 368, 400, 448)
MODES = ("resident", "active", "drained")
LANES = ("split", "same_qword")
EDGES = ("beam", "release", "complete", "drain")
CPU_FIELDS = "lo beam status_before dram_before local dram_after status_after hi".split()
RSP_FIELDS = "dram_before local busy full dram_after".split()
SIZE = HEADER.size + 4 * len(LANES) * (len(PHASES) + 2) * ROW.size
STRIDE, ROW_BYTES, ROWS = 8184, 4096, 256
SPAN = (ROWS - 1) * STRIDE + ROW_BYTES
RESIDENT, COPIED = [0x10, 0x40], [0x20, 0x80]


def difference(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def delta(later, earlier):
    return [difference(later[0], earlier[1]), difference(later[1], earlier[0])]


def progress(address, base):
    row, offset = divmod(address - base, STRIDE)
    if 0 <= row < ROWS and offset <= ROW_BYTES:
        return row * ROW_BYTES + offset
    return None


def points(words, fields, source):
    result = {}
    for index, name in enumerate(("before", "after")):
        start = index * len(fields)
        p = dict(zip(fields, words[start:start + len(fields)], strict=True))
        p["payload"] = [progress(p[key], source) for key in ("dram_before", "dram_after")]
        result[name] = p
    return result


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    (magic, version, ready, attempted, source, span, program_hash, control, h_sync, h_start, v_start, origin,
     driver, call, split, same) = HEADER.unpack_from(raw)
    if (magic, version, ready) != (MAGIC, 1, 1) or attempted > (SIZE - HEADER.size) // ROW.size:
        raise ValueError("Missing or invalid fixed-layout first-fetch packet")
    rows = []
    for words in list(ROW.iter_unpack(raw[HEADER.size:]))[:attempted]:
        visit, lane, mode, delay, failed, irq, ack, imem_errors = words[:8]
        if lane >= len(LANES) or mode >= len(MODES):
            raise ValueError("Unknown producer placement or phase mode")
        edges = {name: list(words[8 + 2*k:10 + 2*k]) for k, name in enumerate(EDGES)}
        cpu = points(words[16:32], CPU_FIELDS, source)
        rsp = points(words[32:42], RSP_FIELDS, source)
        first, second, status, local, dram, length = words[42:48]
        first_byte = rsp["before"]["payload"][0]
        last_byte = rsp["after"]["payload"][1]
        window = [first_byte, last_byte] if (rsp["before"]["busy"] and rsp["after"]["busy"]
                                           and first_byte is not None and last_byte is not None) else None
        rows.append(dict(visit=visit, lane=LANES[lane], mode=MODES[mode], nops=delay, failed=failed,
                         edges=edges, cpu=cpu, rsp=rsp, fetch_payload_window=window,
                         operands=[first, second], irq=irq, ack=ack,
                         final=dict(status=status, local=local, dram=dram, length=length, imem_errors=imem_errors),
                         signed_count={f"{a}_to_{b}": delta(edges[b], edges[a])
                                       for a, b in (("beam", "release"), ("release", "complete"),
                                                    ("complete", "drain")) if edges[a][1] and edges[b][1]}))
    return dict(attempted=attempted, source=source, span=span, program_hash=program_hash,
                vi=dict(control=control, h_sync=h_sync, h_start=h_start, v_start=v_start, origin=origin),
                layout=dict(driver=driver, call=call, split=split, same_qword=same), rows=rows)


def expected_pairs(row, layout):
    mode = row["mode"]
    if mode == "resident" or mode == "active" and row["nops"] <= 56:
        return (RESIDENT,)
    if mode == "drained" or row["fetch_payload_window"] is None:
        return (COPIED,)

    # Bracket both instruction qwords with the RSP-side DMA cursor.
    # The VI opening and the NOP count do not determine whether that
    # aperture crosses the tagged parcel.
    pc = layout[row["lane"]]
    first_qword = pc & ~7
    end = (pc + 15) & ~7
    first, last = row["fetch_payload_window"]
    if last < first_qword:
        return (RESIDENT,)
    if first >= end:
        return (COPIED,)
    return (RESIDENT, COPIED)


def check(report):
    failures = {"setup": [], "operands": [], "dma": []}
    vi = report["vi"]
    origins = {0x4d690: 0x273c0, 0x44d690: 0x4273c0}
    if (report["source"] not in origins or report["span"] != SPAN or report["program_hash"] != 0x91d111b2
            or vi != dict(control=0x13016, h_sync=0xc15, h_start=0, v_start=0x2501ff, origin=origins.get(report["source"]))
            or report["layout"] != dict(driver=0x520, call=0xf40, split=0x7fc, same_qword=0x7e8)):
        failures["setup"].append("Unexpected VI geometry, DMA source or IMEM layout")
    expected = []
    for visit in range(4):
        lanes = LANES[::-1] if visit & 1 else LANES
        arms = [("resident", 0), *(("active", n) for n in PHASES), ("drained", 0)]
        if visit & 1:
            arms.reverse()
        expected.extend((visit, lane, mode, nops) for lane in lanes for mode, nops in arms)
    actual = [(r["visit"], r["lane"], r["mode"], r["nops"]) for r in report["rows"]]
    if actual != expected:
        failures["setup"].append("Incomplete or out-of-order reciprocal visits")
    for row in report["rows"]:
        label = f"{row['lane']} {row['mode']} {row['nops']} NOPs, visit {row['visit']}"
        cpu, rsp, final = row["cpu"], row["rsp"], row["final"]
        if (row["failed"] or not row["irq"] & 1 or row["ack"] & 1
                or cpu["before"]["beam"] & 0x3fe != 192 or not cpu["after"]["status_before"] & 3 == 3
                or any(hi == 0 or not 0 <= difference(hi, lo) < 3000000 for lo, hi in row["edges"].values())):
            failures["setup"].append(f"{label}: beam, bracket, BREAK or ACK")
        operands, mode = row["operands"], row["mode"]
        row["expected_producers"] = expected_pairs(row, report["layout"])
        if operands not in row["expected_producers"]:
            failures["operands"].append(f"{label}: unexpected producer tags {operands}")
        if final["imem_errors"] or final["status"] & 0xf != 3:
            failures["dma"].append(f"{label}: final IMEM or SP status")
        active = mode == "active"
        if (cpu["before"]["status_before"] & 0xd != 1
                or any(cpu["after"][key] & 0xc != (4 if active else 0)
                       for key in ("status_before", "status_after"))):
            failures["dma"].append(f"{label}: unexpected CPU-side DMA flags across the run")
        if (mode != "resident" and (final["local"], final["dram"], final["length"])
                != (0x1000, report["source"] + SPAN, 0xff800ff8)):
            failures["dma"].append(f"{label}: unexpected final DMA cursors or LEN")
        for sample in rsp.values():
            lo, hi = sample["payload"]
            if (sample["busy"] != int(active) or sample["full"]
                    or active and (lo is None or hi is None or not 0 <= lo <= hi < ROWS * ROW_BYTES
                                   or not sample["local"] & 0x1000)):
                failures["dma"].append(f"{label}: unexpected RSP-side cursor or flags")
                break
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require the qualified control and phase results")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    report["failures"] = check(report)
    print(json.dumps(report, indent=2))
    if args.check and any(report["failures"].values()):
        parser.exit(1)


if __name__ == "__main__":
    main()
