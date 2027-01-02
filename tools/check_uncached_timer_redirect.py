#!/usr/bin/env python3
"""Decode TRD1's timer redirect, saved frame and retirement markers."""
import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s23I")
ROW = Struct(">37I")
MASK = 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    (magic, version, ident, profile, count, expected, flags, origin, source, target,
     status, compare, restored_status, restored_compare, mi_before, mi_after, *sp) = HEADER.unpack_from(raw)
    if ((magic, version) != (b"TRD1", 1) or ident not in range(4181, 4186) or profile not in (0, 1, 2)
            or not 0 <= count <= expected or len(raw) != HEADER.size + count * ROW.size):
        raise ValueError("Invalid TRD1 header or packet length")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (ident, profile):
        raise ValueError("Mailbox selection disagrees with TRD1")
    rows = []
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        rows.append(dict(phase=w[0], ticks=w[1], masked=w[2], flags=w[3], retired=w[4], entry_clocks=w[5],
                         exit_clocks=w[6], bank=w[7:9], ri=w[9:12], goal=w[12], compare=w[13], readback=w[14],
                         arm_cause=w[15], opening=w[16:19], entry=w[19:22], epc=w[22], cause=w[23],
                         bd=bool(w[23] & 0x80000000), status=w[24], retire=w[25:27], hit=w[27],
                         exit=w[28:31], final_work=w[31:33], final_status=w[33], final_cause=w[34],
                         ack_cause=w[35], done=w[36]))
    return dict(id=ident, profile=profile, count=count, expected=expected, flags=flags, origin=origin,
                source=source, target=target, status=status, compare=compare, restored_status=restored_status,
                restored_compare=restored_compare, mi=(mi_before, mi_after), sp_before=sp[:4], sp_after=sp[4:],
                mailbox=mailbox, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    print(json.dumps(p, indent=2))
    if args.check:
        mailbox = p["mailbox"]
        return int(p["flags"] != 0 or p["count"] != p["expected"] or any(r["flags"] for r in p["rows"])
                   or (mailbox is not None and mailbox["result"] != [1, 0, 0, 0]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
