"""Decode SSF1's matched idle, direct PIF write and block-DMA refill cuts."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .check_icache_index_restart import cycles, launch_phase, relative
    from .check_si_serial_sp_fetch import decode as decode_sp_fetch, check as check_sp_fetch
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_icache_index_restart import cycles, launch_phase, relative
    from check_si_serial_sp_fetch import decode as decode_sp_fetch, check as check_sp_fetch
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s15I")
STATUS_HEADER = struct.Struct(">I")
ROW = struct.Struct(">40I")
SHAPES = ("dirty cross-page LW", "clean cross-page LW", "clean row-hit LW", "cold I line", "cold I + dirty LW")
ARMS = ("idle", "direct", "DMA")
CUTS = ("before", "first", "pair")
KEYS = ("order", "phase", "shape", "arm", "cut")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SSF1 header")
    (magic, version, phases, expected, complete, flags, origin, stride,
     code, target, victim, elapsed, vi_sync, vi_leap, saved_word, dma_source) = HEADER.unpack_from(data)
    if (magic, phases, stride) != (b"SSF1", 6, ROW.size) or version not in (1, 2):
        raise ValueError("Unknown SSF1 layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2871, 0, 0):
        raise ValueError("SSF1 mailbox selection mismatch")
    cells = list(product(range(len(SHAPES)), range(phases // 2), range(len(ARMS)), range(len(CUTS))))
    schedule = [(order, 2 * phase + order, shape, arm, cut) for order in range(2)
                for shape, phase, arm, cut in (reversed(cells) if order else cells)]
    header_size = HEADER.size + (STATUS_HEADER.size if version == 2 else 0)
    end = header_size + complete * stride
    if expected != len(schedule) or complete > expected or len(data) < end:
        raise ValueError("Invalid SSF1 packet length")
    fetch = None
    if len(data) > end:
        if version != 2 or complete != expected or not data[end:].startswith(b"SFE1"):
            raise ValueError("Unknown SSF1 packet suffix")
        fetch = decode_sp_fetch(data[end:])
        if fetch["profile"] != 0:
            raise ValueError("Unexpected SFE1 suffix profile")
    initial_status = STATUS_HEADER.unpack_from(data, HEADER.size)[0] if version == 2 else None
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[header_size:end])):
        if w[:5] != schedule[i] or w[11] != origin:
            raise ValueError(f"Unexpected SSF1 visit at row {i}")
        _, phase, _, _, cut, bad, clocks, backing, pif_word, settled = w[:10]
        lo, hi = w[16:18]
        stamps = w[22:28]
        if not bad & 2 and (launch_phase(stamps[:3], origin) != phase or cut and cycles(stamps) != clocks):
            raise ValueError(f"Incorrect SSF1 CPU-clock reconstruction at row {i}")
        rows.append(dict(zip(KEYS, w[:5])) | dict(
            flags=bad, clocks=clocks, backing=backing, pif_word=pif_word, settled=settled,
            setup=w[10], prime=w[12], port=w[13], payload=w[14], dirty_word=w[15],
            edge=[lo, hi], age=[relative(stamps[2], hi), relative(stamps[2], lo)],
            ri=w[18:20], offer=w[20:22], stamps=stamps, status=w[28:31],
            values=w[31:34], tags_before=w[34:37], tags_after=w[37:40]))
    return dict(version=version, phases=phases, expected=expected, complete=complete,
                flags=flags, origin=origin, code=code, target=target, victim=victim,
                elapsed=elapsed, vi_sync=vi_sync, vi_leap=vi_leap, saved_word=saved_word,
                dma_source=dma_source, initial_status=initial_status, mailbox=mailbox, rows=rows, sp_fetch=fetch)


def groups(packet):
    result = defaultdict(dict)
    for row in packet["rows"]:
        result[row["shape"], row["phase"]][row["arm"], row["cut"]] = row
    return result


def timing_table(packet):
    print(f'#2871: {packet["complete"]}/{packet["expected"]} visits, flags {packet["flags"]:#x}, '
          f'DPC Count origin {packet["origin"]:#x}, elapsed {packet["elapsed"]} Count')
    if packet["initial_status"] is not None:
        print(f'Entry SI_STATUS {packet["initial_status"]:#x}')
    print("Shape                 Phase   idle A B     direct A B       DMA A B     direct-idle  DMA-idle  BUSY")
    for (shape, phase), cohort in sorted(groups(packet).items()):
        counts = []
        codes = []
        for arm in range(len(ARMS)):
            first, pair = (cohort.get((arm, cut)) for cut in (1, 2))
            counts.append((first["clocks"], pair["clocks"] - first["clocks"]) if first and pair else None)
            codes.append("/".join(f'{cohort[arm, cut]["status"][1] & 3}' for cut in range(len(CUTS))
                                  if (arm, cut) in cohort))
        contrasts = [tuple(b - a for a, b in zip(counts[0], values)) if counts[0] and values else None
                     for values in counts[1:]]
        print(f"{SHAPES[shape]:<22} {phase:>3}   " + "  ".join(f"{str(value):>11}" for value in counts + contrasts)
              + "  " + " ".join(codes))


def check(packet):
    if packet["sp_fetch"] is not None:
        check_sp_fetch(packet["sp_fetch"])
    if packet["complete"] != packet["expected"] or packet["flags"] or any(row["flags"] for row in packet["rows"]):
        raise ValueError("SSF1 fixture failed")
    if packet["mailbox"]:
        kind, value, lo, hi = packet["mailbox"]["result"]
        if kind not in (1, 8) or not lo <= value <= hi:
            raise ValueError("SSF1 guest verdict failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="retain the individual opening, status and tag samples")
    parser.add_argument("--check", action="store_true", help="require a complete fixture and check any mailbox verdict")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.json:
            print(json.dumps(packet, indent=2))
        else:
            timing_table(packet)
        if args.check:
            check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
