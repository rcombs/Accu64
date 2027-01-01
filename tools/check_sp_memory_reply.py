#!/usr/bin/env python3
"""Decode SMD1's matched SP memory and register replies during PI drain."""

from argparse import ArgumentParser
from pathlib import Path
from struct import Struct
import json

try:
    from .check_pi_single_drain import decode_observation, decode_row, delta
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_single_drain import decode_observation, decode_row, delta
    from scope_mailbox import decode as decode_mailbox

ID = 4137
MAGIC = 0x534D4431
META = {1: Struct(">41I"), 2: Struct(">42I")}
ROW = Struct(">48I")
CAL_COUNT = 3
LENGTHS = (8, 120, 128)
PORTS = ("dry", "DMEM", "IMEM", "SP_STATUS", "VI_V_INTR", "MI_VERSION", "first RAM word",
         "last RAM word", "Cause")


def parse(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < META[1].size:
        raise ValueError("Truncated SMD1 packet")
    version = Struct(">I").unpack_from(raw, 4)[0]
    layout = META.get(version)
    if layout is None or len(raw) < layout.size + CAL_COUNT * ROW.size:
        raise ValueError("Unsupported or truncated SMD1 header")
    start = layout.size + CAL_COUNT * ROW.size
    h = layout.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, profile = h[:8]
    if ((magic, stride) != (MAGIC, ROW.size) or profile > 6 or complete > expected or
            len(raw) != start + complete * ROW.size or
            mailbox and (mailbox["id"], mailbox["parameter"]) != (ID, profile)):
        raise ValueError("Invalid SMD1 capture header")
    calibration = [decode_row(w) for w in ROW.iter_unpack(raw[layout.size:start]) if w[1]]
    rows = []
    for w in ROW.iter_unpack(raw[start:]):
        case, length, _, port, _ = w[:5]
        if case >= len(LENGTHS) or length != LENGTHS[case] or port >= len(PORTS) or w[43] not in (0, 1):
            raise ValueError("Invalid SMD1 observer or transfer")
        observation = decode_observation(w, PORTS[port])
        observation.update(case=case, bytes=length, address=w[8], completion_gate=w[47],
                           irq_positive_close=delta(w[21], w[15]) if w[43] else None)
        rows.append(observation)
    return dict(mailbox=mailbox, version=version, profile=profile, flags=flags, count=complete, expected=expected,
                elapsed=elapsed, source=h[9], dest=h[10], prime_addr=h[11], offer_pc=h[14], cause_pc=h[15],
                domain=h[18:22], read_pc=h[31], tag_hash=h[32], first=h[33], mi_version=h[34],
                phase_origin=h[35], sp_status=h[36], vi_v_intr=h[37], last=h[38:41],
                started=h[41] if version == 2 else None, calibration=calibration, rows=rows)


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        p = parse(args.packet.read_bytes())
        print(json.dumps(p, indent=2))
        if args.check and (p["flags"] or p["count"] != p["expected"] or not p["mailbox"] or
                           p["mailbox"]["status"] or p["mailbox"]["result"] != [1, 0, 0, 0]):
            raise ValueError("SMD1 did not pass")
    except (ValueError, OSError) as error:
        cli.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
