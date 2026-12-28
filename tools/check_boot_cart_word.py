#!/usr/bin/env python3
"""Decode BCW1 boot-epoch traces and compare PI service in CPU clocks."""

import argparse
import json
from pathlib import Path
from struct import Struct

from raw_text import unwrap
from scope_mailbox import decode as mailbox_decode


HEADER = "magic version profile first before_reset after_reset code dest source memory".split()
EPOCH = ("enter leave complete flags ri_select ri_refresh vi_control sp_before sp_after pi_before pi_after "
         "saved_lat saved_pulse saved_page saved_release live_lat live_pulse live_page live_release "
         "restored_lat restored_pulse restored_page restored_release").split()
ROW = "open0 open1 terminal0 terminal1 drain0 drain1 sum pi_before pi_after last flags".split()
SHAPES = ("4-page", "16-page", "64-page", "64-cross", "192-walk")
TRIPS = (4, 16, 64, 64, 192)
ARMS = ("alu", "load", "store", "copy")
MAGIC = 0x42435731
PROFILES = (0x26, 0x27)
TUPLE = (0x40, 0x12, 7, 3)


def signed_delta(end, start):
    return ((end - start + 2**31) % 2**32) - 2**31


def half_count_span(end, start):
    # Count advances at half PClock. Without an independent Count-half
    # witness, the elapsed CPU clocks can differ from 2*delta by one.
    center = 2 * signed_delta(end, start)
    return [center - 1, center + 1]


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def divide(span, words):
    return [value / words for value in span]


def read_fields(raw, offset, fields):
    layout = Struct(f">{len(fields)}I")
    return dict(zip(fields, layout.unpack_from(raw, offset), strict=True)), offset + layout.size


def decode(data):
    raw = unwrap(data)
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
    head, offset = read_fields(raw, 0, HEADER)
    if (head["magic"], head["version"]) != (MAGIC, 1) or head["profile"] not in PROFILES:
        raise ValueError("Expected a BCW1 header")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1355, head["profile"], 0):
        raise ValueError("Mailbox selector differs from BCW1")

    epochs = []
    for name in ("pre", "post"):
        epoch, offset = read_fields(raw, offset, EPOCH)
        arms = {}
        for shape, trips in zip(SHAPES, TRIPS, strict=True):
            arms[shape] = {}
            for arm in ARMS:
                row, offset = read_fields(raw, offset, ROW)
                row["trips"] = trips
                row["source"] = head["source"] + (384 if shape.endswith(("cross", "walk")) else 0)
                row["open_to_terminal"] = half_count_span(row["terminal0"], row["open0"])
                row["terminal_to_drain"] = half_count_span(row["drain0"], row["terminal0"])
                arms[shape][arm] = row
        epoch["name"] = name
        epoch["shapes"] = arms
        epochs.append(epoch)
    if offset != len(raw):
        raise ValueError("Unexpected BCW1 packet size")
    packet = {"header": head, "epochs": epochs}
    if mailbox:
        packet["guest_result"] = mailbox["result"]
    return packet


def validate(packet):
    header = packet["header"]
    if "guest_result" in packet and packet["guest_result"] != [1, 0, 0, 0]:
        raise ValueError(f"BCW1 guest rejected the packet: {packet['guest_result']}")
    sequence = [(shape, arm) for shape in SHAPES for arm in ARMS]
    if header["profile"] == PROFILES[1]:
        sequence.reverse()
    pre, post = packet["epochs"]
    if ((header["code"], header["dest"]) != (0xA4001800, 0xA4001C10) or header["source"] & 511
            or header["source"] >> 28 != 0xB or header["memory"] not in (0x400000, 0x800000)
            or pre["ri_select"] or not post["ri_select"] or not post["ri_refresh"] & 0x20000
            or signed_delta(pre["enter"], header["first"]) < 0
            or signed_delta(header["before_reset"], pre["leave"]) < 0
            or signed_delta(post["enter"], header["after_reset"]) < 0):
        raise ValueError("BCW1 boot placement or epoch marker failed")
    registers = ("lat", "pulse", "page", "release")
    taps = ("open0", "open1", "terminal0", "terminal1", "drain0", "drain1")
    for epoch in packet["epochs"]:
        if (epoch["flags"] or epoch["complete"] != len(sequence) or epoch["vi_control"] & 3
                or epoch["sp_before"] & 13 != 1 or epoch["sp_before"] != epoch["sp_after"]
                or (epoch["pi_before"] | epoch["pi_after"]) & 7
                or tuple(epoch[f"live_{reg}"] for reg in registers) != TUPLE
                or any(epoch[f"restored_{reg}"] != epoch[f"saved_{reg}"] for reg in registers)):
            raise ValueError(f"BCW1 {epoch['name']} device, count or PI tuple guard failed")
        previous = epoch["enter"]
        for shape, arm in sequence:
            row = epoch["shapes"][shape][arm]
            count = row["trips"]
            first = 0x39A25504 + ((row["source"] - header["source"]) // 4) * 0x26F
            value = first if arm in ("load", "copy") else 0x54BC
            expected_sum = (value * count + (count * (count - 1) // 2 * 0x26F
                                            if arm in ("load", "copy") else 0)) % 2**32
            expected_last = (first + (count - 1) * 0x26F if arm == "copy" else
                             0x54BC if arm == "store" else 0x7241BC05 ^ (count - 1))
            if (row["flags"] or row["sum"] != expected_sum or row["last"] != expected_last
                    or (row["pi_before"] | row["pi_after"]) & 7):
                raise ValueError(f"BCW1 {epoch['name']} {shape} {arm} payload or PI guard failed")
            for tap in taps:
                if signed_delta(row[tap], previous) < 0:
                    raise ValueError(f"BCW1 {epoch['name']} {shape} {arm} Count sequence failed")
                previous = row[tap]
        if signed_delta(epoch["leave"], previous) < 0:
            raise ValueError(f"BCW1 {epoch['name']} close preceded a visit")


def analyze(epoch):
    duration = {shape: {arm: row["open_to_terminal"] for arm, row in arms.items()}
                for shape, arms in epoch["shapes"].items()}
    isolated = {
        shape: {
            "load_minus_alu": subtract(arms["load"], arms["alu"]),
            "store_minus_alu": subtract(arms["store"], arms["alu"]),
            "copy_minus_store": subtract(arms["copy"], arms["store"]),
        } for shape, arms in duration.items()
    }
    contrasts = {}
    groups = (("4-page", "16-page", "short_slope", 12),
              ("16-page", "64-page", "long_slope", 48),
              ("64-page", "64-cross", "boundary_delta", 1),
              ("64-cross", "192-walk", "walking_slope", 128))
    for short, long, name, divisor in groups:
        contrasts[name] = {
            kind: divide(subtract(isolated[long][kind], isolated[short][kind]), divisor)
            for kind in isolated[short]
        }
    return {"isolated": isolated, **contrasts}


def compare(a, b):
    return {kind: {arm: subtract(a[kind][arm], b[kind][arm]) for arm in a[kind]}
            for kind in ("short_slope", "long_slope", "boundary_delta", "walking_slope")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--compare", type=Path, help="Reference packet for signed differences")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        validate(packet)
    pre, post = (analyze(epoch) for epoch in packet["epochs"])
    packet["analysis"] = {"pre": pre, "post": post, "post_minus_pre": compare(post, pre)}
    if args.compare:
        other = decode(args.compare.read_bytes())
        if args.check:
            validate(other)
        if any(packet["header"][key] != other["header"][key] for key in ("source", "dest", "code")):
            raise ValueError("BCW1 comparison uses a different physical layout")
        other_pre, other_post = (analyze(epoch) for epoch in other["epochs"])
        packet["minus_reference"] = {"pre": compare(pre, other_pre), "post": compare(post, other_post)}
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
