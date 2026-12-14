#!/usr/bin/env python3
"""Verify the complete #1145/#1151 prepared launch, poll and drain path."""
import re
import subprocess
import sys
from check_refill_spacing_layout import icache_indices

WINDOW = ("accu_wrap_observer_start", "accu_wrap_observer_end")
GRAPH = {
    "preempt_at": (), "preempt_edge": (), "wrap_drain_snapshot": (),
    "preempt_release": ("accu_rsp_yield_start",),
    "wrap_drain.constprop.0": ("wrap_drain_snapshot",),
    "wait_yield": (), "preempt_sp": ("wait_yield",),
    "begin_yield": ("accu_dmem_bw_dp_reset", "paced_wait_line", "accu_overlap_ai_start"),
    "wrap_trial": ("accu_rsp_yield_paced_offers", "memset", "begin_yield", "preempt_at",
                   "preempt_release", "preempt_sp", "preempt_edge", "accu_rsp_yield_segments",
                   "accu_overlap_ai_drain", "wrap_drain.constprop.0"),
}
LIVE_HELPERS = ("paced_wait_line", "accu_overlap_ai_start", "accu_rsp_yield_start",
                "accu_rsp_yield_segments", "accu_overlap_ai_drain", "drain_ai")


def check_layout(symbols, calls, fills):
    start, end = (symbols[n][0] for n in WINDOW)
    if start % 0x4000 or not 0 < end-start <= 4096:
        raise ValueError("Wrap observer exceeds its aligned 4 KiB prefill")
    indices = icache_indices(start, end-start)
    for name, expected in GRAPH.items():
        address, size = symbols[name]
        if not size or not start <= address < address+size <= end:
            raise ValueError(f"Prepared wrap path omits {name}")
        if {target for _, target in calls[name]} != {symbols[n][0] for n in expected}:
            raise ValueError(f"Unaudited call in wrap path {name}")
    for name in LIVE_HELPERS:
        address, size = symbols[name]
        expected = {symbols["drain_ai"][0]} if name == "accu_overlap_ai_drain" else set()
        if (not size or indices & icache_indices(address, size)
                or {t for _,t in calls[name]} != expected):
            raise ValueError(f"Wrap helper {name} evicts the prepared path or gained a call")
    if len(fills) != 1:
        raise ValueError("Wrap path must retain its audited prefill loop")
    for address, target in calls['begin_yield']:
        before = target == symbols['accu_dmem_bw_dp_reset'][0]
        if (address < fills[0]) != before:
            raise ValueError("Wrap prefill must follow reset and precede alignment/epoch")
    launch = next(a for a,t in calls['wrap_trial'] if t == symbols['begin_yield'][0])
    for name in ('memset', 'accu_rsp_yield_paced_offers'):
        if any(a >= launch for a,t in calls['wrap_trial'] if t == symbols[name][0]):
            raise ValueError("Wrap setup call clobbers the prepared path after launch")


def read_layout(objdump, elf):
    names = set(WINDOW) | set(GRAPH) | set(LIVE_HELPERS) | {n for values in GRAPH.values() for n in values}
    symbols = {}
    for line in subprocess.check_output([objdump, '-t', elf], text=True).splitlines():
        p = line.split()
        if len(p) < 4 or p[-1] not in names or '*UND*' in p: continue
        if p[-1] in GRAPH and '.accu64_overlay_video' not in p: continue
        address, size = int(p[0],16), int(p[-2],16)
        if not size and p[-1] not in WINDOW: continue
        if p[-1] in symbols: raise ValueError(f"Ambiguous wrap symbol {p[-1]}")
        symbols[p[-1]] = (address,size)
    if symbols.keys() != names: raise ValueError(f"Missing wrap symbols: {names-symbols.keys()}")
    calls = {}; fills = []
    for name in set(GRAPH) | set(LIVE_HELPERS):
        address,size = symbols[name]; calls[name] = []
        section = '.accu64_overlay_video' if name in GRAPH else '.text'
        text = subprocess.check_output([objdump,'-d','-j',section,
                    f'--start-address={address}',f'--stop-address={address+size}',elf],text=True)
        for line in text.splitlines():
            m = re.match(r'\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\S+)\s*(.*)',line)
            if not m: continue
            pc,word = int(m[1],16),int(m[2],16)
            if m[3] in ('jal','j'):
                target = int(m[4].split()[0],16)
                if not address <= target < address+size: calls[name].append((pc,target))
            elif m[3] in ('jalr','bal','bgezal','bltzal','bgezall','bltzall'):
                raise ValueError(f"Unaudited indirect call: {line.strip()}")
            if name == 'begin_yield' and word >> 26 == 0x2f and (word >> 16)&31 == 0x14:
                fills.append(pc)
    return symbols,calls,fills


if __name__ == '__main__':
    try: check_layout(*read_layout(*sys.argv[1:]))
    except ValueError as exc: sys.exit(str(exc))
