#!/usr/bin/env python3
"""Decode RSP visibility and CPU issue timing for indexed D-cache writeback."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_dcache_index_pair import DEVICE_FIELDS, delta, quiet
from check_rdp_vi_fetch import VI_NAMES

SELECTIONS = (
    ("leading", 1, 0), ("leading", 2, 0), ("leading", 2, 1),
    ("leading", 16, 0), ("leading", 16, 15), ("spaced", 16, 0), ("spaced", 16, 480),
)
DELAYS = (
    (0, 64, 72, 80, 84, 88, 92, 96, 112, 1400),
    (0, 88, 104, 116, 128, 140, 152, 164, 184, 1400),
    (0, 808, 848, 864, 880, 896, 912, 928, 960, 1400),
)
MODES = ("sham", "dma", "clock")
CASES = tuple(product(range(2), SELECTIONS, range(10), MODES))
HEADER = struct.Struct(">23I")
TRIAL = struct.Struct(">69I")
OLD, NEW, GUARD = 0x3268c000, 0x79b24000, 0xd4315ec2
RSP_FIELDS = "busy donor_at_offer len_at_offer busy_reads terminal_mem terminal_dram terminal_len".split()


def relative(a, b):
    return [delta(a[0], b[1]), delta(a[1], b[0])]


def decode(raw):
    if len(raw) != HEADER.size + len(CASES) * TRIAL.size or raw[:4] != b"DIR1":
        raise ValueError(f"Invalid indexed RSP packet size or magic ({len(raw)} bytes)")
    _, version, ready, failed, tv, count, base, screen, local, *reg = HEADER.unpack_from(raw)
    vi = dict(zip(VI_NAMES, reg, strict=True))
    if (version, ready, tv, base, local, vi["origin"], vi["h_start"], vi["control"], vi["width"],
            vi["v_start"], vi["v_sync"]) != (1, 1, 1, 0x1e0000, 0x380, screen, 0, 0x13016, 320,
                                            0x002501ff, 525):
        raise ValueError("Indexed RSP packet setup")
    errors = [f"Guest result {failed:#x}, {count}/{len(CASES)} arms"] if failed or count != len(CASES) else []
    rows = {}
    for position, (key, w) in enumerate(zip(CASES, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True)):
        visit, (layout, dirty, index), slot, mode = key
        sequence, error, dirty_seen, layout_seen, index_seen, delay, mode_seen, source = w[:8]
        if not sequence:
            continue
        elo, ehi, previous, current, start, end, read_start, read_end, final_sync, value = w[8:18]
        release = list(w[22:24])
        synced, post_lo, status, post_hi, halt = w[24:29]
        offer, drain, irq, ack = [list(w[i:i + 2]) for i in (29, 31, 33, 35)]
        before, after = [dict(zip(DEVICE_FIELDS, w[i:i + 8], strict=True)) for i in (37, 45)]
        mem, dram, length, mi_before, mi_raw, mi_acked = w[53:59]
        rsp = dict(zip(RSP_FIELDS, w[59:66], strict=True))
        copied = list(w[66:68])
        guard_errors = w[68]
        expected_sequence = position + 1 if not visit else len(CASES) * 3 // 2 - position
        want_delay = DELAYS[2 if index == 480 else int(index == 15)][slot]
        age = relative([start, start], [elo, ehi]) if mode != "clock" else None
        issue = delta(end, start) if age else None
        outcome = "sham" if mode == "sham" else "old" if copied[0] == OLD ^ index else "new"
        faults = []
        if (error or guard_errors or (dirty_seen, layout_seen, index_seen, delay, mode_seen, source, sequence) !=
                (dirty, 2 if layout == "spaced" else 0, index, want_delay, MODES.index(mode), base + index * 16,
                 expected_sequence)):
            faults.append(f"plan or guest result {error:#x}")
        if ((previous & 0x3fe, current & 0x3fe) != (190, 192) or not
                0 <= delta(release[0], ehi) < 512 or not 0 <= delta(release[1], release[0]) < 256):
            faults.append("VI edge or release")
        if (not quiet(before) or not quiet(after) or after["sp"] & 0x183 != 0x183
                or mi_before & 1 or not mi_raw & 1 or mi_acked & 1 or rsp["busy"] > 1
                or not 0 <= delta(ack[0], halt) < 100000 or delta(ack[1], ack[0]) < 0):
            faults.append("SP halt/ACK, guards or device state")
        if mode == "sham":
            if copied != [GUARD, GUARD]:
                faults.append("sham changed DMEM")
        else:
            allowed = (OLD ^ index, NEW ^ index) if mode == "dma" else (OLD ^ index,)
            if (copied[0] not in allowed or copied[1] != (0x1c38e502 ^ (index << 5) ^ 1)
                    or (rsp["terminal_mem"], mem, rsp["terminal_dram"], dram) !=
                    (local + 8, local + 8, source + 8, source + 8)):
                faults.append("copied data, neighbor or cursor")
        if mode == "clock":
            for event in (offer, drain, irq):
                if delta(event[0], release[0]) < 0 or delta(event[1], event[0]) < 0 or delta(halt, event[1]) < 0:
                    faults.append("clocked signal brackets")
        elif (not 250 <= age[0] <= age[1] <= 438 or issue <= 0 or
              any(delta(b, a) < 0 for a, b in zip(
                  (end, synced, post_lo, post_hi, halt, read_start, read_end),
                  (synced, post_lo, post_hi, halt, read_start, read_end, final_sync), strict=True)) or
              value != NEW ^ index or any(w[18:22]) or any(offer + drain + irq)):
            faults.append("sweep, SYNC or ordered read")
        if faults:
            errors.append(f"{key}: {', '.join(faults)}")
        rows[key] = dict(visit=visit, layout=layout, dirty=dirty, index=index, slot=slot, mode=mode,
                         sequence=sequence, delay_iterations=delay, source=source, edge=[elo, ehi],
                         beam=[previous, current], release=release, issue_start=start, issue_end=end,
                         opening=age, issue_count=issue, sync_count=delta(synced, end) if age else None,
                         sync_stamp=synced, post_status=status, post=[post_lo, post_hi], halt=halt,
                         ordered_read=[read_start, read_end], ordered_value=value, final_sync=final_sync,
                         copied=copied, outcome=outcome, rsp=rsp, cpu_cursor=[mem, dram, length],
                         offer_signal=offer, drain_signal=drain, raw_sp=irq, ack=ack,
                         mi=[mi_before, mi_raw, mi_acked], devices_before=before, devices_after=after)
    return dict(sha256=sha256(raw).hexdigest(), base=base, vi=vi, count=count, errors=errors, rows=rows)


def contrasts(rows):
    for (visit, selection, slot, mode), active in rows.items():
        if mode != "dma":
            continue
        sham = rows[visit, selection, slot, "sham"]
        clock = rows[visit, selection, slot, "clock"]
        lo = max(active["opening"][0], sham["opening"][0])
        hi = min(active["opening"][1], sham["opening"][1])
        offset = relative(active["release"], [active["issue_start"]] * 2)
        signals = {name: relative(clock[name], clock["release"]) for name in ("offer_signal", "drain_signal")}
        yield dict(visit=visit, layout=active["layout"], dirty=active["dirty"], index=active["index"],
                   delay_iterations=active["delay_iterations"], outcome=active["outcome"],
                   active_sequence=active["sequence"], sham_sequence=sham["sequence"],
                   clock_sequence=clock["sequence"], match=[lo, hi] if lo <= hi else None,
                   issue_signed=active["issue_count"] - sham["issue_count"],
                   sync_signed=active["sync_count"] - sham["sync_count"],
                   calibration_from_cpu_issue={name: [v[0] + offset[0], v[1] + offset[1]]
                                               for name, v in signals.items()},
                   active_post_status=active["post_status"])


def physical_controls(rows):
    return [f"{visit}/{selection}: early and late DMA controls"
            for visit, selection in product(range(2), SELECTIONS)
            if (rows[visit, selection, 0, "dma"]["outcome"],
                rows[visit, selection, len(DELAYS[0]) - 1, "dma"]["outcome"]) != ("old", "new")]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--physical-controls", action="store_true")
    args = p.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        rows = report.pop("rows")
        if report["errors"]:
            raise ValueError("\n".join(report["errors"][:16]))
        controls = physical_controls(rows)
        if controls and args.physical_controls:
            raise ValueError("\n".join(controls))
        report.update(rows=list(rows.values()), contrasts=list(contrasts(rows)), physical_controls=controls)
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        p.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
