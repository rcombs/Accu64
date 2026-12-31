#!/usr/bin/env python3
"""Decode MIT1 Default rows and the guest verdict for each component."""

import argparse
import json
from pathlib import Path
from struct import Struct, error as StructError

from check_mi_instruction_demand import decode_packet as decode_demand
from check_mi_store_train import decode_packet as decode_train
from check_sp_mode_operand import decode as decode_operand
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s6I")
PART = Struct(">IIiii")
PARTS = 3
PAYLOAD = HEADER.size + PARTS * PART.size


def decode(raw):
    magic, version, test_id, count, flags, active_mi, restored_mi = HEADER.unpack_from(raw)
    if (magic, version) != (b"MIT1", 1) or count > PARTS or len(raw) < PAYLOAD:
        raise ValueError("invalid MIT1 header")
    parts = []
    offset = PAYLOAD
    for index in range(PARTS):
        size, kind, observed, lower, upper = PART.unpack_from(raw, HEADER.size + index * PART.size)
        if index >= count:
            if any((size, kind, observed, lower, upper)):
                raise ValueError("unused MIT1 component has data")
            continue
        if size < 4 or offset + size > len(raw):
            raise ValueError("invalid MIT1 component size")
        data = raw[offset:offset + size]
        name = data[:4]
        if name == b"MOP1":
            report = decode_operand(data, family=True)
        elif name == b"MFD1":
            report = decode_demand(data, family=True)
        elif name in (b"MLW1", b"MWD1"):
            report = decode_train(data)
        else:
            raise ValueError("unknown MIT1 component")
        parts.append(dict(magic=name.decode("ascii"), result=[kind, observed, lower, upper], **report))
        offset += size
    if offset != len(raw):
        raise ValueError("extra data after MIT1 components")
    return dict(id=test_id, flags=flags, active_mi=active_mi, restored_mi=restored_mi, parts=parts)


def read(path):
    raw = path.read_bytes()
    mailbox = None
    if not raw.startswith(b"MIT1"):
        mailbox, raw = decode_mailbox(raw)
    report = decode(raw)
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (report["id"], 0, 0):
        raise ValueError("unexpected MIT1 mailbox selection")
    return dict(path=str(path), mailbox=mailbox, **report)


def passed(result):
    kind, value, lower, upper = result
    return kind == 8 and lower <= value <= upper


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete passing guest components")
    args = parser.parse_args()
    try:
        reports = [read(path) for path in args.packets]
        if args.check:
            for report in reports:
                if report["flags"] or not report["parts"]:
                    raise ValueError(f'{report["path"]}: row failed in the ROM')
                if report["mailbox"]:
                    kind, *words = report["mailbox"]["result"]
                    if not passed((kind, *(word ^ 0x80000000 for word in words))):
                        raise ValueError(f'{report["path"]}: mailbox verdict failed')
                for part in report["parts"]:
                    if (part["visits"] != part["expected"] or part["flags"] or
                            not passed(part["result"])):
                        raise ValueError(f'{report["path"]}: {part["magic"]} did not pass in the ROM')
    except (OSError, ValueError, KeyError, StructError) as error:
        parser.error(str(error))
    print(json.dumps(reports, indent=2))


if __name__ == "__main__":
    main()
