#!/usr/bin/env python3
"""Decode and check a running SP IRQ followed by BREAK or quiet HALT during DMA."""

import argparse
import json
from pathlib import Path
import struct

MAGIC = 0x51535032
HEADER = struct.Struct(">8I")
ARM = struct.Struct(">125I")
SIZE = HEADER.size + 2 * ARM.size
ARMS = ("break", "quiet_halt")
EDGES = ("release", "first", "ack_first", "clear_owner", "resume", "second", "ack_second", "promotion", "drain")
POINTS = ("before", "first", "ack_first", "consumer", "second", "ack_second", "after_drain")
FIELDS = "lo mi cause status dram_lo local dram_hi read_len write_len pc owner hi".split()
ROW_BYTES, STRIDE, ROWS = 4096, 8184, 256
SP_MI, IP2 = 1, 0x400
DMA_FLAGS, SIG12, HALT_BROKE, INTR_BREAK = 0xc, 0x300, 3, 0x40
GUARD = 0x63af5c21
BREAK_WORD = 0x0183018d
NEXT_LOCAL, NEXT_WORDS = 0xf00, 16


def delta(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def progress(address, base):
    row, offset = divmod(address - base, STRIDE)
    if 0 <= row < ROWS and offset < ROW_BYTES:
        return row * ROW_BYTES + offset
    return None


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    magic, version, ready, started, vi, dpc, ai, mi_mask = HEADER.unpack_from(raw)
    if (magic, version, ready) != (MAGIC, 1, 1) or started > len(ARMS):
        raise ValueError("Missing or invalid queued SP IRQ packet")
    arms = {}
    for name, words in zip(ARMS, ARM.iter_unpack(raw[HEADER.size:]), strict=True):
        failed, opcode, primary, secondary = words[:4]
        edge_base = 4
        sample_base = edge_base + 2 * len(EDGES)
        tail = sample_base + len(FIELDS) * len(POINTS)
        edges = {label: list(words[edge_base + 2*i:edge_base + 2*i+2]) for i, label in enumerate(EDGES)}
        points = {label: dict(zip(FIELDS, words[offset:offset+len(FIELDS)], strict=True))
                  for label, offset in zip(POINTS, range(sample_base, tail, len(FIELDS)), strict=True)}
        for sample in points.values():
            sample["primary_payload"] = [progress(sample[field], primary) for field in ("dram_lo", "dram_hi")]
        imem_errors, guard_before, guard_after, *payload = words[tail:]
        signed_count = {}
        for first, last in (("release", "first"), ("first", "second"), ("ack_first", "clear_owner"), ("resume", "second"),
                            ("second", "promotion"), ("second", "drain"), ("release", "drain")):
            if edges[first][1] and edges[last][1]:
                signed_count[f"{first}_to_{last}"] = delta(edges[last], edges[first])
        arms[name] = dict(failed=failed, opcode=opcode, primary=primary, secondary=secondary,
                          edges=edges, points=points, signed_count=signed_count, imem_errors=imem_errors,
                          guards=[guard_before, guard_after], payload=payload)
    return dict(started=started, vi_control=vi, dpc_status=dpc, ai_len=ai, incoming_mi_mask=mi_mask, arms=arms)


def check(report):
    failures = {"setup": [], "interrupts": [], "break": [], "owner": [], "dma": [], "payload": []}
    if report["started"] != len(ARMS) or report["vi_control"] & 3 or report["dpc_status"] & 0x740 or report["ai_len"]:
        failures["setup"].append("Not all arms started with VI, DPC and AI quiet")
    for name, arm in report["arms"].items():
        def require(condition, category, message):
            if not condition:
                failures[category].append(f"{name}: {message}")

        breaking = name == "break"
        edges, points = arm["edges"], arm["points"]
        require(not arm["failed"], "setup", f"guest failure bits {arm['failed']:#x}")
        primary, secondary = arm["primary"], arm["secondary"]
        primary_end = primary + (ROWS - 1) * STRIDE + ROW_BYTES
        secondary_end = secondary + NEXT_WORDS * 4
        require(primary & 0x7ff == 0x598 and secondary and secondary & 63 == 0
                and max(primary_end, secondary_end) <= 0x800000
                and (secondary_end <= primary or primary_end <= secondary),
                "setup", "invalid or overlapping DMA source ranges")
        require(arm["opcode"] == (BREAK_WORD if breaking else 0), "break", "wrong staged instruction")
        require(all(0 <= lo <= hi and hi for lo, hi in edges.values()), "setup", "incomplete Count brackets")
        require(all(0 <= p["lo"] <= p["hi"] and p["hi"] for p in points.values()),
                "setup", "incomplete bus observations")
        for label, point in points.items():
            raised = label == "first" or (label == "second" and breaking)
            require(bool(point["mi"] & SP_MI) == raised, "interrupts", f"unexpected raw MI.SP at {label}")
            require(bool(point["cause"] & IP2) == raised, "interrupts", f"unexpected CPU IP2 at {label}")
            require(point["owner"] == (1 if label in ("before", "first", "ack_first") else 0),
                    "owner", f"unexpected CPU-owned marker at {label}")
        require(edges["ack_first"][1] + 4096 <= edges["clear_owner"][0]
                and edges["clear_owner"][1] <= edges["resume"][0] <= edges["second"][1],
                "owner", "ACK, owner clear and RSP release did not occur in order")
        for label in ("first", "ack_first", "consumer", "second", "ack_second", "after_drain"):
            want = SIG12 | INTR_BREAK
            if label in ("second", "ack_second", "after_drain"):
                want |= HALT_BROKE if breaking else 1
            require(points[label]["status"] & (SIG12 | HALT_BROKE | INTR_BREAK) == want,
                    "break", f"unexpected SIG1/SIG2, INTR_BREAK or HALT/BROKE at {label}")
        before, first, second, final = (points[k] for k in ("before", "first", "second", "after_drain"))
        require(before["pc"] == 0x780 and final["pc"] == (0x7f8 if breaking else 0x804),
                "break", "unexpected SP PC at release or after drain")
        require(not before["status"] & DMA_FLAGS and not final["status"] & DMA_FLAGS, "dma",
                "DMA was active before release or after drain")
        for label in ("first", "ack_first", "consumer", "second", "ack_second"):
            p = points[label]
            require(p["status"] & DMA_FLAGS == DMA_FLAGS, "dma", f"BUSY/FULL not set at {label}")
            lo, hi = p["primary_payload"]
            require(lo is not None and hi is not None and lo <= hi and p["local"] & 0x1000,
                    "dma", f"cursor did not report in-flight primary IMEM at {label}")
        a, b = first["primary_payload"][1], second["primary_payload"][0]
        require(a is not None and b is not None and a < b, "dma", "primary cursor did not advance between IRQs")
        require(final["dram_lo"] == final["dram_hi"] == arm["secondary"] + NEXT_WORDS * 4
                and final["local"] == NEXT_LOCAL + NEXT_WORDS * 4
                and final["read_len"] == final["write_len"] == 0xff8,
                "dma", "unexpected queued DMA terminal cursor or LEN")
        require(not arm["imem_errors"] and arm["guards"] == [GUARD] * 2
                and arm["payload"] == [0x63199000 + i for i in range(NEXT_WORDS)],
                "payload", "IMEM code, DMEM payload or untouched guards differ")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="return failure for any scored group")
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
