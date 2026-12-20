#!/usr/bin/env python3
"""Decode SCG1's fixed release, shifted Cause grid and independent RSP taps."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

try:
    from .check_sp_bank_eligibility import ROW as SBE_ROW, count_delta, decode_visit
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_sp_bank_eligibility import ROW as SBE_ROW, count_delta, decode_visit
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s46I")
PLAN = struct.Struct(">IIiI")
KINDS = ("leading", "trailing", "active-loop", "dry-trailing", "dry-loop",
         "dry-slide", "inert-branch", "busy", "data", "prior-busy", "prior-data")
PHASE_DELAY = (0, 9, 10, 3, 4, 5, 6, 7)


def schedule(full):
    for phase in (range(8) if full else (0, 4)):
        for kind, slot in enumerate((-1, 1, 4, 1, 4)):
            yield phase, kind, slot
        if full or phase == 0:
            for slot in (-1, 0, 2, 3, 4):
                yield phase, 5, slot
        if phase in (0, 4):
            yield phase, 6, 4
    for slot in (range(19, 27) if full else (19, 22, 23, 26)):
        for kind in range(7, 11):
            yield 0, kind, slot


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2490, 0, "SCG1"):
            raise ValueError("Expected a published #2490 SCG1 mailbox")
    (magic, version, full, count, expected, stride, errors, period, source, destination,
     dram_pc, offer_pc, sample_pc, end_pc, code, release_pc, cause_pc, initial_ri, final_ri,
     *video) = HEADER.unpack_from(raw)
    if ((magic, version, stride) != (b"SCG1", 1, PLAN.size + SBE_ROW.size)
            or full not in (0, 1) or len(raw) != HEADER.size + count * stride
            or count > expected or (mailbox is not None and full != mailbox["parameter"])):
        raise ValueError("Invalid SCG1 layout")
    if (period, source, destination, dram_pc, offer_pc, sample_pc, end_pc) != (
            2979, 0x1e0000, 0x380, 0x438, 0x44c, 0x450, 0x55c):
        raise ValueError("SCG1 changed inherited SBE1 geometry")
    plan = [(phase, PHASE_DELAY[phase], slot, kind, (i & 1) ^ visit, -160)
            for i, (phase, kind, slot) in enumerate(schedule(full)) for visit in range(2)]
    if expected != len(plan):
        raise ValueError("Unexpected SCG1 planned count")
    rows = []
    for i in range(count):
        addr = HEADER.size + i * stride
        phase, delay, slot, positive_open = PLAN.unpack_from(raw, addr)
        words = SBE_ROW.unpack_from(raw, addr + PLAN.size)
        kind, bank, offset = words[:3]
        if (phase, delay, slot, kind, bank, offset) != plan[i]:
            raise ValueError(f"Unexpected visit at row {i}")
        r = decode_visit(words, KINDS[kind])
        irq = r["irq_from_release"]
        r.update(phase=phase, delay=delay, slot=slot, positive_open=positive_open,
                 last_negative=[irq[0], irq[0] + 1] if irq else None,
                 first_positive=[count_delta(positive_open, r["release"][0]), irq[1]] if irq else None)
        rows.append(r)
    return dict(mailbox=mailbox, sha256=sha256(raw).hexdigest(), full=full, count=count,
                expected=expected, errors=errors, period=period, source=source, destination=destination,
                dram_pc=dram_pc, offer_pc=offer_pc, sample_pc=sample_pc, end_pc=end_pc, code=code,
                release_pc=release_pc, cause_pc=cause_pc, initial_ri=initial_ri, final_ri=final_ri,
                vi_before=video[:14], vi_after=video[14:], rows=rows)


def summarize(data):
    print(f"{data['count']}/{data['expected']} visits, guest mask {data['errors']:#x}")
    print(f"CPU release {data['release_pc']:#x}, Cause {data['cause_pc']:#x}")
    for r in data["rows"]:
        if r["irq_from_release"]:
            measurement = f"last - {r['last_negative']}, first + {r['first_positive']}"
        else:
            measurement = f"sample {r['sample']:#x}"
        print(f"{r['phase']} {r['delay']:2} BANK{r['bank']} {r['arm']:12} {r['slot']:3} "
              f"{measurement}, edge {r['edge_from_release']}, mask {r['errors']:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        result = decode(args.raw.read_bytes())
    except (ValueError, OSError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    summarize(result)
    return int(bool(result["errors"] or result["count"] != result["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
