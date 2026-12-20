#!/usr/bin/env python3
"""Decode Accu64 CPU register, peripheral-memory and requester crossover cuts."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

TARGETS = ("dry", "sp-dmem", "sp-imem", "sp-status", "dpc-status", "dpc-clock",
           "dps-tbist", "mi-intr", "vi-current", "ai-len", "pi-status", "ri-refresh",
           "si-status", "cart-header", "pif-data", "rdram", "requester-offer",
           "sp-dmem-other", "sp-dmem-sw", "sp-dmem-other-sw", "sp-imem-sw", "sp-dmem-interior")
PEERS = ("quiet", "sp-dma", "dpc-mapped", "dpc-xbus", "pi-dma", "si-rd64b",
         "ai-dma", "rsp-local", "rsp-sp-cop0", "rsp-dpc-cop0", "vi-closed", "vi-open",
         "cpu-ordered", "rsp-alias", "dpc-alias", "sp-alu", "sp-load",
         "cpu-store-rsp-load", "rsp-store-cpu-load", "sp-dma-in", "sp-dma-out")
MODES = ("default", "matrix", "ordered", "requesters", "sp-ports")
FULL_COUNTS = {
    1: (224, 2304, 1020, 850, 2120),
    2: (244, 2304, 1020, 850, 2120),
    3: (238, 2268, 1018, 850, 2120),
    4: (238, 2268, 1018, 850, 2120),
}
HEADER = Struct(">4s13I")
ROW = Struct(">28I")
SCOUT_ROW = Struct(">26I")
MASK = 0xffffffff
SP_PORT_DMA_BYTES = 320
SP_PORT_OUTPUT_OFFSET = 0xa00
CAUSE_IP2 = 1 << 10


def delta(new, old):
    return (new - old) & MASK


def relative(pair, origin):
    return [delta(pair[0], origin[1]), delta(pair[1], origin[0])]


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("short MBC header")
    magic, version, mode, count, stride, flags, pc, vi, h, v, pif, source, commands, cart = HEADER.unpack_from(raw)
    if (magic != b"MBC1" or version not in FULL_COUNTS or mode >= len(MODES) or stride not in (ROW.size, SCOUT_ROW.size)
            or len(raw) != HEADER.size + count * stride):
        raise ValueError("invalid MBC packet")
    layout = ROW if stride == ROW.size else SCOUT_ROW
    if version >= 4 and layout != ROW:
        raise ValueError("missing MBC refresh fields")
    rows = []
    for words in layout.iter_unpack(raw[HEADER.size:]):
        (visit, peer, target, second, errors, ri_before, ri_after, beam, expected, terminal,
         offer_addr, offer_data, address, witness, age, cut, offer_lo, offer_hi, start, close, value,
         witness_lo, witness_hi, progress, cause_before, cause_after, *extended) = words
        if visit > 1 or peer >= len(PEERS) or target >= len(TARGETS):
            raise ValueError("invalid MBC selector")
        paired = mode == 3
        second_domain = PEERS if paired else TARGETS
        if second >= len(second_domain):
            raise ValueError("invalid MBC second endpoint")
        origin = [offer_lo, offer_hi]
        half = cause_before & 1 if version >= 2 else None
        local_cut = peer >= PEERS.index("sp-alu")
        sp_tag = extended[1] if local_cut else None
        anchored = version >= 4 and mode in (0, 1) and peer in (0, 1) and target in (1, 2) and age == 32
        rows.append(dict(visit=visit, peer=PEERS[peer], target=TARGETS[target], second=second_domain[second],
                         flags=errors, ri=[ri_before, ri_after], beam=beam,
                         h_start=extended[0] if extended else None, expected=expected, terminal=terminal,
                         second_terminal=extended[1] if extended and not anchored else None,
                         refresh_age=[extended[1] >> 16, extended[1] & 65535] if anchored else None,
                         offer_address=offer_addr,
                         offer_data=offer_data, address=address, witness=witness, age=age, cut=cut,
                         offer=origin, probe=[start, close], probe_age=relative([start, close], origin),
                         open_age=relative([start, start], origin), return_age=relative([close, close], origin),
                         opening_phase=2 * (start % 3) + half if half is not None else None,
                         probe_count=delta(close, start), value=value,
                         sample=[witness_lo, witness_hi], sample_age=relative([witness_lo, witness_hi], origin),
                         sample_count=delta(witness_hi, witness_lo), progress=progress,
                         cause=[cause_before & ~1 if version >= 2 else cause_before, cause_after],
                         sp_busy=bool(sp_tag & 1) if sp_tag is not None else None,
                         rsp_cursor=sp_tag >> 1 if sp_tag is not None and version >= 2 else None,
                         sp_irq_sample=bool(progress & 0x400) if local_cut else None))
    return dict(magic=magic.decode(), sha256=sha256(raw).hexdigest(), mode=MODES[mode], flags=flags,
                count=count, expected_count=FULL_COUNTS[version][mode],
                pc=pc, video=[vi, h, v], pif=pif, source=source, commands=commands,
                cart=cart, rows=rows)


def overlaps(left, right):
    return max(left[0], right[0]) <= min(left[1], right[1])


def port_comparisons(report):
    """Compare fixed-slot RSP witnesses before considering the later CPU sample."""
    def key(r):
        return (r["visit"], r["peer"], r["age"], r["cut"], r["opening_phase"],
                delta(r["offer"][1], r["offer"][0]), r["probe_age"][0], r["ri"][0])

    controls = {key(r): r for r in report["rows"]
                if not r["flags"] and r["target"] == "dry" and r["rsp_cursor"] is not None}
    pairs = []
    for r in report["rows"]:
        if r["flags"] or r["target"] == "dry" or r["rsp_cursor"] is None:
            continue
        dry = controls.get(key(r))
        if dry is None:
            continue
        same_cause_cut = r["sample_age"] == dry["sample_age"]
        pairs.append(dict(visit=r["visit"], peer=r["peer"], target=r["target"],
                          age=r["age"], cut=r["cut"], opening_phase=r["opening_phase"],
                          ri_before=r["ri"][0], open_age=r["open_age"],
                          cpu_extra_count=r["probe_count"] - dry["probe_count"],
                          cursor_delta_bytes=r["rsp_cursor"] - dry["rsp_cursor"],
                          tag=[dry["terminal"], r["terminal"]], busy=[dry["sp_busy"], r["sp_busy"]],
                          cause_apertures=[dry["sample_age"], r["sample_age"]],
                          matched_cause_latch=[dry["sp_irq_sample"], r["sp_irq_sample"]]
                          if same_cause_cut else None))
    return pairs


def port_cursor_phase(report):
    bases = {"sp-dma-in": report["source"], "sp-dma-out": report["source"] + SP_PORT_OUTPUT_OFFSET}
    by_ri = defaultdict(lambda: defaultdict(lambda: defaultdict(int)))
    after_break = []
    for row in report["rows"]:
        if row["peer"] not in bases or row["rsp_cursor"] is None:
            continue
        progress = row["rsp_cursor"] - bases[row["peer"]]
        ri = "equal" if row["ri"][0] == row["ri"][1] else "different"
        by_ri[row["peer"]][ri][progress] += 1
        if 0 <= progress < SP_PORT_DMA_BYTES and row["cause"][0] & CAUSE_IP2:
            after_break.append(dict(peer=row["peer"], target=row["target"], visit=row["visit"],
                                    age=row["age"], cut=row["cut"], open_age=row["open_age"],
                                    progress=progress, busy=row["sp_busy"], ri=row["ri"]))
    return dict(by_ri_endpoints=by_ri, partial_with_ip2_before_cpu_access=after_break)


def summarize(report):
    cpu = defaultdict(list)
    peer = []
    controls = {(r["visit"], r["peer"], r["age"], r["cut"]): r for r in report["rows"]
                if not r["flags"] and r["target"] == "dry" and
                r["second"] == ("quiet" if report["mode"] == "requesters" else "dry")}
    quiet = defaultdict(list)
    for row in report["rows"]:
        if not row["flags"] and row["peer"] == "quiet":
            quiet[row["visit"], row["target"]].append(row["probe_count"])
    ordered = defaultdict(dict)
    visibility = defaultdict(lambda: defaultdict(int))
    for r in report["rows"]:
        if r["flags"]:
            continue
        cpu[r["peer"], r["target"]].append(r["probe_count"])
        if r["peer"] == "cpu-ordered":
            ordered[r["visit"], r["target"], r["second"]][r["cut"]] = r
        if r["sp_irq_sample"] is not None:
            visibility[r["peer"], r["target"], r["age"]][
                f'{r["value"]:08x}/{r["terminal"]:08x}/{r["second_terminal"]}'
            ] += 1
        control = controls.get((r["visit"], r["peer"], r["age"], r["cut"]))
        if control is None or r is control or not overlaps(r["sample_age"], control["sample_age"]):
            continue
        bands = quiet[r["visit"], r["target"]]
        peer.append(dict(visit=r["visit"], target=r["target"], peer=r["peer"], secondary=r["second"],
                         cut=r["cut"], actual_sample=r["sample_age"], control_sample=control["sample_age"],
                         progress=r["progress"], control_progress=control["progress"],
                         sp_irq_sample=r["sp_irq_sample"], control_sp_irq_sample=control["sp_irq_sample"],
                         probe_minus_quiet=[r["probe_count"] - max(bands),
                                            r["probe_count"] - min(bands)] if bands else None))
    gaps = []
    for (visit, first, second), cuts in sorted(ordered.items()):
        if len(cuts) != 2:
            continue
        short, spaced = (cuts[k] for k in sorted(cuts))
        gaps.append(dict(visit=visit, first=first, second=second,
                         short_gap=delta(short["sample"][0], short["probe"][1]),
                         spaced_gap=delta(spaced["sample"][0], spaced["probe"][1]),
                         second_minus_spaced=short["sample_count"] - spaced["sample_count"]))
    return dict(flags=report["flags"], visits=report["count"],
                cpu_count_bands={"/".join(key): [min(values), max(values)] for key, values in sorted(cpu.items())},
                matched_progress=peer, cpu_ordered_contrasts=gaps, sp_port_pairs=port_comparisons(report),
                sp_cursor_phase=port_cursor_phase(report),
                sp_port_values={f"{peer}/{target}/{age}": values
                                for (peer, target, age), values in sorted(visibility.items())})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(summarize(report) if args.summary else report, indent=2))
    return int(args.check and (report["count"] != report["expected_count"] or report["flags"]
                               or any(r["flags"] for r in report["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
