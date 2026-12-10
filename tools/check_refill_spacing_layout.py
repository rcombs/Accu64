#!/usr/bin/env python3
"""Check that the #1362 launch and return can leave the copied body warm."""

import subprocess
import sys


def icache_indices(address, length):
    first = address // 32
    last = (address + length - 1) // 32
    return {line % 512 for line in range(first, last + 1)}


def main(objdump, elf):
    names = ("accu_cache_spacing_destination", "accu_cache_sustain_spacing_work",
             "accu_cache_sustain_timing", "sustain_beam_edge", "memcpy", "accu_cache_sustain",
             "accu_cache_beam_copy_destination", "accu_cache_beam_copy_work",
             "accu_cache_beam_copy_work_end", "measure_stores",
             "accu_cache_beam_store_work", "accu_cache_beam_store_work_end",
             "accu_cache_beam_store_first", "accu_cache_beam_store_group",
             "measure_first", "measure_gate", "accu_cache_beam_first_work", "accu_cache_beam_first_work_end",
             "accu_cache_beam_first_pre_slot", "accu_cache_beam_first_demand_slot")
    symbols = {}
    table = subprocess.check_output([objdump, "-t", elf], text=True)
    for line in table.splitlines():
        parts = line.split()
        if len(parts) >= 4 and parts[-1] in names and "*UND*" not in parts:
            # Skip the synthetic overlay symbol when the function has a size.
            if parts[-1] in ("measure_stores", "measure_first", "measure_gate") and int(parts[-2], 16) == 0:
                continue
            if parts[-1] in symbols:
                raise SystemExit(f"Ambiguous #1362 layout symbol {parts[-1]}")
            symbols[parts[-1]] = int(parts[0], 16), int(parts[-2], 16)
    if symbols.keys() != set(names):
        raise SystemExit(f"Missing #1362 layout symbols: {set(names) - symbols.keys()}")
    target, body = names[:2]
    address, length = symbols[target][0], symbols[body][1]
    if not length or address % 32:
        raise SystemExit("Invalid #1362 copied body size or alignment")
    body_indices = icache_indices(address, length)
    for name in ("accu_cache_sustain_timing", "sustain_beam_edge", "memcpy"):
        address, length = symbols[name]
        if not length or not body_indices.isdisjoint(icache_indices(address, length)):
            raise SystemExit(f"#1362 copied body shares I-cache indices with {name}")

    destination = symbols["accu_cache_beam_copy_destination"][0]
    measure, measure_size = symbols["measure_stores"]
    store_start, store_end = (symbols[name][0] for name in
                              ("accu_cache_beam_store_work", "accu_cache_beam_store_work_end"))
    first, group = (symbols[name][0] for name in
                    ("accu_cache_beam_store_first", "accu_cache_beam_store_group"))
    if not store_start < first < group < store_end or group - first != 16:
        raise SystemExit("Invalid #1362 beam-store observer slots")
    store_indices = icache_indices(destination, store_end - store_start)
    if store_end - store_start > 1024 or not measure_size or not store_indices.isdisjoint(
            icache_indices(measure, measure_size)):
        raise SystemExit("#1362 beam-store body overlaps its C caller or exceeds its reservation")

    start, end = (symbols[name][0] for name in
                  ("accu_cache_beam_first_work", "accu_cache_beam_first_work_end"))
    pre, demand = (symbols[name][0] for name in
                   ("accu_cache_beam_first_pre_slot", "accu_cache_beam_first_demand_slot"))
    if not start < pre < demand < end or end - start > 1024:
        raise SystemExit("Invalid #1362 first-access timing body")
    for caller in ("measure_first", "measure_gate"):
        measure, size = symbols[caller]
        if not size or not icache_indices(destination, end - start).isdisjoint(icache_indices(measure, size)):
            raise SystemExit(f"#1362 first-access body overlaps {caller}")

    address = destination
    start, end = (symbols[name][0] for name in ("accu_cache_beam_copy_work", "accu_cache_beam_copy_work_end"))
    if address % 32 or end <= start:
        raise SystemExit("Invalid #1362 beam-copy body size or alignment")
    copy_indices = icache_indices(address, end - start)
    start, size = symbols["memcpy"]
    lib_window = start & ~31
    if start + size > lib_window + 1024 or (copy_indices | store_indices) & icache_indices(lib_window, 1024):
        raise SystemExit("#1362 beam-copy body overlaps the warmed memcpy window")
    caller, size = symbols["accu_cache_sustain"]
    if not size or not copy_indices.isdisjoint(icache_indices(caller, size)):
        raise SystemExit("#1362 beam-copy body overlaps its C caller")


if __name__ == "__main__":
    main(*sys.argv[1:])
