#!/usr/bin/env python3
"""Decode DCF1 and keep dense, sparse and prefix cuts in the same VI phase cell."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

try:
    from .check_dcache_dense_word import decode_sample, elapsed
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_dcache_dense_word import decode_sample, elapsed
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">29I")
ROWS = {1: struct.Struct(">87I"), 2: struct.Struct(">64I"), 3: struct.Struct(">64I")}
LEGACY_PREFIXES = (2, 496, 504, 508, 512)
LEGACY_AGES = tuple(range(44, 121, 4))
SCOUT_PREFIXES = (2, 8, 32, 496, 504, 508, 512)
SCOUT_AGES = (*LEGACY_AGES, 121, 124, 125, 128, 129, 132, 140, 152, 168, 192)
PREFIXES = (2, 8, 16, 32, 496, 504, 508, 512)
AGES = (44, 48, 52, 56, 60, 64, 72, 80, 88, 96, 104, 112, 116, 120,
        121, 124, 125, 128, 129, 132, 140, 152, 156, 160, 164, 168, 172, 176, 184, 192)


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2415, 0, "DCF1"):
            raise ValueError("Expected a DCF1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DCF1 header")
    (magic, version, count, expected, flags, stride, parameter, target, victim,
     scan, code, first_pc, dpc_origin, refresh, scan_hash, *video) = HEADER.unpack_from(raw)
    wire = ROWS.get(version)
    if (not wire or (magic, stride, target, victim, first_pc - code) != (
            int.from_bytes(b"DCF1", "big"), wire.size, 0x406000, 0x402000, 0x16c)):
        raise ValueError("Invalid DCF1 header or placement")
    ages = (LEGACY_AGES, SCOUT_AGES, AGES)[version - 1]
    prefixes = (LEGACY_PREFIXES, SCOUT_PREFIXES, PREFIXES)[version - 1]
    if version == 1 and expected == 4 * len(ages) * (len(prefixes) - 1):
        prefixes = prefixes[1:]
    if (parameter not in (5, 6) or expected != 4 * len(ages) * len(prefixes) or
            count > expected or len(raw) != HEADER.size + count * stride or
            (mailbox and mailbox["parameter"] != parameter)):
        raise ValueError("Invalid DCF1 selection or packet size")
    rows = []
    reverse = parameter == 6
    for index, row in enumerate(wire.iter_unpack(raw[HEADER.size:])):
        (_, visible, dense, cell, failed, horizontal, before, after, mi_before,
         mi_after, first, last, eviction_errors, data_errors) = row[:14]
        sample = decode_sample(row[14:37])
        pad, clocks, edge_half, open_half, phase, bank_lo, bank_hi, bank, old_bank = row[37:46]
        (origin, jump, open_1, open_2, close_2, close_3, edge_check, clear_cause,
         rise_cause, polls_left, arm_beam, ri_lo, ri_hi, ri_before, after_lo,
         after_hi, ri_after, untouched) = row[69 if version == 1 else 46:]
        arm, prefix = index % 2, index // 2 % len(prefixes)
        slot, mode = index // 2 // len(prefixes) % len(ages), index // (2 * len(prefixes) * len(ages))
        if reverse:
            arm, prefix, slot, mode = 1 - arm, len(prefixes) - 1 - prefix, len(ages) - 1 - slot, 1 - mode
        if (visible, dense, cell, pad) != (mode, arm, slot, ages[slot] - 22):
            raise ValueError(f"Unexpected visit order in DCF1 row {index}")
        if not failed and (sample["lines"] != prefixes[prefix] or (version == 1 and row[14:37] != row[46:69])):
            raise ValueError(f"Conflicting timing witnesses in DCF1 row {index}")
        rise = sample["edge"][3]
        opening = sample["count"][0]
        age = 2 * elapsed(rise, opening) + open_half - edge_half + 6
        start_age = [age, age + 6]
        valid = (origin == dpc_origin and phase == (22 + pad) % 6 and
                 start_age == [22 + pad, 28 + pad] and edge_half <= 1 and open_half <= 1 and
                 before == ri_before and after == ri_after and (old_bank ^ bank) == 0x10000)
        rows.append(dict(index=index, visible=bool(visible), dense=bool(dense), cell=cell,
                         prefix=prefixes[prefix], flags=failed, horizontal=horizontal, clocks=clocks,
                         phase=phase, edge_half=edge_half, open_half=open_half, first_store_age=start_age,
                         arm_beam=arm_beam, cause=[clear_cause, rise_cause], edge_check=edge_check,
                         polls_left=polls_left, open_stamps=[open_1, open_2, opening],
                         close_stamps=[sample["count"][1], close_2, close_3],
                         bank=[bank_lo, bank_hi, old_bank, bank], ri_before=[ri_lo, ri_hi, ri_before],
                         ri_after=[after_lo, after_hi, ri_after], mi=[mi_before, mi_after],
                         evicted=[first, last], untouched=untouched, eviction_errors=eviction_errors,
                         data_errors=data_errors, runway=jump, valid=valid, **sample))
    return dict(mailbox=mailbox, sha256=sha256(raw).hexdigest(), count=count, expected=expected,
                flags=flags, parameter=parameter, target=target, victim=victim, scan=scan, code=code,
                first_pc=first_pc, dpc_origin=dpc_origin, refresh=refresh, scan_hash=scan_hash,
                video=video, ages=ages, prefixes=prefixes, rows=rows)


def pairs(report):
    visits = {(r["cell"], r["prefix"], r["visible"], r["dense"]): r
              for r in report["rows"] if not r["flags"] and r["valid"]}
    results = []
    previous = {}
    for cell in range(len(report["ages"])):
        for prefix in report["prefixes"]:
            rows = [visits.get((cell, prefix, visible, dense))
                    for visible in (False, True) for dense in (False, True)]
            if any(r is None for r in rows):
                continue
            clocks = [r["clocks"] for r in rows]
            cs, cd, vs, vd = clocks
            earlier = previous.get(cell)
            results.append(dict(cell=cell, prefix=prefix, phase=rows[0]["phase"],
                                first_store_age=rows[0]["first_store_age"], clocks=clocks,
                                dense_minus_sparse=[cd - cs, vd - vs], visible_minus_closed=[vs - cs, vd - cd],
                                previous_prefix=earlier[0] if earlier else None,
                                prefix_increments=[a - b for a, b in zip(clocks, earlier[1], strict=True)] if earlier else None,
                                rows=[r["index"] for r in rows], closing_beams=[r["closing_beam"][0] for r in rows]))
            previous[cell] = (prefix, clocks)
    return results


def mailbox_passed(mailbox):
    if mailbox is None:
        return True
    kind, *words = mailbox["result"]
    if kind == 1:
        return words == [0, 0, 0]
    value, lower, upper = struct.unpack(">3i", struct.pack(">3I", *words))
    return kind == 8 and lower <= value <= upper


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path, help="write raw witnesses and paired comparisons")
    parser.add_argument("--check", action="store_true", help="require all visits to pass their guest checks")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    report["pairs"] = pairs(report)
    print(f"DCF1 /{report['parameter']} {report['count']}/{report['expected']} visits, flags {report['flags']:#x}")
    print("age CPU clocks | lines | sparse closed, dense closed, sparse visible, dense visible | dense minus sparse")
    for pair in report["pairs"]:
        print(pair["first_store_age"], pair["prefix"], pair["clocks"], pair["dense_minus_sparse"])
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    if args.check and (report["flags"] or report["count"] != report["expected"] or
                       any(r["flags"] or not r["valid"] for r in report["rows"]) or
                       not mailbox_passed(report["mailbox"])):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
