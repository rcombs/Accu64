#!/usr/bin/env python3
"""Check scalar loads, guarded IMEM DMA and the no-BREAK endpoint."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">16I")
ROW = struct.Struct(">105I")
MAGIC = 0x53494431
LOADS = ("lh", "unaligned_lw", "aligned_lw", "supplied")
OBSERVERS = ("plain", "sham", "poll")
CUTS = (128, 256, 384, 512, 768, 1024, 1536, 2048)
END_CUT = 16384
LENGTH = 0xf80
LOCAL = 0x1080
SAMPLE = ("lo", "status_lo", "mem", "dram", "rd_len", "wr_len", "status_hi", "mi", "hi")
FIELDS = ("visit", "sequence", "load_id", "observer_id", "instruction",
          "release_lo", "release_hi", "live_pc", "stop_pc", "stop_status", "mi_after_stop",
          "scalar", "staged_mem", "staged_dram", "staged_len", "done", "imem_hash",
          "imem_guard", "dmem_hash", "dmem_guard", "source_hash",
          "imem_errors", "dmem_errors", "source_errors")
BUSY, FULL, INTR_BREAK = 4, 8, 0x40
# Qualified for the fixture's 51 C2 83 B4 26 56 E8 19 DMEM byte pattern.
SCALARS = (0xffff83b4, 0x83b42656, 0x51c283b4, 0x83b42656)


def delta(left, right):
    """Signed Count difference, including wraparound."""
    return (left - right + 0x80000000) % 0x100000000 - 0x80000000


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def decode(packet):
    wanted = HEADER.size + 2 * len(LOADS) * len(OBSERVERS) * ROW.size
    if len(packet) != wanted:
        raise ValueError(f"Expected {wanted} bytes, got {len(packet)}")
    header = HEADER.unpack_from(packet)
    if header[:3] != (MAGIC, 3, 1):
        raise ValueError("Invalid scalar IMEM DMA header")
    data = dict(zip(("setup", "tv", "completed", "base", "stop_pc", "pattern", "tail", "initial_sp",
                     "vi", "ai", "dpc", "pi", "si"), header[3:], strict=True))
    data["rows"] = []
    for words in ROW.iter_unpack(packet[HEADER.size:]):
        row = dict(zip(FIELDS, words[:len(FIELDS)], strict=True))
        times = words[len(FIELDS):]
        observations = [dict(zip(SAMPLE, times[i:i + len(SAMPLE)], strict=True))
                        for i in range(0, len(times), len(SAMPLE))]
        row.update(samples=observations[:-1], final=observations[-1])
        data["rows"].append(row)
    return data


def timing(row):
    release_lo, release_hi = row["release_lo"], row["release_hi"]
    windows = []
    first_busy, last_busy, complete = None, None, None
    poll = row["observer"] == "poll"
    for deadline, obs in zip((*CUTS, END_CUT), [*row["samples"], row["final"]], strict=True):
        if deadline != END_CUT and row["observer"] == "plain":
            continue
        window = [delta(obs["lo"], release_hi), delta(obs["hi"], release_lo)]
        windows.append(dict(deadline=deadline, release_relative=window,
                            sample_width=delta(obs["hi"], obs["lo"]),
                            launch_late=delta(obs["lo"], release_hi) - deadline))
        if (poll and obs["status_lo"] & BUSY and obs["status_hi"] & BUSY
                and row["staged_dram"] <= obs["dram"] < row["staged_dram"] + LENGTH):
            if first_busy is None:
                first_busy = window
            last_busy = window
            complete = None
        if (complete is None and obs["dram"] == row["staged_dram"] + LENGTH
                and obs["mem"] == 0x1000 and not (obs["status_hi"] & BUSY)):
            complete = window

    return dict(release_width=delta(release_hi, release_lo), observations=windows,
                first_busy=first_busy, last_busy=last_busy, first_drained=complete,
                drain_bracket=[last_busy[0], complete[1]] if last_busy and complete else None)


def contrasts(data):
    pairs = {(r["visit"], r["load"], r["observer"]): r["timing"] for r in data["rows"]}
    result = []
    for visit in range(2):
        for load in LOADS:
            current = {observer: pairs[visit, load, observer]["observations"] for observer in OBSERVERS}
            drain = pairs[visit, load, "poll"]["drain_bracket"]
            aligned = pairs[visit, "aligned_lw", "poll"]["drain_bracket"]
            result.append(dict(visit=visit, load=load, samples=[
                dict(deadline=p["deadline"],
                     poll_minus_sham_width=p["sample_width"] - s["sample_width"],
                     poll_minus_sham_release=difference(p["release_relative"], s["release_relative"]))
                for p, s in zip(current["poll"], current["sham"], strict=True)],
                final_poll_minus_plain=difference(current["poll"][-1]["release_relative"],
                                                  current["plain"][-1]["release_relative"]),
                final_sham_minus_plain=difference(current["sham"][-1]["release_relative"],
                                                  current["plain"][-1]["release_relative"]),
                poll_drain_minus_aligned=difference(drain, aligned) if drain and aligned else None))
    return result


def check(data):
    issues = {"setup": [], "scalar": [], "staging": [], "cursor": [], "memory": [], "irq": []}

    if (data["setup"], data["completed"], data["initial_sp"] & 0x0d) != (0, 24, 1):
        issues["setup"].append(f"setup {data['setup']:#x}, {data['completed']}/24 arms completed")
        return issues
    base, stop_pc = data["base"], data["stop_pc"]
    if (base == 0 or base & 0xfff or base + 16 * 4096 > 0x400000
            or stop_pc != 0x74 or (data["pattern"], data["tail"]) != (0x51c283b4, 0x2656e819)
            or data["vi"] or data["ai"] & 0x80000000 or data["dpc"] & 0x740
            or data["pi"] & 3 or data["si"] & 3):
        issues["setup"].append("unexpected layout or device state")
    for index, row in enumerate(data["rows"]):
        visit, sequence = divmod(index, 12)
        case = 11 - sequence if visit else sequence
        load, observer = divmod(case, len(OBSERVERS))
        row.update(load=LOADS[load], observer=OBSERVERS[observer])
        row["timing"] = timing(row)
        label = f"visit {visit + 1} {row['load']}/{row['observer']}"
        opcode = (0x84020032, 0x8c020032, 0x8c020030, 0x8c020032)[load]
        if (row["visit"], row["sequence"], row["load_id"], row["observer_id"],
            row["instruction"]) != (visit, sequence, load, observer, opcode):
            issues["setup"].append(f"{label}: order or opcode")

        # Stage and payload checks follow the actual scalar even when it differs.
        got = row["scalar"]
        if got != SCALARS[load]:
            issues["scalar"].append(f"{label}: {got:08x}, expected {SCALARS[load]:08x}")
        slot = 2 if load == 3 else (got ^ (got >> 16)) & 15
        start = base + (slot << 12)
        if (row["staged_mem"], row["staged_dram"], row["staged_len"]) != (LOCAL, start, LENGTH - 1):
            issues["staging"].append(f"{label}: address or length from scalar {got:08x}")
        final = row["final"]
        if (final["mem"], final["dram"], final["rd_len"], final["wr_len"]) != (
                0x1000, start + LENGTH, 0xff8, 0xff8):
            issues["cursor"].append(f"{label}: final MEM/DRAM/LEN")
        if (row["done"] != 0x5ac9 or row["stop_pc"] != stop_pc + 4
                or row["stop_status"] & 0xef != (INTR_BREAK | 0x81)
                or final["status_lo"] & 0xef != INTR_BREAK
                or final["status_hi"] & 0xef != INTR_BREAK):
            issues["cursor"].append(f"{label}: terminal loop, status or drain tag")
        early_irq = observer == 2 and any(obs["mi"] & 1 for obs in row["samples"])
        if early_irq or (final["mi"] | row["mi_after_stop"]) & 1:
            issues["irq"].append(f"{label}: unexpected raw MI.SP")
        if observer == 2:
            for cut, obs in zip(CUTS, row["samples"], strict=True):
                if (obs["status_lo"] & FULL) or (obs["status_hi"] & FULL):
                    issues["cursor"].append(f"{label}: DMA_FULL at cut {cut}")
                if obs["status_lo"] & BUSY and obs["status_hi"] & BUSY:
                    if (not 0x1080 <= obs["mem"] < 0x2000 or obs["mem"] & 7
                            or not start <= obs["dram"] < start + LENGTH or obs["dram"] & 7):
                        issues["cursor"].append(f"{label}: live cursor outside the transfer at cut {cut}")
        for key in ("imem_errors", "dmem_errors", "source_errors"):
            if row[key]:
                issues["memory"].append(f"{label}: {key}={row[key]}")
        if observer == 0 and any(any(obs.values()) for obs in row["samples"]):
            issues["setup"].append(f"{label}: an early sample was recorded")
        if observer == 1 and any((obs["status_lo"], obs["mem"], obs["dram"], obs["rd_len"],
                                  obs["wr_len"], obs["status_hi"], obs["mi"]) != (
                                     0xf17e0005, 0xf17e0001, 0xf17e0002, 0xf17e0003,
                                     0xf17e0004, 0xf17e0005, 0xf17e0006)
                                 for obs in row["samples"]):
            issues["setup"].append(f"{label}: early reads missed the sham buffer")
    data["observer_contrasts"] = contrasts(data)
    return issues


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    data = decode(args.packet.read_bytes())
    data["issues"] = check(data)
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    for category, issues in data["issues"].items():
        for issue in issues:
            print(f"{category}: {issue}")
    differences = sum(map(len, data["issues"].values()))
    print(f"{data['completed']}/24 arms, {differences} differences")
    return differences != 0


if __name__ == "__main__":
    raise SystemExit(main())
