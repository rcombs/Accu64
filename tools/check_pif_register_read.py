#!/usr/bin/env python3
"""Decode the PRX1 locked-PIF and register-read measurements."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
else:
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER = Struct(">4s37I")
ROW = Struct(">41I")
PORTS = ("sham", "sp-status", "sp-busy", "mi-version", "dpc-status")
SHAPES = ("empty", "first", "pair", "prefix", "isolated", "reciprocal")


def signed(number):
    return number - (1 << 32) if number >= (1 << 31) else number


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
    if len(blob) < HEADER.size:
        raise ValueError("truncated PRX1 header")
    (magic, version, stride, profile, expected, count, flags, elapsed, code, first, middle, second,
     tail, close, origin, ri, ram_before, ram_after, si_before, mi_before, si_after, mi_after,
     *state) = HEADER.unpack_from(blob)
    if (magic != b"PRX1" or version != 1 or stride != ROW.size or profile > 3
            or count > expected or len(blob) != HEADER.size + count * stride
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4171, profile, 0)):
        raise ValueError("invalid PRX1 header or length")
    rows = []
    for phase, port, shape, gap, errors, residue, elapsed_cpu, *trace in ROW.iter_unpack(blob[HEADER.size:]):
        if phase >= 6 or port >= len(PORTS) or shape >= len(SHAPES) or gap >= 6 or residue >= 3:
            raise ValueError("invalid PRX1 visit")
        register_pc = None
        if port:
            register_pc = tail if SHAPES[shape] == "reciprocal" else middle + 4 * (5 - gap)
        rows.append(dict(phase=phase, port=PORTS[port], shape=SHAPES[shape], gap=gap, flags=errors,
                         close_class=residue, clocks=signed(elapsed_cpu), register_pc=register_pc,
                         anchor_open=trace[3:6], anchor_close=trace[6:9], anchor_value=trace[9],
                         open=trace[10:13], close=trace[13:16], pif_uses=trace[16:18],
                         pif_values=trace[18:20], line=trace[23:25], ri_before=trace[25],
                         ri_start=trace[26], ri_after=trace[27], ri_end=trace[28],
                         register_value=trace[29], register_use=trace[30], age=trace[32],
                         complete=bool(trace[33])))
    return dict(profile=profile, expected=expected, count=count, flags=flags, elapsed_count=elapsed,
                pc=dict(code=code, first=first, middle=middle, second=second, tail=tail, close=close),
                rcp_origin=origin, initial_ri=ri, ram=(ram_before, ram_after), si=(si_before, si_after),
                mi=(mi_before, mi_after), registers=dict(zip(PORTS, zip(state[:5], state[5:10]))),
                video=dict(zip(("control", "h_sync", "h_start", "v_start", "v_sync", "leap"), state[10:])),
                rows=rows)


def groups(rows):
    phases = defaultdict(dict)
    for row in rows:
        key = row["close_class"], row["shape"], row["port"], row["gap"]
        phases[key][row["phase"]] = row["clocks"]
    return [dict(close_class=phase, shape=shape, port=port, gap=gap,
                 clocks=[visits.get(i) for i in range(6)])
            for (phase, shape, port, gap), visits in sorted(phases.items())]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true", help="include raw per-visit observations")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    data["summary"] = groups(data["rows"])
    if not args.rows:
        del data["rows"]
    print(json.dumps(data, indent=2))


if __name__ == "__main__":
    main()
