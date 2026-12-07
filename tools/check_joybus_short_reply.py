#!/usr/bin/env python3
"""Verify the Accu64 four-port short READ probe and report bracketed SI timing."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">8I")
ROW = struct.Struct(">15I64s")
MAGIC = 0x4a535231
SIZE = HEADER.size + 6 * ROW.size
OPERATIONS = ("info_write", "info_read", "read_write", "seed", "shared_short", "target")
WORDS = (
    (0x00000321, 0x00000732, 0x00000b43, 0x00000f54),
    (0x00001231, 0x00001742, 0x00001b53, 0x00001f64),
    (0x000021a1, 0x000026b2, 0x00002bc3, 0x00002ed4),
)
NEED_FOUR_PADS = 4
# Direct SC64, two independent boots per width with the supplied tape.
MI_SI_BANDS = {7: [63624, 63680], 15: [66143, 66215]}


def movie():
    """All arms transmit the same literal input reports at the board."""
    header = bytearray(1024)
    header[:4] = b"M64\x1a"
    struct.pack_into("<I", header, 4, 3)
    struct.pack_into("<I", header, 12, 8)
    struct.pack_into("<BB", header, 20, 60, 4)
    struct.pack_into("<I", header, 24, 8 * 4)
    struct.pack_into("<H", header, 28, 2)
    struct.pack_into("<I", header, 32, 15)
    return bytes(header) + b"".join(struct.pack(">4I", *words) for words in WORDS) + bytes(5 * 16)


def delta(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def comparison(measured, hardware):
    error = delta(measured, hardware)
    return dict(measured=measured, hardware=hardware, signed_error=error,
                overlaps=error[0] <= 0 <= error[1])


def command_packet(command):
    response_size = 4 if command else 3
    rows = [bytes([0xff, 1, response_size, command, 0xad, 0xb0, 0xb3,
                   0x91 + port if command else 0xff]) for port in range(4)]
    return b"".join(rows) + b"\xfe" + bytes(30) + b"\x01"


def readback(history, words, short_mask):
    result = bytearray(history)
    for port, word in enumerate(words):
        base = 8 * port
        width = 3 if short_mask & (1 << port) else 4
        result[base + 2] = 0x44 if width == 3 else 4
        result[base + 4:base + 4 + width] = word.to_bytes(4, "big")[:width]
    result[-1] = 0
    return bytes(result)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    magic, version, ready, outcome, connected, unsupported, operations, tv = HEADER.unpack_from(raw)
    if (magic, version, ready) != (MAGIC, 1, 1) or operations > len(OPERATIONS):
        raise ValueError("Invalid short-reply report header")
    rows = {}
    for name, words in zip(OPERATIONS[:operations], ROW.iter_unpack(raw[HEADER.size:])):
        address, il, ih, bl, bh, ql, qh, ss, ms, fs, fm, cursor, sa, ma, guards, data = words
        issue = [il, ih]
        rows[name] = dict(address=address, issue=issue, busy_samples=[bl, bh], mi_samples=[ql, qh],
                          busy_clear=delta([bl, bh], issue), raw_mi_si=delta([ql, qh], issue),
                          busy_observed=bl > ih,
                          pre_status=ss, pre_mi=ms, final_status=fs, final_mi=fm, cursor=cursor,
                          ack_status=sa, ack_mi=ma, bad_guards=guards, pif=data.hex())
    return dict(packet_sha256=sha256(raw).hexdigest(), outcome=outcome, connected=connected,
                unsupported=unsupported, tv=tv, operations=rows)


def info_matches(report, row):
    data = bytes.fromhex(row["pif"])
    expected = bytearray(command_packet(0))
    expected[-1] = 0
    connected, unsupported = 0, 0
    for port in range(4):
        base = 8 * port
        flag = data[base + 2]
        if flag == 3:
            connected |= 1 << port
            if data[base + 4:base + 6] != b"\x05\x00":
                unsupported |= 1 << port
            expected[base + 4:base + 7] = data[base + 4:base + 7]
        elif flag == 0x83:
            expected[base + 2] = flag
        else:
            return False
    return (data == expected and connected == report["connected"]
            and unsupported == report["unsupported"])


def check(report, mask=None):
    errors = []
    rows = report["operations"]
    for name, row in rows.items():
        if (not 0 < row["issue"][1] < 1000 or row["issue"][0] != 0
                or not 0 <= row["busy_samples"][0] <= row["busy_samples"][1] < 141000
                or not 0 <= row["mi_samples"][0] <= row["mi_samples"][1] < 141000
                or not row["busy_samples"][1] or not row["mi_samples"][1]
                or row["address"] & 63 or row["cursor"] != row["address"] + 56
                or row["bad_guards"] or row["pre_status"] & 0x1003 or row["pre_mi"] & 2
                or row["final_status"] & 0x100b != 0x1000 or not row["final_mi"] & 2
                or row["ack_status"] & 0x100b or row["ack_mi"] & 2):
            errors.append(f"{name}: SI issue, completion, ACK, cursor or guards")
    if "info_write" in rows and bytes.fromhex(rows["info_write"]["pif"]) != command_packet(0):
        errors.append("INFO command buffer changed on WR64B")
    if "info_read" not in rows or not info_matches(report, rows["info_read"]):
        errors.append("INFO response, detected controller mask or PIF guards")
    if report["outcome"] == NEED_FOUR_PADS and tuple(rows) == OPERATIONS[:2]:
        if mask is not None:
            errors.append("The programmed four-port replay needs four detected standard controllers")
        return "controllers", errors
    if (report["outcome"] != 0 or tuple(rows) != OPERATIONS or report["connected"] != 15
            or report["unsupported"]):
        return "incomplete", errors + ["Incomplete four-port probe"]
    base = command_packet(1)
    if bytes.fromhex(rows["read_write"]["pif"]) != base:
        errors.append("READ command buffer changed on WR64B")
    if mask is None:
        if all(bytes.fromhex(rows["target"]["pif"])[2 + 8 * port] == 4 for port in range(4)):
            return "width stimulus", errors
        mask = sum((bytes.fromhex(rows["target"]["pif"])[2 + 8 * port] == 0x44) << port for port in range(4))
    if mask not in (7, 15):
        return "incomplete", errors + ["Unrecognized target width pattern"]
    for name, words, short in zip(OPERATIONS[-3:], WORDS, (0, 4, mask), strict=True):
        base = readback(base, words, short)
        if bytes.fromhex(rows[name]["pif"]) != base:
            errors.append(f"{name}: transmitted bytes, RX flags, retained fourth bytes or PIF guards")
    return mask, errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--mask", type=int, choices=(7, 15), help="require the programmed four-port replay")
    parser.add_argument("--pair", type=Path, help="compare with the opposite width on the same ROM and tape")
    parser.add_argument("--check", action="store_true", help="require valid SI state and complete reply words")
    parser.add_argument("--check-timing", action="store_true", help="require overlap with qualified N64 timing")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        other = decode(args.pair.read_bytes()) if args.pair else None
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    report["arm"], report["issues"] = check(report, args.mask)
    reports = {report["arm"]: report}
    if other is not None:
        other["arm"], other["issues"] = check(other)
        if {report["arm"], other["arm"]} != {7, 15}:
            parser.exit(1, "A comparison requires one valid width schedule of each kind\n")
        reports[other["arm"]] = other
        report["pair"] = other
    for arm, row in reports.items():
        if arm in MI_SI_BANDS:
            row["raw_mi_si_comparison"] = comparison(row["operations"]["target"]["raw_mi_si"], MI_SI_BANDS[arm])
    if other is not None:
        pair = delta(reports[15]["operations"]["target"]["raw_mi_si"],
                     reports[7]["operations"]["target"]["raw_mi_si"])
        report["four_minus_three_mi_si"] = comparison(pair, delta(MI_SI_BANDS[15], MI_SI_BANDS[7]))
    print(json.dumps(report, indent=2))
    if (args.check or args.check_timing) and any(row["issues"] for row in reports.values()):
        parser.exit(1)
    if args.check_timing and (
        any(not row.get("raw_mi_si_comparison", {}).get("overlaps") for row in reports.values())
        or other is not None and not report["four_minus_three_mi_si"]["overlaps"]
    ):
        parser.exit(1)


if __name__ == "__main__":
    main()
