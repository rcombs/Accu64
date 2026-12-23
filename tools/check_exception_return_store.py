#!/usr/bin/env python3
"""Decode the #2437 CRS1 exception-return store and EPC contrasts."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">26I")
ROW = Struct(">24I16Q")
ARM_COUNT = 62
PHASES = 6
MASK_EPC_STORE, MASK_RETURN_STORE, MASK_STATUS, MASK_RESTORE = 1, 2, 4, 8
MASK_PRESET, MASK_JR, MASK_REWRITE, MASK_GAP_EPC, MASK_GAP_RETURN = 16, 32, 64, 128, 256
MASK_INDEPENDENT = 512
TIMING_MISMATCH = 32
KEYS = ("magic version profile count flags origin arms status "
        "runner handler trap resume frame live store_epc epc_write store_return return_op "
        "vector0 vector1 restored_vector0 restored_vector1 epc_before epc_after status_after reserved").split()


def mode_for(arm):
    if arm < 32:
        return arm
    if arm < 40:
        index = arm - 32
        second = index & 2
        store = MASK_RETURN_STORE if second else MASK_EPC_STORE
        return (index & MASK_STATUS) | (MASK_GAP_RETURN if second else MASK_GAP_EPC) | (store if index & 1 else 0)
    if arm < 48:
        return arm - 40 | MASK_PRESET | MASK_JR
    if arm < 50:
        return MASK_PRESET | MASK_REWRITE | (MASK_STATUS if arm == 49 else 0)
    context, stores = divmod(arm - 50, 3)
    return (MASK_INDEPENDENT | (stores + 1) | (MASK_STATUS if context & 1 else 0) |
            (MASK_PRESET if context & 2 else 0))


def delta(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated CRS1 header")
    p = dict(zip(KEYS, HEADER.unpack_from(raw), strict=True))
    if ((p["magic"], p["version"], p["arms"]) != (0x43525331, 1, ARM_COUNT) or p["profile"] not in (1, 2) or
            p["count"] > ARM_COUNT * PHASES or len(raw) != HEADER.size + p["count"] * ROW.size):
        raise ValueError("Invalid CRS1 packet")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2437, p["profile"], 0):
        raise ValueError("CRS1 mailbox selection differs from the packet")
    p.update(mailbox=mailbox, rows=[])
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        arm, phase, mode, flags, cycles, departure, ready_sr, _ = words[:8]
        cell = index if p["profile"] == 1 else ARM_COUNT * PHASES - 1 - index
        if (arm, phase) != divmod(cell, PHASES) or mode != mode_for(arm):
            raise ValueError(f"Invalid CRS1 visit order at {index}")
        stamp = words[8:14]
        opening = (stamp[0] + 4) & 0xffffffff
        entry, saved, tail_store, return_store, resume, cause, epc, entry_sr, exit_sr, target = words[14:24]
        aperture = 2 * delta(departure, opening) - (phase & 1)
        forwarded = 2 * delta(return_store, opening) - (phase & 1) if mode & MASK_RETURN_STORE and not mode & MASK_INDEPENDENT else None
        p["rows"].append(dict(index=index, arm=arm, phase=phase, mode=mode, flags=flags, cycles=cycles,
                              stamps=stamp, opening=opening, intermediate=departure, entry=entry, saved=saved, resume=resume,
                              opening_to_intermediate=delta(departure, opening),
                              intermediate_to_resume=delta(stamp[3], departure),
                              intermediate_cycle_bracket=[aperture, aperture + 1],
                              forwarded_cycle_bracket=None if forwarded is None else [forwarded, forwarded + 1],
                              tail_store=tail_store, return_store=return_store,
                              cause=cause, epc=epc, entry_sr=entry_sr, exit_sr=exit_sr,
                              ready_sr=ready_sr, target=target, regs=words[24:]))
    return p


def compare(packet):
    rows = {(r["mode"], r["phase"]): r for r in packet["rows"] if not r["flags"] & ~TIMING_MISMATCH}
    pairs = defaultdict(list)
    for (mode, phase), row in rows.items():
        options = {}
        independent = mode & MASK_INDEPENDENT
        if mode & MASK_EPC_STORE:
            base = mode ^ MASK_EPC_STORE
            options["independent_store_before_epc" if independent else "dependent_store_before_epc"] = (
                base if base & MASK_RETURN_STORE else base & ~MASK_INDEPENDENT)
        if mode & MASK_RETURN_STORE:
            base = mode ^ MASK_RETURN_STORE
            options["independent_store_before_return" if independent else "dependent_store_before_return"] = (
                base if base & MASK_EPC_STORE else base & ~MASK_INDEPENDENT)
        if not mode & (MASK_PRESET | MASK_JR | MASK_GAP_EPC | MASK_GAP_RETURN):
            options["measured_epc_write"] = mode | MASK_PRESET
        if mode & MASK_REWRITE:
            options["preset_epc_rewrite"] = mode ^ MASK_REWRITE
        if mode & MASK_STATUS:
            options["status_write"] = mode ^ MASK_STATUS
        if mode & MASK_JR:
            options["jr_minus_eret"] = mode ^ MASK_JR
        if mode & MASK_INDEPENDENT:
            options["independent_minus_dependent"] = mode ^ MASK_INDEPENDENT
            options["independent_stores_minus_nops"] = mode & ~(MASK_INDEPENDENT | MASK_EPC_STORE | MASK_RETURN_STORE)
        for name, base_mode in options.items():
            base = rows.get((base_mode, phase))
            if base:
                contrast = dict(row=row["index"], control=base["index"], mode=mode, phase=phase,
                                cycles=row["cycles"], base_cycles=base["cycles"],
                                delta_cycles=row["cycles"] - base["cycles"])
                if name == "jr_minus_eret":
                    contrast["eret_minus_jr_excluding_delay_slot"] = 1 - contrast["delta_cycles"]
                pairs[name].append(contrast)
    return dict(pairs)


def passing(packet):
    if packet["flags"] or packet["count"] != ARM_COUNT * PHASES or any(r["flags"] for r in packet["rows"]):
        return False
    if packet["mailbox"]:
        kind, measured, low, high = packet["mailbox"]["result"]
        return (kind in (1, 9) and measured == low == high) or (kind in (8, 10) and low <= measured <= high)
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except (ValueError, OSError) as error:
        parser.error(str(error))
    pairs = compare(packet)
    print(f"CRS1 {packet['count']}/{ARM_COUNT * PHASES} visits, flags {packet['flags']:#x}")
    for name, group in pairs.items():
        values = sorted({p["delta_cycles"] for p in group})
        print(name, len(group), "phase-matched pairs with cycle deltas", values)
    if args.json:
        args.json.write_text(json.dumps(dict(packet=packet, comparisons=pairs), separators=(",", ":")) + "\n")
    return int(args.check and not passing(packet))


if __name__ == "__main__":
    raise SystemExit(main())
