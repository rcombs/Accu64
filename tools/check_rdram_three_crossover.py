#!/usr/bin/env python3
"""Check RTC1's SP/DPC/PI crossover packet and expose timed witnesses."""

import argparse
from collections import Counter, defaultdict
from itertools import combinations, permutations
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">4s24I")
KEY = Struct(">4H5Bb2x")
WITNESS = Struct(">40I")
ROW_BYTES = KEY.size + WITNESS.size
MASK = 0xffffffff
PI, SP, DP = 1, 2, 4
CLIENTS = {PI: "pi", SP: "sp", DP: "dp"}
COHORTS = ("pi-only", "solo", "forced", "pair", "triad", "occupied", "insertion")
OBSERVERS = ("dry", "sp-word", "dp-cursor", "pi-word", "owner-cursor", "pi-tail", "sp-status", "dp-status")
PAGES = (0x1d0000, 0x1d0800)
GUARD, PI_GUARD = 0x69784219, 0x6a3db493
SP_TAG = 0xb921af64


def elapsed(start, end):
    return (end - start) & MASK


def payload(asset, cart, offset=0):
    def half(i):
        return (i * 0x9e37 ^ i >> 3 ^ 0x4567) & 0xffff

    i = (cart - asset + offset) // 2
    return half(i) << 16 | half(i + 1)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = mailbox_decode(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 4036, "RTX1"):
            raise ValueError("Expected a #4036 RTX1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RTX1 header")
    (magic, version, stride, profile, planned, count, flags, origin, cart, asset, code, pi_pc, sp_pc, dp_pc,
     rsp_offer, rsp_tap, vi, hs, vs, ri, lat, pulse, page, release, duration) = HEADER.unpack_from(data)
    if (magic != b"RTX1" or version != 1 or profile not in (6, 7, 8, 9, 10) or stride != ROW_BYTES
            or len(data) != HEADER.size + planned * stride or count > planned
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Bad RTX1 packet layout")
    rows = []
    for i in range(planned):
        if count < planned and (i < planned - count if profile in (7, 10) else i >= count):
            continue
        start = HEADER.size + i * stride
        pi_age, dp_age, tap_age, slots, clients, observer, page_index, swap, cohort, dp_half = KEY.unpack_from(data, start)
        w = WITNESS.unpack_from(data, start + KEY.size)
        rows.append(dict(
            index=i, pi_age=pi_age, dp_age=dp_age, dp_half=dp_half, tap_age=tap_age, slots=slots, clients=clients,
            observer=OBSERVERS[observer], target=page_index, swap=swap, cohort=COHORTS[cohort],
            bank=w[:3], opening=w[3:6], pi=w[6:8], sp=w[8:10], dpc=w[10:12], tap=w[12:14],
            tap_word=w[14], marker=w[15:17], retire=w[17:19], state=w[19:23], probe=w[23:25],
            probe_word=w[25], ri=w[26], prime=w[27], half_tap=w[28:32], local=w[32], sp_cursor=w[33], pi_dram=w[34],
            pi_cart=w[35], pi_status=w[36], pending=w[37], ack=w[38], flags=w[39],
        ))
    return dict(profile=profile, planned=planned, count=count, flags=flags, origin=origin, cart=cart, asset=asset,
                code=code, launch_pcs=(pi_pc, sp_pc, dp_pc), rsp_pcs=(rsp_offer, rsp_tap),
                vi=(vi, hs, vs), ri=ri, domain=(lat, pulse, page, release), elapsed=duration,
                mailbox=mailbox, rows=rows)


def check(packet):
    if (packet["flags"] or packet["count"] != packet["planned"] or not passing_result(packet["mailbox"])
            or packet["vi"][0] & 3 or packet["vi"][1:] != (0, 0x03ff0000)
            or not packet["ri"] & 0x20000 or packet["domain"] != (0x40, 0x12, 7, 3)
            or packet["cart"] % 512 or not 0 <= packet["cart"] - packet["asset"] < 512):
        raise ValueError(f"RTX1 setup or result failed, flags {packet['flags']:#x}")
    for r in packet["rows"]:
        origin = r["opening"][2]
        bank_lo, bank_hi, bank = r["bank"]
        mask = r["clients"]
        sp_page = PAGES[r["swap"]]
        dp_page = PAGES[1 - r["swap"]]
        dp_list = dp_page + 0x100
        dp_end = dp_list + (8 if mask & DP else 0)
        target = (sp_page, dp_page, 0x1d1000)[r["target"]] + 0x280
        expected_primer = 0x37fd549b
        expected_probe_word = 0xab421c00 | ((target >> 11) & 255)
        if (r["flags"] or elapsed(r["opening"][0], origin) != 4
                or elapsed(r["opening"][0], r["opening"][1]) != 1
                or elapsed(packet["origin"], origin) % 3 or elapsed(bank_lo, bank_hi) > 128
                or not 256 <= elapsed(bank_hi, origin) <= 384 or bank & 0x30000 != 0x30000
                or r["ri"] != bank or elapsed(bank_lo, r["probe"][1]) >= 2910
                or elapsed(origin, r["pi"][0]) != r["pi_age"]
                or elapsed(origin, r["sp"][0]) != 1160
                or elapsed(origin, r["dpc"][0]) != r["dp_age"]
                or (r["tap_age"] - r["dp_age"] >= 26 and elapsed(origin, r["tap"][0]) != r["tap_age"])
                or (r["tap_age"] - r["dp_age"] < 26 and
                    (elapsed(r["dpc"][1], r["tap"][0]) > 16 or elapsed(r["dpc"][0], r["tap"][0]) > 24))
                or elapsed(origin, r["retire"][0]) != 1680 or elapsed(origin, r["probe"][0]) != 1800
                or r["dp_half"] not in (-1, 0)
                or tuple(elapsed(r[key][0], stamp)
                         for key, stamp in zip(("pi", "sp", "dpc"), r["half_tap"][:3], strict=True))
                    != (2, 2, 2 + r["dp_half"])
                or elapsed(r["tap"][0], r["half_tap"][3]) not in (1, 2)
                or mask & SP and r["sp_cursor"] != sp_page + 0x2c8
                or not r["marker"][1] or elapsed(r["sp"][1], r["marker"][1]) > 520
                or r["state"][0] & 15 != 3 or r["state"][1] != dp_end or r["state"][2] & 0x740
                or r["state"][3] != (8 if mask & PI else 0) or r["pi_status"] != r["state"][3]
                or r["pi_dram"] != 0x1d1500 + (128 if mask & PI else 0)
                or r["pi_cart"] != packet["cart"] + (128 if mask & PI else 0)
                or r["pending"] & 0x31 != (0x11 if mask & PI else 1) or r["ack"] & 0x31
                or r["prime"] != expected_primer or r["probe_word"] != expected_probe_word):
            raise ValueError(f"RTX1 row {r['index']} failed, flags {r['flags']:#x}")
        pi_observer = r["observer"] in ("pi-word", "pi-tail")
        marker = payload(packet["asset"], packet["cart"], 124 if r["observer"] == "pi-tail" else 0)
        owner_pending = 0x1d4880 <= r["local"] < 0x1d4f80
        if (r["observer"] == "sp-word" and r["local"] not in (GUARD, (SP_TAG ^ r["swap"]) if mask & SP else GUARD)
                or r["observer"] == "dp-cursor" and r["local"] not in (dp_list, dp_end)
                    and not (r["cohort"] == "occupied" and owner_pending)
                or r["observer"] == "owner-cursor" and not owner_pending
                or r["observer"] == "sp-status" and r["local"] & 1
                or r["observer"] == "dp-status" and r["local"] & ~0x7ff
                or pi_observer and r["tap_word"] not in (PI_GUARD, marker if mask & PI else PI_GUARD)
                or (r["observer"] == "dry" or pi_observer) and r["local"]
                or not pi_observer and r["tap_word"]):
            raise ValueError(f"RTX1 row {r['index']} has invalid observer data")


def slot_floor(row, rsp_pc):
    """Earliest scalar slot in half CPU clocks from the Count epoch."""
    # 40 taken-loop visits replace one linear pass through three words.
    # Count starts before the CPU's release SW and the RSP can only be later.
    instructions = rsp_pc[0] // 4 + 39 * 3 + 7 + row["slots"]
    return 4 * elapsed(row["opening"][2], row["sp"][0]) + 3 * instructions


def observation(packet, r):
    epoch = r["opening"][2]
    if r["observer"] == "sp-word":
        port = SP
        new = r["local"] == SP_TAG ^ r["swap"]
    elif r["observer"] == "dp-cursor":
        port = DP
        new = r["local"] == PAGES[1 - r["swap"]] + 0x108
    elif r["observer"] == "pi-word":
        port = PI
        new = r["tap_word"] == payload(packet["asset"], packet["cart"])
        early, late = stamp_span(r, "tap")
        return port, new, early + 8, late
    else:
        return None
    # The post-read marker is an upper boundary for an already observed
    # publication. Its negative Cause tap cannot bound the read from below.
    # The marker instruction is five scalar RSP clocks after the
    # local tap. IRQ propagation can only increase that distance.
    return port, new, slot_floor(r, packet["rsp_pcs"]), 4 * elapsed(epoch, r["marker"][1]) + 2 - 15


def row_groups(packet):
    groups = defaultdict(list)
    for r in packet["rows"]:
        groups[visit_key(r)].append(r)
    return groups


def aperture(rows):
    """Intersection of Count ages after the same rising BANK state."""
    lo = max(elapsed(r["bank"][1], r["opening"][2]) for r in rows)
    hi = min(elapsed(r["bank"][0], r["opening"][2]) for r in rows)
    return (lo, hi) if lo <= hi and len({r["bank"][2] for r in rows}) == 1 else None


def stamp_span(r, key):
    e = r["opening"][2]
    clocks = 4 * elapsed(e, r[key][0])
    taps = {"pi": 0, "sp": 1, "dpc": 2, "tap": 3}
    if key in taps:
        clocks += 2 * (elapsed(r[key][0], r["half_tap"][taps[key]]) - 1)
    return clocks, 4 * elapsed(e, r[key][1]) + 2


def visit_key(row):
    return row["cohort"], row["swap"], row["clients"], row["pi_age"], row["dp_age"], row["dp_half"]


def forced_last(row):
    if row["clients"] & PI:
        return PI if row["pi_age"] == 260 else row["clients"] ^ PI
    return DP if row["dp_age"] > 1358 else SP


def analyse(packet):
    groups = row_groups(packet)
    signatures = defaultdict(set)
    for key, rows in groups.items():
        clean = [r for r in rows if r["observer"] == "dry"]
        if key[0] == "forced" and len(clean) == 3 and aperture(clean):
            vector = tuple(elapsed(*r["probe"]) for r in clean)
            signatures[(key[1], key[2], vector)].add(forced_last(clean[0]))
    result = []
    for key, rows in groups.items():
        cohort, swap, mask, pi, dp, dp_half = key
        clean = [r for r in rows if r["observer"] == "dry"]
        if len(clean) != 3 or not aperture(clean):
            continue
        ports = [port for port in CLIENTS if mask & port]
        vector = tuple(elapsed(*r["probe"]) for r in clean)
        matches = signatures[swap, mask, vector]
        # The calibrated signatures apply to two-client paths only.
        last = next(iter(matches)) if len(matches) == 1 else None
        baseline = {r["target"]: elapsed(*r["probe"]) for r in clean}
        offers = {port: stamp_span(clean[0], name) for port, name in ((PI, "pi"), (SP, "sp"), (DP, "dpc"))
                  if port in ports}
        useful = {port: [offers[port][0], stamp_span(clean[0], "retire")[1]] for port in ports}
        calls = defaultdict(list)
        changed = []
        for r in rows:
            sample = observation(packet, r)
            if sample is None:
                continue
            port, new, lo, hi = sample
            if port not in offers:
                continue
            # Outcomes from a different terminal-page read become
            # diagnostics. The dry rows keep their independent timing.
            if (elapsed(*r["probe"]) != baseline[r["target"]] or not aperture([r, *clean])
                    or any(max(stamp_span(r, name)[0], offers[c][0]) > min(stamp_span(r, name)[1], offers[c][1])
                           for c, name in ((PI, "pi"), (SP, "sp"), (DP, "dpc")) if c in offers)):
                changed.append((r["index"], CLIENTS[port], new))
                continue
            calls[port].append((r["slots"], new, lo, hi))
            limb = 1 if new else 0
            useful[port][limb] = (min(useful[port][1], hi) if new else max(useful[port][0], lo))
        inconsistent = {port for port, (lower, upper) in useful.items() if lower > upper}
        separated = []
        local_slots = []
        for a, b in permutations(ports, 2):
            if a not in inconsistent and b not in inconsistent and useful[a][1] < useful[b][0]:
                separated.append((CLIENTS[a], CLIENTS[b]))
            if a in (SP, DP) and b in (SP, DP):
                first_new = min((sample[0] for sample in calls[a] if sample[1]), default=1000)
                last_old = max((sample[0] for sample in calls[b] if not sample[1]), default=-1)
                if first_new < last_old:
                    local_slots.append((CLIENTS[a], CLIENTS[b], first_new, last_old))
        status_taps = [(r["observer"], r["slots"], r["local"], stamp_span(r, "marker"))
                       for r in rows if r["observer"] in ("sp-status", "dp-status")]
        observed_sequences = []
        for first, middle, last_port in permutations(tuple(CLIENTS[p] for p in ports), 3):
            if (first, middle) in separated and (middle, last_port) in separated:
                observed_sequences.append(dict(publication_order=(first, middle, last_port),
                    initial_decision=dict(chosen=first, contender=middle, eligibility="unresolved"),
                    handoff=dict(chosen=middle, contender=last_port, eligibility="unresolved")))
        result.append(dict(cohort=cohort, swap=swap, clients=mask, pi_age=pi, dp_age=dp, dp_half=dp_half,
                           bank_age=aperture(clean), probe_count=vector,
                           last_page_client=CLIENTS.get(last), offer=offers, useful_data=useful,
                           samples={CLIENTS[k]: v for k, v in calls.items()}, separated_publications=separated,
                           incompatible_observation_intervals=sorted(CLIENTS[k] for k in inconsistent),
                           local_slot_constraints=local_slots, unmatched_or_changed_observers=changed,
                           occupied_pre_offer=[r["local"] for r in rows if r["observer"] == "owner-cursor"],
                           readiness_taps=status_taps, observed_sequences=observed_sequences))
    return result


def closure(edges):
    """Bounds on three signed delay differences. None means inconsistent."""
    nodes = (SP, DP, PI)
    dist = {(a, b): 0 if a == b else float("inf") for a in nodes for b in nodes}
    for a, b, cap in edges:
        dist[a, b] = min(dist[a, b], cap)
    for m in nodes:
        for a in nodes:
            for b in nodes:
                dist[a, b] = min(dist[a, b], dist[a, m] + dist[m, b])
    return dist if all(dist[a, a] >= 0 for a in nodes) else None


def models(groups):
    # Hypothesis only. For a single offer per client, interpret the
    # calibrated last-page witness as the second client. PI delivery
    # can span parcels, so this is a test of the proxy, not a grant log.
    evidence = []
    pairs = (("sp", "dp"), ("dp", "pi"), ("pi", "sp"))
    limits = dict.fromkeys(pairs)
    for row in groups:
        label = row["last_page_client"]
        if row["cohort"] not in ("pair", "forced") or not label:
            continue
        a, b = sorted(row["offer"], key=lambda c: CLIENTS[c] == label)
        lo, hi = row["offer"][a][0], row["offer"][b][1]
        evidence.append((a, b, hi - lo))
        forward, backward = (CLIENTS[a], CLIENTS[b]), (CLIENTS[b], CLIENTS[a])
        pair = forward if forward in limits else backward
        low, high = limits[pair] or (None, None)
        if pair == forward:
            high = hi - lo if high is None else min(high, hi - lo)
        else:
            low = lo - hi + 1 if low is None else max(low, lo - hi + 1)
        limits[pair] = low, high

    candidates = []
    for order in permutations((SP, DP, PI)):
        rank = {port: n for n, port in enumerate(order)}
        edges = [(a, b, hi - (rank[a] > rank[b])) for a, b, hi in evidence]
        if closure(edges) is not None:
            candidates.append((rank, edges))
    grid = []
    example_vectors = set()
    for row in groups:
        if row["cohort"] not in ("triad", "insertion"):
            continue
        feasible = set()
        offers = row["offer"]
        for rank, edges in candidates:
            for ordering in permutations((SP, DP, PI)):
                strict = [int(rank[a] > rank[b]) for a, b in zip(ordering, ordering[1:])]
                constraints = []
                for i, j in combinations(range(3), 2):
                    a, b = ordering[i], ordering[j]
                    constraints.append((a, b, offers[b][1] - offers[a][0] - sum(strict[i:j])))
                fit = closure(edges + constraints)
                if fit is None:
                    continue
                feasible.add(tuple(CLIENTS[k] for k in ordering))
                delay = {k: min(fit[k, j] for j in offers) for k in offers}
                example_vectors.add((tuple(sorted(rank, key=rank.get)), delay[PI] - delay[SP], delay[DP] - delay[SP]))
        supported = [order for order in sorted(feasible)
                     if all(order.index(a) < order.index(b) for a, b in row["separated_publications"])]
        grid.append(dict(swap=row["swap"], pi_age=row["pi_age"], dp_age=row["dp_age"], dp_half=row["dp_half"],
                         predicted_publication_orders=sorted(feasible),
                         compatible_with_separated_publications=supported,
                         separated_publications=row["separated_publications"],
                         local_slot_constraints=row["local_slot_constraints"],
                         readiness_taps=row["readiness_taps"], observed_sequences=row["observed_sequences"]))
    # Illustrative point policies are sampled from the feasible
    # differences above. Predictions use only the launch apertures,
    # then compare against the independent public-data observations.
    triads = [row for row in groups if row["cohort"] in ("triad", "insertion")]
    def predict(vector, row):
        rank, pi_delay, dp_delay = vector
        delays = {SP: 0, PI: pi_delay, DP: dp_delay}
        return tuple(CLIENTS[c] for c in sorted(rank, key=lambda c: (row["offer"][c][0] + delays[c], rank.index(c))))

    example = None
    outcomes = {}
    for vector in sorted(example_vectors):
        signature = tuple(predict(vector, row) for row in triads)
        outcomes.setdefault(signature, vector)
    best = 0
    for left, right in combinations(outcomes, 2):
        different = [i for i, (a, b) in enumerate(zip(left, right, strict=True)) if a[:2] != b[:2]]
        if len(different) > best:
            best = len(different)
            example = dict(vectors=(outcomes[left], outcomes[right]), disagreement=[
                dict(swap=triads[i]["swap"], pi_age=triads[i]["pi_age"], dp_age=triads[i]["dp_age"], dp_half=triads[i]["dp_half"],
                     first_two=(left[i][:2], right[i][:2]),
                     separated_publications=triads[i]["separated_publications"],
                     local_slot_constraints=triads[i]["local_slot_constraints"])
                for i in different])
    sums = [sum(bound) if all(value is not None for value in bound) else None
            for bound in zip(*(limits[p] or (None, None) for p in pairs))]
    return dict(
        conditional_thresholds={"→".join(k): v for k, v in limits.items()}, conditional_sum=sums,
        observed_pairs=len(evidence), illustrative_competing_models=example,
        consistent_tie_ranks=[tuple(CLIENTS[c] for c in sorted(rank, key=rank.get)) for rank, _ in candidates],
        example_delay_vectors=sorted(example_vectors)[:16], triad=grid,
        units="half CPU clocks; example delays are PI minus SP and DPC minus SP",
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--raw", action="store_true", help="Decode a failed scout")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    packets = []
    for path in args.packet:
        packet = decode(path.read_bytes())
        if not args.raw:
            check(packet)
        if not args.raw or not packet["flags"]:
            packet["groups"] = analyse(packet)
            packet["model"] = models(packet["groups"])
        packets.append(packet)
        if not args.json:
            faults = Counter(row["flags"] for row in packet["rows"] if row["flags"])
            print(f"{path}: RTX1 {packet['profile']}, {packet['count']}/{packet['planned']} visits, flags {packet['flags']:#x}")
            if faults:
                print(faults)
    if args.json:
        print(json.dumps(packets, indent=2))


if __name__ == "__main__":
    main()
