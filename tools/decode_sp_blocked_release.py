#!/usr/bin/env python3
"""Decode the SBR1 fixed-issue CPU load and autonomous RSP witnesses."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_dpc_clock_epoch import exact
from check_pi_read_admission import passing_result
from raw_text import unwrap
from scope_mailbox import decode

HEADER = Struct(">4s15I")
ROWS = {1: Struct(">8B33I"), 2: Struct(">8B34I"), 3: Struct(">8B34I"), 4: Struct(">8B34I")}
HEADER_KEYS = (
    "magic", "version", "stride", "count", "expected", "profile", "origin", "flags",
    "elapsed", "source", "dest", "release_pc", "load_pc", "imem", "dma_slot", "tail",
)
TARGETS = ("sham", "dmem", "imem", "sp-status", "mi-version", "dpc-end", "sp-set-signal")
PROBES = ("none", "publish", "busy", "sp-clear-signal", "read-end")
LENGTHS = (0, 136, 256)
SRS_LENGTHS = {3: (*LENGTHS, 512), 4: (*LENGTHS, 448)}
COUNT_MASK = (1 << 32) - 1


def parse(data):
    data = unwrap(data)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SBR1 header")
    header = dict(zip(HEADER_KEYS, HEADER.unpack_from(data), strict=True))
    layout = ROWS.get(header["version"])
    residues = header["magic"] == b"SRS1"
    if (header["magic"] not in (b"SBR1", b"SRS1") or not layout or header["stride"] != layout.size
            or (residues and header["version"] not in SRS_LENGTHS) or (not residues and header["version"] == 4)):
        raise ValueError("unsupported SBR1 header")
    if len(data) != HEADER.size + header["count"] * layout.size:
        raise ValueError("incorrect SBR1 packet size")
    if mailbox and (mailbox["id"], mailbox["parameter"]) != (4133 if residues else 4125, header["profile"]):
        raise ValueError("SBR1 header disagrees with mailbox selection")
    header["magic"] = header["magic"].decode("ascii")
    lengths = SRS_LENGTHS[header["version"]] if residues else LENGTHS
    rows = []
    for row in layout.iter_unpack(data[HEADER.size:]):
        length, target, probe, slot, phase, advance, initial_signal, extra, flags = row[:9]
        tap_slot = extra if header["version"] >= 3 else 0
        command_control = not residues and header["profile"] in (7, 8)
        if (length >= len(lengths) or target >= len(TARGETS) or probe >= len(PROBES)
                or phase >= 6 or initial_signal > 1 or tap_slot >= header["tail"]):
            raise ValueError("invalid SBR1 visit identity")
        bank, ri, prime = row[9:11], row[11:13], row[13:16]
        release, released = row[16:19], row[19]
        start, close = row[20:23], row[23:26]
        value, irq = row[26], row[27:29]
        final_ri, sp, dram_before, dram_after, local_after = row[29:34]
        status, dp_start, dp_end, current, tap, dp_clock, rsp_pc = row[34:41]
        dp_reference = row[41] if len(row) > 41 else None
        dp_elapsed = (dp_clock - dp_reference) & 0xffffff if dp_reference is not None else None
        # The last pre-access Count is followed by one NOP, BNZL and LW.
        issue = exact(release, 2, start, 2) + 3
        window = exact(start, 2, close)
        irq_window = [2 * ((stamp - release[2]) & COUNT_MASK) for stamp in irq]
        rows.append(dict(
            length=lengths[length], target=TARGETS[target], probe=PROBES[probe],
            slot=slot, advance=advance, phase=phase, initial_signal=initial_signal,
            command_control=command_control, tap_slot=tap_slot, flags=flags, bank=bank, ri=ri, prime=prime,
            release=release, released=released, start=start, close=close, irq=irq,
            issue_clocks=issue, window_clocks=window, irq_window_clocks=irq_window,
            value=value, final_ri=final_ri, sp=sp, dram_before=dram_before, dram_after=dram_after,
            local_after=local_after, status=status, dp_start=dp_start, dp_end=dp_end,
            current=current, tap=tap, dp_clock=dp_clock, rsp_pc=rsp_pc,
            dp_reference=dp_reference, dp_elapsed=dp_elapsed,
        ))
    return header, rows, mailbox


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        header, rows, mailbox = parse(args.packet.read_bytes())
        print(json.dumps(dict(header=header, rows=rows, mailbox=mailbox), indent=2))
        if args.check and (not rows or len(rows) != header["expected"] or header["flags"]
                           or not passing_result(mailbox) or any(row["flags"] for row in rows)):
            raise ValueError("SBR1 scope failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
