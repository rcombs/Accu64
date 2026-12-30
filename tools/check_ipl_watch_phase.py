#!/usr/bin/env python3
"""Decode the reciprocal #4058 portable Watch return and BANK-edge visits."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s9I")
ROW = Struct(">3Ii42I")
PATHS = ("sham-hot", "watch-hot", "watch-imem", "second-watch-hot", "second-watch-imem")
BANK = 1 << 16
LINE = 2979
OPENINGS = (-280, -232, -208, -192, -176, -160, -144, -128, -112, -96, -80, -64, -32, 0)
ROW_KEYS = ("path", "write", "phase", "opening", "seed", "stored", "close", "failed",
            "watchlo", "target", "guard", "second_target", "ri_before", "ri_after")
EDGE_KEYS = ("old_open", "old_close", "new_open", "new_close", "old_word", "new_word")
TIMED_KEYS = ("open", "open_next", "entry", "second", "cause", "epc", "second_cause",
              "second_epc", "pre_close", "close_reg", "mark", "final", "value", "aborted")


def signed(end, start):
    return (end - start + (1 << 31)) % (1 << 32) - (1 << 31)


def bank_age(row):
    """Enclose the next crossing using exterior reads only.

    Do not assume when the BANK read samples its response. A projection
    across one quiet line expands the raw bracket by one Count; the
    independent subsequent bracket is intersected when available.
    """
    prior, launch, after = row["edges"]
    close = row["close"]
    if abs(signed(launch["new_close"], prior["new_close"]) - LINE) > 128:
        return None
    # The scheduled crossing is one line after launch. A completed
    # visit can leave either it or the following transition to bracket.
    distance = signed(after["new_close"], launch["new_close"])
    rank = (distance + LINE // 2) // LINE
    if rank not in (1, 2) or bool((after["new_word"] ^ launch["new_word"]) & BANK) != bool(rank & 1):
        return None
    candidates = []
    for edge, lines in ((prior, 2), (launch, 1), (after, 1 - rank)):
        if not (edge["old_word"] ^ edge["new_word"]) & BANK:
            return None
        shift = lines * LINE
        candidates.append((signed(edge["old_open"], close) + shift - abs(lines),
                           signed(edge["new_close"], close) + shift + abs(lines)))
    first = max(lo for lo, _ in candidates)
    last = min(hi for _, hi in candidates)
    return [-last, -first] if first <= last else None


def decode(packet):
    mailbox = None
    if packet.startswith(b"ASMB"):
        mailbox, packet = decode_mailbox(packet)
    magic, version, test_id, origin, parameter, count, failed, h_sync, leap, control = HEADER.unpack_from(packet)
    if (magic != b"IWP1" or version != 1 or test_id != 4058 or parameter not in (8, 9)
            or len(packet) != HEADER.size + ROW.size * count
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (test_id, parameter, 0)):
        raise ValueError("Invalid portable Watch return packet")
    rows = []
    for words in ROW.iter_unpack(packet[HEADER.size:]):
        row = dict(zip(ROW_KEYS, words))
        row["edges"] = [dict(zip(EDGE_KEYS, words[i:i + len(EDGE_KEYS)])) for i in (14, 20, 26)]
        row["timed"] = t = dict(zip(TIMED_KEYS, words[32:]))
        row["name"] = PATHS[row["path"]]
        row["close_half"] = 2 - signed(row["close"], t["pre_close"])
        row["close_phase"] = (2 * ((row["close"] - origin) & 0xffffffff) + row["close_half"]) % 6
        row["close_age"] = bank_age(row)
        marker = t["second"] if row["path"] >= 3 else t["mark"]
        row["to_marker"] = signed(marker, row["close"])
        row["to_final"] = signed(t["final"], row["close"])
        rows.append(row)
    return dict(origin=origin, parameter=parameter, count=count, failed=failed,
                h_sync=h_sync, leap=leap, vi_control=control,
                result=mailbox["result"] if mailbox else None, rows=rows)


def check(p):
    expected = [(opening, phase, path, write) for opening in OPENINGS for phase in range(6)
                for path in range(len(PATHS)) for write in range(2)]
    if p["parameter"] & 1:
        expected.reverse()
    actual = [(r["opening"], r["phase"], r["path"], r["write"]) for r in p["rows"]]
    if p["failed"] or p["result"] != [1, 0, 0, 0] or actual != expected:
        failed = [i for i, row in enumerate(p["rows"]) if row["failed"]]
        raise ValueError(f"Portable Watch ROM flags {p['failed']:#x}, result {p['result']}, "
                         f"rows {p['count']}, first flagged visits {failed[:12]}")
    if (p["h_sync"], p["leap"], p["vi_control"]) != (3093, 0x0c150c15, 0):
        raise ValueError("Unexpected parked NTSC geometry")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
