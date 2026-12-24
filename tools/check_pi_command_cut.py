"""Decode PDC1 read timing and separately scheduled Cause.IP2 cuts."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_single_drain import decode_row, delta
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_single_drain import decode_row, delta
    from scope_mailbox import decode as decode_mailbox


HEADERS = {1: Struct(">40I"), 2: Struct(">41I")}
CALIBRATION = Struct(">48I")
ROW = Struct(">55I")
PORTS = ("dry", "MI_VERSION", "PI_STATUS", "VI_CURRENT")
PAUSE_OPENS = (2330, 2333, 2334, 2337, 2338, 2342, 2345)
STOCK_OPENS = tuple(range(2328, 2349))
PARKED_PI = (25, 26, 25)
PARKED_MI = (15, 15, 14)
IP2 = 0x400


def cause_opening(stamps, launch):
    before, after = delta(stamps[1], stamps[0]), delta(stamps[3], stamps[2])
    half = delta(launch[1], launch[0]) - 1
    if before not in (0, 1) or after != 1 - before or delta(stamps[2], stamps[1]) != 1 or half not in (0, 1):
        return None
    return 2 * delta(stamps[1], launch[2]) + 2 - before - half


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] != 2683 or mailbox["status"] or mailbox["raw_magic"] != "PDC1":
            raise ValueError("Expected the #2683 PDC1 mailbox")
    if len(raw) < HEADERS[1].size:
        raise ValueError("Truncated PDC1 packet")
    header = HEADERS.get(int.from_bytes(raw[4:8], "big"))
    if header is None or len(raw) < header.size + 3 * CALIBRATION.size:
        raise ValueError("Unknown or truncated PDC1 header")
    packet_start = header.size + 3 * CALIBRATION.size
    h = header.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, profile = h[:8]
    if magic != 0x50444331 or stride != ROW.size or profile not in (7, 8, 9):
        raise ValueError("Unknown PDC1 packet layout")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("PDC1 mailbox profile mismatch")
    origin, cut_pc, first, step, cuts = h[35:40]
    opens = PAUSE_OPENS if profile == 9 else STOCK_OPENS
    order = [(opening, first + step * slot, port) for opening in opens for slot in range(cuts) for port in PORTS]
    visits = (0, 1) if profile == 9 else (int(profile == 8),)
    schedule = [(visit, *cell) for visit in visits for cell in (reversed(order) if visit else order)]
    if expected != len(schedule) or complete > expected or len(raw) != packet_start + complete * stride:
        raise ValueError("Invalid PDC1 schedule or payload size")
    calibration = [decode_row(w) for w in CALIBRATION.iter_unpack(raw[header.size:packet_start])] if origin < 3 else []
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[packet_start:])):
        r = decode_row(words[:48])
        stamps = words[48:52]
        cause, cut, paused_ri = words[52:55]
        if (words[0], r["pad"] + 13, cut, r["port"]) != schedule[i] or not r["active"]:
            raise ValueError(f"Unexpected PDC1 visit at row {i}")
        read_phase = (r["read_open_cycles"] + 1) % 3
        nominal = 3 if r["port"] == "dry" else (PARKED_MI if r["port"] == "MI_VERSION" else PARKED_PI)[read_phase]
        rows.append(dict(r, visit=words[0], cut=cut, cause_stamps=stamps, cut_cause=cause, paused_ri=paused_ri,
                         actual_cut=cause_opening(stamps, r["launch_stamps"]), extra_read=r["read_cycles"] - nominal))
    return dict(mailbox=mailbox, version=version, profile=profile, complete=complete, expected=expected, flags=flags,
                elapsed=elapsed, origin=origin, cut_pc=cut_pc, source=h[9], dest=h[10], prime=h[11],
                offer_pc=h[14], poll_pc=h[15], read_pc=h[31], domain=h[18:22], started=h[40] if version == 2 else None,
                calibration=calibration, rows=rows)


def cuts_by_opening(packet):
    groups = defaultdict(list)
    for row in packet["rows"]:
        if not row["flags"] and row["actual_cut"] is not None:
            groups[row["visit"], row["read_open_cycles"], row["port"]].append(row)

    results = {}
    for key, rows in groups.items():
        last = max((r["actual_cut"] for r in rows if not r["cut_cause"] & IP2), default=None)
        first = min((r["actual_cut"] for r in rows if r["cut_cause"] & IP2), default=None)
        results[key] = dict(visit=key[0], opening=key[1], port=key[2], last_clear=last, first_set=first,
                            cut_count=len(rows), read_cycles=sorted({r["read_cycles"] for r in rows}),
                            extra_read=sorted({r["extra_read"] for r in rows}),
                            split=last is not None and first is not None and last >= first)
    for (visit, opening, port), item in sorted(results.items()):
        dry = results.get((visit, opening, "dry"))
        if dry and item["last_clear"] is not None and item["first_set"] is not None:
            if (item["last_clear"] + 1 == item["first_set"] and dry["last_clear"] is not None
                    and dry["last_clear"] + 1 == dry["first_set"] and len(item["extra_read"]) == 1):
                shift = item["first_set"] - dry["first_set"]
                item["signed_cause_shift"] = shift
                item["classification"] = (("both" if shift else "CPU only") if item["extra_read"][0]
                                          else ("DMA only" if shift else "neither"))
        yield item


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    failed = False
    for path in args.packet:
        packet = decode(path.read_bytes())
        summaries = list(cuts_by_opening(packet))
        failed |= bool(packet["complete"] != packet["expected"] or packet["flags"] or any(r["flags"] for r in packet["rows"]))
        if mailbox := packet["mailbox"]:
            kind, value, lower, upper = mailbox["result"]
            failed |= kind not in (1, 3, 8) or not lower <= value <= upper
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, summaries=summaries)))
        else:
            print(f"{path}: {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}")
            for item in summaries:
                print(item)
    return bool(args.check and failed)


if __name__ == "__main__":
    raise SystemExit(main())
