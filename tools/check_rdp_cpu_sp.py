#!/usr/bin/env python3
"""Decode the mapped CPU × SP crossover, progress and refill prefix scopes."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">21I")
ROW = struct.Struct(">99I")
TAIL_ROW = struct.Struct(">104I")
DEFERRED_ROW = struct.Struct(">107I")
RASTER_ROW = struct.Struct(">111I")
TAPS = ("quiet", "current", "sp_dram", "sp_len", "sp_status")
ARMS = len(TAPS) * 2 * 2 * 4
PROGRESS_TAPS = ("sp_status", "sp_dram", "sp_len", "dmem")
PROGRESS_REGS = (0xa4040010, 0xa4040004, 0xa4040008, 0xa400053c)
PROGRESS_AGES = (30, 45, 60, 75, 90, 120)
PROGRESS_ARMS = len(PROGRESS_TAPS) * len(PROGRESS_AGES) * 2 * 2
TAIL_CUTS = (1, 2, 4, 8, 47)
TAIL_TAPS = ("quiet", "sp_status", "sp_dram")
TAIL_PROFILES = ((1, 0), (0, 1), (0, 0))
TAIL_ARMS = len(TAIL_CUTS) * len(TAIL_TAPS) * len(TAIL_PROFILES) * 4
DEFERRED_CUTS = (8, 47)
DEFERRED_TAPS = (0, 1, 3)
DEFERRED_ARMS = len(DEFERRED_CUTS) * len(DEFERRED_TAPS) * 2 * 2 * 2 * 4
RASTER_SITES = {
    "color_interior": ("color", 20, 12),
    "depth_interior": ("depth", 20, 12),
    "depth_lower": ("depth", 20, 20),
    "color_frontier": ("color", 20, 16),
    "depth_frontier": ("depth", 20, 16),
    "depth_guard": ("depth", 0, 16),
}
TAIL_OBSERVERS = (*TAIL_TAPS, "current", *RASTER_SITES)
RASTER_TAPS = (0, 3, *range(4, len(TAIL_OBSERVERS)))
RASTER_ARMS = len(DEFERRED_CUTS) * len(RASTER_TAPS) * 2 * 2 * 4
CLEAR_COLOR = 0x294b294b
CLEAR_DEPTH = 0xfffcfffc
DEFERRED_OFFERS = (16384 + 4096, 24576 + 4096)
LAST_TAG = 0x716d9bc3 ^ (0x10001 * 79)


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def relative(span, origin):
    return [delta(span[0], origin[1]), delta(span[1], origin[0])]


def halfwords(word):
    return (word >> 16, word & 0xffff)


def tap(words):
    lo, value, hi = words
    return {"count": [lo, hi], "value": value}


def decode(raw):
    magic = raw[:4]
    progress = magic == b"JRA2"
    raster = magic == b"JRA5"
    deferred = magic == b"JRA4" or raster
    tail_scope = magic == b"JRA3" or deferred
    layout = RASTER_ROW if raster else DEFERRED_ROW if deferred else TAIL_ROW if tail_scope else ROW
    arms = (RASTER_ARMS if raster else DEFERRED_ARMS if deferred else
            TAIL_ARMS if tail_scope else PROGRESS_ARMS if progress else ARMS)
    if magic not in (b"JRA1", b"JRA2", b"JRA3", b"JRA4", b"JRA5") or len(raw) != HEADER.size + layout.size * 2 * arms:
        raise ValueError("Invalid mapped arbitration packet")
    (_, stride, trials, complete, errors, base, end, color, depth, scan, commands,
     code, cpu_pc, sp_pc, cpu_data, near, remote, window, h_start, v_start, vi_control) = HEADER.unpack_from(raw)
    if (stride != layout.size or trials != 2 * arms or complete > trials or
            (code, cpu_data, near, remote, window) != (0x801a4000, 0x1a6800, 0x1a9400, 0x5a9400, 2048)
            or not code <= cpu_pc < sp_pc < code + 1280):
        raise ValueError("Invalid mapped arbitration header")
    if complete and (h_start, v_start, vi_control) != (0x006c02ec, 0x002501ff, 0x13016):
        raise ValueError("Unexpected mapped arbitration video settings")

    rows = []
    for i in range(complete):
        w = layout.unpack_from(raw, HEADER.size + i * stride)
        visit, place, order, factors, observer, flags, epoch, edge_lo, beam = w[:9]
        ordinal = i if i < arms else 2 * arms - 1 - i
        if progress:
            ordinal, expected_live = divmod(ordinal, 2)
            expected_factors = 2 + 4 * expected_live
            expected_order = 1
        else:
            ordinal, expected_factors = divmod(ordinal, 4)
            ordinal, expected_order = (ordinal, 1) if tail_scope else divmod(ordinal, 2)
        if deferred:
            ordinal, expected_live = divmod(ordinal, 2)
            taps = RASTER_TAPS if raster else DEFERRED_TAPS
            ordinal, tap_kind = divmod(ordinal, len(taps))
            ordinal, cut = divmod(ordinal, len(DEFERRED_CUTS))
            expected_observer, expected_place = (ordinal, 1 - ordinal) if raster else divmod(ordinal, 2)
            expected_factors |= 4 * expected_live
            prefix, tail_observer = w[99:101]
            if (prefix, tail_observer) != (DEFERRED_CUTS[cut], taps[tap_kind]):
                raise ValueError(f"Unexpected deferred prefix or observer at row {i}")
        elif tail_scope:
            ordinal, tap_kind = divmod(ordinal, len(TAIL_TAPS))
            case, cut = divmod(ordinal, len(TAIL_CUTS))
            expected_place, expected_observer = TAIL_PROFILES[case]
            prefix, tail_observer = w[99:101]
            if (prefix, tail_observer) != (TAIL_CUTS[cut], tap_kind):
                raise ValueError(f"Unexpected JRA3 prefix or observer at row {i}")
        else:
            expected_observer, expected_place = divmod(ordinal, 2)
        if (visit, place, order, factors, observer) != (
                int(i >= arms), expected_place, expected_order, expected_factors, expected_observer):
            raise ValueError(f"Unexpected mapped arbitration row {i}")
        offers = [
            dict(write=list(w[j:j + 2]), accept=list(w[j + 2:j + 4]),
                 beam=w[j + 4], accepted_beam=w[j + 5], end=w[j + 6])
            for j in range(9, 37, 7)
        ]
        gate, demand, sp_reg, sp_data, observed_order, observed_tap, *sample = w[42:70]
        opened, current, accepted_end, status, anchor_mi, anchor_beam, closed = sample[:7]
        sp_offer = list(sample[7:9])
        cpu_open, cpu_first, cpu_close, checksum, window_close = sample[9:14]
        early, late = tap(sample[14:17]), tap(sample[17:20])
        beam_start, beam_end = sample[20:]
        fetched, irq, sp_irq = (list(w[j:j + 2]) for j in range(70, 76, 2))
        current_final, status_final, mi_final = w[76:79]
        sp_post, sp_ack, dp_ack, payload_errors, source_errors = list(w[79:84]), *w[84:88]
        color_hash, depth_hash, *paint = w[88:99]
        source = (near, remote)[place]
        anchor = dict(count=[opened, closed], current=current, end=accepted_end, status=status,
                      mi=anchor_mi, beam=anchor_beam)
        kind = PROGRESS_TAPS[observer % len(PROGRESS_TAPS)] if progress else TAPS[observer]
        row = dict(visit=visit, placement=place, source=source, order=order, factors=factors,
                   observer=kind, flags=flags, beam_edge=[edge_lo, epoch], beam=beam,
                   anchor=anchor, offers=offers, gate=gate, demand=demand, sp_reg=sp_reg,
                   sp_data=sp_data, tap=observed_tap, sp_offer=sp_offer, sp_pre=list(w[37:42]),
                   cpu_open=cpu_open, cpu_first=cpu_first, cpu_close=cpu_close, checksum=checksum,
                   window_close=window_close, early=early, late=late, beam_start=beam_start, beam_end=beam_end,
                   fetched=fetched, irq=irq, sp_irq=sp_irq, current=current_final, status=status_final,
                   mi=mi_final, sp_post=sp_post, sp_ack=sp_ack, dp_ack=dp_ack, payload_errors=payload_errors,
                   source_errors=source_errors, color_hash=color_hash, depth_hash=depth_hash,
                   pixels=paint[:4], depths=paint[4:8], guards=paint[8])
        if tail_scope:
            row.update(prefix=prefix, tail_observer=TAIL_OBSERVERS[tail_observer], tail=tap(w[101:104]))
        live = not (progress or deferred) or bool(factors & 4)
        if deferred:
            row.update(background="live" if live else "parked", held_end=tap(w[104:107]))
        if raster:
            site = RASTER_SITES.get(row["tail_observer"])
            if site:
                surface, x, y = site
                address = 0xa0000000 | ((color if surface == "color" else depth) + (y * 256 + x) * 2)
                clear = CLEAR_COLOR if surface == "color" else CLEAR_DEPTH
                settled = tap(w[108:111])
                if w[107] != address:
                    raise ValueError(f"Invalid surface tap address at row {i}")
                value = row["tail"]["value"]
                row["publication"] = dict(address=address, surface=surface, x=x, y=y, clear=clear,
                                          settled=settled, written_halves=sum(old != new for old, new in zip(
                                              halfwords(clear), halfwords(value), strict=True)))
                if not flags and row["tail"]["count"][1]:
                    if ((not live or row["tail_observer"] == "depth_guard") and value != clear or
                            not 0 <= delta(settled["count"][1], settled["count"][0]) <= 512):
                        raise ValueError(f"Invalid surface state or settled aperture at row {i}")
            elif any(w[107:]):
                raise ValueError(f"Unexpected surface tap at row {i}")
        if progress:
            row.update(background="live" if live else "parked",
                       programmed_age=PROGRESS_AGES[observer // len(PROGRESS_TAPS)],
                       programmed_issue=72 + 12 * place)
        if not flags:
            valid_anchor = base <= current < accepted_end if live else current == accepted_end and not status & 0x740
            if (observed_order != order or demand != 0x801a6800 or current_final != end or
                    offers[-1]["end"] != end or not valid_anchor or anchor_mi & 0x20 or
                    not mi_final & 0x20 or dp_ack & 0x21 or sp_ack & 1 or
                    payload_errors or source_errors or row["guards"]):
                raise ValueError(f"Invalid mapped arbitration guard at row {i}")
            if progress and (observed_tap != PROGRESS_REGS[observer % len(PROGRESS_TAPS)] or
                             sp_reg != 0xa4040008 or sp_data != 319 or
                             (not live and accepted_end != offers[0]["end"])):
                raise ValueError(f"Unexpected JRA2 descriptor or tap at row {i}")
            if deferred:
                held = row["held_end"]
                if ((not live and accepted_end != offers[0]["end"]) or
                        held["value"] != accepted_end or
                        delta(held["count"][0], window_close) < 0 or
                        not 0 <= delta(held["count"][1], held["count"][0]) <= 512 or
                        delta(offers[2]["write"][0], held["count"][1]) < 0 or
                        any(not 0 <= delta(offer["write"][0], epoch) - due <= 128
                            for offer, due in zip(offers[2:], DEFERRED_OFFERS, strict=True))):
                    raise ValueError(f"Unexpected JRA4 held END at row {i}")
                if tail_observer == 3 and (row["tail"]["value"] & 7 or
                                            not current <= row["tail"]["value"] <= accepted_end):
                    raise ValueError(f"Unexpected JRA4 prefix CURRENT at row {i}")
            if tail_scope and (sp_reg, sp_data, observed_tap) != (
                    0xa4040008 if factors & 2 else 0xa4040010, 319 if factors & 2 else 0,
                    0xa4100008 if observer == 1 else 0):
                raise ValueError(f"Unexpected JRA3 descriptor or early tap at row {i}")
        if gate and cpu_close:
            edge = row["beam_edge"]
            row["anchor_age"] = relative(anchor["count"], edge)
            row["cpu_age"] = relative([cpu_open, cpu_open], edge)
            row["sp_age"] = relative(sp_offer, edge)
            row["first_end_age"] = relative(offers[1]["accept"], edge)
            row["skew"] = relative(sp_offer, [cpu_open, cpu_open])
            row["cpu_count"] = [delta(cpu_close, cpu_open)] * 2
            row["cpu_first_count"] = [delta(cpu_first, cpu_open)] * 2
            row["through_early_count"] = [delta(early["count"][1], cpu_open)] * 2
            row["post_tap_count"] = [delta(cpu_close, early["count"][1])] * 2
            row["close_age"] = relative([cpu_close, cpu_close], edge)
            for name, cut in (("early", early), ("late", late)):
                cut["age"] = relative(cut["count"], edge)
                cut["from_sp_offer"] = relative(cut["count"], sp_offer)
                if kind == "sp_dram" and factors & 2 and source <= cut["value"] <= source + 320:
                    cut["sp_advance"] = cut["value"] - source
            if tail_scope and row["tail"]["count"][1]:
                post = row["tail"]
                post["age"] = relative(post["count"], edge)
                post["from_sp_offer"] = relative(post["count"], sp_offer)
                post["from_cpu_close"] = relative(post["count"], [cpu_close, cpu_close])
                if raster:
                    post["from_first_end"] = relative(post["count"], offers[1]["accept"])
                if row["tail_observer"] == "sp_dram" and factors & 2:
                    post["sp_advance"] = post["value"] - source if source <= post["value"] <= source + 320 else None
                if row["tail_observer"] == "sp_status":
                    post["busy"] = bool(post["value"] & 4)
                if row["tail_observer"] == "current":
                    post["advance"] = post["value"] - current
                    post["unread"] = accepted_end - post["value"]
                    post["fetched_to_held_end"] = post["value"] == accepted_end
            if deferred:
                row["held_end"]["age"] = relative(row["held_end"]["count"], edge)
                row["later_offer_from_prefix"] = [
                    relative(offer["write"], [cpu_close, cpu_close]) for offer in offers[2:]]
        if offers[-1]["write"][1]:
            for name in ("fetched", "irq", "sp_irq"):
                if row[name][1]:
                    row[name + "_from_final_offer"] = relative(row[name], offers[-1]["write"])
                    row[name + "_from_window"] = relative(row[name], [gate, gate])
        if fetched[1] and irq[1]:
            row["fetched_to_irq"] = relative(irq, fetched)
        if progress:
            for cut in (early, late):
                cut["settled"] = progress_settled(kind, cut["value"], source)
        rows.append(row)
    return dict(magic=magic.decode(), sha256=sha256(raw).hexdigest(), trials=trials, complete=complete, errors=errors,
                base=base, end=end, color=color, depth=depth, scan=scan, commands=commands,
                code=code, cpu_pc=cpu_pc, sp_pc=sp_pc, cpu_data=cpu_data, sources=[near, remote], window=window,
                vi=dict(h_start=h_start, v_start=v_start, control=vi_control), rows=rows)


def intersection(spans):
    lo = max(pair[0] for pair in spans)
    hi = min(pair[1] for pair in spans)
    return [lo, hi] if lo <= hi else None


def opening(rows):
    fields = ("anchor_age", "cpu_age", "sp_age", "first_end_age", "skew")
    spans = {field: intersection([row[field] for row in rows]) for field in fields}
    anchor = {(row["anchor"]["current"], row["anchor"]["end"], row["anchor"]["beam"] & 0x3fe,
               row["beam_start"] & 0x3fe) for row in rows}
    return dict(intersection=spans, phase_match=len(anchor) == 1 and all(x is not None for x in spans.values()),
                anchors=sorted(anchor))


def signed(spans):
    def linear(terms):
        lo = sum(spans[i][0 if sign > 0 else 1] * sign for i, sign in terms)
        hi = sum(spans[i][1 if sign > 0 else 0] * sign for i, sign in terms)
        return [lo, hi]

    return dict(cpu_only=linear(((1, 1), (0, -1))),
                sp_only=linear(((2, 1), (0, -1))),
                both_minus_singles=linear(((3, 1), (1, -1), (2, -1), (0, 1))))


def quartets(capture):
    groups = {}
    for row in capture["rows"]:
        fields = ("visit", "placement", "order", "observer")
        if capture["magic"] in ("JRA4", "JRA5"):
            fields += ("background",)
        if capture["magic"] in ("JRA3", "JRA4", "JRA5"):
            fields += ("prefix", "tail_observer")
        key = tuple(row[field] for field in fields)
        groups.setdefault(key, {})[row["factors"] & 3] = row
    return {key: [group[i] for i in range(4)] for key, group in groups.items()
            if len(group) == 4 and not any(row["flags"] for row in group.values())}


def cohorts(capture):
    result = []
    for key, rows in quartets(capture).items():
        if capture["magic"] == "JRA5" and key[-1] != "quiet":
            continue
        phase = opening(rows)
        offer_ages = []
        for i in range(len(rows[0]["offers"])):
            offers = [row["offers"][i] for row in rows]
            writes = [relative(offer["write"], row["beam_edge"])
                      for offer, row in zip(offers, rows, strict=True)]
            accepts = [relative(offer["accept"], row["beam_edge"])
                       for offer, row in zip(offers, rows, strict=True)]
            beam = {(offer["beam"] & 0x3fe, offer["accepted_beam"] & 0x3fe) for offer in offers}
            offer_ages.append(dict(write=intersection(writes), accept=intersection(accepts),
                                   same_beam=len(beam) == 1))
        schedule_match = all(offer["accept"] is not None and offer["same_beam"] for offer in offer_ages)
        values = {field: signed([row[field] for row in rows])
                  for field in ("cpu_count", "cpu_first_count", "through_early_count", "post_tap_count",
                                "fetched_from_final_offer", "irq_from_final_offer",
                                "fetched_from_window", "irq_from_window", "fetched_to_irq")}
        cuts = {}
        for name in ("early", "late"):
            bracket = intersection([row[name]["age"] for row in rows])
            sp_bracket = intersection([row[name]["from_sp_offer"] for row in rows])
            cuts[name] = dict(intersection=bracket, sp_intersection=sp_bracket,
                              phase_match=phase["phase_match"] and bracket is not None and sp_bracket is not None,
                              values=[row[name]["value"] for row in rows])
            if rows[0]["observer"] == "current":
                cuts[name]["signed"] = signed([[row[name]["value"]] * 2 for row in rows])
        result.append(dict(cohort=key, **phase, end_schedule_match=phase["phase_match"] and schedule_match,
                           offer_ages=offer_ages, skews=[row["skew"] for row in rows], signed=values, cuts=cuts))
    return result



def progress_settled(kind, value, source):
    if kind == "sp_status":
        return not value & 4
    if kind == "sp_dram":
        return value == source + 320
    if kind == "sp_len":
        return value == 0xff8
    return value == LAST_TAG


def progress_comparison(capture):
    pairs, sweeps = {}, {}
    for row in capture["rows"]:
        if row["flags"]:
            continue
        key = tuple(row[k] for k in ("visit", "placement", "observer", "programmed_age"))
        pairs.setdefault(key, {})[row["background"]] = row
        sweeps.setdefault((*key[:-1], row["background"]), []).append(row)
    contrasts = []
    for key, pair in pairs.items():
        if len(pair) != 2:
            continue
        parked, live = pair["parked"], pair["live"]
        launch = intersection([parked["sp_age"], live["sp_age"]])
        aperture = intersection([parked["early"]["from_sp_offer"], live["early"]["from_sp_offer"]])
        beam = (parked["beam_start"] & 0x3fe) == (live["beam_start"] & 0x3fe)
        change = None
        if key[2] == "sp_dram" and all("sp_advance" in row["early"] for row in pair.values()):
            change = live["early"]["sp_advance"] - parked["early"]["sp_advance"]
        contrasts.append(dict(pair=key, same_beam=beam, issue_overlap=launch, tap_overlap=aperture,
                              phase_match=beam and launch is not None and aperture is not None,
                              sampled=[parked["early"], live["early"]], live_minus_parked_bytes=change))
    bounds = []
    for key, sweep in sweeps.items():
        # The matching later read provides an upper bound when all early
        # visits are still active. Treat separate launches as observations.
        ordered = [row["early"] for row in sorted(sweep, key=lambda row: row["programmed_age"])]
        settled = [cut for cut in ordered if cut["settled"]]
        unsettled = [cut for cut in ordered if not cut["settled"]]
        lo = max((cut["from_sp_offer"][0] for cut in unsettled), default=None)
        hi = min(cut["from_sp_offer"][1] for cut in (settled or [row["late"] for row in sweep]))
        bounds.append(dict(sweep=key, last_unsettled_lower=lo, first_settled_upper=hi,
                           settled_early=len(settled), sampled=len(ordered),
                           reversed_bounds=lo is not None and lo > hi))
    return dict(contrasts=contrasts, bounds=bounds)

def tail_comparison(capture):
    groups = quartets(capture)
    intervals, observations = [], []
    raster = capture["magic"] == "JRA5"
    deferred = raster or capture["magic"] == "JRA4"
    prefixes = DEFERRED_CUTS if deferred else TAIL_CUTS
    observers = (("current", *RASTER_SITES) if raster else
                 ("sp_status", "current") if deferred else TAIL_TAPS[1:])
    interval_rows = {}
    for key, primary in groups.items():
        if key[-1] != "quiet":
            continue
        prefix = key[-2]
        for observer in observers:
            measured = groups.get((*key[:-1], observer))
            if measured is None:
                continue
            for a, b in zip(primary, measured, strict=True):
                aperture = intersection([a["early"]["from_sp_offer"], b["early"]["from_sp_offer"]])
                close = intersection([a["close_age"], b["close_age"]])
                observations.append(dict(
                    cohort=key[:-1], observer=observer, factors=a["factors"],
                    phase_match=opening([a, b])["phase_match"] and aperture is not None and close is not None,
                    early_overlap=aperture, close_overlap=close, sample=b["tail"],
                    post_tap_change=b["post_tap_count"][0] - a["post_tap_count"][0]))
        if prefix == prefixes[0]:
            previous_prefix, previous = 0, primary
            cost = [row["post_tap_count"] for row in primary]
        else:
            previous_prefix = prefixes[prefixes.index(prefix) - 1]
            previous = groups.get((*key[:-2], previous_prefix, "quiet"))
            if previous is None:
                continue
            cost = [[b["post_tap_count"][0] - a["post_tap_count"][0]] * 2
                    for a, b in zip(previous, primary, strict=True)]
        combined = primary if previous_prefix == 0 else previous + primary
        phase = opening(combined)
        early = intersection([row["early"]["from_sp_offer"] for row in combined])
        phase["phase_match"] = phase["phase_match"] and early is not None
        interval = dict(cohort=key[:-2], from_prefix=previous_prefix, to_prefix=prefix,
                        **phase, early_overlap=early, signed=signed(cost))
        intervals.append(interval)
        if deferred:
            interval_rows[(*key[:-2], previous_prefix, prefix)] = (interval, combined)
    result = dict(intervals=intervals, observations=observations)
    if deferred:
        result["background_comparisons"] = compare_backgrounds(interval_rows)
    if raster:
        result["publication"] = publication_comparison(groups)
    return result


def publication_comparison(groups):
    results = []
    for key, early in groups.items():
        if key[-2] != DEFERRED_CUTS[0] or key[-1] not in RASTER_SITES:
            continue
        late = groups.get((*key[:-2], DEFERRED_CUTS[-1], key[-1]))
        if late is None:
            continue
        for factor, samples in enumerate(zip(early, late, strict=True)):
            if any((*key[:-2], row["prefix"], observer) not in groups
                   for row in samples for observer in ("quiet", "current")):
                continue
            quiet, current, close, early_overlap = [], [], [], []
            for row in samples:
                prefix_key = (*key[:-2], row["prefix"])
                q = groups[(*prefix_key, "quiet")][factor]
                c = groups[(*prefix_key, "current")][factor]
                controls = (row, q, c)
                quiet.append(q)
                current.append(c)
                close.append(intersection([arm["close_age"] for arm in controls]))
                early_overlap.append(intersection([arm["early"]["from_sp_offer"] for arm in controls]))
            phase = opening([*samples, *quiet, *current])
            matched = (phase["phase_match"] and all(span is not None for span in close + early_overlap))
            cursors = [row["tail"]["value"] for row in current]
            values = [row["tail"]["value"] for row in samples]
            witnesses = [row["publication"] for row in samples]
            results.append(dict(
                cohort=key[:-2], observer=key[-1], factors=samples[0]["factors"],
                phase_match=matched, intersection=phase["intersection"], early_overlap=early_overlap,
                close_overlap=close, current=cursors, held_end=[row["held_end"]["value"] for row in samples],
                cursor_apertures=[row["tail"] for row in current],
                quiet_cpu=[row["post_tap_count"] for row in quiet],
                aperture=[row["tail"] for row in samples], publication=witnesses,
                value_changed=values[0] != values[1],
                newly_written=any(a == b and c != b for a, b, c in
                                  zip(halfwords(values[0]), halfwords(witnesses[0]["clear"]),
                                      halfwords(values[1]), strict=True)),
            ))
    return results


def compare_backgrounds(intervals):
    results = []
    for key, (live, live_rows) in intervals.items():
        if key[-3] != "live":
            continue
        other = intervals.get((*key[:-3], "parked", *key[-2:]))
        if other is None:
            continue
        parked, parked_rows = other
        both = live_rows + parked_rows
        # Each quartet has its own expected cursor and END. Pair the time
        # apertures and beam across backgrounds, retaining those distinct cursors.
        phase = opening(both)
        beam = {(row["anchor"]["beam"] & 0x3fe, row["beam_start"] & 0x3fe) for row in both}
        early = intersection([row["early"]["from_sp_offer"] for row in both])
        matched = (live["phase_match"] and parked["phase_match"] and
                   all(span is not None for span in phase["intersection"].values()) and
                   len(beam) == 1 and early is not None)
        contrast = {name: [span[0] - parked["signed"][name][1], span[1] - parked["signed"][name][0]]
                    for name, span in live["signed"].items()}
        results.append(dict(cohort=key[:-3], from_prefix=key[-2], to_prefix=key[-1],
                            phase_match=matched, intersection=phase["intersection"],
                            early_overlap=early, anchors=phase["anchors"], live=live["signed"],
                            parked=parked["signed"], live_minus_parked=contrast))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Require all guest guards and visits")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    if result["magic"] == "JRA2":
        result["progress"] = progress_comparison(result)
    else:
        result["cohorts"] = cohorts(result)
        if result["magic"] in ("JRA3", "JRA4", "JRA5"):
            result["tail"] = tail_comparison(result)
    print(json.dumps(result, indent=2))
    return int(args.check and (result["complete"] != result["trials"] or result["errors"] != 0))


if __name__ == "__main__":
    raise SystemExit(main())
