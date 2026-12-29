#!/usr/bin/env python3
"""Decode #4062 SRW1 and compare read-to-store handback at matched store phases."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_read_admission import passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_read_admission import passing_result
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">36I")
ROW = Struct(">28I")
DATA_WITNESS = Struct(">3I")
VICTIM_WITNESS = Struct(">6I")
SINKS = ("RDRAM", "DMEM")
VICTIM_STATES = ("invalid", "clean", "dirty", "hit")
WIDTH_STATES = ("miss", "resident", "RAM stores at original index", "RAM stores at adjacent index")
READS = ("ALU", "MI_VERSION", "SP_STATUS")
FILL_READS = READS + ("RAM LW", "RAM LD", "hit +0", "hit +12", "fill +0", "fill +12")
PORT_READS = ("ALU", "hit +0", "fill +0", "fill LD")
WIDTH_READS = ("ALU", "LW", "LD", "LBU", "LHU", "LWU", "LWC1", "LDC1", "LB", "LH")
WITNESSES = ("isolated", "early", "late", "adjacent", "SP successor", "RAM successor")
VICTIM_WITNESSES = (*WITNESSES, "victim-bank RAM successor")
VICTIM_PORTS = (VICTIM_WITNESSES[0], *VICTIM_WITNESSES[3:])
LOCAL_WITNESSES = (*VICTIM_WITNESSES[:3], "MI_VERSION", "SP_STATUS", *VICTIM_WITNESSES[5:],
                   "MI_INTR", "MI_INTR_MASK", "RI_REFRESH")
LOCAL_PORTS = ("isolated", "MI_VERSION", "MI_INTR", "MI_INTR_MASK", "SP_STATUS", "RI_REFRESH")
OWN_ROW_PORTS = ("isolated", "MI_VERSION", "SP_STATUS")
LOCAL_GAPS = (0, 25, 26, 27, 28, 29, 30, 48)
OWN_ROW_GAPS = (0, 17, 18, 19, 20, 21, 22, 25, 48)
MI_MASK = Struct(">2I")
GAPS = (*range(9), 48)
COMPACT_GAPS = (0, 1, 48)
FILL_GAPS = (*range(6), 48)
PORT_GAPS = (*range(4), 48)
VICTIM_GAPS = (0, 1, 3, 25, 26, 28, 29, 48)
WIDTH_GAPS = (0, 1, 2, 3)
PHASES = 6
LOCAL_ROWS = 4 * PHASES * (len(LOCAL_GAPS) * len(LOCAL_PORTS)
                           + len(OWN_ROW_GAPS) * len(OWN_ROW_PORTS))
STORE_SLOT = 56


def delta(new, old):
    return (new - old) & 0xffffffff


def half(stamps):
    return delta(stamps[1], stamps[0]) - 1


def coordinates(profile, adjacent=True, *, local=False):
    if local:
        cases = [
            (state, gap, read, own_row, port, phase)
            for own_row, (cuts, ports) in enumerate(((LOCAL_GAPS, LOCAL_PORTS), (OWN_ROW_GAPS, OWN_ROW_PORTS)))
            for state in ("clean", "dirty")
            for gap in cuts
            for read in ("ALU", "fill +0")
            for port in ports
            for phase in range(PHASES)
        ]
        return cases[::-1] if profile in (0x0c, 0x0e) else cases
    if profile in (11, 12):
        cases = []
        for state in WIDTH_STATES:
            stores = state in WIDTH_STATES[2:]
            schedule = ((1, "early"), (1, "late"), (2, "early"), (2, "late")) if stores else (
                (0, "isolated"), (0, "adjacent"), (1, "late"))
            cases.extend(
                (state, gap, read, write, witness, phase)
                for gap in (WIDTH_GAPS[:2] if stores else WIDTH_GAPS)
                for read in (WIDTH_READS[:2] if stores else WIDTH_READS)
                for write, witness in schedule
                if gap != 2 or witness != "adjacent"
                for phase in range(PHASES)
            )
        return cases[::-1] if profile == 12 else cases
    if profile in (7, 8):
        cases = [
            (state, gap, read, 0, port, phase)
            for state in VICTIM_STATES
            for gap in VICTIM_GAPS
            for read in ("ALU", "fill +0")
            for port in VICTIM_PORTS
            for phase in range(PHASES)
        ]
        return cases[::-1] if profile == 8 else cases
    if profile in (5, 6):
        cases = [
            (sink, gap, read, write, witness, phase)
            for sink in SINKS
            for gap in PORT_GAPS
            for read in PORT_READS
            for write in range(3 if sink == "RDRAM" else 2)
            for witness in WITNESSES
            if (witness in ("early", "late") or (not write and
                    (witness == "isolated" or sink == "DMEM")))
            for phase in range(PHASES)
        ]
        return cases[::-1] if profile == 6 else cases
    fill = profile in (3, 4)
    cases = [
        (sink, gap, read, write, witness, phase)
        for sink in (("DMEM",) if fill else SINKS)
        for gap in (FILL_GAPS if fill else GAPS if profile else COMPACT_GAPS)
        for read in (FILL_READS if fill else READS)
        for write in range(2)
        for witness in WITNESSES
        if ((witness in ("early", "late")) or (witness == "isolated" and not write)
            or (witness == "adjacent" and fill and adjacent and not gap and not write))
        for phase in range(PHASES)
    ]
    return cases[::-1] if profile in (2, 4) else cases


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (4062, 0, "SRW1"):
            raise ValueError("Expected an SRW1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SRW1 packet")
    h = HEADER.unpack_from(data)
    magic, version, stride, expected, count, flags, profile, origin, code, store, early, late = h[:12]
    fill = version > 1
    ports = version == 4
    # Standalone local-return v6 used the same selectors as width v6.
    local = version == 7 or (version == 6 and expected == LOCAL_ROWS)
    victim = version == 5 or local
    width = version == 6 and not local
    trailer = VICTIM_WITNESS if victim else DATA_WITNESS
    row_end = HEADER.size + count * stride
    profiles = {1: (0, 1, 2), 2: (3, 4), 3: (3, 4), 4: (5, 6), 5: (7, 8),
                6: (11, 12), 7: (0x0d, 0x0e)}
    trailer_end = row_end + (count * trailer.size if fill else 0)
    mask_bytes = MI_MASK.size if local and (count or len(data) > HEADER.size) else 0
    if ((magic, stride) != (0x53525731, ROW.size) or profile not in profiles.get(version, ())
            or not 0 <= count <= expected or len(data) != trailer_end + mask_bytes
            or mailbox and mailbox["parameter"] != profile
            or (store - code, early - store, late - early) != (
                (0x380 if victim or width else 0x280) + 4 * STORE_SLOT, 4, 192)):
        raise ValueError("Invalid SRW1 header")
    schedule = coordinates(profile, adjacent=version >= 3, local=local)
    if expected != len(schedule):
        raise ValueError("Invalid SRW1 expected visit count")

    rows = []
    names = WIDTH_READS if width else FILL_READS + ("fill LD",) if ports else FILL_READS if fill else READS
    states = WIDTH_STATES if width else VICTIM_STATES if victim else SINKS
    witnesses = LOCAL_WITNESSES if local else VICTIM_WITNESSES if victim else WITNESSES
    for i, values in enumerate(ROW.iter_unpack(data[HEADER.size:row_end])):
        sink, gap, read, write, witness, phase, row_flags = values[:7]
        if sink >= len(states) or read >= len(names) or witness >= len(witnesses):
            raise ValueError(f"Invalid SRW1 visit {i}")
        key = (states[sink], gap, names[read], write, witnesses[witness], phase)
        if key != schedule[i]:
            raise ValueError(f"Unexpected SRW1 visit {i}")
        bank, stamps = values[7:11], values[11:17]
        rows.append(dict(zip(("sink", "gap", "first", "store", "witness", "phase"), key)) | dict(
            flags=row_flags, bank=bank, stamps=stamps,
            clocks=2 * delta(stamps[3], stamps[0]) + half(stamps[3:]) - half(stamps),
            words=values[17:19], primes=values[19:21], bad_tags=values[21], settled=values[22:]))
        if fill:
            pre, post, high, *extra = trailer.unpack_from(data, row_end + i * trailer.size)
            rows[-1].update(data_tags=(pre, post), first_high=high, first_pc=store - 4 * (gap + 1))
            if victim:
                backing, cached, prime = extra
                rows[-1].update(victim_backing_before=backing, cached_before=cached)
                if local:
                    rows[-1].update(victim_prime=prime, own_row=bool(write))
                else:
                    rows[-1].update(victim_peer_prime=prime)
    return dict(mailbox=mailbox, version=version, profile=profile, origin=origin, code=code, store=store,
                early=early, late=late, expected=expected, count=count, flags=flags,
                elapsed=h[12], pending=h[13:15], sp_status=h[15], saved_dmem=h[16:22],
                saved_vi=h[22:], rows=rows,
                **({"mi_mask": MI_MASK.unpack_from(data, trailer_end) if mask_bytes else None} if local else {}))


def bracket(row, offset):
    before, after, _, _ = row["bank"]
    opening = row["stamps"][0]
    adjustment = half(row["stamps"]) + offset
    return 2 * delta(opening, after) + adjustment - 1, 2 * delta(opening, before) + adjustment


def matched(rows, offsets):
    intervals = [bracket(row, offset) for row, offset in zip(rows, offsets, strict=True)]
    return (all(r["flags"] == 0 and r["bank"][2] == rows[0]["bank"][2] for r in rows)
            and max(lo for lo, _ in intervals) <= min(hi for _, hi in intervals))


def compare(packet):
    if packet["version"] >= 5:
        return []
    groups = defaultdict(dict)
    for r in packet["rows"]:
        groups[r["sink"], r["gap"]][r["first"], r["store"], r["witness"], r["phase"]] = r

    comparisons = []
    ports = packet["version"] == 4
    names = PORT_READS if ports else FILL_READS if packet["version"] > 1 else READS
    for (sink, gap), rows in sorted(groups.items()):
        for first in names[1:]:
            for phase in range(PHASES):
                isolated = [rows.get((read, 0, "isolated", phase)) for read in ("ALU", first)]
                if not all(isolated):
                    continue
                read_cost = isolated[1]["clocks"] - isolated[0]["clocks"]
                control = (phase + read_cost) % PHASES
                store_phase = (control + STORE_SLOT) % PHASES
                for width in (1, 2) if ports and sink == "RDRAM" else (1,):
                    for witness in ("early", "late"):
                        arms = [rows.get((read, write, witness, launch))
                                for read, launch in (("ALU", control), (first, phase))
                                for write in (0, width)]
                        if not all(arms):
                            continue
                        quiet, store, read, both = (r["clocks"] for r in arms)
                        comparison = dict(sink=sink, gap=gap, first=first, witness=witness, width=width,
                                          phase=phase, control_phase=control, store_phase=store_phase,
                                          read_cost=read_cost, spans=(quiet, store, read, both),
                                          store_only_cost=store - quiet, store_after_read_cost=both - read)
                        is_matched = (matched(isolated, (0, 0))
                                      and matched(arms, (0, 0, read_cost, read_cost)))
                        comparison.update(matched=is_matched,
                                          interaction=both - read - store + quiet if is_matched else None,
                                          read_pair_excess=read - quiet - read_cost if is_matched else None)
                        comparisons.append(comparison)
    return comparisons


def compare_adjacent(packet):
    if packet["version"] >= 5:
        return []
    if packet["version"] < 3:
        return []
    ports = packet["version"] == 4
    groups = defaultdict(dict)
    for r in packet["rows"]:
        if r["sink"] == "DMEM" and (ports or not r["gap"]) and not r["store"]:
            groups[r["gap"]][r["first"], r["witness"], r["phase"]] = r
    comparisons = []
    for gap, rows in sorted(groups.items()):
        for read in (PORT_READS if ports else FILL_READS)[1:]:
            for phase in range(PHASES):
                isolated = [rows.get((kind, "isolated", phase)) for kind in ("ALU", read)]
                if not all(isolated):
                    continue
                cost = isolated[1]["clocks"] - isolated[0]["clocks"]
                control = (phase + cost) % PHASES
                for witness in WITNESSES[3:] if ports else ("adjacent",):
                    pair = [rows.get(("ALU", witness, control)), rows.get((read, witness, phase))]
                    if not all(pair):
                        continue
                    is_matched = matched(isolated, (0, 0)) and matched(pair, (0, cost))
                    spans = tuple(r["clocks"] for r in pair)
                    comparisons.append(dict(first=read, gap=gap, witness=witness, phase=phase,
                                            control_phase=control, read_cost=cost, spans=spans,
                                            matched=is_matched, excess=spans[1] - spans[0] - cost if is_matched else None))
    return comparisons


def port_holds(packet):
    """Test the two-clock read and three-clock store hypotheses against same-port controls."""
    if packet["version"] != 4:
        return []
    index = {(r["sink"], r["gap"], r["first"], r["store"], r["witness"], r["phase"]): r
             for r in packet["rows"]}
    cells = []
    for r in packet["rows"]:
        sink, gap, first, write, witness, phase = (
            r[k] for k in ("sink", "gap", "first", "store", "witness", "phase"))
        if first not in ("fill +0", "fill LD") or not (write or witness in WITNESSES[3:]):
            continue
        quiet = index.get((sink, gap, "ALU", 0, "isolated", phase))
        isolated = index.get((sink, gap, first, 0, "isolated", phase))
        if quiet is None or isolated is None or not matched((quiet, isolated), (0, 0)):
            continue
        first_cost = isolated["clocks"] - quiet["clocks"]
        presumed = 3 if write else 2
        predictions = {}
        for hold in range(9):
            shift = first_cost + max(0, hold - gap)
            baseline = index.get((sink, gap, "ALU", write, witness, (phase + shift) % PHASES))
            if baseline is not None and matched((baseline, r), (0, shift)):
                predictions[hold] = baseline["clocks"] + shift
        predicted = predictions.get(presumed)
        cells.append(dict(sink=sink, gap=gap, first=first, store=write, witness=witness, phase=phase,
                          first_cost=first_cost, clocks=r["clocks"], expected=predicted,
                          excess=r["clocks"] - predicted if predicted is not None else None,
                          consistent_holds=[h for h, span in predictions.items() if span == r["clocks"]]))
    return cells


def victim_contrasts(packet):
    """Remove each state's own first-load span and match the shifted follower."""
    if packet["version"] != 5:
        return [], []
    index = {(r["sink"], r["gap"], r["first"], r["witness"], r["phase"]): r
             for r in packet["rows"]}
    controls = defaultdict(list)
    contrasts = []
    differences = []
    for r in packet["rows"]:
        state, gap, read, witness, phase = (r[k] for k in ("sink", "gap", "first", "witness", "phase"))
        if read != "fill +0" or witness == "isolated":
            continue
        idle = index.get((state, gap, "ALU", "isolated", phase))
        alone = index.get((state, gap, read, "isolated", phase))
        if idle is None or alone is None:
            continue
        cost = alone["clocks"] - idle["clocks"]
        shifted = (phase + cost) % PHASES
        baseline = index.get((state, gap, "ALU", witness, shifted))
        if baseline is None:
            continue
        comparable = matched((idle, alone, r, baseline), (cost, cost, cost, 0))
        residual = r["clocks"] - cost - baseline["clocks"] if comparable else None
        cell = dict(state=state, gap=gap, witness=witness, phase=phase,
                    follower_phase=(shifted + STORE_SLOT) % PHASES, first_cost=cost,
                    spans=(idle["clocks"], alone["clocks"], baseline["clocks"], r["clocks"]),
                    matched=comparable, residual=residual)
        contrasts.append(cell)
        if comparable:
            controls[gap, witness, cell["follower_phase"], state].append((r, cell))

    for state, reference in (("clean", "invalid"), ("dirty", "clean")):
        for (gap, witness, phase, treatment), cells in sorted(controls.items()):
            if treatment != state:
                continue
            for r, cell in cells:
                for control, comparison in controls.get((gap, witness, phase, reference), []):
                    shifts = cell["first_cost"], comparison["first_cost"]
                    if matched((r, control), shifts):
                        differences.append(dict(
                            state=state, reference=reference, gap=gap, witness=witness, follower_phase=phase,
                            openings=(r["phase"], control["phase"]),
                            first_costs=shifts,
                            residual_difference=cell["residual"] - comparison["residual"]))
    return contrasts, differences


def width_contrasts(packet):
    """Subtract the measured isolated load and sample ALU service at its new phase."""
    if packet["version"] != 6 or "mi_mask" in packet:
        return []
    index = {(r["sink"], r["gap"], r["first"], r["store"], r["witness"], r["phase"]): r
             for r in packet["rows"]}
    cells = []
    for r in packet["rows"]:
        state, gap, op, write, witness, phase = (r[k] for k in ("sink", "gap", "first", "store", "witness", "phase"))
        if op == "ALU" or witness == "isolated":
            continue
        isolated = []
        if state in WIDTH_STATES[:2]:
            isolated = [index.get((state, gap, load, 0, "isolated", phase)) for load in ("ALU", op)]
            if not all(isolated):
                continue
        cost = isolated[1]["clocks"] - isolated[0]["clocks"] if isolated else 0
        predictions = {}
        spans = {}
        for hold in range(5):
            shift = cost + max(0, hold - gap)
            ref = index.get((state, gap, "ALU", write, witness, (phase + shift) % PHASES))
            offsets = (0,) + (shift,) * (1 + len(isolated))
            if ref is not None and matched((ref, r, *isolated), offsets):
                predictions[hold] = ref["clocks"] + shift
                spans[hold] = ref["clocks"]
        presumed = (3 if write else 2) if state == "miss" else 0
        baseline = predictions.get(0)
        expected = predictions.get(presumed)
        cells.append(dict(
            state=state, gap=gap, first=op, store=write, witness=witness, phase=phase,
            first_pc=r["first_pc"], first_phase=(phase + STORE_SLOT - gap - 1) % PHASES,
            reindexed_phase=(phase + STORE_SLOT + cost) % PHASES,
            first_cost=cost, clocks=r["clocks"], expected=expected,
            isolated_spans=[reference["clocks"] for reference in isolated],
            baseline_span=spans.get(0), matched=baseline is not None and expected is not None,
            residual=r["clocks"] - baseline if baseline is not None else None,
            error=r["clocks"] - expected if expected is not None else None,
            consistent_holds=[hold for hold, predicted in predictions.items() if predicted == r["clocks"]]))
    return cells


def first_zero(cells):
    grouped = defaultdict(lambda: defaultdict(dict))
    for c in cells:
        grouped[c["sink"], c["first"], c.get("width", 1), c["witness"]][c["gap"]][c["phase"]] = c["interaction"]
    return [dict(sink=sink, first=read, width=width, witness=witness,
                 by_launch=[next((gap for gap, phases in sorted(cuts.items()) if phases.get(phase) == 0),
                                 None) for phase in range(PHASES)],
                 all_launches=next((gap for gap, phases in sorted(cuts.items())
                                    if len(phases) == PHASES and set(phases.values()) == {0}), None))
            for (sink, read, width, witness), cuts in sorted(grouped.items())]


def local_returns(packet):
    """Infer the remaining wait using each follower's full no-fill span."""
    index = {(r["own_row"], r["sink"], r["gap"], r["first"], r["witness"], r["phase"]): r
             for r in packet["rows"]}
    cells = []
    candidates = {}
    controls = defaultdict(set)
    for (page, state, gap, first, port, phase), row in index.items():
        if port == "isolated":
            continue
        key = page, state, gap
        quiet = index.get((*key, "ALU", "isolated", phase))
        if quiet is None:
            continue
        group = page, state, port
        if first == "ALU":
            issue = (phase + STORE_SLOT) % 3
            controls[(*group, issue)].add(row["clocks"] - quiet["clocks"])
            continue
        alone = index.get((*key, "fill +0", "isolated", phase))
        if alone is None:
            continue
        cost = alone["clocks"] - quiet["clocks"]
        compatible = []
        matched_controls = []
        immediate = None
        for delay in range(49):
            shift = cost + delay
            control = index.get((*key, "ALU", port, (phase + shift) % PHASES))
            if control is None or not matched((quiet, alone, row, control), (shift, shift, shift, 0)):
                continue
            residual = row["clocks"] - control["clocks"] - cost
            if not delay:
                immediate = residual
            if residual == delay:
                compatible.append(delay)
                matched_controls.append(dict(delay=delay, phase=control["phase"], span=control["clocks"]))
        holds = {hold for hold in range(49) if max(0, hold - gap) in compatible}
        candidates.setdefault(group, set(range(49))).intersection_update(holds)
        cells.append(dict(own_row=page, state=state, gap=gap, witness=port, phase=phase,
                          spans=(quiet["clocks"], alone["clocks"], row["clocks"]),
                          first_cost=cost, immediate_residual=immediate, controls=matched_controls,
                          matched=bool(matched_controls)))
    summaries = [
        dict(own_row=page, state=state, witness=port, holds=sorted(holds),
             service=[sorted(controls[page, state, port, phase]) for phase in range(3)])
        for (page, state, port), holds in candidates.items()
    ]
    return cells, summaries


def phase_coverage(cells):
    groups = defaultdict(lambda: defaultdict(list))
    for c in cells:
        if c["matched"]:
            key = c["sink"], c["first"], c.get("width", 1), c["witness"], c["gap"]
            groups[key][c["store_phase"]].append(c["phase"])
    return [dict(sink=sink, first=read, width=width, witness=witness, gap=gap,
                 launches_by_store_phase=[phases.get(phase, []) for phase in range(PHASES)])
            for (sink, read, width, witness, gap), phases in sorted(groups.items())]


def check_reciprocal(forward, reverse):
    if (forward["profile"], reverse["profile"]) not in ((1, 2), (3, 4), (5, 6), (7, 8), (11, 12), (0x0d, 0x0e)):
        raise ValueError("Expected matching forward and reverse SRW1 selectors")
    if forward["count"] != reverse["count"]:
        raise ValueError("Reciprocal packets have different visit counts")
    fields = ("sink", "gap", "first", "store", "witness", "phase", "clocks",
              "words", "primes", "bad_tags", "settled")
    if forward["version"] == 5:
        fields += ("victim_backing_before", "cached_before", "victim_peer_prime")
    if ("mi_mask" in forward) != ("mi_mask" in reverse):
        raise ValueError("Reciprocal SRW1 packet formats differ")
    if "mi_mask" in forward:
        fields += ("victim_backing_before", "cached_before", "victim_prime")
        if (forward["pending"], forward["mi_mask"]) != (reverse["pending"], reverse["mi_mask"]):
            raise ValueError("Reciprocal SRW1 pending or mask snapshots differ")
    for a, b in zip(forward["rows"], reversed(reverse["rows"]), strict=True):
        same = all(a[field] == b[field] for field in fields) and matched((a, b), (0, 0))
        if forward["version"] > 1:
            # Invalid D slots may retain stale physical tag bits.
            states = [tuple(t & 0x0fffffc0 if t & 0xc0 else 0 for t in r["data_tags"]) for r in (a, b)]
            high_defined = forward["version"] != 6 or a["first"] != "LWC1"
            same &= states[0] == states[1] and (a["first_high"] == b["first_high"] or not high_defined)
        if not same:
            key = tuple(a[field] for field in fields[:6])
            raise ValueError(f"SRW1 reciprocal mismatch in {key}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true", help="require complete passing guest verdicts")
    parser.add_argument("--reciprocal", action="store_true", help="compare one reciprocal selector pair")
    args = parser.parse_args()
    packets = []
    failed = False
    for path in args.packets:
        packet = decode(path.read_bytes())
        comparison = compare(packet)
        packet["comparisons"] = comparison
        packet["adjacent_reads"] = compare_adjacent(packet)
        packet["port_holds"] = port_holds(packet)
        if packet["version"] == 5:
            packet["victim_contrasts"], packet["victim_differences"] = victim_contrasts(packet)
        if "mi_mask" in packet:
            packet["local_cells"], packet["local_returns"] = local_returns(packet)
            for item in packet["local_returns"]:
                page = "same row" if item["own_row"] else "opposing row"
                print(f"{page}, {item['state']}, {item['witness']}: "
                      f"hold {item['holds']}, service {item['service']}")
        elif packet["version"] == 6:
            packet["width_contrasts"] = width_contrasts(packet)
        packet["first_sampled_zero"] = first_zero(comparison)
        packet["phase_coverage"] = phase_coverage(comparison)
        packets.append(packet)
        all_comparisons = (comparison + packet["adjacent_reads"] + packet.get("victim_contrasts", [])
                           + packet.get("width_contrasts", []) + packet.get("local_cells", []))
        unresolved = sum(not row["matched"] for row in all_comparisons)
        print(f"{path}: SRW1 {packet['count']}/{packet['expected']} visits, "
              f"flags {packet['flags']:#x}, {unresolved}/{len(all_comparisons)} unresolved contrasts, "
              f"guest {packet['mailbox']['result'] if packet['mailbox'] else 'raw only'}")
        failed |= (packet["count"] != packet["expected"] or bool(packet["flags"])
                   or unresolved != 0 or not packet["mailbox"] or not passing_result(packet["mailbox"]))
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    if args.reciprocal:
        if len(packets) != 2:
            parser.error("--reciprocal requires two packets")
        try:
            check_reciprocal(*packets)
        except ValueError as error:
            parser.exit(1, f"{error}\n")
        print(f"{packets[0]['count']} reciprocal SRW1 visits matched")
    return int(args.check and failed)


if __name__ == "__main__":
    raise SystemExit(main())
