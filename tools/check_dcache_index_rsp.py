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
CUT_HEADER = struct.Struct(">26I")
CUT_ROW = struct.Struct(">78I")
CUTS = ("register", "busy", "dram", "rd_len", "data", "dram@3", "dram@4", "rd_len@4",
        "dram@6", "dram@8", "dram@12", "dram@16", "rd_len@8", "data@12")
CUT_PC_OFFSETS = (0, 0, 4, 8, 4, 8, 12, 12, 20, 28, 44, 60, 28, 44)
CUT_MODES = tuple(product(CUTS[:5], MODES[:2]))
CUT_SWEEP = tuple((dirty, delay, 0, cut, mode)
                  for dirty, delay in product((1, 2), (84, 88, 92))
                  for cut, mode in (*CUT_MODES, ("register", "clock")))
CUT_ISOLATED = tuple((0, 88, shift, cut, mode) for shift, cut, mode in product(range(6), CUTS, MODES[:2]))
CUT_CASES = CUT_SWEEP + CUT_ISOLATED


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


def decode_cuts(raw):
    if len(raw) != CUT_HEADER.size + 2 * len(CUT_CASES) * CUT_ROW.size or raw[:4] != b"DIR2":
        raise ValueError("Invalid indexed RSP cuts packet")
    _, version, ready, failed, tv, count, base, screen, local, *tail = CUT_HEADER.unpack_from(raw)
    vi = dict(zip(VI_NAMES, tail[:14], strict=True))
    offer_pc, first_cut_pc, end_pc = tail[14:]
    if (version, ready, tv, base, local, vi["origin"], vi["h_start"], vi["control"], vi["width"],
            vi["v_start"], vi["v_sync"], offer_pc, first_cut_pc, end_pc) != (
            1, 1, 1, 0x1e0000, 0x380, screen, 0, 0x13016, 320, 0x002501ff, 525, 52, 60, 240):
        raise ValueError("Invalid indexed RSP cuts setup")
    errors = [f"Guest result {failed:#x}, {count}/{2 * len(CUT_CASES)} arms"] if failed or count != 2 * len(CUT_CASES) else []
    rows = {}
    for position, w in enumerate(CUT_ROW.iter_unpack(raw[CUT_HEADER.size:])):
        visit, arm = divmod(position, len(CUT_CASES))
        dirty, delay, shift, observer, mode = CUT_CASES[arm]
        key = (visit, dirty, delay, shift, observer, mode)
        if not w[0]:
            continue
        _, error, dirty_seen, layout, index, delay_seen, mode_seen, source = w[:8]
        edge_lo, edge_hi, prev, beam, start, end, order_lo, order_hi, synced, ordered = w[8:18]
        release = list(w[22:24])
        cpu_sync, post_lo, post_status, post_hi, halted = w[24:29]
        offer, drain, irq, ack = [list(w[i:i + 2]) for i in (29, 31, 33, 35)]
        before, after = [dict(zip(DEVICE_FIELDS, w[i:i + 8], strict=True)) for i in (37, 45)]
        mem, dram, length, mi_before, mi_raw, mi_acked = w[53:59]
        sample, rsp_mem, rsp_dram, rsp_len = w[60], *w[63:66]
        copied = list(w[66:68])
        guard, observed, shift_seen, pre_mem, pre_dram, pre_len, pc, anchor, anchor_next, release_next = w[68:]
        sweep = dirty and mode != "clock"
        active = mode != "sham"
        source_expected = base + 16
        expected_sequence = visit * len(CUT_CASES) + (len(CUT_CASES) - arm if visit else arm + 1)
        expected = (dirty, 0, 1, delay, MODES.index(mode), source_expected, CUTS.index(observer), shift)
        if (dirty_seen, layout, index, delay_seen, mode_seen, source, observed, shift_seen) != expected or w[0] != expected_sequence:
            errors.append(f"{key}: case or visit order")
        if (error or guard or pc != end_pc or not quiet(before) or not quiet(after)
                or after["sp"] & 0x183 != 0x183 or mi_before & 1 or not mi_raw & 1 or mi_acked & 1
                or (mem, dram, length) != (rsp_mem, rsp_dram, rsp_len)):
            errors.append(f"{key}: guest {error:#x}, guards, stopped state or ACK")
        old, new = OLD ^ 1, NEW ^ 1
        if active:
            allowed = (old, new) if sweep and dirty == 2 else (old,)
            if copied[0] not in allowed or copied[1] != 0x1c38e523 or (mem, dram, length) != (local + 8, source + 8, 0xff8):
                errors.append(f"{key}: terminal transfer")
        elif copied != [GUARD, GUARD]:
            errors.append(f"{key}: dry transfer")
        allowed_sample = {
            "register": (0x5a5a,), "busy": (0, int(active)),
            "dram": (pre_dram, source, source + 8) if active else (pre_dram,),
            "rd_len": (pre_len, 0, 7, 0xff8) if active else (pre_len,),
            "data": (GUARD, copied[0]) if active else (GUARD,),
        }
        if sample not in allowed_sample[observer.split("@")[0]]:
            errors.append(f"{key}: {observer} sample {sample:#x}")
        release_age = relative(release, [edge_lo, edge_hi])
        if ((prev & 0x3fe, beam & 0x3fe) != (190, 192)
                or not 0 <= release_age[0] <= release_age[1] < 512):
            errors.append(f"{key}: beam or release bracket")
        opening = relative([start, start], [edge_lo, edge_hi]) if sweep else None
        if sweep and (not 250 <= opening[0] <= opening[1] <= 438 or any(w[18:22])
                      or ordered != (new if dirty == 2 else old) or delta(end, start) <= 0
                      or any(delta(b, a) < 0 for a, b in zip((end, cpu_sync, post_lo, post_hi, halted, order_lo, order_hi),
                             (cpu_sync, post_lo, post_hi, halted, order_lo, order_hi, synced), strict=True))):
            errors.append(f"{key}: sweep, SYNC or ordered read")
        if mode == "clock" and any(not 0 <= delta(event[0], release[0]) <= delta(event[1], release[0]) <= delta(halted, release[0])
                                   for event in (offer, drain, irq)):
            errors.append(f"{key}: independent signal clocks")
        half = delta(release_next, release[0]) if not dirty else None
        if not dirty and (half not in (0, 1) or not 0 <= delta(anchor_next, anchor) <= 1
                          or 2 * delta(release[0], anchor) + half - delta(anchor_next, anchor) != shift + 4
                          or (pre_mem, pre_dram, pre_len) != (0x448, source + 24, 0xff8)):
            errors.append(f"{key}: isolated launch phase or primer")
        rows[key] = dict(visit=visit, dirty=dirty, delay=delay, shift=shift, observer=observer, mode=mode,
                         sequence=w[0], guest=error, word=sample, copied=copied, before_sp=[pre_mem, pre_dram, pre_len],
                         sample_pc=first_cut_pc + CUT_PC_OFFSETS[observed] if observed < len(CUTS) else None,
                         terminal=[mem, dram, length, pc], rsp_terminal=[rsp_mem, rsp_dram, rsp_len],
                         source=source, edge=[edge_lo, edge_hi], beam=[prev, beam], release=release,
                         release_age=release_age, release_half=half, phase_stamps=[anchor, anchor_next, release_next],
                         opening=opening, issue=[start, end], issue_count=delta(end, start) if sweep else None,
                         post_sync=cpu_sync, post_sp=[post_lo, post_hi, post_status], halted=halted,
                         ordered=[order_lo, order_hi, synced, ordered], mi=[mi_before, mi_raw, mi_acked],
                         offer_signal=offer, drain_signal=drain, raw_sp=irq, ack=ack,
                         devices_before=before, devices_after=after, guard_errors=guard)
    for row in rows.values():
        if row["issue_count"] is None:
            continue
        clock = rows.get((row["visit"], row["dirty"], row["delay"], 0, "register", "clock"))
        if clock and not clock["guest"]:
            issue = row["issue"][0]
            release_from_issue = relative(row["release"], [issue, issue])
            offer_from_release = relative(clock["offer_signal"], clock["release"])
            row["clocked_offer_from_issue"] = [a + b for a, b in zip(release_from_issue, offer_from_release, strict=True)]
    return dict(sha256=sha256(raw).hexdigest(), base=base, vi=vi, offer_pc=offer_pc,
                first_cut_pc=first_cut_pc, count=count, errors=errors, rows=rows)


def cut_contrasts(rows, reference=None):
    for key, row in rows.items():
        visit, dirty, delay, shift, observer, mode = key
        if reference is None and (dirty != 2 or mode == "clock"):
            continue
        other = reference if reference is not None else rows
        control = other.get(key if reference is not None else (visit, 1, delay, shift, observer, mode))
        if not control:
            continue
        measures = {}
        for field in ("release_age", "opening", "clocked_offer_from_issue"):
            a, b = row.get(field), control.get(field)
            if a is not None and b is not None:
                measures[field] = dict(signed=[a[0] - b[1], a[1] - b[0]], overlaps=max(a[0], b[0]) <= min(a[1], b[1]))
        issue = None if row["issue_count"] is None else row["issue_count"] - control["issue_count"]
        phase = None if row["release_half"] is None else row["release_half"] == control["release_half"]
        yield dict(key=key, issue_signed=issue, apertures=measures, sampled=[row["word"], control["word"]],
                   release_half_matches=phase, copied=[row["copied"][0], control["copied"][0]])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--physical-controls", action="store_true")
    p.add_argument("--reference", type=Path, action="append", default=[])
    args = p.parse_args()
    try:
        raw = args.packet.read_bytes()
        cuts = raw[:4] == b"DIR2"
        report = (decode_cuts if cuts else decode)(raw)
        rows = report.pop("rows")
        if cuts:
            if args.physical_controls:
                raise ValueError("--physical-controls applies to the legacy DIR1 profile")
            comparisons = []
            for path in args.reference:
                ref = decode_cuts(path.read_bytes())
                comparisons.append(dict(sha256=ref["sha256"], errors=ref["errors"],
                                        contrasts=list(cut_contrasts(rows, ref["rows"]))))
            report.update(rows=list(rows.values()), contrasts=list(cut_contrasts(rows)), comparisons=comparisons)
            print(json.dumps(report, indent=2))
            return bool(report["errors"] or any(ref["errors"] for ref in comparisons))
        if args.reference:
            raise ValueError("--reference requires a DIR2 cuts packet")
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
    raise SystemExit(main())
