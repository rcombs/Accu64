#!/usr/bin/env python3
"""Decode Accu64 #2876 pointer-dependent SH/SW allocation captures."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">17I")
ROW = Struct(">80I")
MODE = ("sham", "sw", "sh", "sw+merges", "sh+merges")
CUT = ("readback", "first", "second", "train")
BAD_TIMING = 32


def named(names, values):
    return dict(zip(names.split(), values, strict=True))


def decode(data):
    if data[:4] == b"ASMB":
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != 2876 or mailbox["status"]:
            raise ValueError("Expected a #2876 scope mailbox")
    p = named(
        "magic version stride count elapsed flags profile origin code open store follow nodes demand near far expected",
        HEADER.unpack_from(data),
    )
    if (p["magic"], p["version"], p["stride"]) != (0x50484131, 1, ROW.size):
        raise ValueError("Unexpected PHA1 packet format")
    rows = list(ROW.iter_unpack(data[HEADER.size:]))
    if len(rows) != p["count"]:
        raise ValueError("PHA1 payload length disagrees with its visit count")
    p["rows"] = []
    for r in rows:
        visit = named("placement mode cut flags clocks sync_clocks ri_after", r[:7])
        visit.update(named("victim length phase origin dirty bank hot", r[7:14]),
                     bank_edge=r[14:16], ri=r[16], primes=r[17:19],
                     open=r[19:22], close=r[22:25], drain=r[25:28], value=r[28], target=r[29],
                     node_pre=r[30:38], index_pre=r[38:46], node_post=r[48:56], index_post=r[56:64],
                     last_cached=r[64:68], last_before_flush=r[68:72],
                     last_after_flush=r[72:76], last_victim=r[76:80])
        p["rows"].append(visit)
    return p


def contrasts(packet):
    pairs = defaultdict(dict)
    for r in packet["rows"]:
        if r["hot"] or not r["mode"] or r["flags"] & ~BAD_TIMING:
            continue
        key = tuple(r[name] for name in ("placement", "dirty", "phase", "bank", "cut"))
        pairs[key][r["mode"]] = r
    for key, pair in sorted(pairs.items()):
        if set(pair) != {1, 2, 3, 4}:
            continue
        for word, half in ((1, 2), (3, 4)):
            w, h = pair[word], pair[half]
            yield (*key, f"{MODE[half]} vs {MODE[word]}",
                   h["clocks"] - w["clocks"], h["sync_clocks"] - w["sync_clocks"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    failed = False
    for path in args.packets:
        p = decode(path.read_bytes())
        pairs = list(contrasts(p))
        if args.json:
            print(json.dumps(dict(path=str(path), packet=p, contrasts=pairs), indent=2))
        else:
            print(f"{path} PHA1 {p['count']}/{p['expected']} flags={p['flags']:#x}")
            for place, dirty, phase, bank, cut, mode, delta, tail in pairs:
                print(f"place={place} dirty={dirty} phase={phase} bank={bank} {CUT[cut]} "
                      f"{mode} {delta:+d} CPU clocks, SYNC difference {tail:+d}")
            for i, r in enumerate(p["rows"]):
                if r["flags"]:
                    print(f"visit {i} flags={r['flags']:#x}")
        failed |= bool(p["flags"] or p["count"] != p["expected"] or any(row["flags"] for row in p["rows"]))
    return int(args.check and failed)


if __name__ == "__main__":
    raise SystemExit(main())
