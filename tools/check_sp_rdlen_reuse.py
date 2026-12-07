#!/usr/bin/env python3
"""Check staged SP DMA addresses across two fully drained reads."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">16I")
ROW = struct.Struct(">88I")
ORIGINS = ("cpu_to_cpu", "cpu_to_rsp", "rsp_to_cpu", "rsp_to_rsp")
OVERRIDES = ("neither", "mem_only", "dram_only", "both")
VISITS = 2
BLOCKS, WORDS, LEADING = 3, 10, 2
REGS = ("status", "mem", "dram", "rd_len", "wr_len", "pc", "mi")


def windows(words):
    return [list(words[i:i + WORDS]) for i in range(0, BLOCKS * WORDS, WORDS)]


def decode(raw):
    size = HEADER.size + VISITS * len(ORIGINS) * len(OVERRIDES) * ROW.size
    if len(raw) != size:
        raise ValueError(f"Expected {size} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x53525231, 1, 1) or h[14:] != (VISITS, 16):
        raise ValueError("Invalid drained RD_LEN header")
    rows = iter(ROW.iter_unpack(raw[HEADER.size:]))
    trials = []
    for _ in range(VISITS):
        for origin in ORIGINS:
            for override in OVERRIDES:
                r = next(rows)
                trials.append(dict(origin=origin, override=override, ordinal=r[0],
                                   first_rsp=r[1], second_rsp=r[2], writes=r[3], completed=r[4],
                                   staged=dict(zip(REGS, r[5:12], strict=True)),
                                   first=dict(zip(REGS, r[12:19], strict=True)),
                                   second=dict(zip(REGS, r[19:26], strict=True)),
                                   before=windows(r[26:56]), after=windows(r[56:86]),
                                   source_errors=r[86], code_errors=r[87]))
    return dict(failed=h[3], tv=h[4], completed=h[5], initial_sp=h[6], break_pc=h[7],
                local=list(h[8:11]), dram=list(h[11:14]), trials=trials)


def tag(phase, block, word):
    return 0x5d800071 ^ (phase << 26) ^ (block << 20) ^ (word * 0x00012345)


def guard(block, word):
    return 0xc400a769 ^ (block << 20) ^ (word * 0x00010421)


def verify(data):
    errors = []
    if (data["failed"], data["completed"], data["initial_sp"] & 0x0d) != (0, 32, 1):
        errors.append(f"setup {data['failed']:#x}, {data['completed']}/32 completed")
    local, dram, break_pc = (data[name] for name in ("local", "dram", "break_pc"))
    if (local != [0x380, 0x5c0, 0x900] or dram != list(range(dram[0], dram[0] + 192, 64))
            or any(a & 7 or not 0 < a < 0x400000 - 64 for a in dram)
            or break_pc != 0x1c8):
        errors.append("test placement or BREAK endpoint")
    prior = None
    common = [[guard(block, w) for w in range(WORDS)] for block in range(BLOCKS)]
    common[0][LEADING:LEADING + 4] = [tag(1, 0, w) for w in range(LEADING, LEADING + 4)]
    for ordinal, row in enumerate(sorted(data["trials"], key=lambda r: r["ordinal"]), 1):
        label = f"visit {(ordinal - 1) // 16 + 1} {row['origin']} {row['override']}"
        slot = (ordinal - 1) % 16
        case = 15 - slot if ordinal > 16 else slot
        origin, writes = divmod(case, 4)
        first_rsp, second_rsp = origin >> 1, origin & 1
        if (row["origin"], row["override"], row["ordinal"], row["first_rsp"], row["second_rsp"],
                row["writes"], row["completed"]) != (
                ORIGINS[origin], OVERRIDES[writes], ordinal, first_rsp, second_rsp, writes, 7):
            errors.append(f"{label}: omitted stage or incorrect execution order")
            continue
        for stage, rsp in (("staged", second_rsp), ("first", first_rsp), ("second", second_rsp)):
            regs = row[stage]
            if regs["status"] & 0x6f != (1 | (rsp << 1)) or regs["mi"] & 1:
                errors.append(f"{label}: {stage} HALT/BREAK/BUSY/FULL or raw MI.SP")
            if rsp and regs["pc"] != break_pc:
                errors.append(f"{label}: {stage} RSP PC {regs['pc']:03x}")
            if stage != "staged" and (regs["rd_len"], regs["wr_len"]) != (0xff8, 0xff8):
                errors.append(f"{label}: {stage} drained LEN aliases")
        keys = ("mem", "dram", "rd_len", "wr_len")
        if prior and any(row["staged"][k] != prior[k] for k in keys):
            errors.append(f"{label}: address-only stage moved architectural readback")
        prior = row["second"]
        if (row["first"]["mem"], row["first"]["dram"]) != (local[0] + 16, dram[0] + 16):
            errors.append(f"{label}: initial transfer cursor")
        if row["before"] != common:
            errors.append(f"{label}: first payload or guard")
        mem_index, dram_index = writes & 1, writes >> 1
        want_mem, want_dram = local[mem_index] + 8, dram[dram_index] + 8
        if row["second"]["mem"] != want_mem:
            errors.append(f"{label}: second MEM {row['second']['mem']:03x} expected {want_mem:03x}")
        if row["second"]["dram"] != want_dram:
            errors.append(f"{label}: second DRAM {row['second']['dram']:06x} expected {want_dram:06x}")
        expected = [list(block) for block in common]
        expected[mem_index][LEADING:LEADING + 2] = [
            tag(2, dram_index, w) for w in range(LEADING, LEADING + 2)]
        if row["after"][mem_index][LEADING:LEADING + 2] != expected[mem_index][LEADING:LEADING + 2]:
            errors.append(f"{label}: second payload")
        if any(row["after"][b][w] != expected[b][w] for b in range(BLOCKS) for w in range(WORDS)
               if b != mem_index or w not in (LEADING, LEADING + 1)):
            errors.append(f"{label}: second transfer modified untouched DMEM")
        if row["source_errors"] or row["code_errors"]:
            errors.append(f"{label}: modified RDRAM source or RSP program")
    return errors


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    data = decode(args.packet.read_bytes())
    data["issues"] = verify(data)
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    for issue in data["issues"]:
        print(issue)
    print(f"{data['completed']}/32 arms completed, {len(data['issues'])} differences")
    return bool(data["issues"])


if __name__ == "__main__":
    raise SystemExit(main())
