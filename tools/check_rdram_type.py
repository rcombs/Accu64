#!/usr/bin/env python3
"""Check RDRAM TYPE observations for the measured TAS-Mini NEC setup."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re

if __package__:
    from . import check_rdram_mode_auto as mode
    from . import check_text
else:
    import check_rdram_mode_auto as mode
    import check_text

PROFILE = "tas-mini-sc64-nec-expansion"
TYPE = 0xB4190010
MANUFACTURER = 0x00000500
MEMORY = 0x800000
FIRST = 0xA3F00000
BROADCAST = 0xA3F80000
CACHED = 0x83F00000
IDS = frozenset(("1244", "1278", "1279", "1281"))
WORD = re.compile(r"[0-9a-fA-F]{8}")


def hex_word(word):
    return f"{word:08X}"


def sample(access, address, value, **context):
    return dict(access=access, address=hex_word(address), actual=hex_word(value),
                expected=hex_word(TYPE), xor=hex_word(value ^ TYPE), match=value == TYPE, **context)


def memory_map(text, generation):
    reports = [rows for g, rows in check_text.batches(text) if g == generation]
    if len(reports) != 1:
        raise ValueError(f"Expected one complete generation {generation}")
    rows = reports[0]
    if rows.get(160, ())[:2] != ("OBSERVED", (MEMORY, 0, 0)):
        raise ValueError("Expected the observed 8 MiB memory size in #160")
    if any(rows.get(test_id, ("",))[0] != "OBSERVED" for test_id in (1244, 1279)) or any(
            rows.get(test_id, ("",))[0] not in ("MATCH", "DIFFERENT") for test_id in (1278, 1281)):
        raise ValueError("Expected completed memory-map results for all four TYPE paths")

    details = {}
    active = False
    for line in text.splitlines():
        line = line.strip()
        start = check_text.BEGIN.fullmatch(line)
        if start:
            active = int(start[1]) == generation
            details.clear()
        elif active and check_text.END.fullmatch(line):
            break
        elif active:
            fields = line.split()
            if len(fields) < 3 or fields[:2] != ["ACCU64/1", "MEMMAP"] or fields[2] not in IDS:
                continue
            if len(fields) != 7 or any(not WORD.fullmatch(word) for word in fields[3:]):
                raise ValueError(f"Malformed MEMMAP record for #{fields[2]}")
            address, before, operand, after = (int(word, 16) for word in fields[3:])
            key = (int(fields[2]), address)
            if key in details:
                raise ValueError(f"Duplicate MEMMAP record for #{key[0]} at {address:08X}")
            details[key] = before, operand, after

    addresses = {(1244, FIRST + offset) for offset in range(0, 0x28, 4)}
    addresses.update(((1278, BROADCAST), (1279, BROADCAST), (1281, CACHED)))
    if details.keys() != addresses or rows[1244][1] != (10, 0, 0):
        raise ValueError("Incomplete or unexpected MEMMAP detail addresses")
    if any(record[:2] != (0, 0) for (test_id, _), record in details.items() if test_id == 1244):
        raise ValueError("Unexpected operands on #1244 register reads")

    device = details[1244, FIRST + 4][2]
    manufacturer = details[1244, FIRST + 0x24][2]
    if (device, manufacturer) != (0, MANUFACTURER):
        raise ValueError(f"Unqualified first device ID/manufacturer {device:08X}/{manufacturer:08X}")
    unicast = details[1244, FIRST][2]
    before_write, store, after_write = details[1278, BROADCAST]
    before_read, read_operand, broadcast = details[1279, BROADCAST]
    uncached, cache_operand, cached = details[1281, CACHED]
    if (store, read_operand, cache_operand) != (0x13579BE0, 0, 0):
        raise ValueError("Unexpected broadcast store tag or read operand")
    if (rows[1278][1][:2] != (after_write, before_write)
            or rows[1279][1] != (broadcast, 0, 0)
            or rows[1281][1][:2] != (cached, uncached)):
        raise ValueError("MEMMAP samples disagree with the result rows")

    readings = [
        sample("defined_unicast", FIRST, unicast, test_id=1244),
        sample("before_broadcast_write", FIRST, before_write, test_id=1278),
        sample("after_broadcast_write", FIRST, after_write, test_id=1278),
        sample("before_broadcast_read", FIRST, before_read, test_id=1279),
        sample("broadcast_read", BROADCAST, broadcast, test_id=1279),
        sample("uncached_control", FIRST, uncached, test_id=1281),
        sample("cached_read", CACHED, cached, test_id=1281),
    ]
    return dict(input="memory-map", generation=generation, memory_bytes=MEMORY,
                device_id=hex_word(device), manufacturer=hex_word(manufacturer),
                broadcast_store=dict(address=hex_word(BROADCAST), operand=hex_word(store)),
                observations=readings)


def gated_unicast(raw):
    report = mode.decode(raw)
    if (report["version"], report["size"], report["installed"], report["tested"]) != (3, MEMORY, 15, 4):
        raise ValueError("Expected four selectors in the 8 MiB gated MODE schedule")
    errors = mode.functional(report)
    if errors:
        raise ValueError(f"Gated MODE schedule, MI or scratch checks failed: {errors}")
    readings = []
    expected_visits = {(visit, predecessor) for visit in range(2) for predecessor in (28, 34)}
    for slot, chip in enumerate(report["chips"]):
        visits = set()
        for row in chip["rows"]:
            if row["schedule"] != "device_type":
                continue
            visit = row["visit"], row["predecessor"]
            port = row["samples"][0]
            if visit in visits or port["role"] != "device_type":
                raise ValueError(f"Duplicate or invalid TYPE sample in selector {slot}")
            visits.add(visit)
            readings.append(sample("gated_unicast", chip["address"] - 12, port["raw"], selector=slot,
                                   visit=visit[0], predecessor=visit[1], count=port["count"]))
        if visits != expected_visits:
            raise ValueError(f"Missing reciprocal TYPE visits in selector {slot}")
    return dict(input="gated-unicast", memory_bytes=MEMORY, selectors=4, observations=readings)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("capture", type=Path, help="Complete Accu64 text transcript or version-3 RAM1 packet")
    cli.add_argument("--profile", required=True, choices=(PROFILE,),
                     help="Explicitly select the measured board or the emulator configured to reproduce it")
    cli.add_argument("--generation", type=int, default=1, help="Text batch generation")
    args = cli.parse_args()
    try:
        raw = args.capture.read_bytes()
        result = (gated_unicast(raw) if raw.startswith(b"RAM1")
                  else memory_map(raw.decode(errors="replace"), args.generation))
    except (OSError, ValueError) as error:
        cli.error(str(error))
    result.update(profile=args.profile, sha256=sha256(raw).hexdigest(),
                  mismatches=sum(not row["match"] for row in result["observations"]))
    print(json.dumps(result, indent=2))
    return bool(result["mismatches"])


if __name__ == "__main__":
    raise SystemExit(main())
