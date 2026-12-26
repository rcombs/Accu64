#!/usr/bin/env python3
"""Decode the SRI1 projected BANK aperture, SP marker and single-tap visits."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .check_sp_bank_eligibility import HEADER, ROW, count_delta, decode_visit
    from .check_sp_word_offer_phase import EXTRA, MARKER_SLOT, PRECISE_SHARED_ORIGIN, precise_clocks
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
except ImportError:
    from check_sp_bank_eligibility import HEADER, ROW, count_delta, decode_visit
    from check_sp_word_offer_phase import EXTRA, MARKER_SLOT, PRECISE_SHARED_ORIGIN, precise_clocks
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

ID = 2856
# Submitted receipts used 7 and 8 before SRI1 moved after the SMF1 profiles.
REVERSE_BY_PROFILE = {7: False, 8: True, 11: False, 12: True}
STROBES = 120
PHASES = (1, 2, 4)
OFFSETS = (6, 8, 10, 14)
ARMS = ("marker", "dry", "len-12", "len-20", "len-22", "len-23", "len-24", "len-25", "len-28",
        "busy-20", "busy-28", "word-20", "word-28", "bank-read")
SLOTS = (0, 0, 12, 20, 22, 23, 24, 25, 28, 20, 28, 20, 28, 0)
VISITS = 4 * len(OFFSETS) * len(PHASES) * (len(ARMS) - 1)
LATTICE = {1: Struct(">2I2i"), 2: Struct(">I4i")}
FOOTER = {1: Struct(">5I2i"), 2: Struct(">5I2i3I2i")}
CLOCK_OFFSET = ROW.size + EXTRA.size + PRECISE_SHARED_ORIGIN.size


def plan(cell):
    if cell < STROBES // 2 or cell >= STROBES // 2 + VISITS:
        strobe = cell if cell < STROBES // 2 else cell - VISITS
        shot = strobe // 2
        return len(ARMS) - 1, (strobe ^ shot) & 1, 170 + 29 * shot % (STROBES // 2), 0, shot % 6
    cell -= STROBES // 2
    arms = len(ARMS) - 1
    group, arm = cell // (2 * arms), cell // 2 % arms
    trial = group // len(PHASES)
    return arm, (cell ^ group ^ arm) & 1, OFFSETS[trial // 2], trial & 1, PHASES[group % len(PHASES)]


def decode(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, "SRI1"):
            raise ValueError("expected an SRI1 mailbox")
    if len(raw) < HEADER.size + FOOTER[1].size:
        raise ValueError("truncated SRI1 packet")
    (magic, version, profile, count, expected, stride, errors, period, source, destination,
     dram_pc, offer_pc, sample_pc, end_pc, code, release_pc, initial_ri, final_ri, *video) = HEADER.unpack_from(raw)
    lattice, footer = LATTICE.get(version), FOOTER.get(version)
    if (not lattice or not footer or (magic, stride, expected) != (b"SRI1", CLOCK_OFFSET + lattice.size, STROBES + VISITS) or
            profile not in REVERSE_BY_PROFILE or count > expected or (mailbox and mailbox["parameter"] != profile) or
            len(raw) != HEADER.size + count * stride + footer.size):
        raise ValueError("invalid SRI1 layout or selection")
    if (period, source, destination, dram_pc, offer_pc, sample_pc, end_pc) != (
            2979, 0x1e0000, 0x380, 0x448, 0x44c, 0x450, 0x55c):
        raise ValueError("unexpected SRI1 worker layout")
    idle, origin, training, models, width, rate_lo, rate_hi, *cutoff = footer.unpack_from(raw, len(raw) - footer.size)
    cut_training, cut_models, cut_width, cut_rate_lo, cut_rate_hi = cutoff or (0, 0, 0, 0, 0)
    rows = []
    for index in range(count):
        start = HEADER.size + index * stride
        words = ROW.unpack_from(raw, start)
        pad, slot = EXTRA.unpack_from(raw, start + ROW.size)
        clock_at = start + ROW.size + EXTRA.size
        proof = (origin, *PRECISE_SHARED_ORIGIN.unpack_from(raw, clock_at))
        ages = lattice.unpack_from(raw, start + CLOCK_OFFSET)
        if version == 1:
            line, post_line, lo, hi = ages
            cut_lo, cut_hi = 0, 0
        else:
            line, lo, hi, cut_lo, cut_hi = ages
            post_line = None
        cell = expected - 1 - index if REVERSE_BY_PROFILE[profile] else index
        arm, bank, offset, expected_pad, phase = plan(cell)
        if (*words[:3], pad, slot, proof[1]) != (arm, bank, offset, expected_pad, SLOTS[arm], phase):
            raise ValueError(f"unexpected SRI1 coordinates at row {index}")
        row = decode_visit(words, ARMS[arm])
        row.update(index=index, pad=pad, slot=slot, line=line, post_line=post_line,
                   projected_open=[lo, hi] if models else None, heldout=index % 5 == 4,
                   missed_bank=((row["post_begin"][2] >> 16) & 1) != bank,
                   cutoff_open=[cut_lo, cut_hi] if cut_models else None)
        release = precise_clocks(row, proof)
        row.update(release)
        if arm == len(ARMS) - 1:
            op0, op1, opening, closing, cl1, cl2 = row["release_stamps"]
            half, close_half = row["release_half"], row["close_half"]
            row["precise_valid"] = (release["actual_phase"] == phase and 0 <= release["advance_cpu"] < 6 and
                                   all(h in (0, 1) for h in (release["bank_half"], half, close_half)) and
                                   count_delta(opening, op0) == 4 and count_delta(cl2, closing) == 3)
            row["read_phase"] = (phase + 1) % 6
            row["bank_read_window_master"] = [0, 4 * count_delta(closing, opening) + 2 * (close_half - half - 2)]
        elif models and release["precise_valid"] and not row["missed_bank"]:
            marker = 3 * (sample_pc // 4 + MARKER_SLOT)
            # Issue is causally after CLEAR_HALT and before the later
            # marker becomes visible in Cause. A stall can only add time.
            tail = hi + row["marker_from_issue_qcount"][1] - marker
            offer = 3 * (offer_pc // 4 + pad)
            row["offer_age_master"] = [lo + offer, tail + offer]
            if cut_models:
                first, last = row["marker_from_issue_qcount"]
                row["offer_cutoff_master"] = [cut_lo + first - marker + offer, cut_hi + last - marker + offer]
            if slot:
                tap = 3 * (sample_pc // 4 + slot + pad)
                row["tap_age_master"] = [lo + tap, tail + tap]
                if cut_models:
                    row["tap_cutoff_master"] = [cut_lo + first - marker + tap, cut_hi + last - marker + tap]
        rows.append(row)
    return dict(mailbox=mailbox, profile=profile, count=count, expected=expected, errors=errors, period=period,
                release_pc=release_pc, ri=[initial_ri, final_ri], video=video, origin=origin, idle_mi=idle,
                rate_master=[4 * period + d / 4096 for d in (rate_lo, rate_hi)] if models else None,
                training=training, models=models, max_bank_width_master=width, rows=rows,
                cutoff_training=cut_training, cutoff_models=cut_models, max_cutoff_width_master=cut_width,
                cutoff_rate_master=[4 * period + d / 4096 for d in (cut_rate_lo, cut_rate_hi)] if cut_models else None)


def paired_reads(report):
    groups = defaultdict(dict)
    for r in report["rows"]:
        if not r["errors"] and r.get("offer_age_master"):
            key = r["offset"], r["pad"], r["phase"], r["bank"]
            groups[key][r["arm"]] = r
    for (offset, pad, phase, bank), rows in sorted(groups.items()):
        yield dict(offset=offset, pad=pad, phase=phase, bank=bank,
                   arms={name: dict(row=r["index"], value=r["sample"], offer=r["offer_age_master"],
                                    tap=r.get("tap_age_master"), offer_cutoff=r.get("offer_cutoff_master"),
                                    tap_cutoff=r.get("tap_cutoff_master")) for name, r in rows.items()})


def mailbox_passed(mailbox):
    if mailbox is None:
        return True
    kind, *words = mailbox["result"]
    if kind == 1:
        return words == [0, 0, 0]
    value, lo, hi = Struct(">3i").unpack(Struct(">3I").pack(*words))
    return kind == 8 and lo <= value <= hi


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(f"SRI1 /{report['profile']} {report['count']}/{report['expected']} visits, flags {report['errors']:#x}")
    print(f"Clock fits {report['training']} training, {report['models']} after holdout, rate {report['rate_master']} master ticks per opportunity")
    print(f"Largest projected BANK interval {report['max_bank_width_master']} master ticks")
    if report["cutoff_models"]:
        print(f"RI strobe cutoff fits {report['cutoff_training']} training, {report['cutoff_models']} after holdout; "
              f"largest interval {report['max_cutoff_width_master']} master ticks")
    report["pairs"] = list(paired_reads(report))
    for group in report["pairs"]:
        args_at_open = tuple(group[name] for name in ("offset", "pad", "phase", "bank"))
        print(args_at_open, {name: (f"{arm['value']:#x}", arm['tap']) for name, arm in group["arms"].items()})
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    if args.check and (report["errors"] or report["count"] != report["expected"] or not report["models"] or
                       any(r["errors"] or not r["precise_valid"] for r in report["rows"]) or
                       not mailbox_passed(report["mailbox"])):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
