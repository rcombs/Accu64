#!/usr/bin/env python3
"""Keep #1025's full CPU launch/poll/return path in the prepared I-cache."""

import re
import subprocess
import sys

from check_refill_spacing_layout import icache_indices

NAMES = ('branch_trial', 'scalar_branch', 'write_program', 'wait_beam_line',
         'accu_rsp_branch_warm_bytes')


def check_layout(symbols, calls):
    missing = set(NAMES) - symbols.keys()
    if missing:
        raise ValueError(f'Missing #1025 layout symbols: {missing}')
    entry, size = symbols['branch_trial']
    window = entry & ~31
    length = symbols['accu_rsp_branch_warm_bytes'][0]
    if not size or length <= 0 or length % 32 or entry + size > window + length:
        raise ValueError('#1025 branch_trial exceeds its prepared I-cache window')
    indices = icache_indices(window, length)
    helpers = ('scalar_branch', 'write_program', 'wait_beam_line')
    for name in helpers:
        address, size = symbols[name]
        if not size or indices & icache_indices(address, size):
            raise ValueError(f'#1025 prepared window shares I-cache indices with {name}')
    expected = {symbols[name][0] for name in ('write_program', 'wait_beam_line')}
    if calls['branch_trial'] != expected:
        raise ValueError('#1025 branch_trial call path changed; audit cache preparation')
    if entry not in calls['scalar_branch']:
        raise ValueError('#1025 scalar_branch no longer calls the prepared branch_trial')
    if calls['write_program'] or calls['wait_beam_line']:
        raise ValueError('#1025 setup/alignment helper gained an unaudited call')


def main(objdump, elf):
    symbols = {}
    for line in subprocess.check_output([objdump, '-t', elf], text=True).splitlines():
        parts = line.split()
        if len(parts) < 4 or parts[-1] not in NAMES or '*UND*' in parts:
            continue
        address, size = int(parts[0], 16), int(parts[-2], 16)
        if not size and parts[-1] != 'accu_rsp_branch_warm_bytes':
            continue  # Overlay catalog aliases have zero size.
        if parts[-1] in symbols:
            raise ValueError(f'Ambiguous #1025 layout symbol {parts[-1]}')
        symbols[parts[-1]] = address, size
    calls = {}
    for name in NAMES[:-1]:
        calls[name] = set()
        address, size = symbols.get(name, (0, 0))
        disassembly = subprocess.check_output([objdump, '-d', f'--disassemble={name}', elf], text=True)
        for line in disassembly.splitlines():
            match = re.match(r'\s*([0-9a-f]+):\s+[0-9a-f]{8}\s+(\S+)\s*(.*)', line)
            if not match or not address <= int(match[1], 16) < address + size:
                continue
            if match[2] == 'jal':
                calls[name].add(int(match[3].split()[0], 16))
            elif match[2] in ('jalr', 'bal', 'bgezal', 'bltzal', 'bgezall', 'bltzall'):
                raise ValueError(f'#1025 {name} gained an unaudited call: {line.strip()}')
    check_layout(symbols, calls)


if __name__ == '__main__':
    try:
        main(*sys.argv[1:])
    except ValueError as error:
        sys.exit(str(error))
