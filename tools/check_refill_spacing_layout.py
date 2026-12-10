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
             "accu_cache_sustain", "sustain_beam_edge", "memcpy")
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
    for name in names[2:]:
        address, length = symbols[name]
        if not length or not body_indices.isdisjoint(icache_indices(address, length)):
            raise SystemExit(f"#1362 copied body shares I-cache indices with {name}")


if __name__ == "__main__":
    main(*sys.argv[1:])
