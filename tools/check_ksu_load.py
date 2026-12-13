#!/usr/bin/env python3
"""Decode Accu64 #1529's KSU1 exception and TLB restoration witnesses."""

import argparse
import hashlib
import json
from pathlib import Path
import struct


HEADER = struct.Struct(">20I")
TLB = struct.Struct(">Q4I")
ARM = struct.Struct(">QIIQQ10I")
SIZE = HEADER.size + 5 * TLB.size + 2 * ARM.size


def decode(data):
    if len(data) != SIZE:
        raise ValueError(f"Expected {SIZE} KSU1 bytes, got {len(data)}")
    header = HEADER.unpack_from(data)
    if header[:3] != (0x4B535531, 1, 2) or header[5] != ARM.size:
        raise ValueError("Unrecognized KSU1 packet")
    names = ("version", "count", "complete", "flags", "stride", "mapped", "lw_pc",
             "data_address", "word", "sentinel", "slot", "status_before", "status_after",
             "epc_before", "epc_after", "word_after", "low_guard", "high_guard", "installed")
    result = dict(zip(names, header[1:]))
    result["sha256"] = hashlib.sha256(data).hexdigest()
    offset = HEADER.size
    for name in ("caller", "caller_after", "previous_entry", "active_entry", "restored_entry"):
        result[name] = dict(zip(("hi", "index", "mask", "even", "odd"), TLB.unpack_from(data, offset)))
        offset += TLB.size
    for name in ("kernel", "reserved"):
        (value, normal, status, fault_value, address, hits, cause, epc, fault_status, fault_normal,
         _, requested, returned, status_after, _) = ARM.unpack_from(data, offset)
        result[name] = dict(value=value, normal=normal, status=status, requested=requested,
                            returned=returned, status_after=status_after,
                            first=dict(hits=hits, cause=cause, exc_code=(cause >> 2) & 31,
                                       bd=bool(cause >> 31), epc=epc, badvaddr=address,
                                       value=fault_value, status=fault_status, normal=fault_normal))
        offset += ARM.size
    return result


def check(packet):
    kernel, reserved = packet["kernel"], packet["reserved"]
    fault = reserved["first"]
    status = packet["status_before"]
    expected_status = status & 0x24000000
    expected_map = dict(hi=0x04200000 | (packet["caller"]["hi"] & 0xFF), index=31,
                        mask=0, even=(0x1A4 << 6) | 0x1A, odd=0)
    saved, restored = packet["previous_entry"], packet["restored_entry"]
    normalized = dict(saved, hi=saved["hi"] & ~saved["mask"])
    checks = {
        "completion": (packet["complete"], packet["flags"], packet["installed"]) == (2, 0, 1),
        "addresses": (packet["mapped"], packet["lw_pc"], packet["data_address"], packet["slot"])
        == (0x04200000, 0x04200034, 0x801A5004, 31),
        "data and guards": (packet["word"], packet["word_after"], packet["sentinel"],
                            packet["low_guard"], packet["high_guard"])
        == (0x913B5EC7, 0x913B5EC7, 0x6754A219, 0x8C917DF4, 0x491ED27B),
        "cacheable TLB mapping": packet["active_entry"] == expected_map,
        "caller restoration": (status & 0x1E == 0 and status == packet["status_after"]
                               and packet["epc_before"] == packet["epc_after"]
                               and packet["caller"] == packet["caller_after"]
                               and restored in (saved, normalized)
                               and kernel["returned"] == reserved["returned"] == 1
                               and kernel["status_after"] == reserved["status_after"] == status & ~1),
        "kernel load": (kernel["requested"] == kernel["status"] == expected_status
                        and kernel["value"] == 0xFFFFFFFF913B5EC7
                        and kernel["normal"] == 1 and kernel["first"]["hits"] == 0),
        "reserved KSU data fault": (reserved["requested"] == expected_status | 0x18
                                    and fault["hits"] == 1 and fault["exc_code"] == 4 and not fault["bd"]
                                    and fault["epc"] == packet["lw_pc"]
                                    and fault["badvaddr"] & 0xFFFFFFFF == packet["data_address"]
                                    and fault["status"] == reserved["requested"] | 2
                                    and fault["value"] == reserved["value"] == packet["sentinel"]
                                    and fault["normal"] == reserved["normal"] == 0),
    }
    return [label for label, passed in checks.items() if not passed]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="RAW 1529 payload")
    parser.add_argument("--check", action="store_true", help="require the qualified exception and guards")
    args = parser.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(packet, indent=2))
    if args.check and (failures := check(packet)):
        parser.exit(1, "KSU1 check failed: " + ", ".join(failures) + "\n")


if __name__ == "__main__":
    main()
