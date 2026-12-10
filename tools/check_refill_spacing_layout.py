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
             "accu_cache_beam_copy_work_end")
    symbols = {}
    table = subprocess.check_output([objdump, "-t", elf], text=True)
    for line in table.splitlines():
        parts = line.split()
        if len(parts) >= 4 and parts[-1] in names:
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

    address = symbols["accu_cache_beam_copy_destination"][0]
    start, end = (symbols[name][0] for name in ("accu_cache_beam_copy_work", "accu_cache_beam_copy_work_end"))
    if address % 32 or end <= start:
        raise SystemExit("Invalid #1362 beam-copy body size or alignment")
    copy_indices = icache_indices(address, end - start)
    start, size = symbols["memcpy"]
    lib_window = start & ~31
    if start + size > lib_window + 1024 or not copy_indices.isdisjoint(icache_indices(lib_window, 1024)):
        raise SystemExit("#1362 beam-copy body overlaps the warmed memcpy window")
    caller, size = symbols["accu_cache_sustain"]
    if not size or not copy_indices.isdisjoint(icache_indices(caller, size)):
        raise SystemExit("#1362 beam-copy body overlaps its C caller")


if __name__ == "__main__":
    main(*sys.argv[1:])
