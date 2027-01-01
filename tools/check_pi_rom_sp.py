#!/usr/bin/env python3
"""Decode PRS1 cartridge LW and autonomous SP DMA timing."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">92I")
ROW = Struct(">51I")
MOVE_ROW = {3: Struct(">58I"), 4: Struct(">59I")}
DIRECTIONS = ("parked", "to-sp", "from-sp")
ARMS = ("alu", "cart", "sp-only", "marker-alu", "marker-cart")
PHASES = (384, 1024)
DELAYS = (240, 280, 304, 320, 352, 376, 400, 420, 432, 448, 464, 488)
COMPACT = (0, 5, 8, 11)
EDGE_DELAYS = {
    1: (432, 440, 444, 448, 452, 456, 460, 464, 472),
    2: (432, 441, 444, 448, 452, 456, 460, 464, 472),
}
COMPACT_EDGE = (1, 3)
POLL_LIMIT = 128
IRQ_TAIL = 32
RSP_PREFIX = 11
MOVE_DELAYS = (439, 440, 441, 442, 448)


def delta(later, earlier):
    return ((later - earlier + 0x80000000) & 0xffffffff) - 0x80000000


def cells(profile, version):
    delays = DELAYS if profile else tuple(DELAYS[i] for i in COMPACT)
    edge_delays = EDGE_DELAYS[version]
    edge = edge_delays if profile else tuple(edge_delays[i] for i in COMPACT_EDGE)
    return (
        [(0, 0, arm) for arm in (0, 1)]
        + [(delay, direction, arm) for delay in delays for direction in (1, 2) for arm in range(3)]
        + [(delay, direction, arm) for delay in edge for direction in (1, 2) for arm in (3, 4)]
    )


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2510, "PRS1"):
            raise ValueError("Expected the #2510 PRS1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PRS1 header")
    words = HEADER.unpack_from(raw)
    keys = ("magic version profile count expected stride flags elapsed code access entry ram local cart "
            "dma_bytes signature usb_status hardware_revision firmware_version firmware_revision").split()
    packet = dict(zip(keys, words[:len(keys)], strict=True))
    version = packet["version"]
    moved = version in MOVE_ROW
    if version not in EDGE_DELAYS and not moved:
        raise ValueError("Unexpected PRS1 version")
    profile = packet["profile"]
    if profile not in ((2, 3) if moved else (0, 1)) or (mailbox and mailbox["parameter"] != profile):
        raise ValueError("Unexpected PRS1 profile")
    for index, name in enumerate(("saved", "before", "after", "restored")):
        start = len(keys) + index * 18
        values = words[start:start + 18]
        state = "vi_control vi_h_start vi_v_start mask pending ri busy pi_dram pi_cart pi_status".split()
        packet[name] = dict(zip(state, values[:10], strict=True), domain=values[10:])
    if mailbox:
        packet["result"] = mailbox["result"]
    if moved:
        lat_base = packet["before"]["domain"][0]
        move_cells = [(0, 0, 1, False)] + [(delay, 2, arm, completion)
                     for delay in MOVE_DELAYS for completion in (False, True) for arm in (3, 4)]
        move_schedule = [(lat, phase, *cell) for lat in range(lat_base, lat_base + 3)
                         for phase in range(6) for cell in move_cells]
        if profile == 3:
            move_schedule.reverse()
        expected, row_layout = len(move_schedule), MOVE_ROW[version]
    else:
        phases = PHASES if profile else PHASES[:1]
        schedule = [(phase, opening, *cell) for phase in phases for opening in (0, 1) for cell in cells(profile, version)]
        expected, row_layout = len(schedule) * 2, ROW
    if ((packet["magic"], packet["expected"], packet["stride"]) !=
            (0x50525331, expected, row_layout.size) or packet["count"] > expected
            or len(raw) != HEADER.size + packet["count"] * row_layout.size):
        raise ValueError("Unexpected PRS1 layout or length")
    rows = []
    for index, w in enumerate(row_layout.iter_unpack(raw[HEADER.size:])):
        if moved:
            lat, target_phase, delay, direction, arm, completion = move_schedule[index]
            phase, opening, visit = 384, 0, int(profile == 3)
            if (w[51], w[52], w[55]) != (target_phase, lat, completion):
                raise ValueError(f"Unexpected PRS1 phase or LAT {index}")
        else:
            visit, slot = divmod(index, len(schedule))
            if visit:
                slot = len(schedule) - 1 - slot
            phase, opening, delay, direction, arm = schedule[slot]
        if w[:5] != (visit, phase, delay, direction, arm) or w[32] != opening:
            raise ValueError(f"Unexpected PRS1 arm {index}")
        row = dict(visit=visit, phase=phase, delay=delay, direction=DIRECTIONS[direction], arm=ARMS[arm],
                   flags=w[5], pi_before=w[6], pi_after=w[7], ri_after=w[8], mi_after=w[9],
                   sp_regs=w[10:17], rsp=w[17:20], errors=w[20], ram_guards=w[21:25], local_guards=w[25:29],
                   cart_before=w[29], cart_after=w[30], dma_bytes=w[31], opening_goal=w[32])
        stamps = ("edge_lo edge_hi ri_lo ri_hi release_lo release_hi access_lo access_hi value "
                  "cause_before cause_after irq_lo irq_hi pre_cause_lo post_cause_hi busy_lo busy_hi busy").split()
        row.update(zip(stamps, w[33:51], strict=True))
        row["access_count"] = delta(row["access_hi"], row["access_lo"])
        row["opening_age"] = delta(row["access_lo"], row["release_lo"])
        open_half = 2 - delta(row["access_lo"], row["pre_cause_lo"])
        close_half = delta(row["post_cause_hi"], row["access_hi"]) - 1
        if open_half in (0, 1) and close_half in (0, 1):
            row["halves"] = (open_half, close_half)
            row["access_clocks"] = 2 * row["access_count"] + close_half - open_half
        row["edge_to_release"] = (delta(row["release_lo"], row["edge_hi"]),
                                  delta(row["release_lo"], row["edge_lo"]))
        if moved:
            row.update(lat=lat, target_phase=target_phase, completion=bool(completion), lat_before=w[53],
                       lat_after=w[54], origin=w[56], release_half=w[57])
            row["release_phase"] = 2 * (((row["release_lo"] - w[56]) & 0xffffffff) % 3) + w[57]
            row["access_phase"] = 2 * (((row["access_lo"] - w[56]) & 0xffffffff) % 3) + open_half
            if version >= 4:
                row["release_sample"] = w[58]
        if arm >= 3:
            bracket = (delta(row["irq_lo"], row["access_lo"]), delta(row["irq_hi"], row["access_lo"]))
            if moved and completion:
                row["break_bracket"] = bracket
                samples = POLL_LIMIT - row["rsp"][0]
                # The marked path reaches its first counted poll at
                # scalar slot 12 after the offer, then polls every seven
                # slots while BUSY remains set.
                if row["rsp"][2] == 0 and 2 <= samples <= POLL_LIMIT:
                    minimum = RSP_PREFIX + delay + 12 + 7 * (samples - 2)
                    row["completion_at_least"] = delta(row["release_lo"], row["access_lo"]) + minimum * 3 // 4
                row["completion_at_most"] = bracket[1] - IRQ_TAIL * 3 // 4
            else:
                row["offer_marker_bracket"] = bracket
            row["busy_sample_bracket"] = (delta(row["busy_lo"], row["access_lo"]),
                                          delta(row["busy_hi"], row["access_lo"]))
            row["busy_after_return_with_marker"] = (
                not row["cause_before"] & 0x400 and bool(row["cause_after"] & 0x400)
                and 1 <= delta(row["post_cause_hi"], row["access_hi"]) <= 2
                and delta(row["busy_lo"], row["access_hi"]) > 0 and row["busy"] == 1 and not (moved and completion)
            )
        elif direction and 0 < row["rsp"][0] < POLL_LIMIT and row["rsp"][1:] == (1, 0):
            lower = delta(row["release_lo"], row["access_lo"])
            samples = POLL_LIMIT - row["rsp"][0]
            row["offer_at_least"] = lower + ((delay + RSP_PREFIX) * 3) // 4
            row["completion_at_least"] = lower + ((delay + RSP_PREFIX + 7 * (samples - 2)) * 3) // 4
            row["completion_at_most"] = delta(row["irq_hi"], row["access_lo"]) - IRQ_TAIL * 3 // 4
            row["break_bracket"] = (delta(row["irq_lo"], row["access_lo"]),
                                    delta(row["irq_hi"], row["access_lo"]))
        rows.append(row)
    packet["rows"] = rows
    return packet


def contrasts(rows):
    idle = {(r["visit"], r["phase"], r["opening_goal"], r["arm"]): r
            for r in rows if r["direction"] == "parked"}
    plan = {}
    for row in rows:
        if row["direction"] != "parked":
            key = row["visit"], row["phase"], row["opening_goal"], row["delay"], row["direction"]
            plan.setdefault(key, {})[row["arm"]] = row
    pairs = []
    for (visit, phase, opening, delay, direction), group in plan.items():
        baseline = idle.get((visit, phase, opening, "cart"))
        if not all(arm in group for arm in ARMS[:3]) or baseline is None:
            continue
        cart, alu, sp_only = group["cart"], group["alu"], group["sp-only"]
        pairs.append(dict(visit=visit, phase=phase, opening_goal=opening, delay=delay, direction=direction,
                          live_minus_parked_lw=cart["access_count"] - baseline["access_count"],
                          cart_minus_alu_busy_samples=alu["rsp"][0] - cart["rsp"][0],
                          cart_minus_sp_only_busy_samples=sp_only["rsp"][0] - cart["rsp"][0]))
    return pairs


def return_contrasts(rows):
    groups = {}
    for row in rows:
        if row["arm"].startswith("marker"):
            key = row["visit"], row["phase"], row["opening_goal"], row["delay"], row["direction"]
            groups.setdefault(key, {})[row["arm"]] = row
    pairs = []
    for (visit, phase, opening, delay, direction), group in groups.items():
        if len(group) != 2 or any("access_clocks" not in r for r in group.values()):
            continue
        cart = group["marker-cart"]
        alu = group["marker-alu"]
        pairs.append(dict(visit=visit, phase=phase, opening_goal=opening, delay=delay, direction=direction,
                          cart_minus_alu_clocks=cart["access_clocks"] - alu["access_clocks"],
                          cart_in_flight_at_return=cart["busy_after_return_with_marker"],
                          alu_in_flight_at_return=alu["busy_after_return_with_marker"]))
    return pairs


def move_contrasts(rows):
    parked = {(r["lat"], r["access_phase"]): r for r in rows if r["direction"] == "parked"}
    arms = {(r["lat"], r["target_phase"], r["delay"], r["completion"], r["arm"]): r
            for r in rows if r["direction"] != "parked"}
    pairs = []
    for (lat, phase, delay, completion, arm), cart in arms.items():
        if arm != "marker-cart" or "access_clocks" not in cart:
            continue
        idle = parked.get((lat, cart["access_phase"]))
        alu = arms.get((lat, phase, delay, completion, "marker-alu"))
        if idle is None or alu is None or "access_clocks" not in idle or "access_clocks" not in alu:
            continue
        pairs.append(dict(lat=lat, release_phase=phase, access_phase=cart["access_phase"], delay=delay,
                          completion=completion, cart=cart["access_clocks"], parked=idle["access_clocks"],
                          cart_minus_parked=cart["access_clocks"] - idle["access_clocks"],
                          cart_minus_alu=cart["access_clocks"] - alu["access_clocks"],
                          cart_busy=cart["busy"], alu_busy=alu["busy"],
                          cart_noticed=cart.get("break_bracket", cart.get("offer_marker_bracket")),
                          alu_noticed=alu.get("break_bracket", alu.get("offer_marker_bracket"))))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing PRS1 capture")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    if packet["version"] in MOVE_ROW:
        packet["move_contrasts"] = move_contrasts(packet["rows"])
    else:
        packet["contrasts"] = contrasts(packet["rows"])
        packet["return_contrasts"] = return_contrasts(packet["rows"])
    print(json.dumps(packet, indent=2))
    return bool(args.check and (packet["flags"] or packet["count"] != packet["expected"]
                                or any(r["flags"] for r in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
