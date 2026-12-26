#!/usr/bin/env python3
"""Decode the retained Count epoch and SP/SI return cuts from SRT1."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER = Struct(">32I")
ROW = Struct(">43I")
PHASES = 6
MODES = ("alu", "likely", "status")
LOADS = ("sham", "andi", "or")
BANKS = ("imem", "dmem")
VISITS = PHASES * len(BANKS) * len(MODES) * (len(LOADS) + 1)
COUNT_PROFILE = 0x174
COUNT_CELLS = PHASES * len(BANKS) * 2 * 2
PERIOD = 96


def delta(after, before):
    return (after - before) & 0xffffffff


def half(stamps):
    first = delta(stamps[1], stamps[0])
    return first - 1 if first in (1, 2) and delta(stamps[2], stamps[0]) == 3 else None


def elapsed(first, last):
    return 2 * delta(last[0], first[0]) + half(last) - half(first)


def phase(stamps, origin):
    return (2 * delta(stamps[0], origin) + half(stamps)) % PHASES


def decode(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (559, 0, "SRT1"):
            raise ValueError("Expected a successful #559 SRT1 capture")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SRT1 header")
    header = HEADER.unpack_from(raw)
    magic, version, profile, expected, complete, flags, stride, origin = header[:8]
    count_bridge = profile == COUNT_PROFILE
    visits = 2 * COUNT_CELLS if count_bridge else VISITS
    if (magic != 0x53525431 or version != 1 or profile not in (0x16c, 0x170, COUNT_PROFILE) or
            (expected, stride) != (visits, ROW.size) or complete > expected or
            len(raw) != HEADER.size + complete * stride):
        raise ValueError("Invalid SRT1 packet")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("SRT1 profile differs from its mailbox")
    caller, load_pc, return_pc, worker, imem, dmem, original, ticks = header[8:16]
    rows = []
    for i, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if count_bridge:
            visit, cell = divmod(i, COUNT_CELLS)
            if visit:
                cell = COUNT_CELLS - 1 - cell
            group, control = divmod(cell, 2)
            placement, requested = divmod(group, PHASES)
            mode, bank = divmod(placement, len(BANKS))
            mode += 1
            kind = 2
        else:
            visit = int(profile == 0x170)
            cell = VISITS - 1 - i if visit else i
            pair = cell // len(BANKS)
            variant, requested = divmod(pair, PHASES)
            control = variant >= len(MODES) * len(LOADS)
            mode, kind = (variant - len(MODES) * len(LOADS), 0) if control else divmod(variant, len(LOADS))
            bank = (cell ^ pair) & 1
        if tuple(r[:5]) != (requested, bank, mode, kind, control):
            raise ValueError(f"Unexpected SRT1 row {i}")
        reference, opened, returned, late_open, late_close = (r[k:k + 3] for k in (6, 9, 12, 15, 18))
        (entry, landing, value, use, direct_status, filtered, marker, first_word,
         late_word, tag0, tag1, edge0, edge1, bank_word, row_origin, status, worker_pc) = r[21:38]
        reset = bool(count_bridge and control)
        item = dict(visit=visit, requested=requested, bank=BANKS[bank], mode=MODES[mode], load=LOADS[kind],
                    extra_fetch=bool(control and not count_bridge), count_reset=reset,
                    flags=r[5], reference=reference, opening=opened, returned=returned,
                    late_open=late_open, late_close=late_close, entry=entry, landing=landing,
                    value=value, used=use, direct_status=direct_status, filtered=filtered, marker=marker,
                    words=(first_word, late_word), tags=(tag0, tag1), origin=row_origin, edge=(edge0, edge1),
                    bank_word=bank_word, worker_pc=worker_pc, status=(status, r[38]), mi=r[39:41], ri=r[41:43])
        if not item["flags"]:
            if any(half(t) is None for t in (reference, opened, returned, late_open, late_close)):
                raise ValueError(f"Invalid Count triplets in SRT1 row {i}")
            item.update(phase=phase(opened, row_origin), reference_phase=phase(reference, row_origin),
                        age=elapsed(reference, opened),
                        entry_count=delta(entry, opened[0]), landing_count=delta(landing, opened[0]),
                        late_span=elapsed(late_open, late_close))
            if reset:
                item.update(return_from_seed=2 * returned[0] + half(returned),
                            late_from_return=elapsed(returned, late_close))
            else:
                item.update(span=elapsed(opened, returned),
                            return_from_landing=(2 * delta(returned[0], landing) + half(returned) - 1,
                                                 2 * delta(returned[0], landing) + half(returned)),
                            return_residue=elapsed(reference, returned) % PERIOD,
                            late_residue=elapsed(reference, late_close) % PERIOD)
        rows.append(item)
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                origin=origin, pcs=dict(caller=caller, cached_pif=load_pc, returned=return_pc, body=worker,
                                        imem=imem, dmem=dmem),
                original=original, ticks=ticks, sp=(header[16:22], header[22:28]),
                refresh=header[28:30], video=header[30:32], mailbox=mailbox, rows=rows)


def bank_contrasts(packet):
    groups = defaultdict(dict)
    for r in packet["rows"]:
        if not r["flags"] and not r["count_reset"]:
            key = tuple(r[k] for k in ("phase", "mode", "load", "extra_fetch"))
            groups[key][r["bank"]] = r
    for (phase, mode, load, extra), banks in sorted(groups.items()):
        if len(banks) == len(BANKS):
            same, cross = (banks[b] for b in BANKS)
            diff = cross["span"] - same["span"]
            yield dict(phase=phase, mode=mode, load=load, extra_fetch=extra,
                       matched_reference=same["age"] == cross["age"],
                       entry_count=(same["entry_count"], cross["entry_count"]),
                       landing_count=(same["landing_count"], cross["landing_count"]),
                       dmem_minus_imem=diff, signed_residue=(diff + PERIOD // 2) % PERIOD - PERIOD // 2)


def count_contrasts(packet):
    pairs = defaultdict(dict)
    for r in packet["rows"]:
        if not r["flags"]:
            key = tuple(r[k] for k in ("visit", "bank", "mode", "requested"))
            pairs[key][r["count_reset"]] = r
    for (visit, bank, mode, requested), pair in sorted(pairs.items()):
        if len(pair) == 2:
            retain, write = pair[False], pair[True]
            projected = elapsed(retain["reference"], retain["returned"]) + write["late_from_return"]
            old_landing = [2 * delta(r["landing"], r["reference"][0]) - half(r["reference"])
                           for r in (retain, write)]
            yield dict(visit=visit, bank=bank, mode=mode, requested=requested,
                       reference_phase=(retain["reference_phase"], write["reference_phase"]),
                       reference_age=(retain["age"], write["age"]),
                       old_landing_ranges=[(age, age + 1) for age in old_landing],
                       return_from_seed=write["return_from_seed"],
                       projected_late_residue=projected % PERIOD)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.check:
            if packet["complete"] != packet["expected"] or packet["flags"] or any(r["flags"] for r in packet["rows"]):
                raise ValueError("Incomplete or failing SRT1 fixture")
            if packet["mailbox"] and not timing_pass(packet["mailbox"]["result"]):
                raise ValueError("SRT1 guest timing verdict failed")
        if packet["profile"] == COUNT_PROFILE:
            packet["count_contrasts"] = list(count_contrasts(packet))
        else:
            packet["bank_contrasts"] = list(bank_contrasts(packet))
        print(json.dumps(packet, indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))


def timing_pass(result):
    kind, value, lo, hi = result
    return kind == 8 and lo <= value <= hi


if __name__ == "__main__":
    main()
