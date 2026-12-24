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


HEADERS = {1: Struct(">40I"), 2: Struct(">41I"), 3: Struct(">41I")}
CALIBRATION = Struct(">48I")
ROW = Struct(">55I")
PORTS = ("dry", "MI_VERSION", "PI_STATUS", "VI_CURRENT")
EXTERNAL_PORTS = PORTS + ("SP_STATUS", "DPC_CLOCK")
RAM_PORTS = ("dry", "KSEG1 RAM", "clean KSEG0 miss", "hot KSEG0 hit")
RAM_OPENS = tuple(range(2320, 2343))
RAM_COMPACT_OPENS = (2321, 2322, 2324, 2325, 2338, 2339, 2340, 2341)
EXTERNAL_OPENS = tuple(range(2330, 2343))
COMPACT_OPENS = (2328, 2333, 2336, 2339)
TIMING_FLAG = 128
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


def ram_first_pending(port, opening):
    if port in RAM_PORTS[1:3] and 2322 <= opening < 2339:
        return 4633 + opening - 2322 + 1 + (opening % 3 == 0)
    return 4633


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
    ram_scope = profile in (12, 13)
    ram = version == 3
    if (magic != 0x50444331 or stride != ROW.size or profile not in (0, 7, 8, 9, 10, 11, 12, 13)
            or (ram_scope and not ram) or (ram and not (ram_scope or profile == 0))):
        raise ValueError("Unknown PDC1 packet layout")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("PDC1 mailbox profile mismatch")
    origin, cut_pc, first, step, cuts = h[35:40]
    compact = profile == 0
    external = compact or profile >= 10
    if ram_scope:
        schedule = []
    elif compact:
        schedule = [(0, opening, slot, port, False) for opening in COMPACT_OPENS
                    for port in EXTERNAL_PORTS for slot in range(3)]
    else:
        opens = EXTERNAL_OPENS if external else PAUSE_OPENS if profile == 9 else STOCK_OPENS
        ports = EXTERNAL_PORTS if external else PORTS
        deadlines = [first + step * slot for slot in range(cuts)] + ([0] if external else [])
        order = [(opening, cut, port) for opening in opens for cut in deadlines for port in ports]
        visits = (0, 1) if profile == 9 else (int(profile in (8, 11)),)
        schedule = [(visit, *cell, False) for visit in visits for cell in (reversed(order) if visit else order)]
    if ram:
        opens = RAM_COMPACT_OPENS if compact else RAM_OPENS
        ram_order = [(opening, cut, port) for opening in opens for port in RAM_PORTS
                     for cut in (0, ram_first_pending(port, opening) - 1, ram_first_pending(port, opening))]
        schedule.extend((int(profile == 13), *cell, True)
                        for cell in (reversed(ram_order) if profile == 13 else ram_order))
    if expected != len(schedule) or complete > expected or len(raw) != packet_start + complete * stride:
        raise ValueError("Invalid PDC1 schedule or payload size")
    calibration = [decode_row(w) for w in CALIBRATION.iter_unpack(raw[header.size:packet_start])] if origin < 3 else []
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[packet_start:])):
        visit, opening, deadline, port, ram_observer = schedule[i]
        fields = words[:46] + (0, 0) if ram_observer else words[:48]
        r = decode_row(fields, command_ports=external)
        stamps = words[48:52]
        cause, cut, paused_ri = words[52:55]
        valid = (words[0], r["pad"] + 13, r["port"]) == (visit, opening, port) and r["active"] == bool(deadline)
        if ram_observer:
            valid &= cut == deadline
        elif compact and deadline:
            valid &= first <= cut < first + cuts * step and (deadline == 1 or cut == rows[-1]["cut"] + step)
        else:
            valid &= cut == deadline
        if not valid:
            raise ValueError(f"Unexpected PDC1 visit at row {i}")
        read_phase = (r["read_open_cycles"] + 1) % 3
        nominal = 3 if r["port"] == "dry" else (PARKED_MI if r["port"] == "MI_VERSION" else PARKED_PI)[read_phase]
        r.update(visit=words[0], cut=cut, cause_stamps=stamps, cut_cause=cause, paused_ri=paused_ri,
                 actual_cut=cause_opening(stamps, r["launch_stamps"]) if r["active"] else None,
                 extra_read=r["read_cycles"] - nominal)
        if ram_observer:
            r["ram_observer"] = True
            r["observer_tags"] = words[46:48]
        rows.append(r)
    if external:
        idle = {(r["visit"], r["read_open_cycles"], r["port"], r.get("ram_observer", False)): r["read_cycles"]
                for r in rows if not r["active"] and not r["flags"] & ~TIMING_FLAG}
        for r in rows:
            baseline = idle.get((r["visit"], r["read_open_cycles"], r["port"], r.get("ram_observer", False)))
            r["parked_read_cycles"] = baseline
            r["extra_read"] = r["read_cycles"] - baseline if baseline is not None else None
    return dict(mailbox=mailbox, version=version, profile=profile, complete=complete, expected=expected, flags=flags,
                elapsed=elapsed, origin=origin, cut_pc=cut_pc, source=h[9], dest=h[10], prime=h[11],
                offer_pc=h[14], poll_pc=h[15], read_pc=h[31], domain=h[18:22], started=h[40] if version >= 2 else None,
                calibration=calibration, rows=rows)


def cuts_by_opening(packet):
    groups = defaultdict(list)
    for row in packet["rows"]:
        if not row["flags"] & ~TIMING_FLAG and row["actual_cut"] is not None:
            groups[row["visit"], row["read_open_cycles"], row["port"], row.get("ram_observer", False)].append(row)

    results = {}
    for key, rows in groups.items():
        last = max((r["actual_cut"] for r in rows if not r["cut_cause"] & IP2), default=None)
        first = min((r["actual_cut"] for r in rows if r["cut_cause"] & IP2), default=None)
        baselines = {r.get("parked_read_cycles") for r in rows}
        extra = {r["extra_read"] for r in rows if r["extra_read"] is not None}
        results[key] = dict(visit=key[0], opening=key[1], port=key[2], last_clear=last, first_set=first,
                            cut_count=len(rows), read_cycles=sorted({r["read_cycles"] for r in rows}),
                            parked_read_cycles=next(iter(baselines)) if len(baselines) == 1 else None,
                            extra_read=sorted(extra),
                            split=last is not None and first is not None and last >= first)
    for (visit, opening, port, ram_observer), item in sorted(results.items()):
        if ram_observer:
            item["ram_observer"] = True
        dry = results.get((visit, opening, "dry", ram_observer))
        if dry and item["last_clear"] is not None and item["first_set"] is not None:
            if (item["last_clear"] + 1 == item["first_set"] and dry["last_clear"] is not None
                    and dry["last_clear"] + 1 == dry["first_set"] and len(item["extra_read"]) == 1
                    and item["extra_read"][0] is not None):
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
