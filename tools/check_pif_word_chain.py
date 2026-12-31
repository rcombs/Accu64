#!/usr/bin/env python3
"""Report locked PIF word-chain clocks and the raw and corrected close phases."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pif_rom_read import PERIOD, clocks, half
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

ID = 4087
HEADER = Struct(">4s17I")
ROW = Struct(">37I")
ROUTES = ("first", "last", "alternating")
PHASES, CELLS = 6, 25


def decode(raw, *, check=False):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated PCH1 header")
    (magic, version, profile, expected, count, flags, stride, code, first_pc, close_pc, elapsed,
     status_before, mi_before, status_after, mi_after, ram_before, ram_after, ri) = HEADER.unpack_from(raw)
    if ((magic, version, expected, stride) != (b"PCH1", 1, PHASES * CELLS, ROW.size)
            or profile not in (0, 1, 2, 3) or count > expected or len(raw) != HEADER.size + count * stride):
        raise ValueError("invalid PCH1 packet layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, profile, 0):
        raise ValueError("PCH1 mailbox selection does not match the packet")
    rows = []
    for step, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        phase, route, words, early, bad = w[:5]
        index = expected - 1 - step if profile == 2 else step
        want_phase, cell = divmod(index, CELLS)
        want_route, want_words, want_early = 0, 0, 0
        if cell:
            want_early, slot = divmod(cell - 1, 12)
            length, want_route = divmod(slot, 3)
            want_words = length + 1
        if (phase, route, words, early) != (want_phase, want_route, want_words, want_early):
            raise ValueError(f"PCH1 visit schedule differs at row {step}")
        anchor_open, anchor_close, opening, closing = w[12:15], w[15:18], w[19:22], w[22:25]
        place = "after-first" if early else "after-last"
        row = dict(phase=phase, route=ROUTES[route] if words else "sham", reads=words, independent=place,
                   flags=bad, line=w[5:7], ri=w[7:9], pre_status=w[9], pre_mi=w[10], quiet=w[11],
                   anchor_open=anchor_open, anchor_close=anchor_close, anchor_value=w[18],
                   open=opening, close=closing, nonzero=w[25:29], nonzero_use=w[29:33],
                   post_status=w[33], post_mi=w[34], post_count=w[35], done=w[36])
        if all(half(stamp) in (0, 1) and (stamp[2] - stamp[0]) & 0xffffffff == 3
               for stamp in (anchor_open, anchor_close, opening, closing)):
            finish = clocks(anchor_close, 0, closing, 0)
            duration = clocks(opening, 2, closing, 0)
            row.update(clocks=duration, anchor_gap=clocks(anchor_close, 0, opening, 2),
                       close_from_anchor=finish, close_phase=finish % PERIOD)
            if words:
                trailing = 2 * (4 - words) + (not early or words == 1)
                row.update(trailing_clocks=trailing, response_clocks=duration - trailing,
                           response_phase=(finish - trailing) % PERIOD)
        rows.append(row)
    if check and (flags or count != expected or any(row["flags"] for row in rows)
                  or mailbox and not passing_result(mailbox["result"])):
        raise ValueError("PCH1 guest verdict failed")
    return dict(profile=profile, expected=expected, count=count, flags=flags, code=code, first_pc=first_pc,
                close_pc=close_pc, elapsed_count=elapsed, status=[status_before, status_after], mi=[mi_before, mi_after],
                ram=[ram_before, ram_after], ri=ri, mailbox=mailbox, rows=rows)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packets", nargs="+", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    try:
        print(json.dumps([decode(path.read_bytes(), check=args.check) for path in args.packets], indent=2))
    except (OSError, ValueError) as error:
        p.error(str(error))


if __name__ == "__main__":
    main()
