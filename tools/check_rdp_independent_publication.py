#!/usr/bin/env python3
"""Decode DRO2 independent CURRENT observations and CPU posting contrasts."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .check_rdp_ordered_read_drain import EMPTY, ID, PREFIX, RFC_ROW, cpu_row, delta
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_rdp_ordered_read_drain import EMPTY, ID, PREFIX, RFC_ROW, cpu_row, delta
    from scope_mailbox import decode as decode_mailbox

HEADERS = {1: Struct(">4s15I"), 2: Struct(">4s16I")}
WITNESSES = {1: Struct(">13I"), 2: Struct(">16I")}
SLOTS = {1: (196, 224, 248, 276, 308), 2: (248, 256, 264, 272, 284)}
CACHE, INDEPENDENT = 16, 32
IP2 = 0x400
PARK, SHAM, CURRENT = range(3)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] != ID or mailbox["status"] or mailbox["raw_magic"] != "DRO2":
            raise ValueError("Expected a published DRO2 mailbox")
    magic, version = Struct(">4sI").unpack_from(raw)
    if magic != b"DRO2" or version not in HEADERS:
        raise ValueError("Invalid DRO2 header")
    header, witness, slots = HEADERS[version], WITNESSES[version], SLOTS[version]
    taps = 1 + 2 * len(slots)
    per_pass = 2 * 2 * 8 * taps
    (_, _, parameter, count, expected, stride, flags, command, code,
     start_pc, edit_pc, freeze_pc, read_pc, scratch, rsp_pc, cause_age, *fast_age) = header.unpack_from(raw)
    if (expected, stride) != (2 * per_pass, PREFIX.size + RFC_ROW.size + witness.size):
        raise ValueError("Invalid DRO2 layout")
    if (parameter not in (2, 3) or count > expected or len(raw) != header.size + count * stride or
            (mailbox and mailbox["parameter"] != parameter)):
        raise ValueError("Invalid DRO2 progress or selection")
    if (edit_pc - start_pc, freeze_pc - start_pc, read_pc - start_pc, scratch - command) != (8, 12, 20, 64):
        raise ValueError("The CPU offer layout moved")
    deferred = parameter == 3
    rows = []
    for i in range(count):
        offset = header.size + i * stride
        gap, *guards = PREFIX.unpack_from(raw, offset)
        w = RFC_ROW.unpack_from(raw, offset + PREFIX.size)
        timing = witness.unpack_from(raw, offset + PREFIX.size + RFC_ROW.size)
        release, release_status, release_close, cause_open, cause, cause_close, *fast = timing[:-7]
        mode, slot, value, pc, status, mi, ack = timing[-7:]
        order = i // per_pass
        arm, tap = divmod(expected - 1 - i if order else i, taps)
        bank, route = arm // 16, arm % 8
        spec = (order, 0, bank, route | INDEPENDENT | (CACHE if deferred else 0), 32 if arm & 8 else 0,
                SHAM + ((tap - 1) & 1) if tap else PARK, slots[(tap - 1) // 2] if tap else 0)
        if (*w[:4], gap, mode, slot) != spec:
            raise ValueError(f"Unexpected DRO2 visit {i}")
        cpu = cpu_row(w, gap, guards)
        origin = cpu["stamps"][3]
        release_age = [delta(t, origin) for t in (release, release_close)]
        valid = bool(w[53]) and not w[4]
        rows.append(dict(cpu, route=route, cpu_cut="cached-tail" if deferred else "ordered-read",
                         mode=mode, slot=slot, rsp_value=value, rsp_stop_pc=pc, rsp_status=status,
                         rsp_mi=mi, rsp_ack=ack, release=[release, release_close],
                         release_status=release_status, release_age=release_age,
                         ideal_sample_quarter_count=[4 * t + 3 * slot for t in release_age] if mode and valid else None,
                         cause=[cause_open, cause, cause_close] if deferred else None,
                         cause_age=[delta(t, origin) for t in (cause_open, cause_close)] if deferred and valid else None,
                         fast_cause=fast if deferred and fast else None,
                         fast_age=[delta(t, origin) for t in (fast[0], fast[2])] if deferred and valid and fast else None,
                         completed_before_cpu_mmio=bool(cause & IP2) if deferred and valid and mode else None))
    return dict(mailbox=mailbox, version=version, parameter=parameter, count=count, expected=expected, flags=flags,
                command=command, code=code, start_pc=start_pc, edit_pc=edit_pc,
                freeze_pc=freeze_pc, read_pc=read_pc, scratch=scratch, rsp_pc=rsp_pc,
                cause_programmed_age=cause_age, fast_programmed_age=fast_age[0] if fast_age else None, rows=rows)


def pairs(packet):
    cells = {(r["visit"], r["phase"], r["bank"], r["gap"], r["route"], r["mode"], r["slot"]): r
             for r in packet["rows"] if not r["flags"]}
    for key, row in cells.items():
        order, phase, bank, gap, route, mode, slot = key
        cases = {}
        if not route & EMPTY:
            cases["real_minus_empty"] = (route | EMPTY, mode, slot)
        if mode == SHAM:
            cases["running_sham_minus_halted"] = (route, PARK, 0)
        if mode == CURRENT:
            cases["probe_minus_running_sham"] = (route, SHAM, slot)
        for kind, control in cases.items():
            other = cells.get((order, phase, bank, gap, *control))
            if other is not None:
                yield dict(kind=kind, order=order, phase=phase, bank=bank, gap=gap, route=route, mode=mode, slot=slot,
                           through_cut=row["through_read"] - other["through_read"],
                           from_open=row["duration"] - other["duration"])


def cross(first, second):
    if (first["parameter"], second["parameter"]) != (2, 3) or first["version"] != second["version"]:
        raise ValueError("Expected ordered then deferred packets")
    def key(r):
        return tuple(r[name] for name in ("visit", "phase", "bank", "gap", "route", "mode", "slot"))
    other = {key(r): r for r in second["rows"] if not r["flags"]}
    result = []
    for row in first["rows"]:
        k = key(row)
        tail = other.get(k)
        if row["flags"] or tail is None:
            continue
        upper = tail["fast_age"][1] if tail["fast_cause"] and tail["fast_cause"][1] & IP2 else None
        result.append(dict(order=k[0], phase=k[1], bank=k[2], gap=k[3], route=k[4], mode=k[5], slot=k[6],
                           through_cut=row["through_read"] - tail["through_read"],
                           opening_displacement=row["issued"] - tail["issued"],
                           from_open=row["duration"] - tail["duration"],
                           deferred_completion_upper=upper, ordered_cpu_return=row["through_read"],
                           completion_bound_before_paired_return=upper is not None and upper < row["through_read"]))
    return result


def grade(packet):
    """Apply the scoped ROM value and timing rules to retained version-2 packets."""
    if packet["version"] != 2 or packet["flags"] or packet["count"] != packet["expected"]:
        raise ValueError("The scoped grade needs a complete, valid version-2 packet")
    deferred = packet["parameter"] == 3
    start = packet["command"]
    result = dict(aperture=[], cpu_value=[], rsp_value=[], cpu_timing=[], paired_timing=[],
                  shifted_slot_256=[])
    for i, row in enumerate(packet["rows"]):
        empty = row["route"] & EMPTY
        end = start if empty else start + 8
        if row["issued"] != 2 + row["gap"] // 2:
            result["aperture"].append(i)
        if not deferred and row["observer"] == "CURRENT" and row["first"]["value"] != end:
            result["cpu_value"].append(i)
        if row["mode"] == CURRENT:
            release, close = row["release_age"]
            slot = row["slot"]
            if not (-188 <= release <= -184 and -173 <= close <= -169):
                result["shifted_slot_256" if slot == 256 else "aperture"].append(i)
            else:
                allowed = {start + 40} if slot == 248 else {end} if slot == 284 else {start}
                if slot == 272:
                    allowed.add(end)
                if row["rsp_value"] not in allowed:
                    result["rsp_value"].append(i)
        desired = 3 + row["gap"] // 2 if deferred else 37 if empty else 46
        if row["through_read"] != desired:
            result["cpu_timing"].append(i)
    for pair in pairs(packet):
        if pair["kind"] == "real_minus_empty" and pair["through_cut"] != (0 if deferred else 9):
            result["paired_timing"].append(pair)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--deferred", type=Path)
    parser.add_argument("--grade", action="store_true", help="apply the qualified DRO2 checks to retained data")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    result = packet | {"pairs": list(pairs(packet))}
    bad = packet["flags"] or packet["count"] != packet["expected"]
    if args.grade and not bad:
        result["grade"] = grade(packet)
        bad = any(value for key, value in result["grade"].items() if key != "shifted_slot_256")
    if args.deferred:
        deferred = decode(args.deferred.read_bytes())
        bad |= deferred["flags"] or deferred["count"] != deferred["expected"]
        result["ordered_minus_deferred"] = cross(packet, deferred)
    print(json.dumps(result, indent=2))
    return bool(bad)


if __name__ == "__main__":
    raise SystemExit(main())
