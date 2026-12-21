#!/usr/bin/env python3
"""Decode PRW1 and compare idle PI data loads at matched CPU phases."""

import argparse
import json
from pathlib import Path
from struct import Struct, unpack_from

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">64I")
ROWS = {1: Struct(">16I"), 2: Struct(">18I")}
ARMS = ("sham", "immediate", "delayed", "same-page", "next-page", "after-status")
STATE = "sp dp ai_len ai_status si pi mi ri vi_control h_start v_start".split()
ADDRESSES = (0xB0000004, 0xB0000008, 0xB0000204)
SEED, SALT = 0x2D7E, 0x41A5


def elapsed(close, opening):
    return (close - opening) & 0xFFFFFFFF


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2509, 0, "PRW1"):
            raise ValueError("Expected the #2509 PRW1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PRW1 header")
    words = HEADER.unpack_from(raw)
    p = dict(zip(
        "magic version stride expected complete flags elapsed_count profile qualified "
        "code code_bytes first_pc next_pc use_pc pre_pc".split(), words,
    ))
    row_format = ROWS.get(p["version"])
    if (p["magic"] != 0x50525731 or row_format is None or p["stride"] != row_format.size
            or p["profile"] not in (0, 1) or (mailbox and mailbox["parameter"] != p["profile"])):
        raise ValueError("Unexpected PRW1 layout")
    order = [(visit, arm, phase) for visit in range(2)
             for arm in (range(5, -1, -1) if visit ^ p["profile"] else range(6))
             for phase in (range(5, -1, -1) if visit ^ p["profile"] else range(6))]
    if (p["expected"] != len(order) or p["complete"] > len(order)
            or len(raw) != HEADER.size + p["complete"] * row_format.size or words[20:23] != ADDRESSES):
        raise ValueError("Invalid PRW1 packet size or addresses")
    p.update(cart_identity=words[15:20], addresses=words[20:23], words=words[23:26],
             domains_before=(words[26:30], words[30:34]), domains_after=(words[34:38], words[38:42]),
             before=dict(zip(STATE, words[42:53])), after=dict(zip(STATE, words[53:64])),
             mailbox=mailbox, rows=[])
    for i, r in enumerate(row_format.iter_unpack(raw[HEADER.size:])):
        visit, arm, phase = order[i]
        secondary = {3: 1, 4: 2}.get(arm)
        if r[:3] != order[i] or r[3] != (0 if secondary is None else ADDRESSES[secondary]):
            raise ValueError(f"Unexpected PRW1 observation at row {i}")
        c0, c1, opening, early, late, pre_open, pre_close, status, first, second, used = r[5:16]
        row = dict(visit=visit, arm=ARMS[arm], phase=phase, second_address=r[3], flags=r[4],
                   count_open=(c0, c1, opening), early=early, late=late, pre=(pre_open, pre_close),
                   pre_status=status, values=(first, second, used), count_early=elapsed(early, opening),
                   count_late=elapsed(late, opening), pre_span=elapsed(pre_close, pre_open),
                   pre_to_open=elapsed(opening, pre_close))
        if p["version"] == 2:
            bank_lo, bank_hi = r[16:18]
            row["bank_edge"] = (bank_lo, bank_hi)
            row["opening_after_bank"] = (elapsed(opening, bank_hi), elapsed(opening, bank_lo))
        if not row["flags"]:
            first_expected = SEED if arm == 0 else p["words"][0]
            second_expected = SEED if secondary is None else p["words"][secondary]
            half = elapsed(c1, c0) - 1
            if ((first, second, used) != (first_expected, second_expected, first_expected ^ SALT)
                    or half not in (0, 1) or 2 * (opening % 3) + half != phase):
                raise ValueError(f"Inconsistent PRW1 guest witnesses at row {i}")
        p["rows"].append(row)
    return p


def check_payload(packet, rom):
    if rom[:4] != b"\x80\x37\x12\x40":
        raise ValueError("Expected a big-endian N64 ROM")
    expected = tuple(unpack_from(">I", rom, addr - 0xB0000000)[0] for addr in ADDRESSES)
    if packet["words"] != expected:
        raise ValueError("PRW1 expected data differs from the supplied cartridge image")


def contrasts(packet):
    cells = {(r["visit"], r["phase"], r["arm"]): r for r in packet["rows"] if not r["flags"]}
    result = []
    for (visit, phase, arm), row in cells.items():
        for base in {
            "immediate": ("sham",), "delayed": ("sham", "immediate"),
            "same-page": ("sham", "delayed"), "next-page": ("sham", "delayed", "same-page"),
            "after-status": ("sham", "immediate"),
        }.get(arm, ()):
            other = cells.get((visit, phase, base))
            if other:
                result.append(dict(visit=visit, phase=phase, arm=arm, base=base,
                                   early=row["count_early"] - other["count_early"],
                                   late=row["count_late"] - other["count_late"]))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--rom", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    rom = args.rom.read_bytes() if args.rom else None
    failed = False
    for path in args.packets:
        packet = decode(path.read_bytes())
        if rom is not None:
            check_payload(packet, rom)
        pairs = contrasts(packet)
        failed |= bool(packet["flags"]) or packet["complete"] != packet["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, signed=pairs)))
            continue
        print(f"{path}: {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}, "
              f"timing qualified {bool(packet['qualified'])}")
        for arm in ARMS:
            rows = [r for r in packet["rows"] if r["arm"] == arm]
            values = sorted({(r["count_early"], r["count_late"], r["flags"]) for r in rows})
            signed = sorted({(r["early"], r["late"]) for r in pairs if (r["arm"], r["base"]) == (arm, "sham")})
            print(f"  {arm:12} (early, late, flags) {values}, signed vs sham {signed}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
