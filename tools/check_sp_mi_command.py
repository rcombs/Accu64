#!/usr/bin/env python3
"""Decode MIC1 and compare only paired command, client and RI phases."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER_FIELDS = (
    "magic version stride profile count complete flags elapsed cpu launch_pc command_pc fill_pc "
    "rsp_offer_pc source fill sink pi_cart dp_list initial_mode restored_mode"
).split()
ROW_FIELDS = (
    "client live arm readback calibrate consume flags bank command_age fill_age launch_addr launch_value "
    "command_addr command mode_addr fill_addr sink_addr edge_lo edge_hi ri_edge release_lo release_hi "
    "issue_lo issue_hi drain fill_lo fill_hi irq_lo irq_hi endpoint latch cause ordered fill_return fill_word mode_after ri_after "
    "width vi_control mi ack progress status fill_bytes sink_bytes guard_errors"
).split()
HEADER = Struct(f">{len(HEADER_FIELDS)}I")
ROWS = {
    3: ROW_FIELDS,
    4: ROW_FIELDS + "first last expected_first expected_last irq_mask".split(),
}
CLIENTS = ("SP", "PI", "DP")
ARMS = ("sham", "MI_MASK", "inert MODE", "VI_WIDTH", "repeat 0", "repeat 7",
        "repeat 15", "repeat 63", "repeat 127")


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != 2679 or mailbox["raw_magic"] != "MIC1":
            raise ValueError("Expected a MIC1 mailbox for test 2679")
    if len(data) < HEADER.size:
        raise ValueError("Truncated MIC1 header")
    packet = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    fields = ROWS.get(packet["version"])
    if packet["magic"] != 0x4d494331 or fields is None or packet["stride"] != 4 * len(fields):
        raise ValueError("Invalid MIC1 layout")
    layout = Struct(f">{len(fields)}I")
    if (packet["complete"] > packet["count"] or
            len(data) != HEADER.size + packet["complete"] * layout.size):
        raise ValueError("Invalid MIC1 packet length")
    packet["rows"] = [dict(zip(fields, row, strict=True))
                      for row in layout.iter_unpack(data[HEADER.size:])]
    return packet


def elapsed(end, start):
    return (end - start + 0x80000000) % 0x100000000 - 0x80000000


def aperture(row, name):
    if name == "irq" and not row["cause"] & 0x400:
        return None
    return (elapsed(row[name + "_lo"], row["release_hi"]),
            elapsed(row[name + "_hi"], row["release_lo"]))


def difference(first, second):
    if first is None or second is None:
        return None
    return first[0] - second[1], first[1] - second[0]


def release_phase(row):
    return (elapsed(row["release_lo"], row["edge_hi"]),
            elapsed(row["release_hi"], row["edge_lo"]))


def overlaps(first, second):
    return max(first[0], second[0]) <= min(first[1], second[1])


def compare(packet):
    cohorts = {}
    for row in packet["rows"]:
        key = tuple(row[name] for name in ("client", "bank", "command_age", "readback", "consume"))
        cohorts.setdefault(key, {})[row["live"], row["arm"]] = row
    for (client, bank, age, readback, consume), rows in sorted(cohorts.items()):
        for (live, arm), row in sorted(rows.items()):
            anchor = rows.get((live, 0))
            quiet = rows.get((0, arm))
            quiet_sham = rows.get((0, 0))
            if anchor is None or quiet is None or quiet_sham is None:
                continue
            # Keep the bank, requested age and readback class in every row.
            # The raw RI edge values and actual per-visit launch/offer
            # brackets remain available for finer matching.
            rcp = aperture(row, "irq")
            over_sham = difference(rcp, aperture(anchor, "irq"))
            quiet_over_sham = difference(aperture(quiet, "irq"), aperture(quiet_sham, "irq"))
            yield dict(client=CLIENTS[client], bank=bool(bank), command_age=age, readback=readback,
                       consume=bool(consume), live=bool(live), arm=ARMS[arm], flags=row["flags"],
                       issue=aperture(row, "issue"), fill=aperture(row, "fill"),
                       release_phase=release_phase(row),
                       release_vs_sham=difference(release_phase(row), release_phase(anchor)),
                       release_overlaps_sham=overlaps(release_phase(row), release_phase(anchor)),
                       fill_bytes=row["fill_bytes"], sink_bytes=row["sink_bytes"],
                       irq=rcp, irq_vs_sham=over_sham,
                       irq_interaction=difference(over_sham, quiet_over_sham) if live else None,
                       irq_vs_dry=difference(rcp, aperture(quiet, "irq")) if live else None,
                       issue_width=elapsed(row["issue_hi"], row["issue_lo"]),
                       issue_width_vs_sham=elapsed(row["issue_hi"], row["issue_lo"]) -
                                           elapsed(anchor["issue_hi"], anchor["issue_lo"]),
                       issue_width_live_minus_dry=elapsed(row["issue_hi"], row["issue_lo"]) -
                                                  elapsed(quiet["issue_hi"], quiet["issue_lo"]) if live else None,
                       fill_issue_width=elapsed(row["fill_hi"], row["fill_lo"]),
                       ordered_value=row["ordered"],
                       fill_return_vs_issue=elapsed(row["fill_return"], row["fill_hi"]),
                       fill_word=row["fill_word"],
                       ordered_vs_issue=elapsed(row["drain"], row["issue_hi"]),
                       ordered_vs_sham=elapsed(row["drain"], row["issue_hi"]) -
                                       elapsed(anchor["drain"], anchor["issue_hi"]))


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true", help="Print raw rows and signed paired observations")
    parser.add_argument("--check", action="store_true", help="Require the guest verdict and every expected row")
    args = parser.parse_args()
    clean = True
    for path in args.packet:
        packet = decode(path.read_bytes())
        contrasts = list(compare(packet))
        clean &= not packet["flags"] and packet["complete"] == packet["count"] and bool(packet["complete"])
        if args.json:
            print(json.dumps(dict(path=str(path), **packet, contrasts=contrasts)))
            continue
        print(f"{path}: {packet['complete']}/{packet['count']} flags={packet['flags']:#x} "
              f"{packet['elapsed'] / 46875:.3f} ms")
        for index, row in enumerate(packet["rows"]):
            if row["flags"]:
                print(f"  row {index}: {CLIENTS[row['client']]} {ARMS[row['arm']]} flags={row['flags']:#x} "
                      f"MODE={row['mode_after']:#x} latch={row['latch']:#x} "
                      f"IRQ={aperture(row, 'irq')} progress={row['progress']:#x} "
                      f"fill/sink={row['fill_bytes']}/{row['sink_bytes']} guards={row['guard_errors']}")
    return int(args.check and not clean)


if __name__ == "__main__":
    raise SystemExit(main())
