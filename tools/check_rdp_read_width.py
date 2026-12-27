#!/usr/bin/env python3
"""Decode #1477 RWL1 and RWL2 one-line KSEG1 load timing."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">16I")
ROW = struct.Struct(">45I")
PHASE_HEADER = struct.Struct(">17I")
PHASE_ROW = struct.Struct(">62I")
DEADLINES = (1152, 1156, 1408, 1412)
OPS = ("sham", "lhu", "lw")
ARMS = [(op, draw, visible, due) for due in DEADLINES for draw in range(2)
        for visible in range(2) for op in range(3)]
DP, PIPE = 0x20, 0x20


def since(a, b):
    return (a - b) & 0xffffffff


def read_state(words, epoch):
    begin, current, status, mi, end = words
    return dict(aperture=[since(begin, epoch), since(end, epoch)],
                current=current, status=status, mi=mi)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing read-width header")
    magic, version = struct.unpack_from(">2I", raw)
    if (magic, version) == (0x52574c32, 2):
        header, row, shift = PHASE_HEADER, PHASE_ROW, 3
    elif (magic, version) == (0x52574c31, 1):
        header, row, shift = HEADER, ROW, 0
    else:
        raise ValueError("Invalid read-width version")
    if len(raw) != header.size + len(ARMS) * 2 * row.size:
        raise ValueError(f"Invalid RWL{version} length")
    w = header.unpack_from(raw)
    magic, version, completed, count, errors, stride, start, end, target, pattern, mode = w[:11]
    gate, *pcs, list_hash = w[11:16]
    origin = w[16] if shift else None
    if count != len(ARMS) * 2 or completed > count or stride != row.size or target & 3:
        raise ValueError(f"Invalid RWL{version} header")
    if gate >> 29 != 4 or gate & 31 or pcs[0] & 31 or pcs != [pcs[0] + i * 32 for i in range(3)]:
        raise ValueError("Read-width gate and bodies have invalid alignment")
    rows = []
    for i in range(completed):
        r = row.unpack_from(raw, header.size + i * row.size)
        visit, op, draw, visible, deadline, flags, epoch = r[:7]
        if (op, draw, visible, deadline) != ARMS[min(i, count - 1 - i)] or visit != i // len(ARMS):
            raise ValueError(f"Invalid RWL{version} visit {i}")
        prior, edge, scan, h_start = r[7:11]
        beam = list(r[11:13])
        before = read_state(r[15:20], epoch)
        after = read_state(r[20:25], epoch)
        cpu_start, cpu_end = (since(x, epoch) for x in r[27:29])
        span = since(r[28], r[27])
        open_age = [since(r[27], beam[1]), since(r[27], beam[0])]
        busy = bool(before["status"] & after["status"] & PIPE and not (before["mi"] | after["mi"]) & DP)
        idle = not (before["status"] | after["status"]) & PIPE and not (before["mi"] | after["mi"]) & DP
        terminal = 30 + shift
        observed = dict(visit=visit, op=OPS[op], draw=bool(draw), visible=bool(visible), deadline=deadline,
                         flags=flags, epoch=epoch, beam=beam, prior=prior, edge=edge, scan=scan, h_start=h_start,
                         sample_line=list(r[25:27]), issue=[since(x, epoch) for x in r[13:15]],
                         before=before, after=after, busy=busy, idle=idle,
                         count_absolute=list(r[27:29]), count=[cpu_start, cpu_end], open_age=open_age, span=span,
                         result=r[29] ^ 0x1357,
                         final=dict(zip(("start", "end", "current", "status", "mi", "ack_mi", "sp"),
                                        r[terminal:terminal + 7], strict=True)),
                         irq=[since(x, epoch) for x in r[terminal + 7:terminal + 9]] if r[terminal + 8] else None,
                         ack=[since(x, epoch) for x in r[terminal + 9:terminal + 11]],
                         backing=r[terminal + 11], guard=r[terminal + 12],
                         color=r[terminal + 13], depth=r[terminal + 14])
        if shift:
            (edge_lo, edge_hi, prime_lo, prime_hi, bank_edge, bank_pre, bank_post,
             prime_word, phase, vertical, close_a, close_b, prior_lo, prior_hi) = r[terminal + 15:]
            open_half = since(r[31], r[30]) - 1
            close_half = since(close_a, r[28]) - 1
            valid_taps = (open_half in (0, 1) and close_half in (0, 1)
                          and since(r[32], r[30]) == 4 and since(r[27], r[32]) == (3 + open_half) // 2
                          and since(close_b, r[28]) == 3)
            observed.update(phase=phase, phase_taps=list(r[30:33]),
                            close_taps=[close_a, close_b],
                            clocks=2 * span + close_half - (open_half ^ 1) if valid_taps else None,
                            bank_edge=[edge_lo, edge_hi], prior_bank=[prior_lo, prior_hi],
                            bank=[bank_edge, bank_pre, bank_post],
                            prime=[since(prime_lo, epoch), since(prime_hi, epoch)],
                            prime_word=prime_word, v_start=vertical)
        rows.append(observed)
    return dict(sha256=hashlib.sha256(raw).hexdigest(), version=version, count_origin=origin,
                completed=completed, planned=count, flags=errors,
                start=start, end=end, target=target, pattern=pattern, mode=mode, gate_pc=gate,
                pcs=dict(zip(OPS, pcs, strict=True)), list_hash=list_hash, rows=rows)


def intersect(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def contrasts(report, refs):
    def key(r):
        return r["visit"], r["draw"], r["visible"], r["deadline"], r["op"]

    def diff(a, b):
        return dict(signed=a["span"] - b["span"],
                    overlapping_age=intersect(a["open_age"], b["open_age"]),
                    same_device_state=(a["busy"], a["idle"]) == (b["busy"], b["idle"]),
                    same_cursors=[a[side]["current"] == b[side]["current"] for side in ("before", "after")])

    rows = {key(r): r for r in report["rows"]}
    within = []
    for k, read in rows.items():
        visit, draw, visible, deadline, op = k
        for control, peer in (
            ("width", rows.get((*k[:-1], "lw")) if op == "lhu" else None),
            ("register", rows.get((*k[:-1], "sham")) if op != "sham" else None),
            ("raster", rows.get((visit, False, visible, deadline, op)) if draw else None),
            ("scanout", rows.get((visit, draw, False, deadline, op)) if visible else None),
        ):
            if peer is not None:
                within.append(dict(key=k, control=control, **diff(read, peer)))
    cross = {
        other["sha256"]: [dict(key=k, **diff(rows[k], peer))
                          for peer in other["rows"] if (k := key(peer)) in rows]
        for other in refs
    }
    return dict(within=within, capture_minus_reference=cross)



def timing_bands(report, references):
    """Use matching idle/paint state and intersecting measured beam-edge ages."""
    groups = {}
    for reference in references:
        if reference["flags"] or reference["completed"] != reference["planned"]:
            raise ValueError("Reference must be a complete original-console packet")
        if any(reference[k] != report[k] for k in ("pcs", "gate_pc", "target", "mode", "list_hash")):
            raise ValueError("Reference came from a different measured layout")
        for row in reference["rows"]:
            state = "busy" if row["draw"] else "idle"
            if row[state]:
                groups.setdefault((row["op"], row["draw"], row["visible"], row["deadline"]), []).append(row)
    bands = []
    for row in report["rows"]:
        key = (row["op"], row["draw"], row["visible"], row["deadline"])
        state = "busy" if row["draw"] else "idle"
        times = [r["span"] for r in groups.get(key, ()) if row[state] and intersect(r["open_age"], row["open_age"])]
        band = [min(times), max(times)] if times else None
        signed = [row["span"] - band[1], row["span"] - band[0]] if band else None
        bands.append(dict(key=key, visit=row["visit"], reference_count=len(times),
                          band=band, signed=signed))
    return bands

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("raw", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    p.add_argument("--json", type=Path)
    p.add_argument("--check", action="store_true", help="Require functional guards and intended DP state")
    p.add_argument("--check-timing", action="store_true",
                   help="Require every sample to fit a phase-matched original-console band")
    args = p.parse_args()
    if args.check_timing and not args.reference:
        p.error("--check-timing requires an original-console --reference")
    report = decode(args.raw.read_bytes())
    refs = [decode(path.read_bytes()) for path in args.reference]
    report.update(contrasts(report, refs))
    report["bands"] = bands = timing_bands(report, refs) if refs else []
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"RWL{report['version']} {report['completed']}/{report['planned']} visits, flags {report['flags']:#x}")
    for draw in (False, True):
        for visible in (False, True):
            for op in OPS:
                rows = [r for r in report["rows"] if (r["draw"], r["visible"], r["op"]) == (draw, visible, op)]
                spans = [r["span"] for r in rows]
                if spans:
                    label = "busy" if draw else "idle"
                    print(f"{label} scanout={int(visible)} {op:4} {min(spans)}..{max(spans)} Count, "
                          f"{sum(r[label] for r in rows)}/{len(rows)} intended DPC states")
    unmatched = sum(not b["band"] for b in bands)
    outside = sum(bool(b["signed"]) and not b["signed"][0] <= 0 <= b["signed"][1] for b in bands)
    if refs:
        print(f"{unmatched} samples without a phase-matched band, {outside} outside matched bands")
    failed = (report["flags"] or report["completed"] != report["planned"]
              or any(not (r["busy"] if r["draw"] else r["idle"]) for r in report["rows"]))
    if (args.check or args.check_timing) and failed:
        return 1
    return int(args.check_timing and bool(unmatched or outside))


if __name__ == "__main__":
    raise SystemExit(main())
