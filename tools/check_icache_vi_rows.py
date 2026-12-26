#!/usr/bin/env python3
"""Decode the closed-H VI row and service probes in #2414."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_icache_demand_locality import DEVICES, elapsed
from raw_text import unwrap
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">8I")
DEVICE = Struct(">20I")
ROW = Struct(">10I")
PHASE_ROW = Struct(">16I")
INTERVAL_ROW = Struct(">28I")
LAYOUTS = ((320, 0), (320, 128), (320, 2048), (320, 96), (320, 104), (320, 120),
           (316, 336), (308, 1008), (256, 1280))
LINES = (*range(4, 50, 3), 85, 97, 106, 112)
TRAIN_LINES = (4, 10, 14, 18, 23, 35, 39, 43, 48, 60, 64, 68, 73, 85, 89, 93,
               98, 110, 114, 118, 123, 135, 139, 143, 148, 160, 164, 168, 173, 186)
INTERVAL_STARTS = (4, 13, 19)
INTERVAL_OFFSETS = (0, 3, 7, 81, 84, 88, 162, 165, 169)
FOUR_LINE_OFFSETS = tuple(range(0, 169, 4))
INTERVAL_PATHS = ("early", "register", "late", "late", "register", "early")
GROUPS = 4 * len(LAYOUTS)
TOTAL = GROUPS * 8 * len(LINES)
OFFSET = HEADER.size + GROUPS * 2 * DEVICE.size


def deadlines(y, stride, passing, hit, late, phase):
    """CPU clocks from LW issue (late) or first high IP2 (early) to Count."""
    if late:
        return [(35, 35, 34)[phase] if hit else (42, 43, 42)[phase]]
    slots = 80
    if passing:
        first = y // 2048
        slots = 99 + 5 * ((y - stride + 24) // 2048 != first)
        slots += 10 * ((y + 2 * stride + 24) // 2048 != first)
        for address, cost in zip((y, y + stride, y + 2 * stride), (12, 7, 7)):
            if address // 2048 != (address + 24) // 2048:
                slots += cost
    slots -= 5 * hit
    return [(3 * n + phase) // 2 - 1 for n in (slots, slots + 1)]


def decode(data):
    data = unwrap(data, 2414)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"]) != (2414, 0):
            raise ValueError("wrong VRW1 mailbox selection")
    if len(data) < HEADER.size:
        raise ValueError("truncated VRW1 header")
    magic, version, flags, count, origin, scan, prime, code = HEADER.unpack_from(data)
    parameters = {1: 26, 2: 27, 3: 28, 4: 32, 5: 33}
    if magic != 0x56525731 or version not in parameters or (mailbox and mailbox["parameter"] != parameters[version]):
        raise ValueError("invalid VRW1 header")
    if version in (4, 5):
        return decode_intervals(data, mailbox, version, flags, count, origin, scan, prime, code)
    phase_sweep = version == 2
    train = version == 3
    lines = {1: LINES, 2: (4, 5, 6), 3: TRAIN_LINES}[version]
    layouts = LAYOUTS if version == 1 else LAYOUTS[:1]
    arms = 24 if train else 8
    row_format = PHASE_ROW if phase_sweep else ROW
    data_offset = HEADER.size + len(layouts) * 8 * DEVICE.size
    total = len(layouts) * 4 * arms * len(lines)
    if count > total or len(data) != data_offset + count * row_format.size:
        raise ValueError("invalid VRW1 packet")
    states = [dict(zip(DEVICES, s, strict=True)) for s in DEVICE.iter_unpack(data[HEADER.size:data_offset])]
    if not flags:
        if (scan, prime, code) != (0x1ced80, 0x1a0400, 0x801a8800):
            raise ValueError("unexpected VRW1 placement")
        for index, state in enumerate(states):
            layout, order = divmod(index // 2, 4)
            width, offset = layouts[layout]
            vertical = 0x002501ff if order in (1, 2) else 0x03ff0000
            if (state["origin"] != scan + offset or state["width"] != width or state["h_start"]
                    or state["v_start"] != vertical or state["h_sync"] != 3093
                    or not state["ri_refresh"] & 0x20000):
                raise ValueError(f"invalid VRW1 device snapshot at {index}")
    rows = []
    for index, raw in enumerate(row_format.iter_unpack(data[data_offset:])):
        n, plan, address, t0, t1, t2, t3, word, mask, after = raw[:10]
        block, step = divmod(index, len(lines))
        group, arm = divmod(block, arms)
        layout, order = divmod(group, 4)
        visit, passing = order // 2, order in (1, 2)
        width, offset = layouts[layout]
        y = scan + offset + (42 + n) * 2 * width
        if train:
            expected_plan = 6 + ((arm + (not visit)) % 4 == 0)
        else:
            expected_plan = 7 - arm if visit else arm
        a_probe = bool(expected_plan & 2) if phase_sweep else expected_plan >= 6
        if phase_sweep:
            target = prime if a_probe else scan + (42 + lines[0]) * 2 * width
        else:
            target = (y - 2048, y, y + 2048, prime)[expected_plan // 2]
        expected_n = lines[-1 - step] if phase_sweep and visit else lines[step]
        half = elapsed(t0, t1) - 1
        last = elapsed(t2, t3)
        irq = (mask & -mask).bit_length() - 1
        row = dict(index=index, group=group, visit=visit, passing=passing, n=n, plan=plan,
                   address=address, y=y, stamp=[t0, t1, t2, t3], word=word, ip2=mask, after=after)
        rows.append(row)
        if ((n, plan, address) != (expected_n, expected_plan, target)
                or after != 124 + 2 * n or half not in (0, 1) or last not in (0, 1)
                or not 0 < irq < 21 or mask != (1 << 21) - (1 << irq)):
            if flags:
                continue
            raise ValueError(f"invalid VRW1 schedule or stamps at {index}")
        late = bool(plan & 1)
        shift = 4 * (plan >> 2) if phase_sweep else 0
        start = 221 - shift if late else irq
        cursor = 2 * elapsed(origin, t0) + half + 4
        irq_phase = (cursor + irq) % 3
        phase = (cursor + start) % 3
        hit = address // 2048 == (y + 24 if passing else prime) // 2048
        expected = deadlines(y, 2 * width, passing, hit, late, phase)
        clocks = 2 * elapsed(t0, t2) + last - half - 4 - start
        row.update(irq=irq, irq_phase=irq_phase, late=late, hit=hit, phase=phase, clocks=clocks, expected=expected,
                   match=irq_phase != 2 and clocks in expected and word == (0x2d96b853 if a_probe else 0x39cf39cf))
        if train and step:
            previous = rows[index - 1]
            row["match"] &= 0 < elapsed(previous["stamp"][0], t0) < 4096 * (n - previous["n"])
        if phase_sweep:
            p0, p1, f0, f1, following_mask, following_line = raw[10:]
            previous_half = elapsed(p0, p1) - 1
            following_half = elapsed(f0, f1) - 1
            following_irq = (following_mask & -following_mask).bit_length() - 1
            before = 2 * elapsed(p0, t0) + half - previous_half + irq + 7
            period = 2 * elapsed(t0, f0) + following_half - half + following_irq - irq
            valid = (previous_half in (0, 1) and following_half in (0, 1) and 0 < following_irq < 21
                     and following_mask == (1 << 21) - (1 << following_irq) and following_line == after + 2)
            row.update(shift=shift, normalized_irq=irq + shift, previous_stamp=[p0, p1],
                       following_stamp=[f0, f1], following_ip2=following_mask, following_line=following_line,
                       previous_period=[before, before + 5], following_period=period)
            row["match"] &= valid and before <= 5966 and before + 5 >= 5950 and 5950 <= period <= 5966
    mismatches = [r["index"] for r in rows if not r.get("match")]
    return dict(mailbox=mailbox, version=version, flags=flags, count=count, total=total, origin=origin, scan=scan, prime=prime,
                code=code, states=states, rows=rows, mismatches=mismatches,
                ok=not flags and count == total and not mismatches)


def decode_intervals(data, mailbox, version, flags, count, origin, scan, prime, code):
    offsets = FOUR_LINE_OFFSETS if version == 5 else INTERVAL_OFFSETS
    arms = (2 if version == 5 else 12) * len(INTERVAL_STARTS)
    offset = HEADER.size + len(INTERVAL_PATHS) * 2 * DEVICE.size
    total = len(INTERVAL_PATHS) * arms * len(offsets)
    if count > total or len(data) != offset + count * INTERVAL_ROW.size:
        raise ValueError("invalid VI interval packet size")
    states = [dict(zip(DEVICES, state, strict=True)) for state in DEVICE.iter_unpack(data[HEADER.size:offset])]
    if not flags:
        if (scan, prime, code) != (0x1ced80, 0x1a0400, 0x801a8800):
            raise ValueError("unexpected VI interval placement")
        for index, state in enumerate(states):
            if ((state["origin"], state["width"], state["h_start"], state["v_start"], state["h_sync"])
                    != (scan, 320, 0, 0x03ff0000, 3093) or not state["ri_refresh"] & 0x20000):
                raise ValueError(f"invalid VI interval snapshot at {index}")
            if index % 2 and (state["ri_refresh"] ^ states[index - 1]["ri_refresh"]) & ~0x10000:
                raise ValueError(f"refresh changed in VI interval visit {index // 2}")
    rows = []
    for index, raw in enumerate(INTERVAL_ROW.iter_unpack(data[offset:])):
        n, after, t0, t1, t2, t3, word, *cause = raw
        block, step = divmod(index, len(offsets))
        group, arm = divmod(block, arms)
        path = INTERVAL_PATHS[group]
        ip2 = sum(((value >> 10) & 1) << i for i, value in enumerate(cause))
        irq = (ip2 & -ip2).bit_length() - 1
        row = dict(index=index, group=group, arm=arm, path=path, n=n, after=after,
                   stamp=[t0, t1, t2, t3], word=word, cause=cause, ip2=ip2, irq=irq)
        rows.append(row)
        half, last = elapsed(t0, t1) - 1, elapsed(t2, t3)
        start = INTERVAL_STARTS[arm % len(INTERVAL_STARTS)]
        valid = (n == start + offsets[step] and after == 124 + 2 * n
                 and half in (0, 1) and last in (0, 1) and 0 < irq < len(cause)
                 and ip2 == (1 << len(cause)) - (1 << irq))
        if not valid:
            row["match"] = False
            continue
        phase = (2 * elapsed(origin, t0) + half + 4) % 3
        irq_phase = (phase + irq) % 3
        close = 2 * elapsed(t0, t2) + last - half - 4
        if path == "register":
            clocks, expected = close, [31]
        elif path == "late":
            clocks = close - 221
            expected = deadlines(0, 0, False, True, True, (phase + 221) % 3)
        else:
            clocks = close - irq
            expected = deadlines(0, 0, False, True, False, irq_phase)
            row["release_slots"] = (2 * (clocks + 1) + 1 - irq_phase) // 3
        row.update(irq_phase=irq_phase, clocks=clocks, expected=expected,
                   match=irq_phase != 2 and clocks in expected and word == 0x2d96b853)
        if step:
            previous = rows[index - 1]
            row["match"] &= 0 < elapsed(previous["stamp"][0], t0) < 4096 * (n - previous["n"])
    mismatches = [row["index"] for row in rows if not row["match"]]
    return dict(mailbox=mailbox, version=version, flags=flags, count=count, total=total, origin=origin,
                scan=scan, prime=prime, code=code, states=states, rows=rows, mismatches=mismatches,
                ok=not flags and count == total and not mismatches)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.capture.read_bytes())
    if args.json:
        print(json.dumps(packet))
    else:
        print(f"VRW1 v{packet['version']} {packet['count']}/{packet['total']} "
              f"flags={packet['flags']:#x} mismatches={len(packet['mismatches'])}")
        for index in packet["mismatches"][:5]:
            print(packet["rows"][index])
    if args.check and not packet["ok"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
