#!/usr/bin/env python3
"""Decode the PBC1 posted-word and first-read timing packet."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


ID = 2851
LAYOUTS = {1: (Struct(">13I"), Struct(">32I")), 2: (Struct(">16I"), Struct(">34I")),
           3: (Struct(">16I"), Struct(">35I"))}
STATES = ("refresh-after-A", "refresh-after-B", "same-row", "clean-other", "dirty-other",
          "refresh-dirty-A", "refresh-dirty-B")
ARMS = ("warm-0", "warm-1", "warm-2", "cold-0", "cold-1", "cold-2", "read-A", "read-B")


def plan(version):
    forward = tuple(product(range(len(STATES) if version >= 3 else 5), range(len(ARMS)), range(6)))
    return tuple((*cell, 0) for cell in forward) + tuple((*cell, 1) for cell in reversed(forward))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"]) != (ID, 0):
            raise ValueError("unexpected PBC1 mailbox selection")
    if len(data) < 8:
        raise ValueError("short PBC1 header")
    version = int.from_bytes(data[4:8], "big")
    if version not in LAYOUTS:
        raise ValueError("unsupported PBC1 version")
    header, row = LAYOUTS[version]
    if len(data) < header.size:
        raise ValueError("short PBC1 header")
    keys = ("magic version id count flags origin code opening slots redirect target sink other "
            "parameter initial_ri restored_ri").split()
    packet = dict(zip(keys, header.unpack_from(data)))
    if (packet["magic"], packet["id"]) != (0x50424331, ID):
        raise ValueError("unexpected PBC1 identity")
    if mailbox and mailbox["parameter"] != packet.get("parameter", 0):
        raise ValueError("unexpected PBC1 parameter")
    schedule = plan(version)
    count = packet["count"]
    if count > len(schedule) or len(data) != header.size + count * row.size:
        raise ValueError("invalid PBC1 sweep size")
    sample_words = row.size // 4 - 10
    rows = []
    for i, words in enumerate(row.iter_unpack(data[header.size:])):
        state, arm, phase, visit, flags, whole, prefix, *backing = words[sample_words:]
        if (state, arm, phase, visit) != schedule[i]:
            raise ValueError(f"unexpected PBC1 visit {i}")
        rows.append(dict(state=STATES[state], arm=ARMS[arm], phase=phase, visit=visit, flags=flags,
                         stamps=words[:6], redirect=words[6:8], edges=words[8:12], ri=words[12:14],
                         tags=words[14:16], primes=words[16:19], witness=words[19], gate=words[20],
                         done=words[21], whole=whole, prefix=prefix, target_clocks=whole - prefix,
                         bank_status=words[22:min(24, sample_words)],
                         pre_status=words[24] if version >= 3 else None, backing=backing))
    return dict(packet, mailbox=mailbox, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(decode(args.capture.read_bytes()), indent=2))
    except (ValueError, OSError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
