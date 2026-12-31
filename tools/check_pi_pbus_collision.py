#!/usr/bin/env python3
"""Decode sparse PI PIO/DMA crossover visits and retained destination data."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .check_rdram_post_grant_row import difference, intersection, signed
    from .scope_mailbox import decode as mailbox
else:
    from check_rdram_post_grant_row import difference, intersection, signed
    from scope_mailbox import decode as mailbox

FIELDS = """
magic version profile expected count flags stride elapsed origin code source_pc offer_pc read_pc
status_pc terminal_pc asset within_source cross_source pio_source pio_word mi_version initial_ri
final_ri destination bytes busy_at_entry cart_signature usb_status hardware_revision firmware
firmware_revision
""".split()
STATE = "dram cart status lat pwd pgs rls mask vi_control vi_h vi_v".split()
ROW = """
geometry active kind known age reverse flags beam_before beam_after ri_after pi_status pi_cart
pi_dram mi ack_status ack_mi mismatches guards terminal_lo terminal_hi
""".split()
TAGGED_ROW = ROW[:-2] + ["primer_address", "primer_word"] + ROW[-2:]
ROWS = {1: ROW, 2: TAGGED_ROW, 3: TAGGED_ROW, 4: TAGGED_ROW, 5: TAGGED_ROW}
CLOCK = """
origin phase age target op active cart ri_lo ri_hi bank setup_lo setup_hi
offer_a offer_b offer_c offer_close open_a open_b open_c close_a close_b close_c value
status_lo status_hi status_value irq_last_lo irq_last_hi irq_lo irq_hi mi done
""".split()
HEADER = Struct(f">{len(FIELDS) + 2 * len(STATE)}I")
KINDS = ("unprobed", "count", "register", "pio", "pio-status", "status", "cursor", "first", "last", "pio-alt",
         "raw-mi")
PIO_KINDS = ("pio", "pio-status", "pio-alt")
GEOMETRY = ("within-page", "cross-page")
OLD = 0x621D930B
DENSE_VISITS = {3: 668, 4: 740}
RETURN_VISITS = {0: 248, 6: 276, 7: 276}
COMPACT_LEGACY_ROWS = 8
RECOVERY_FLANKS = (4, 5)
BAD_RECOVERY = 128


def pattern(address, asset):
    i = (address - asset) // 2

    def halfword(index):
        return ((index * 0x9E37) ^ (index >> 3) ^ 0x4567) & 0xFFFF

    return (halfword(i) << 16) | halfword(i + 1)


def relative(lo, hi, base):
    return [signed(lo - base), signed(hi - base)]


def dense_timing(row):
    c = row["c"]
    epoch = c["status_lo"]
    offer_half = signed(c["offer_b"] - c["offer_a"]) - 1
    offer_stamp = 2 * signed(c["offer_c"] - epoch) + offer_half
    # The last offer stamp precedes WR_LEN by three clocks, and the
    # last opening stamp precedes the shared LW by three clocks.
    offer = offer_stamp + 3
    timing = dict(epoch=epoch, offer=offer, domain=c["status_hi"], bank=c["bank"],
                  ri_bracket=[2 * signed(c["ri_lo"] - epoch), 2 * signed(c["ri_hi"] - epoch) + 1])
    if "cpu_aperture" in row:
        issue = 2 * signed(c["open_c"] - epoch) + row["cpu_open_half"] + 3
        close = 2 * signed(c["close_a"] - epoch) + row["cpu_close_half"]
        timing["load"] = [issue, close]
    if c["irq_hi"]:
        # This is a separate sticky latch observation, not the PIO
        # acceptance time. A late first-positive sample is one-sided.
        timing["mi_pi"] = [
            2 * signed(c["irq_last_lo"] - epoch) if c["irq_last_hi"] else None,
            2 * signed(c["irq_hi"] - epoch) + 1,
        ]
    return timing


def decode(raw):
    words = HEADER.unpack_from(raw)
    head = dict(zip(FIELDS, words[:len(FIELDS)], strict=True))
    head["saved"] = dict(zip(STATE, words[len(FIELDS):len(FIELDS) + len(STATE)], strict=True))
    head["restored"] = dict(zip(STATE, words[-len(STATE):], strict=True))
    if head["magic"] != 0x50424331 or head["version"] not in ROWS:
        raise ValueError("Invalid PBC1 header")
    row_fields = ROWS[head["version"]]
    record = Struct(f">{len(row_fields) + len(CLOCK) + 34}I")
    if head["stride"] != record.size or len(raw) != HEADER.size + head["count"] * record.size:
        raise ValueError("Unexpected PBC1 packet length")
    rows = []
    for words in record.iter_unpack(raw[HEADER.size:]):
        row = dict(zip(row_fields, words[:len(row_fields)], strict=True))
        row["age"] = signed(row["age"])
        row["c"] = c = dict(zip(CLOCK, words[len(row_fields):len(row_fields) + len(CLOCK)], strict=True))
        row["destination"] = list(words[-34:])
        row["visit"] = KINDS[row["kind"]]
        row["placement"] = GEOMETRY[row["geometry"]]
        row["pi_error"] = bool(row["pi_status"] & 4)
        if c["done"]:
            offer = c["offer_c"]
            row["offer_ri_aperture"] = [signed(offer - c["ri_hi"]), signed(c["offer_close"] - c["ri_lo"])]
            row["irq_aperture"] = relative(c["irq_last_lo"], c["irq_hi"], offer) if c["irq_last_hi"] and c["irq_hi"] else None
            row["irq_positive"] = relative(c["irq_lo"], c["irq_hi"], offer) if c["irq_hi"] else None
            if c["op"]:
                row["cpu_aperture"] = relative(c["open_c"], c["close_a"], offer)
                open_half = signed(c["open_b"] - c["open_a"]) - 1
                close_half = signed(c["close_b"] - c["close_a"]) - 1
                row["cpu_open_half"] = open_half
                row["cpu_close_half"] = close_half
                row["cpu_clocks"] = 2 * signed(c["close_a"] - c["open_c"]) + close_half - open_half
            if c["op"] == 3:
                row["post_pio_aperture"] = relative(c["status_lo"], c["status_hi"], offer)
            if (head["version"] in DENSE_VISITS or
                    head["version"] == 5 and (head["profile"] or len(rows) >= COMPACT_LEGACY_ROWS)):
                row["timing"] = dense_timing(row)
        if row["visit"] in PIO_KINDS:
            row["alias_addresses"] = [addr for addr in range(c["cart"], c["cart"] + head["bytes"] - 2, 2)
                                      if pattern(addr, head["asset"]) == c["value"]]
            row["value_class"] = ("requested" if c["value"] == head["pio_word"] else
                                  "primer" if c["value"] == row.get("primer_word") else
                                  "dma-source" if row["alias_addresses"] else "other")
        if row["visit"] in ("first", "last"):
            address = c["cart"] if row["visit"] == "first" else c["cart"] + head["bytes"] - 4
            row["value_class"] = ("old" if c["value"] == OLD else
                                  "committed" if c["value"] == pattern(address, head["asset"]) else "other")
        rows.append(row)
    return head, rows


def comparisons(rows):
    cells = defaultdict(dict)
    unprobed = {}
    parked = {}
    for r in rows:
        if r["flags"] or not r["c"]["done"]:
            continue
        cohort = r["reverse"], r["c"]["phase"], r["geometry"]
        if r["visit"] == "unprobed":
            unprobed[cohort] = r
        elif not r["active"]:
            parked[(*cohort, r["visit"])] = r
        else:
            cells[(*cohort, r["age"])][r["visit"]] = r
    pairs = []
    for key, cell in cells.items():
        reference = unprobed.get(key[:3])
        for name, r in cell.items():
            control = cell.get("count")
            control_key = key
            if control is None and name in ("first", "last", "cursor", "status"):
                control = reference
                control_key = (*key[:3], 0)
            if name == "count" or control is None:
                continue
            pair = dict(key=key, visit=name, control_key=control_key, control=control["visit"],
                        common_offer=intersection(r["offer_ri_aperture"], control["offer_ri_aperture"]),
                        same_bank=r["c"]["bank"] == control["c"]["bank"],
                        opening_delta=difference(r["cpu_aperture"], control.get("cpu_aperture")),
                        irq_delta=difference(r["irq_aperture"], control["irq_aperture"]),
                        status=r["pi_status"], value=r["c"]["value"])
            if control["visit"] == "count":
                pair["duration_delta_cpu_clocks"] = r["cpu_clocks"] - control["cpu_clocks"]
            solo = parked.get((*key[:3], "pio-alt" if name == "pio-alt" else "pio"))
            if solo and name in PIO_KINDS:
                pair["parked_duration_delta_cpu_clocks"] = r["cpu_clocks"] - solo["cpu_clocks"]
            if reference:
                pair["unprobed_irq_delta"] = difference(r["irq_aperture"], reference["irq_aperture"])
                pair["unprobed_common_offer"] = intersection(r["offer_ri_aperture"], reference["offer_ri_aperture"])
            if name == "pio-alt" and "pio" in cell:
                ordinary = cell["pio"]
                pair["primer_comparison"] = dict(
                    addresses=[ordinary["primer_address"], r["primer_address"]],
                    seeds=[ordinary["primer_word"], r["primer_word"]],
                    results=[ordinary["c"]["value"], r["c"]["value"]],
                    common_offer=intersection(r["offer_ri_aperture"], ordinary["offer_ri_aperture"]),
                    duration_delta_cpu_clocks=r["cpu_clocks"] - ordinary["cpu_clocks"],
                    irq_delta=difference(r["irq_aperture"], ordinary["irq_aperture"]),
                )
            pairs.append(pair)
    return pairs


def publication(rows):
    cells = defaultdict(list)
    for r in rows:
        if (not r["flags"] and r["c"]["done"] and r["visit"] in ("first", "last")
                and r["value_class"] in ("old", "committed")):
            cells[r["reverse"], r["c"]["phase"], r["geometry"], r["visit"]].append(r)
    edges = []
    for key, visits in cells.items():
        old = max((r["cpu_aperture"][0] for r in visits if r["value_class"] == "old"), default=None)
        new = min((r["cpu_aperture"][1] for r in visits if r["value_class"] == "committed"), default=None)
        edges.append(dict(key=key, aperture=[old, new], inverted=old is not None and new is not None and old > new))
    return edges


def pio_transition(rows):
    by_issue = defaultdict(set)
    for row in rows:
        by_issue[row["timing"]["load"][0]].add(row["value_class"])
    last = max((i for i, values in by_issue.items() if "primer" in values), default=None)
    first = min((i for i, values in by_issue.items() if "requested" in values), default=None)
    return dict(last_rejected=last, first_serviced=first,
                conflicting=[i for i, values in sorted(by_issue.items()) if len(values) > 1],
                nonmonotone=last is not None and first is not None and last >= first)


def observer_transition(rows, is_complete):
    old = [r["timing"]["load"][0] for r in rows if not is_complete(r)]
    new = [r["timing"]["load"][1] for r in rows if is_complete(r)]
    return [max(old, default=None), min(new, default=None)]


def matched_visitor(a, b):
    x, y = a["timing"], b["timing"]
    return (x["load"][0] == y["load"][0] and x["bank"] == y["bank"] and x["domain"] == y["domain"]
            and intersection(x["ri_bracket"], y["ri_bracket"]) is not None)


def dense_comparisons(rows, length):
    cohorts = defaultdict(list)
    for r in rows:
        if not (r["flags"] & ~BAD_RECOVERY) and "timing" in r:
            cohorts[r["geometry"], r["c"]["phase"]].append(r)
    summary = []
    for (geometry, phase), group in sorted(cohorts.items()):
        active = [r for r in group if r["active"] and (r["known"] == 0 or r["known"] in RECOVERY_FLANKS)]
        controls = {r["age"]: r for r in active if r["visit"] == "register"}
        unprobed = next((r for r in active if r["visit"] == "unprobed"), None)
        pairs = []
        matched = []
        for r in active:
            peer = controls.get(r["age"])
            if peer is None or peer is r or "load" not in r["timing"]:
                continue
            t, p = r["timing"], peer["timing"]
            a, b = t.get("mi_pi"), p.get("mi_pi")
            both_bracketed = a and b and None not in (*a, *b)
            same_opening = matched_visitor(r, peer)
            if same_opening:
                matched.append(r)
            pairs.append(dict(age=r["age"], visit=r["visit"], matched=same_opening,
                              opening=t["load"][0], close=t["load"][1], value=r["c"]["value"],
                              return_shift=t["load"][1] - p["load"][1],
                              mi_pi=a, peer_mi_pi=b,
                              mi_pi_shift=difference(a, b) if both_bracketed else None))
        pio = [r for r in matched if r["visit"] in PIO_KINDS]
        parked = [dict(visit=r["visit"], age=r["age"], load=r["timing"]["load"],
                       value=r["c"]["value"], pi_error=r["pi_error"]) for r in group if not r["active"]]
        summaries = dict(geometry=GEOMETRY[geometry], phase=phase, pio=pio_transition(pio),
                         pairs=pairs, parked=parked,
                         unprobed_mi_pi=unprobed["timing"].get("mi_pi") if unprobed else None)
        for visit, is_complete in (
            ("last", lambda r: r["value_class"] == "committed"),
            ("cursor", lambda r: r["c"]["value"] == r["c"]["cart"] + length),
            ("status", lambda r: not r["c"]["value"] & 1),
            ("raw-mi", lambda r: r["c"]["value"] & 0x10),
        ):
            summaries[visit] = observer_transition([r for r in matched if r["visit"] == visit], is_complete)
        summary.append(summaries)
    return summary


def dense_phase_pairs(rows):
    cells = defaultdict(dict)
    for row in rows:
        if not (row["flags"] & ~BAD_RECOVERY) and row["visit"] in PIO_KINDS and "timing" in row:
            cells[row["geometry"], row["age"], row["visit"], row["active"]][row["c"]["phase"]] = row
    result = []
    for key, pair in sorted(cells.items()):
        if pair.keys() != {0, 3}:
            continue
        first, second = pair[0], pair[3]
        a, b = first["timing"], second["timing"]
        result.append(dict(key=key, matched=matched_visitor(first, second),
                           offer_shift=b["offer"] - a["offer"], opening=a["load"][0],
                           close_shift=b["load"][1] - a["load"][1],
                           returns=[first["value_class"], second["value_class"]],
                           error=[first["pi_error"], second["pi_error"]]))
    return result


def return_comparisons(rows):
    cells = defaultdict(dict)
    for row in rows:
        if "timing" in row and "load" in row["timing"]:
            key = row["geometry"], row["active"], row["c"]["phase"], row["age"]
            cells[key][row["visit"]] = row
    result = []
    for key, cell in cells.items():
        control = cell.get("register")
        if control is None:
            continue
        for name, row in cell.items():
            if row is control:
                continue
            result.append(dict(
                key=key, visit=name, matched=matched_visitor(row, control),
                opening=row["timing"]["load"][0], close=row["timing"]["load"][1],
                clocks=row["cpu_clocks"], register_clocks=control["cpu_clocks"],
                signed_clocks=row["cpu_clocks"] - control["cpu_clocks"],
                value=row["c"]["value"], pi_error=row["pi_error"], flags=row["flags"],
            ))
    return result


def return_phases(rows):
    groups = defaultdict(dict)
    for row in rows:
        if "timing" not in row or row["visit"] != "last":
            continue
        geometry, phase = row["geometry"], row["c"]["phase"]
        relative_age = row["age"] - ((2529, 2647)[geometry] + phase)
        if relative_age in (-9, -6, -3):
            groups[geometry, phase][relative_age] = dict(value=row["value_class"], load=row["timing"]["load"])
    return [dict(geometry=GEOMETRY[geometry], phase=phase, last_word=markers)
            for (geometry, phase), markers in sorted(groups.items())]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    if raw.startswith(b"ASMB"):
        _, raw = mailbox(raw)
    head, rows = decode(raw)
    data = dict(header=head, rows=rows)
    if head["version"] in DENSE_VISITS:
        data["dense"] = dense_comparisons(rows, head["bytes"])
        data["phase_pairs"] = dense_phase_pairs(rows)
    elif head["version"] == 5:
        data["returns"] = return_comparisons(rows)
        data["publication_phases"] = return_phases(rows)
    else:
        data.update(comparisons=comparisons(rows), publication=publication(rows))
    print(json.dumps(data, indent=2))
    if args.check and (head["flags"] or head["count"] != head["expected"] or not rows or
                       (head["version"] in DENSE_VISITS and head["count"] != DENSE_VISITS[head["version"]]) or
                       (head["version"] == 5 and head["count"] != RETURN_VISITS.get(head["profile"])) or
                       any(r["flags"] or not r["c"]["done"] for r in rows)):
        parser.exit(1, "PBC1 did not pass the guest checks\n")


if __name__ == "__main__":
    main()
