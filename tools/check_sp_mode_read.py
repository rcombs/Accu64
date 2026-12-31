#!/usr/bin/env python3
"""Decode the installed RDRAM MODE read and MI gate brackets."""

import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .check_sp_dram_register_return import decode as decode_mrg, packet_size
    from .check_sp_mode_operand import decode as decode_mop
else:
    from check_sp_dram_register_return import decode as decode_mrg, packet_size
    from check_sp_mode_operand import decode as decode_mop

HEADER = Struct(">44I")
ROW = Struct(">20I")
ISSUERS = ("dmem", "imem")
ARMS = ("mode-now", "local-now", "sham-now", "mode-gap", "local-gap", "sham-gap",
        "local-ungated", "sham-ungated", "byte-same", "byte-other")
BACKGROUND = ("sp", "pc", "full", "busy", "dpc", "vi", "h_start", "ai_ctl",
              "ai_len", "ai_status", "pi", "si", "ri_mode", "ri_select", "refresh", "mi")
VISITS = 4


def delta(a, b):
    return (a - b) & 0xffffffff


def contrasts(rows):
    cohorts = {}
    for r in rows:
        cohorts.setdefault((r["issuer"], r["visit"]), {})[r["arm"]] = r
    result = []
    for (issuer, visit), arms in cohorts.items():
        if arms.keys() != set(ARMS):
            continue
        control = dict(issuer=issuer, visit=visit, lead=arms["mode-now"]["lead"])
        for metric in ("returned", "closing", "ordered"):
            m, l, s, mg, lg, sg, ln, sn, bs, bd = (arms[arm][metric] for arm in ARMS)
            control[metric] = dict(mode_minus_local=m-l, mode_gap_minus_local=mg-lg,
                                   local_minus_sham=l-s, local_gap_minus_sham=lg-sg,
                                   local_gate_cost=l-ln, local_gap_gate_cost=lg-ln,
                                   sham_gate_cost=s-sn, sham_gap_gate_cost=sg-sn,
                                   ungated_local_cost=ln-sn, mode_gap=mg-m, local_gap=lg-l,
                                   sham_gap=sg-s, byte_same_minus_disjoint=bs-bd)
        result.append(control)
    return result


def decode(raw):
    legacy_bytes = HEADER.size + len(ISSUERS) * VISITS * len(ARMS) * ROW.size
    if len(raw) < legacy_bytes:
        raise ValueError("Unexpected MRD1 packet size")
    h = HEADER.unpack_from(raw)
    magic, version, profile, count, complete, flags, active_mi, restored_mi = h[:8]
    visits = VISITS if profile else VISITS // 2
    if ((magic, version) != (0x4d524431, 1) or profile > 1
            or count != len(ISSUERS) * visits * len(ARMS) or complete > count):
        raise ValueError("Invalid MRD1 packet header")
    rows, errors = [], []
    if profile and len(raw) != legacy_bytes:
        raise ValueError("Unexpected extension to the full MRD1 control")
    tail = raw[legacy_bytes:]
    extension = pairs = operands = None
    if tail:
        size = packet_size(tail)
        extension = decode_mrg(tail[:size])
        tail = tail[size:]
        if tail:
            size = packet_size(tail)
            pairs = decode_mrg(tail[:size])
            if len(tail) > size:
                operands = decode_mop(tail[size:])
    for n, w in enumerate(ROW.iter_unpack(raw[HEADER.size:legacy_bytes])):
        sequence, fault, target, outer_lo, outer_hi = w[:5]
        if not sequence:
            continue
        cohort, which = divmod(n, len(ARMS))
        issuer, visit = divmod(cohort, VISITS)
        arm = ARMS[which]
        opening, returned, ordered, value, after_mi, guard = w[5:11]
        lead, lo, hi, bank = w[11:15]
        before_mi, local, byte_left, byte_right, guard_bits = w[15:20]
        expected_sequence = (issuer * visits + visit) * len(ARMS) + (
            len(ARMS) - which if visit & 1 else which + 1)
        expected_target = {
            "mode-now": 0xa3f0000c, "mode-gap": 0xa3f0000c,
            "byte-same": 0xa4000139, "byte-other": 0xa400013d,
        }.get(arm, 0xa4000134)
        if (visit >= visits or sequence != expected_sequence or target != expected_target
                or lead != (384 if visit < 2 else 1792)):
            errors.append(f"row {n}: test selection, order or target")
        rows.append(dict(issuer=ISSUERS[issuer], visit=visit, arm=arm, sequence=sequence,
                         flags=fault, target=target, outer=(outer_lo, outer_hi),
                         stamps=(opening, returned, ordered), returned=delta(returned, opening),
                         closing=delta(ordered, returned), ordered=delta(ordered, opening), value=value,
                         lead=lead, bank_edge=(lo, hi, bank), after_edge=delta(opening, hi),
                         before_mi=before_mi, after_mi=after_mi, guard=guard, guard_bits=guard_bits,
                         local=local, bytes=(byte_left, byte_right)))
    if count == complete and len(rows) != count:
        errors.append("Missing completed MRD1 arms")
    return dict(profile=profile, count=count, complete=complete, flags=flags,
                active_mi=active_mi, restored_mi=restored_mi, type_before=h[8], mode_before=h[9],
                type_after=h[10], mode_after=h[11],
                before=dict(zip(BACKGROUND, h[12:28], strict=True)),
                after=dict(zip(BACKGROUND, h[28:44], strict=True)),
                visits=rows, errors=errors, contrasts=contrasts(rows), register_gaps=extension,
                **({"register_pairs": pairs} if pairs is not None else {}),
                **({"operands": operands} if operands is not None else {}))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (ValueError, OSError) as exc:
        p.exit(1, f"{exc}\n")
    print(json.dumps(report, indent=2))
    return bool(args.check and (report["flags"] or report["errors"] or report["complete"] != report["count"]))


if __name__ == "__main__":
    raise SystemExit(main())
