"""Decode #2420 parameter 1 and report DPC-relative I-cache refill timings."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_icache_victim_prime import phase, relative, span
from scope_mailbox import ERRORS, decode as decode_mailbox


TEST_ID = 2420
HEADER = struct.Struct(">42I")
REFERENCE = struct.Struct(">11I")
ROW = struct.Struct(">31I")
VIDEO = ("control", "origin", "width", "h_start", "v_start", "h_sync", "v_sync",
         "leap", "x_scale", "y_scale", "busy")


def decode(raw):
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if mailbox["status"] or (mailbox["id"], mailbox["parameter"]) != (TEST_ID, 1):
            raise ValueError(ERRORS.get(mailbox["status"], "expected a #2420 parameter 1 mailbox"))
    data_offset = HEADER.size + 12 * REFERENCE.size
    if len(raw) < data_offset:
        raise ValueError("truncated IVG1 packet")
    h = HEADER.unpack_from(raw)
    (magic, version, stride, complete, expected, flags, elapsed, origin, anchor, end_anchor,
     runner, offer, close, entry, runway, prime0, prime1, witness_open, witness_load,
     witness_close) = h[:20]
    if ((magic, version, stride, expected) != (0x49564731, 1, ROW.size, 144)
            or complete > expected or len(raw) != data_offset + stride * complete):
        raise ValueError("inconsistent IVG1 packet layout")

    references = []
    for words in REFERENCE.iter_unpack(raw[HEADER.size:data_offset]):
        stamps = words[:6]
        value, used, prime, clocks, raw_phase = words[6:]
        references.append(dict(stamps=stamps, value=value, used=used, prime=prime,
                               clocks=clocks, opening=phase(stamps), stamped_phase=raw_phase))

    rows = []
    order = list(product(range(2), range(3), range(6), (0, 3)))
    schedule = [(visit, *cell) for visit in range(2) for cell in (reversed(order) if visit else order)]
    for i, words in enumerate(ROW.iter_unpack(raw[data_offset:])):
        visit, entry_index, prime, requested, state, clocks, bad = words[:7]
        sample = words[7:28]
        gap, opening, rcp = words[28:]
        if entry_index or (visit, prime, gap, requested, state) != schedule[i]:
            raise ValueError(f"unexpected IVG1 treatment at row {i}")
        stamp, edge, prime_stamp = sample[6:12], sample[14:16], sample[1:4]
        rows.append(dict(
            visit=visit, prime=prime, gap=gap, requested=requested, state=state,
            flags=bad, clocks=clocks, prime_addr=sample[0], prime_stamp=prime_stamp,
            prime_return=sample[4], prime_count=relative(sample[4], prime_stamp[2]),
            prime_data=sample[5], stamp=stamp, opening=opening, rcp=rcp if anchor < 3 else None,
            age=(relative(stamp[2], edge[1]), relative(stamp[2], edge[0])),
            beam=sample[12:14], edge=edge, ri=sample[16:18], tags=sample[18:20], marker=sample[20],
        ))
    return dict(
        complete=complete, expected=expected, flags=flags, elapsed_count=elapsed, origin=origin,
        anchor=anchor, end_anchor=end_anchor, runner=runner, offer=offer, close=close,
        entry=entry, runway=runway, primes=[prime0, prime1],
        witness_open=witness_open, witness_load=witness_load, witness_close=witness_close,
        video=[dict(zip(VIDEO, h[start:start+11])) for start in (20, 31)],
        references=[references[:6], references[6:]], rows=rows,
    )


def summary(data):
    print(f"IVG1 {data['complete']}/{data['expected']} visits, flags {data['flags']:#x}, "
          f"reference residues {data['anchor']}/{data['end_anchor']}")
    for index, bookend in enumerate(data["references"]):
        print(f"reference {index} CPU clocks by raw opening: {[r['clocks'] for r in bookend]}")
    anchored = data["anchor"] < 3 and data["anchor"] == data["end_anchor"]
    if not anchored:
        print("No DPC phase reference. Raw Count residues below describe this capture only.")
    print(f"{'RCP residue' if anchored else 'Raw residue'}  prime page    hot CPU clocks   cold CPU clocks  cold minus hot  NOP gaps")
    for residue in range(3):
        for prime, page in enumerate(("target page", "other page")):
            rows = [r for r in data["rows"] if not r["flags"] and r["prime"] == prime and
                    (r["rcp"] if anchored else r["opening"] % 3) == residue]
            hot = [r["clocks"] for r in rows if not r["state"]]
            cold = [r["clocks"] for r in rows if r["state"]]
            delta = [c - h for c, h in product(set(cold), set(hot))]
            gaps = sorted({r["gap"] for r in rows})
            print(f"{residue:>11}  {page:12}  {span(hot) if hot else '-':>14}  "
                  f"{span(cold) if cold else '-':>16}  {span(delta) if delta else '-':>14}  {gaps}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        data = decode(args.capture.read_bytes())
    except ValueError as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(data, indent=2))
    else:
        summary(data)
    return int(bool(data["flags"] or data["complete"] != data["expected"]))


if __name__ == "__main__":
    raise SystemExit(main())
