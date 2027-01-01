#!/usr/bin/env python3
"""Decode and check the PSR1 single-load PI terminal recovery capture."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_single_drain import decode_observation, decode_row
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_single_drain import decode_observation, decode_row
    from scope_mailbox import decode as decode_mailbox

ID = 4138
MAGIC = 0x50535231
HEADER = Struct(">42I")
ROW = Struct(">48I")
CAL_COUNT = 3
LENGTHS = (8, 16, 24, 32, 40, 48, 56, 64, 128)
PORTS = ("head", "tail", "prime", "other", "VI_V_INTR", "dry", "Cause")


def parse(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    start = HEADER.size + CAL_COUNT * ROW.size
    if len(raw) < start:
        raise ValueError("Truncated PSR1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, profile = h[:8]
    selection = profile & ~0x10
    if ((magic, version, stride) != (MAGIC, 2, ROW.size) or complete > expected or
            selection > len(LENGTHS) or len(raw) != start + complete * ROW.size or
            mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, profile)):
        raise ValueError("Invalid PSR1 capture header")

    calibration = [decode_row(w) for w in ROW.iter_unpack(raw[HEADER.size:start]) if w[1]]
    rows = []
    for w in ROW.iter_unpack(raw[start:]):
        group, length, _, port, _ = w[:5]
        if (group >= len(LENGTHS) or selection and group != selection - 1 or length != LENGTHS[group] or
                port >= len(PORTS) or w[43] not in (0, 1) or w[46] not in (0, 2)):
            raise ValueError("Invalid PSR1 observer or length")
        observation = decode_observation(w, PORTS[port])
        observation.update(bytes=length, residue=w[46], address=w[8], other_prime=w[28], completion_gate=w[47])
        rows.append(observation)
    return dict(mailbox=mailbox, profile=profile, flags=flags, count=complete, expected=expected, elapsed=elapsed,
                source=h[9], dest=h[10], prime_addr=h[11], offer_pc=h[14], cause_pc=h[15], domain=h[18:22],
                read_pc=h[31], first=h[33], phase_origin=h[35], vi_v_intr=h[37], started=h[41],
                calibration=calibration, rows=rows)


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        packet = parse(args.packet.read_bytes())
        print(json.dumps(packet, indent=2))
        if args.check and (packet["flags"] or packet["expected"] != packet["count"] or
                           not packet["mailbox"] or packet["mailbox"]["status"] or
                           packet["mailbox"]["result"] != [1, 0, 0, 0]):
            raise ValueError("PSR1 did not pass")
    except (OSError, ValueError) as error:
        cli.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
