#!/usr/bin/env python3
"""Decode JRA6, JRA7 and JRA8 held-range publication timing."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_cpu_sp import CLEAR_COLOR, CLEAR_DEPTH, HEADER, halfwords, relative, tap

ROW = Struct(">69I")
WITHIN_ROW = Struct(">71I")
LATE_ROW = Struct(">70I")
AGES = (96, 192, 320, 480, 720, 960, 1200, 1440, 1632, 1920, 2016,
        2112, 2208, 2496, 2960, 3040, 3200, 3424, 3600, 3808, 4096, 4608)
SITES = (("color", 20, 12), ("depth", 20, 12), ("color", 20, 16), ("depth", 20, 16),
         ("color", 20, 20), ("depth", 20, 20), ("depth", 0, 16))
OBSERVERS = ("color12", "depth12", "color16", "depth16", "color20", "depth20", "guard", "current", "sp_status")
ARMS = len(AGES) * len(OBSERVERS) * 2
ROW_AGES = (1536, 1664, *range(1792, 1889, 16), 1952, 1984, *range(2016, 2049, 8),
            *range(2064, 2137, 8), 2140, *range(2144, 2233, 8), 2236, *range(2240, 2297, 8), 2368, 2496)
ROW_SITES = (("color", 20, 16), ("color", 72, 16), ("color", 0, 16))
ROW_OBSERVERS = ("left", "right", "guard", "current")
ROW_WIDTHS = (92, 76)
ROW_ARMS = len(ROW_AGES) * len(ROW_OBSERVERS) * len(ROW_WIDTHS)
LATE_AGES = (3424, 3528, 3600, *range(3624, 3793, 24), 3808)
LATE_LEADS = (32, 80)
LATE_OBSERVERS = OBSERVERS[4:]
LATE_SITES = SITES[4:]
LATE_ARMS = len(LATE_AGES) * len(LATE_LEADS) * len(LATE_OBSERVERS) * 2
HELD_CURSOR, HELD_UNREAD, MI_DP = 440, 20432, 0x20


def phase_match(*rows):
    if any(r is None or r["flags"] for r in rows):
        return None
    if len({(r["beam"] & 0x3fe, r["tap_beam"] & 0x3fe,
             r["offers"][1]["accepted_beam"] & 0x3fe) for r in rows}) != 1:
        return None
    overlaps = {}
    axes = ("issue_age", "accept_age", "issue_from_dma") if all(r["active"] for r in rows) else (
        "issue_age", "accept_age")
    for axis in axes:
        lo = max(r[axis][0] for r in rows)
        hi = min(r[axis][1] for r in rows)
        if lo > hi:
            return None
        overlaps[axis] = [lo, hi]
    return overlaps


def decode(raw):
    within = raw[:4] == b"JRA7"
    late = raw[:4] == b"JRA8"
    if within:
        plan, labels, sites, arms, layout = ROW_AGES, ROW_OBSERVERS, ROW_SITES, ROW_ARMS, WITHIN_ROW
    elif late:
        plan, labels, sites, arms, layout = LATE_AGES, LATE_OBSERVERS, LATE_SITES, LATE_ARMS, LATE_ROW
    else:
        plan, labels, sites, arms, layout = AGES, OBSERVERS, SITES, ARMS, ROW
    if raw[:4] not in (b"JRA6", b"JRA7", b"JRA8") or len(raw) != HEADER.size + 2 * arms * layout.size:
        raise ValueError("Invalid publication packet")
    (_, stride, total, complete, flags, start, end, color, depth, scan, commands, code,
     load_pc, sp_pc, cpu_data, near, remote, sp_lead, h_start, v_start, vi_control) = HEADER.unpack_from(raw)
    if ((stride, total, code, cpu_data, near, remote, sp_lead) !=
            (layout.size, 2 * arms, 0x801a4000, 0x1a6800, 0x1a9400, 0x5a9400, 32) or
            complete > total or not code <= sp_pc < load_pc < code + 1280):
        raise ValueError("Invalid publication layout")
    if complete and (h_start, v_start, vi_control) != (0x006c02ec, 0x002501ff, 0x13016):
        raise ValueError("Unexpected publication VI configuration")
    rows = []
    for i in range(complete):
        w = layout.unpack_from(raw, HEADER.size + i * stride)
        visit, age, observer, active, errors, epoch, edge_lo, beam, address = w[:9]
        ordinal = i if i < arms else total - i - 1
        if within:
            ordinal, want_observer = divmod(ordinal, len(labels))
            age_index, width_index = divmod(ordinal, len(ROW_WIDTHS))
            width, width_commands = w[69:71]
            want_active = 0
            if (width != ROW_WIDTHS[width_index] or
                    (width_commands == commands) != (width_index == 0)):
                raise ValueError(f"Unexpected geometry in row {i}")
        else:
            ordinal, want_active = divmod(ordinal, 2)
            age_index, want_observer = divmod(ordinal, len(labels))
            if late:
                lead_index, age_index = divmod(age_index, len(plan))
                lead = w[69]
                if lead != LATE_LEADS[lead_index]:
                    raise ValueError(f"Unexpected SP offer lead in row {i}")
                observer -= OBSERVERS.index(LATE_OBSERVERS[0])
        if (visit, age, observer, active) != (i // arms, plan[age_index], want_observer, want_active):
            raise ValueError(f"Unexpected publication visit {i}")
        offers = [dict(write=list(w[j:j + 2]), accept=list(w[j + 2:j + 4]),
                       beam=w[j + 4], accepted_beam=w[j + 5], end=w[j + 6])
                  for j in range(9, 37, 7)]
        sp_offer = list(w[37:39])
        observed, held, settled = (tap(w[j:j + 3]) for j in (39, 42, 45))
        (mi_held, tap_beam, current, status, raw_mi, sp_ack, dp_ack, sp_dram, sp_rdlen, sp_status,
         color_hash, depth_hash, guards, payload_errors, source_errors) = w[48:63]
        first_accept = offers[1]["accept"]
        first_end = offers[1]["end"]
        issue = [observed["count"][0]] * 2
        row = dict(visit=visit, age=age, observer=labels[observer], active=bool(active), flags=errors,
                   beam=beam, beam_edge=[edge_lo, epoch], tap_beam=tap_beam, address=address, offers=offers,
                   sp_offer=sp_offer, tap=observed, held_end=held, mi_held=mi_held, settled=settled,
                   issue_age=relative(issue, first_accept), read_age=relative(observed["count"], first_accept),
                   accept_age=relative(first_accept, [edge_lo, epoch]), issue_from_dma=relative(issue, sp_offer),
                   dma_age=relative(observed["count"], sp_offer),
                   current=current, status=status, raw_mi=raw_mi, sp_ack=sp_ack, dp_ack=dp_ack,
                   sp_post=[sp_dram, sp_rdlen, sp_status], color_hash=color_hash, depth_hash=depth_hash,
                   guards=guards, payload_errors=payload_errors, source_errors=source_errors,
                   fetched=list(w[63:65]), irq=list(w[65:67]), sp_irq=list(w[67:69]))
        if within:
            row.update(width=width, commands=width_commands)
        if late:
            row["lead"] = lead
        if observer < len(sites):
            surface, x, y = sites[observer]
            clear = CLEAR_COLOR if surface == "color" else CLEAR_DEPTH
            expected = 0xa0000000 | ((color if surface == "color" else depth) + (y * 256 + x) * 2)
            if not errors and address != expected:
                raise ValueError(f"Unexpected marker address in row {i}")
            final = halfwords(settled["value"])
            read = halfwords(observed["value"])
            if observed["value"] == clear:
                state = "clear"
            elif read == final:
                state = "written"
            elif all(value in (corresponding, clear & 0xffff) for value, corresponding in zip(read, final)):
                state = "partial"
            else:
                state = "transient"
            row.update(surface=surface, x=x, y=y, clear=clear, state=state)
            if within:
                row["halfwords"] = read
        else:
            if not errors and address != (0xa4100008, 0xa4040010)[observer - len(sites)]:
                raise ValueError(f"Unexpected register address in row {i}")
            if row["observer"] == "current":
                row["offset"] = observed["value"] - start
                row["unread"] = first_end - observed["value"]
            else:
                row["busy"] = bool(observed["value"] & 4)
        rows.append(row)
    return dict(magic=raw[:4].decode(), sha256=sha256(raw).hexdigest(), total=total, complete=complete,
                flags=flags, start=start, end=end,
                color=color, depth=depth, scan=scan, commands=commands, code=code, load_pc=load_pc, sp_pc=sp_pc,
                source=remote, sp_lead=sp_lead, vi=[h_start, v_start, vi_control], rows=rows)


def comparison(report):
    if report.get("magic") == "JRA7":
        return within_row_comparison(report)
    if report.get("magic") == "JRA8":
        return late_age_comparison(report)
    index = {(r["visit"], r["age"], r["active"], r["observer"]): r for r in report["rows"]}
    matches = []
    for key, r in index.items():
        visit, age, active, observer = key
        if observer not in OBSERVERS[:len(SITES)]:
            continue
        current = index.get((visit, age, active, "current"))
        status = index.get((visit, age, active, "sp_status"))
        phase = phase_match(r, current, status)
        matches.append(dict(key=key, phase=phase, state=r["state"], value=r["tap"]["value"],
                            issue=r["issue_age"], read=r["read_age"], dma=r["dma_age"],
                            current=current and current["offset"], unread=current and current["unread"],
                            busy=status and status["busy"]))
    surfaces = {(visit, age, observer, active): r for r in matches
                for visit, age, active, observer in (r["key"],)}
    pairs = []
    for (visit, age, observer, active), quiet in surfaces.items():
        live = surfaces.get((visit, age, observer, True))
        if active or live is None:
            continue
        q_phase, l_phase = quiet["phase"], live["phase"]
        common = None
        if q_phase and l_phase:
            overlap = {axis: [max(q_phase[axis][0], l_phase[axis][0]), min(q_phase[axis][1], l_phase[axis][1])]
                       for axis in ("issue_age", "accept_age")}
            if all(lo <= hi for lo, hi in overlap.values()):
                common = overlap
        pairs.append(dict(key=(visit, age, observer), phase=common,
                          quiet=quiet["state"], dma=live["state"], busy=live["busy"],
                          cursors=[quiet["current"], live["current"]]))
    return dict(markers=matches, dma_pairs=pairs)


def within_row_index(report):
    return {(r["visit"], r["width"], r["age"], r["observer"]): r for r in report["rows"]}


def within_row_comparison(report):
    index = within_row_index(report)
    cohorts, transitions = [], []
    for visit in (0, 1):
        for width in ROW_WIDTHS:
            history = {"left": [], "right": []}
            for age in ROW_AGES:
                key = (visit, width, age)
                left, right, guard, cursor = (index.get((*key, site)) for site in ROW_OBSERVERS)
                match = phase_match(left, right, guard, cursor)
                if not match:
                    continue
                cohorts.append(dict(key=key, phase=match, left=left["state"], right=right["state"],
                                    values=[left["tap"]["value"], right["tap"]["value"]],
                                    reads=[left["read_age"], right["read_age"]], current=cursor["offset"],
                                    unread=cursor["unread"], guard=guard["tap"]["value"]))
                if cursor["offset"] == HELD_CURSOR and guard["state"] == "clear":
                    history["left"].append(left)
                    history["right"].append(right)
            sites = {name: publication_transition(rows) for name, rows in history.items()}
            left, right = (sites[name]["bracket"] for name in ("left", "right"))
            transitions.append(dict(visit=visit, width=width, **sites,
                                    right_minus_left=[right[0] - left[1], right[1] - left[0]]
                                    if left and right else None))
    width_pairs = []
    for visit in (0, 1):
        for age in ROW_AGES:
            arms = [[index.get((visit, width, age, site)) for site in ROW_OBSERVERS] for width in ROW_WIDTHS]
            match = phase_match(*arms[0], *arms[1])
            if match and all(arm[ROW_OBSERVERS.index("current")]["offset"] == HELD_CURSOR for arm in arms):
                width_pairs.append(dict(visit=visit, age=age, phase=match, widths=ROW_WIDTHS,
                                        states=[[r["state"] for r in arm[:2]] for arm in arms],
                                        values=[[r["tap"]["value"] for r in arm[:2]] for arm in arms]))
    width_transitions = []
    for visit in (0, 1):
        wide, narrow = (t for t in transitions if t["visit"] == visit)
        signed = {}
        for name in ("left", "right"):
            a, b = wide[name]["bracket"], narrow[name]["bracket"]
            signed[name] = [b[0] - a[1], b[1] - a[0]] if a and b else None
        width_transitions.append(dict(visit=visit, narrow_minus_original=signed))
    return dict(cohorts=cohorts, transitions=transitions,
                width_pairs=width_pairs, width_transitions=width_transitions)


def publication_transition(rows):
    first = next((row for row in rows if row["state"] != "clear"), None)
    before = next((row for row in reversed(rows)
                   if first and row["age"] < first["age"] and row["state"] == "clear"), None)
    return dict(last_clear=before, first_changed=first,
                bracket=[before["read_age"][0], first["read_age"][1]] if before and first else None,
                mixed=[row for row in rows if row["state"] == "partial"])


def held_publication_cohort(arm):
    _, _, guard, cursor = arm[:4]
    return (cursor["offset"] == HELD_CURSOR and cursor["unread"] == HELD_UNREAD and guard["state"] == "clear"
            and all(not row["mi_held"] & MI_DP and row["held_end"]["value"] == row["offers"][1]["end"]
                    for row in arm))


def late_age_comparison(report):
    index = {(row["visit"], row["lead"], row["age"], row["active"], row["observer"]): row
             for row in report["rows"]}
    cohorts, pairs, transitions = [], [], []
    markers = LATE_OBSERVERS[:2]
    for visit in (0, 1):
        for lead in LATE_LEADS:
            observations = {active: {marker: [] for marker in markers} for active in (False, True)}
            for age in LATE_AGES:
                key = (visit, lead, age)
                arms = [[index.get((*key, active, name)) for name in LATE_OBSERVERS] for active in (False, True)]
                arm_phases = [phase_match(*arm) for arm in arms]
                for active, arm, phase in zip((False, True), arms, arm_phases, strict=True):
                    if phase is None:
                        continue
                    color, depth, guard, cursor, status = arm
                    held = held_publication_cohort(arm)
                    cohorts.append(dict(visit=visit, lead=lead, age=age, active=active, phase=phase, held=held,
                                        current=cursor["offset"], unread=cursor["unread"], mi=cursor["mi_held"],
                                        status=status["tap"], guard=guard["tap"],
                                        markers=[dict(state=row["state"], value=row["tap"]["value"],
                                                      elapsed=row["read_age"], sp_offer=row["sp_offer"],
                                                      from_offer=row["dma_age"]) for row in (color, depth)]))
                phase = phase_match(*arms[0], *arms[1])
                if not phase or not all(arm_phases) or not all(held_publication_cohort(arm) for arm in arms):
                    continue
                pairs.append(dict(visit=visit, lead=lead, age=age, phase=phase,
                                  quiet=[row["state"] for row in arms[0][:2]],
                                  dma=[row["state"] for row in arms[1][:2]],
                                  busy=arms[1][-1]["busy"]))
                for active, arm in zip((False, True), arms, strict=True):
                    for marker, row in zip(markers, arm[:2], strict=True):
                        observations[active][marker].append(row)
            for marker in markers:
                quiet, dma = (publication_transition(observations[active][marker]) for active in (False, True))
                a, b = quiet["bracket"], dma["bracket"]
                transitions.append(dict(visit=visit, lead=lead, site=marker, quiet=quiet, dma=dma,
                                        dma_minus_quiet=[b[0] - a[1], b[1] - a[0]] if a and b else None))
    return dict(cohorts=cohorts, pairs=pairs, transitions=transitions)


def shared_publication_phases(reports):
    indexes = [within_row_index(report) for report in reports]
    matches = {}
    for visit, width, age, observer in indexes[0]:
        if observer != "current":
            continue
        key = (visit, width, age)
        arms = [[index.get((*key, site)) for site in ROW_OBSERVERS] for index in indexes]
        phase = phase_match(*(row for arm in arms for row in arm))
        if phase and all(held_publication_cohort(arm) for arm in arms):
            matches[key] = phase
    return matches


def transition_phases(site, phases):
    result = {}
    for endpoint in ("last_clear", "first_changed"):
        row = site[endpoint]
        if row:
            key = (row["visit"], row["width"], row["age"])
            result[endpoint] = dict(age=row["age"], phase=phases.get(key))
    return result


def absolute_comparison(report, references):
    if any(r["magic"] != "JRA7" for r in (report, *references)):
        raise ValueError("Absolute publication timing requires JRA7 packets")
    if len(references) != 2 or len({r["sha256"] for r in references}) != 2:
        raise ValueError("Reference packets must come from two independent cold captures")
    if any(r["flags"] or r["complete"] != r["total"] or any(row["flags"] for row in r["rows"])
           for r in references):
        raise ValueError("Absolute publication references must pass the guest checks")

    def layout(r):
        fields = ("start", "end", "color", "depth", "scan", "code", "load_pc", "sp_pc", "vi")
        commands = {(row["width"], row["commands"]) for row in r["rows"]}
        return tuple(r[field] for field in fields), commands

    reference_layout = layout(references[0])
    if layout(references[1]) != reference_layout:
        raise ValueError("Absolute publication references use different fixture layouts")
    observed_layout, observed_commands = layout(report)
    reference_addresses, reference_commands = reference_layout
    if observed_layout != reference_addresses or observed_commands - reference_commands:
        raise ValueError("Packet and references use different fixture layouts")

    ref_phases = shared_publication_phases(references)
    observed_phases = shared_publication_phases((report, *references))
    transitions = [within_row_comparison(r)["transitions"] for r in (*references, report)]
    sites = []
    for a, b, measured in zip(*transitions, strict=True):
        for name in ("left", "right"):
            peers = (a[name], b[name])
            reference_brackets = [p["bracket"] for p in peers]
            ref_endpoints = [transition_phases(p, ref_phases) for p in peers]
            if not all(reference_brackets) or any(not cut["phase"] for p in ref_endpoints for cut in p.values()):
                raise ValueError(f"Missing matched reference bracket for visit {a['visit']}, width {a['width']}, {name}")
            hardware = [min(r[0] for r in reference_brackets), max(r[1] for r in reference_brackets)]
            witness = measured[name]
            bracket = witness["bracket"]
            endpoints = transition_phases(witness, observed_phases)
            error, reason = None, None
            if bracket is None:
                status, reason = "unresolved", "missing clear-to-changed bracket at held CURRENT"
            elif any(not cut["phase"] for cut in endpoints.values()):
                status, reason = "unresolved", "transition endpoints do not share the hardware apertures"
            else:
                error = [bracket[0] - hardware[1], bracket[1] - hardware[0]]
                status = "early" if error[1] < 0 else "late" if error[0] > 0 else "overlap"
            sites.append(dict(visit=a["visit"], width=a["width"], site=name, reference_brackets=reference_brackets,
                              reference_endpoints=ref_endpoints, hardware_band=hardware, observed=bracket,
                              endpoints=endpoints, signed_error=error, status=status, reason=reason))
    return dict(reference_sha256=[r["sha256"] for r in references], sites=sites,
                pass_count=sum(s["status"] == "overlap" for s in sites),
                passed=report["complete"] == report["total"] and all(s["status"] == "overlap" for s in sites))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require the guest checks")
    parser.add_argument("--reference", nargs=2, type=Path, metavar=("COLD_A", "COLD_B"),
                        help="compare absolute JRA7 transitions with two qualified cold packets")
    parser.add_argument("--check-absolute", action="store_true", help="require all eight absolute transitions to overlap")
    args = parser.parse_args()
    if args.check_absolute and not args.reference:
        parser.error("--check-absolute requires --reference COLD_A COLD_B")
    try:
        report = decode(args.packet.read_bytes())
        report["compared"] = comparison(report)
        if args.reference:
            references = [decode(path.read_bytes()) for path in args.reference]
            report["absolute"] = absolute_comparison(report, references)
    except (OSError, ValueError) as err:
        parser.exit(1, f"{err}\n")
    print(json.dumps(report, indent=2))
    guest_failed = report["flags"] != 0 or report["complete"] != report["total"]
    return int((args.check and guest_failed) or (args.check_absolute and not report["absolute"]["passed"]))


if __name__ == "__main__":
    raise SystemExit(main())
