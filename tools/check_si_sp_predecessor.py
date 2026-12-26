#!/usr/bin/env python3
"""Decode SPP1 predecessor contrasts in halted SP memory."""

import argparse
import json
from pathlib import Path

from check_si_sp_count_window import signed_phase
from check_si_sp_transition import BANKS, HEADER, PERIOD, PHASES, ROW, delta, elapsed, half, phase, timing_pass
from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

PROFILES = (0x188, 0x18c)
PREDECESSORS = ("nop", "alu", "count-adjacent", "count-earlier")
ACCESSES = ("sham", "pif", "si-status")
GAPS = 2
ARMS = len(PREDECESSORS) * len(ACCESSES) * GAPS
ROWS = len(BANKS) * PHASES * ARMS
OPENING_TARGET = 16512
READ_OFFSET = 16


def decode(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (559, 0, "SPP1"):
            raise ValueError("Expected a #559 SPP1 capture")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SPP1 header")
    header = HEADER.unpack_from(raw)
    magic, version, profile, expected, complete, flags, stride, origin = header[:8]
    if (magic != 0x53505031 or version != 1 or profile not in PROFILES or expected != ROWS or
            not 0 <= complete <= expected or stride != ROW.size or len(raw) != HEADER.size + complete * stride or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Invalid SPP1 packet")

    rows = []
    for i, row in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        group, arm = divmod(ROWS - 1 - i if profile == PROFILES[1] else i, ARMS)
        bank, requested = divmod(group, PHASES)
        predecessor, access = divmod(arm, len(ACCESSES))
        predecessor, gap = divmod(predecessor, GAPS)
        if row[:5] != (requested, bank, predecessor, access, gap):
            raise ValueError(f"Unexpected SPP1 row {i}")
        reference, opened, returned, late_open, late_close = (row[n:n + 3] for n in (6, 9, 12, 15, 18))
        item = dict(flags=row[5], requested=requested, bank=BANKS[bank], predecessor=PREDECESSORS[predecessor],
                    access=ACCESSES[access], gap=gap, reference=reference, opened=opened, returned=returned,
                    late_open=late_open, late_close=late_close, after_use=row[21], landing=row[22],
                    value=row[23], used=row[24], direct_status=row[25], filtered=row[26], marker=row[27],
                    reference_words=row[28:30], warm_tags=row[30:32], bank_edge=row[32:34], bank_word=row[34],
                    origin=row[35], si_status=(row[36], row[38]), worker_pc=row[37],
                    read_pc=row[37] + READ_OFFSET, mi=row[39:41], ri=row[41:43])
        if not item["flags"]:
            ref_phase = phase(reference, item["origin"]) % 3
            correction = (3 - ref_phase) % 3
            normalized_return = elapsed(reference, returned) - correction - OPENING_TARGET
            period, residue = divmod(normalized_return, PERIOD)
            item.update(phase=phase(opened, item["origin"]), reference_phase=ref_phase,
                        opening_age=elapsed(reference, opened), span=elapsed(opened, returned),
                        post_consumer_age=2 * delta(item["after_use"], opened[0]) - half(opened),
                        normalized_return=normalized_return, return_period=period, return_residue=residue,
                        late_residue=elapsed(reference, late_close) % PERIOD)
        rows.append(item)
    return dict(profile=profile, complete=complete, expected=expected, flags=flags, origin=origin,
                pcs=header[8:14], original=header[14], sp=(header[16:22], header[22:28]),
                ri=header[28:30], vi=header[30:32], mailbox=mailbox, rows=rows)


def contrasts(packet):
    key_fields = ("bank", "phase", "predecessor", "gap", "access")
    rows = {tuple(r[k] for k in key_fields): r for r in packet["rows"] if not r["flags"]}
    for key, row in rows.items():
        bank, phase_id, mode, gap, access = key
        controls = {}
        if mode != "nop":
            controls["nop-predecessor"] = bank, phase_id, "nop", gap, access
        if access != "sham":
            controls["copy"] = bank, phase_id, mode, gap, "sham"
        if gap:
            controls["adjacent-or"] = bank, phase_id, mode, 0, access
        for name, control in controls.items():
            if control not in rows:
                continue
            other = rows[control]
            normalized = row["normalized_return"] - other["normalized_return"]
            residue = signed_phase(normalized)
            yield dict(zip(key_fields, key), control=name, normalized_delta=normalized,
                       span_delta=row["span"] - other["span"], residue_delta=residue,
                       whole_periods=(normalized - residue) // PERIOD,
                       opening_age_delta=row["opening_age"] - other["opening_age"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check and (data["flags"] or data["complete"] != data["expected"] or not data["mailbox"] or
                           not timing_pass(data["mailbox"]["result"])):
            raise ValueError("SPP1 requires a complete capture with a passing guest verdict")
        data["contrasts"] = list(contrasts(data))
    except (OSError, TypeError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps(data, indent=2))


if __name__ == "__main__":
    main()
