#!/usr/bin/env python3
"""Decode the stackless ELF-entry DPC START-only probe."""

import argparse
import json
from pathlib import Path
import struct

MAGIC = 0x44504353
MASK32 = 0xffffffff
START_VALID = 0x400
ACTIVE = 0x747
MI_SP_DP = 0x21
OFFER = 0xc80000
MODES = {0x40814000: "start", 0x44814000: "alias", 0: "sham"}
OUTCOMES = {0: "break", 1: "unsuitable_entry", 2: "rsp_timeout"}
HEADER = struct.Struct(">8I")
SAMPLE = struct.Struct(">10I")
FIELDS = "count_lo status start end current clock mi sp_status sp_pc count_hi".split()
SIZE = HEADER.size + 3 * SAMPLE.size


def elapsed(later, earlier):
    return (later - earlier) & MASK32


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    magic, version, ready, outcome, opcode, cp0_status, metadata, vi_control = HEADER.unpack_from(raw)
    if (magic, version, ready) != (MAGIC, 1, 1) or outcome not in OUTCOMES or opcode not in MODES:
        raise ValueError("Missing a complete DPC entry packet")
    snapshots = {}
    for name, fields in zip(("before", "at_break", "settled"),
                            SAMPLE.iter_unpack(raw[HEADER.size:]), strict=True):
        if name != "before" and outcome:
            if any(fields):
                raise ValueError("An incomplete probe recorded post-BREAK samples")
            continue
        sample = dict(zip(FIELDS, fields, strict=True))
        sample["count_span"] = elapsed(sample["count_hi"], sample["count_lo"])
        snapshots[name] = sample

    before = snapshots["before"]
    for name in ("at_break", "settled"):
        if name in snapshots:
            sample = snapshots[name]
            sample["status_xor"] = sample["status"] ^ before["status"]
            sample["mi_xor"] = sample["mi"] ^ before["mi"]
    return dict(mode=MODES[opcode], opcode=opcode, outcome=OUTCOMES[outcome], cp0_status=cp0_status,
                loader_metadata=metadata, tv_type=(metadata >> 16) & 255, reset_type=(metadata >> 8) & 255,
                vi_control=vi_control, snapshots=snapshots)


def check(report):
    if report["outcome"] != "break":
        raise ValueError(f"Probe did not reach BREAK: {report['outcome']}")
    before, at_break, settled = (report["snapshots"][key] for key in ("before", "at_break", "settled"))
    if (report["cp0_status"] & 0x1f or before["status"] & ACTIVE
            or before["mi"] & MI_SP_DP or (before["sp_status"] & 0xd) != 1):
        raise ValueError("Unsafe entry state for a START-only offer")
    if elapsed(settled["count_lo"], at_break["count_hi"]) < 4096:
        raise ValueError("Settled sample did not follow the 4,096-Count wait")
    start_only = report["mode"] != "sham"
    wanted = START_VALID if start_only else 0
    for name, sample in (("at BREAK", at_break), ("settled", settled)):
        if (sample["start"] != (OFFER if start_only else before["start"])
                or sample["status"] & ACTIVE != wanted):
            raise ValueError(f"{name}: unexpected START or pending-range status")
        if (sample["end"], sample["current"]) != (before["end"], before["current"]):
            raise ValueError(f"{name}: END or CURRENT changed without an END write")
        if sample["mi_xor"] & MI_SP_DP:
            raise ValueError(f"{name}: unexpected raw MI.DP or MI.SP change")
        if (sample["sp_status"] & 0x6f) != 3 or sample["sp_pc"] != 0xc:
            raise ValueError(f"{name}: missing isolated RSP BREAK")


def check_sc64_direct(report):
    check(report)
    if (report["tv_type"], report["reset_type"], report["vi_control"]) != (1, 0, 0):
        raise ValueError("Expected a cold NTSC ELF-entry profile")
    wanted = 0x0a8 if report["mode"] == "sham" else 0x4a8
    statuses = [sample["status"] for sample in report["snapshots"].values()]
    if statuses != [0x0a8, wanted, wanted]:
        raise ValueError(f"Direct SummerCart64 status profile differs: {[f'{s:03x}' for s in statuses]}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="check START_VALID, unchanged cursor/IRQs and BREAK")
    parser.add_argument("--check-sc64-direct", action="store_true",
                        help="also check the measured status profile from a cold NTSC direct SummerCart64 boot")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check_sc64_direct:
            check_sc64_direct(report)
        elif args.check:
            check(report)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
