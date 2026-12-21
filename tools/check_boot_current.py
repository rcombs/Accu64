#!/usr/bin/env python3
"""Decode the CRT1 cold IPL3 current-calibration report."""

import argparse
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">4sIII")
TRIAL = struct.Struct(">IiII")
COMMANDS = struct.Struct(">4I")
SLOT_COUNT = 4


def unpack_bytes(word):
    return [(word >> shift) & 0xff for shift in (24, 16, 8, 0)]


def sample(value):
    return None if value == 0xff else value


def decode(packet):
    mailbox = None
    if packet.startswith(b"ASMB"):
        mailbox, packet = decode_mailbox(packet)
        if mailbox["status"] or mailbox["raw_magic"] != "CRT1":
            raise ValueError("expected a CRT1 scope mailbox")
    commands_at = HEADER.size + SLOT_COUNT * TRIAL.size
    if len(packet) != commands_at + COMMANDS.size:
        raise ValueError("invalid CRT1 packet size")
    magic, ri_select, size, mask = HEADER.unpack_from(packet)
    if magic != b"CRT1":
        raise ValueError("missing CRT1 header")
    slots = []
    for slot, (record, command) in enumerate(zip(
            TRIAL.iter_unpack(packet[HEADER.size:commands_at]),
            COMMANDS.unpack_from(packet, commands_at), strict=True)):
        manual, target, automatic, result = record
        count, earlier, prior, terminal = unpack_bytes(manual)
        auto_count, auto_prior, auto_terminal, winner = unpack_bytes(automatic)
        passes, _, restored, flags = unpack_bytes(result)
        valid = bool(mask & (1 << slot))
        slots.append(dict(
            slot=slot, device_id=slot * 2, base=slot << 21, valid=valid,
            passes=passes, manual_trials=count, manual_full=bool(flags & 1),
            manual_exhausted=valid and count == 64 and not flags & 1,
            manual_hits=[sample(earlier), sample(prior), terminal] if valid else None,
            weighted_target=target if valid else None, auto_trials=auto_count,
            auto_crossed=bool(flags & 2),
            auto_exhausted=valid and auto_count == 64 and not flags & 2,
            auto_prior=sample(auto_prior) if valid else None,
            auto_terminal=auto_terminal if valid else None,
            winning_seed=winner if valid else None,
            restored_readback=restored if valid else None, restored_command=f"0x{command:08x}",
        ))
    return dict(scope="CRT1", mailbox=mailbox, initial_ri_select=ri_select,
                memory_size=size, installed=mask, slots=slots)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    args = parser.parse_args()
    print(json.dumps({str(path): decode(path.read_bytes()) for path in args.packet}, indent=2))


if __name__ == "__main__":
    main()
