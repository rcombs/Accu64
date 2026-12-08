#!/usr/bin/env python3
"""Verify phased cached work, raw MI edges, ERET and first worker continuation."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

HEADER, ROW = struct.Struct(">60I"), struct.Struct(">71I")
AXES = (range(2), (5600, 8200, 10800), (640, 4200), ("cold", "warm"),
        ("live", "peer", "deferred"))
MODES = AXES[-1]
SP, VI = 1, 8
EVENTS = {"sp": SP, "vi": VI}
SLICES, LOADS_PER_SLICE, LINES, LINE_STRIDE = 64, 64, 256, 37
EXPECTED_SUM = sum(0x1145 + 17 * i for i in range(LINES)) * SLICES * LOADS_PER_SLICE // LINES
IRQ_FIELDS = ("entry status cause epc mi_lo mi mi_hi beam sp acked before_eret after_eret exit_status "
              "completed_slices resume_count resume_pc resume_next peer_lo peer_hi peer_checksum").split()


def elapsed(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def span_after(a, b):
    return [elapsed(a[0], b[1]), elapsed(a[1], b[0])]


def follows(*stamps):
    return all(elapsed(b, a) >= 0 for a, b in zip(stamps, stamps[1:]))


def parked(words):
    sp, dpc, start, end, current, clock, busy, pipe, ai_len, ai_status, pi, si, mi = words
    if sp & 0xd != 1 or dpc & 0x742 or ai_len or ai_status & 0xc0000000 or (pi | si) & 3:
        raise ValueError(f"Active device at fixture boundary: {words}")
    return dict(sp=sp, dpc=dpc, start=start, end=end, current=current,
                clock=clock, busy=busy, pipe=pipe, ai_len=ai_len, ai_status=ai_status, pi=pi, si=si, mi=mi)


def read_irq(words, key, header, work, edges):
    irq = dict(zip(IRQ_FIELDS, words, strict=True))
    entry, before, after = (irq[k] for k in ("entry", "before_eret", "after_eret"))
    slices = irq["completed_slices"]
    resumable = 0 < slices < SLICES
    src = irq["mi"] & (SP | VI)
    if (not src or irq["acked"] & src or irq["cause"] & 0x47c != 0x400
            or irq["status"] & 0x407 != 0x403 or irq["exit_status"] & 7
            or not header["irq_wait"] <= irq["epc"] <= header["irq_wait_end"]
            or not follows(entry, irq["mi_lo"], irq["mi_hi"], before, after) or not 0 < elapsed(after, entry) < 4096
            or (src & SP and irq["sp"] & 0x4f != 0x43)):
        raise ValueError(f"{key}: raw source, service, ACK or EXL witness")
    if not 0 <= slices <= SLICES or (key[-1] == "deferred" and slices != SLICES):
        raise ValueError(f"{key}: invalid work progress at service")
    if ((slices == 0 and not follows(after, work[0])) or
            (slices == SLICES and not follows(work[1], entry)) or
            (resumable and not follows(work[0], entry, after, irq["resume_count"], work[1]))):
        raise ValueError(f"{key}: IRQ/worker chronology")
    if resumable:
        next_line = (slices * LOADS_PER_SLICE * LINE_STRIDE) % LINES
        if (irq["resume_pc"], irq["resume_next"]) != (header["worker"], header["line_base"] + 16 * next_line):
            raise ValueError(f"{key}: continuation PC or original worker pointer")
    elif any(irq[k] for k in ("resume_count", "resume_pc", "resume_next")):
        raise ValueError(f"{key}: continuation outside work")
    peer = [irq["peer_lo"], irq["peer_hi"]]
    if resumable and key[-1] == "peer":
        if (irq["peer_checksum"] != 1024 * 9 or not follows(after, *peer, irq["resume_count"])
                or elapsed(peer[1], peer[0]) <= 0):
            raise ValueError(f"{key}: peer outside EXL")
    elif any(peer) or irq["peer_checksum"]:
        raise ValueError(f"{key}: peer ran in its control")

    irq["raw_to_service"] = {source: span_after([entry, entry], edges[source]["count"])
                             for source, bit in EVENTS.items() if src & bit}
    irq["exit_bracket"] = [before, after]
    irq["service_to_exit"] = span_after(irq["exit_bracket"], [entry, entry])
    irq["exit_to_resume"] = span_after([irq["resume_count"]] * 2, irq["exit_bracket"]) if resumable else None
    irq["service_to_resume"] = elapsed(irq["resume_count"], entry) if resumable else None
    irq["peer_count"] = elapsed(peer[1], peer[0]) if irq["peer_checksum"] else 0
    return irq


def read_row(words, key, header):
    visit, phase, release, preparation, mode = key
    failed, mode_index, phase_index, release_index, warm = words[:5]
    if (failed, MODES[mode_index], AXES[1][phase_index], AXES[2][release_index], AXES[3][warm]) != (
            0, mode, phase, release, preparation):
        raise ValueError(f"{key}: cell identity or guest failure {failed:#x}")
    anchor, old_line, new_line = list(words[5:7]), words[7], words[8]
    launch, issued, work = map(list, (words[9:11], words[11:13], words[13:15]))
    beam, launch_mi, work_count, checksum, terminal, slices, count, sp_tag = words[15:23]
    if ((old_line & 0x3fe, new_line & 0x3fe) != (110, 112) or
            not 0 < elapsed(anchor[1], anchor[0]) < 256 or
            not follows(*anchor, *issued, *launch, *work) or
            not release <= elapsed(issued[0], anchor[1]) <= release + 512 or
            not phase <= elapsed(launch[0], anchor[1]) <= phase + 2500):
        raise ValueError(f"{key}: anchor, launch or release aperture")
    duration = elapsed(work[1], work[0])
    if ((checksum, terminal, slices, sp_tag) != (EXPECTED_SUM, header["line_base"], SLICES, 2048 * 7) or
            not 0 < work_count <= duration < 200000 or count not in (1, 2)):
        raise ValueError(f"{key}: worker progress, checksum or SP tag")
    edges = {}
    for index, (source, bit) in enumerate(EVENTS.items()):
        lo, hi, mi, observer = words[23 + 4 * index:27 + 4 * index]
        if not (mi & bit and observer in (1, 2) and follows(anchor[0], lo, hi) and 0 < elapsed(hi, lo) < 4000):
            raise ValueError(f"{key}: raw MI.{source.upper()} aperture")
        edges[source] = dict(count=[lo, hi], mi=mi, observer=observer, raw_minus_launch=span_after([lo, hi], work[:1] * 2))
    if elapsed(edges["vi"]["count"][0], edges["sp"]["count"][1]) > 0:
        order = "sp_first"
    elif elapsed(edges["sp"]["count"][0], edges["vi"]["count"][1]) > 0:
        order = "vi_first"
    else:
        order = "overlapping"
    irqs = [read_irq(words[31 + i * 20:51 + i * 20], key, header, work, edges) for i in range(count)]
    handled = 0
    for irq in irqs:
        mask = irq["mi"] & (SP | VI)
        if handled & mask:
            raise ValueError(f"{key}: duplicate service")
        handled |= mask
    if handled != SP | VI or (count == 1 and any(words[51:])):
        raise ValueError(f"{key}: missing or extra service record")
    return dict(visit=visit, phase=phase, release=release, preparation=preparation, mode=mode,
                anchor=anchor, anchor_lines=[old_line, new_line], launch=launch, launch_beam=beam,
                launch_mi=launch_mi, launch_skew=elapsed(launch[0], anchor[1]) - phase, issued=issued,
                release_skew=elapsed(issued[0], anchor[1]) - release,
                work=work, work_wall=duration, work_slices=work_count, checksum=checksum, terminal=terminal,
                sp_tag=sp_tag, edges=edges, raw_order=order, irqs=irqs)


def decode(raw):
    cases = tuple(product(*AXES))
    if len(raw) != HEADER.size + len(cases) * ROW.size:
        raise ValueError(f"Unexpected workload IRQ packet size {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:6] != (0x57514931, 1, 1, 0, 1, len(cases)):
        raise ValueError(f"Invalid workload IRQ setup {h[3]:#x}, {h[5]}/{len(cases)} arms")
    header = dict(zip(("worker", "irq_wait", "irq_wait_end", "irq_exit", "line_base"), h[6:11], strict=True))
    if (h[11] != EXPECTED_SUM or h[12] != h[13] or h[14] != h[15] or h[16:18] != h[18:20]
            or header["worker"] & 31 or header["line_base"] & 15):
        raise ValueError("Worker layout, interrupt mask or exception vector restoration")
    if (h[20], h[22], h[26], h[29], h[30]) != (0x13016, 320, 525, 0, 0x002501ff):
        raise ValueError("NTSC closed-aperture VI setup")
    before, after = parked(h[34:47]), parked(h[47:60])
    if any(before[k] != after[k] for k in ("start", "end", "current")):
        raise ValueError("DPC range moved during the workload")
    rows = {key: read_row(words, key, header) for key, words in zip(cases, ROW.iter_unpack(raw[HEADER.size:]), strict=True)}
    return dict(sha256=sha256(raw).hexdigest(), header=header, vi=list(h[20:34]), before=before, after=after, rows=rows)


def relative_edge(row, source):
    return [elapsed(t, row["anchor"][1]) for t in row["edges"][source]["count"]]


def service_contrasts(treatment, control):
    result = {}
    for source, bit in EVENTS.items():
        a = next(irq for irq in treatment["irqs"] if irq["mi"] & bit)
        b = next(irq for irq in control["irqs"] if irq["mi"] & bit)
        result[source] = dict(
            completed_slices=[a["completed_slices"], b["completed_slices"]],
            raw_to_service=span_after(a["raw_to_service"][source], b["raw_to_service"][source]),
            service_to_exit=span_after(a["service_to_exit"], b["service_to_exit"]),
            exit_to_resume=span_after(a["exit_to_resume"], b["exit_to_resume"])
            if a["exit_to_resume"] and b["exit_to_resume"] else None,
            peer_count=a["peer_count"] - b["peer_count"],
        )
    return result


def comparisons(rows):
    result = []
    for visit, phase, release, preparation in product(*AXES[:-1]):
        prefix = visit, phase, release, preparation
        live = rows[(*prefix, "live")]
        for arm in ("peer", "deferred"):
            other = rows[(*prefix, arm)]
            result.append(dict(visit=visit, phase=phase, release=release, preparation=preparation, treatment=arm,
                               launch_skew=other["launch_skew"] - live["launch_skew"],
                               launch_beams=[other["launch_beam"], live["launch_beam"]],
                               release_skew=other["release_skew"] - live["release_skew"],
                               work_wall=other["work_wall"] - live["work_wall"],
                               work_slices=other["work_slices"] - live["work_slices"],
                               raw_edges={src: span_after(relative_edge(other, src), relative_edge(live, src))
                                          for src in EVENTS}, service=service_contrasts(other, live)))
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        rows = report["rows"]
        report["contrasts"] = comparisons(rows)
        report["rows"] = list(rows.values())
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        print(f"{len(rows)} functional arms, "
              f"{sum(bool(i['resume_count']) for row in rows.values() for i in row['irqs'])} stamped continuations")
    except (IndexError, OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
