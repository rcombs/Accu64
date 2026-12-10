#!/usr/bin/env python3
"""Decode Accu64 startup SI reset and read-only EEPROM timing scopes."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">12I")
SAVE_BYTES = 512
ROW = struct.Struct(">68I")
ROW_OFFSET = HEADER.size + 2 * SAVE_BYTES
RESET_GAPS = (0, 512, 8192, 16384, 30720, 49152)
EEPROM_GAPS = (0, 8192, 30720)
RESET_ARMS = tuple((gap, mode) for gap in RESET_GAPS for mode in range(2))
ABSENT_ARMS = RESET_ARMS + tuple((gap, 2) for gap in RESET_GAPS[-2:])
ABSENT_PORT = 3
PIF_HEADER = struct.Struct(">6I")


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def decode_sample(words):
    lo, hi, cursor, status, mi = words
    return dict(count=[lo, hi], cursor=cursor, status=status, mi=mi)


def decode_dma(words):
    return dict(issue=list(words[:2]), irq=list(words[2:4]), irq_mi=words[4],
                drain=decode_sample(words[5:10]), ack=list(words[10:12]),
                cleared=decode_sample(words[12:17]))


def expected_arm(ident, index, absent=False):
    if absent:
        arm = min(index, 2 * len(ABSENT_ARMS) - 1 - index)
        gap, mode = ABSENT_ARMS[arm]
        return index // len(ABSENT_ARMS), gap, mode, 0xff, 0
    eeprom = ident == 589
    gaps = EEPROM_GAPS if eeprom else RESET_GAPS
    per_group = 6 if eeprom else 1
    group = index // per_group
    modes = 4 if eeprom else 2
    arms = modes * len(gaps)
    arm = min(group, 2 * arms - 1 - group)
    block = 0x30 + index % per_group // 2 if eeprom else 0
    command = (4 if index % 2 else 0) if eeprom else 0xff
    return group // arms, gaps[arm // modes], arm % modes, command, block


def decode(raw):
    if len(raw) != ROW_OFFSET + 144 * ROW.size:
        raise ValueError("Invalid SIS1 packet size")
    magic, version, ready, ident, completed, planned, failed, tv, mask, present, tx, rx = HEADER.unpack_from(raw)
    if (magic, version, ready) != (0x53495331, 1, 1) or ident not in (557, 558, 589):
        raise ValueError("Invalid SIS1 packet header")
    absent = ident == 558 and planned == 2 * len(ABSENT_ARMS)
    if planned != (144 if ident == 589 else 2 * len(ABSENT_ARMS) if absent else 24) or completed > planned:
        raise ValueError("Invalid SIS1 visit count")

    trials = []
    for index in range(completed):
        offset = ROW_OFFSET + index * ROW.size
        w = ROW.unpack_from(raw, offset)
        visit, gap, mode, opcode, block, origin, errors = w[:7]
        if (visit, gap, mode, opcode, block) != expected_arm(ident, index, absent):
            raise ValueError(f"Invalid trial identity at row {index}")
        wr, rd = decode_dma(w[7:24]), decode_dma(w[24:41])
        row = dict(visit=visit, gap=gap, mode=mode, opcode=opcode, block=block, origin=origin,
                   failed=errors, wr=wr, rd=rd, pace=list(w[41:43]),
                   reply=raw[offset + 43 * 4:offset + 59 * 4].hex(), burst_seen=w[67])
        if rd["irq"][1]:
            row["intervals"] = {
                "wr_service": subtract(wr["irq"], wr["issue"]),
                "wr_ack": subtract(wr["ack"], wr["irq"]),
                "wait_to_rd": subtract(rd["issue"], wr["irq"]),
                "rd_service": subtract(rd["irq"], rd["issue"]),
                "rd_ack": subtract(rd["ack"], rd["irq"]),
                "wr_to_rd_irq": subtract(rd["irq"], wr["issue"]),
            }
        if row["burst_seen"]:
            row.update(bursts=[dict(last_old=w[59+i], first_new=[w[61+i], w[63+i]]) for i in range(2)],
                       split=list(w[65:67]) if w[66] else None)
        if absent:
            word_offset = offset + (43 + ABSENT_PORT * 2) * 4
            row["rd_header"] = struct.unpack_from(">I", raw, word_offset)[0]
            if mode == 2:
                slot = 2 * visit + RESET_GAPS.index(gap) - (len(RESET_GAPS) - 2)
                lo, hi, before, start, end, after = PIF_HEADER.unpack_from(raw, HEADER.size + slot * PIF_HEADER.size)
                row["pif_header"] = dict(before=dict(count=[lo, hi], word=before),
                                         after=dict(count=[start, end], word=after))
        if ident == 589:
            row.update(paced=bool(mode & 1), padded_read=bool(mode & 2))
        if ident == 589 and opcode and w[42] and index % 6 != 5 and index + 1 < completed:
            next_origin = ROW.unpack_from(raw, offset + ROW.size)[5]
            next_wr = ROW.unpack_from(raw, offset + ROW.size)[7:9]
            separation = (next_origin - origin) & 0xffffffff
            row["ack_to_next_wr"] = subtract([separation + n for n in next_wr], rd["ack"])
        trials.append(row)
    report = dict(id=ident, sha256=sha256(raw).hexdigest(), planned=planned, completed=completed,
                  failed=failed, tv=tv, addressed=mask, present=present, tx=tx, rx=rx, trials=trials)
    if absent:
        report["absent_port"] = ABSENT_PORT + 1
    if ident == 589:
        report["save"] = {label: sha256(raw[start:start + SAVE_BYTES]).hexdigest()
                          for label, start in (("before", HEADER.size), ("after", HEADER.size + SAVE_BYTES))}
    return report


def key(row):
    return row["visit"], row["gap"], row["mode"], row["opcode"], row["block"]


def compare(row, peer):
    return dict(arm=key(row), peer=key(peer), failed=[row["failed"], peer["failed"]],
                signed={name: subtract(a, peer["intervals"][name])
                        for name, a in row["intervals"].items()},
                actual_gaps=[v["intervals"]["wait_to_rd"] for v in (row, peer)],
                ack_to_next_wr=[v.get("ack_to_next_wr") for v in (row, peer)])


def pairs(report):
    rows = {key(r): r for r in report["trials"] if "intervals" in r}
    eeprom = report["id"] == 589
    results = {"gap_minus_zero": [], "paced_minus_unpaced" if eeprom else "burst_minus_irq_only": []}
    if eeprom:
        results["read_pad_minus_unpadded"] = []
    if "absent_port" in report:
        results["header_probe_minus_irq_only"] = []
    for (visit, gap, mode, opcode, block), row in rows.items():
        if gap and (peer := rows.get((visit, 0, mode, opcode, block))):
            results["gap_minus_zero"].append(compare(row, peer))
        if mode & 1 and (peer := rows.get((visit, gap, mode & ~1, opcode, block))):
            results["paced_minus_unpaced" if eeprom else "burst_minus_irq_only"].append(compare(row, peer))
        if eeprom and mode & 2 and (peer := rows.get((visit, gap, mode & ~2, opcode, block))):
            results["read_pad_minus_unpadded"].append(compare(row, peer))
        if not eeprom and mode == 2 and (peer := rows.get((visit, gap, 0, opcode, block))):
            results["header_probe_minus_irq_only"].append(compare(row, peer))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["pairs"] = pairs(report)
    report["references"] = {}
    for path in args.reference:
        other = decode(path.read_bytes())
        if other["id"] != report["id"]:
            parser.error("reference must have the same test ID")
        peers = {key(r): r for r in other["trials"] if "intervals" in r}
        report["references"][other["sha256"]] = [
            compare(r, peers[key(r)]) for r in report["trials"] if "intervals" in r and key(r) in peers
        ]
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"#{report['id']} {report['completed']}/{report['planned']} transactions, failures {report['failed']:#x}")
    return bool(report["failed"] or report["completed"] != report["planned"])


if __name__ == "__main__":
    raise SystemExit(main())
