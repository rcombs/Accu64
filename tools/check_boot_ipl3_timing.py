#!/usr/bin/env python3
"""Join development IPL3 USB arrivals to the cold-boot Teensy clock."""

import argparse
from hashlib import sha256
import json
import math
from pathlib import Path
import re
import struct

if __package__:
    from . import check_boot_phase as phase
else:
    import check_boot_phase as phase


MARKERS = {
    "entry": ("A64 IPL3 ENTRY:", "Libdragon IPL3"),
    "ram": ("A64 IPL3 RAM:", "Total memory:"),
    "before_stage2_pi": ("A64 IPL3 PI:", "stage2 "),
    "stage2": ("Hello from RDRAM",),
    "boot_flags": ("Boot flags:",),
}


def raw_frames(raw):
    offset = 0
    while offset < len(raw):
        tag, length = struct.unpack_from(">4sI", raw, offset)
        stop = offset + 8 + length
        if stop > len(raw) or tag[:3] not in (b"PKT", b"CMP"):
            raise ValueError("Invalid SC64 frame")
        if tag == b"PKTU":
            payload = raw[offset + 8:stop]
            if len(payload) < 4 or len(payload) - 4 != int.from_bytes(payload[1:4], "big"):
                raise ValueError("Invalid SC64 USB payload length")
            yield offset, stop - offset, payload[0], payload[4:]
        offset = stop


def dwt_bracket(host, sync, hz, tolerance_ppm):
    # An acknowledged snapshot was taken between the host send and receive.
    # Restrict to local probes so the oscillator tolerance does not dominate.
    # All probes used here are inside the first DWT lap after arming.
    rate = [hz * (1 + sign * tolerance_ppm / 1e6) / 1e9 for sign in (-1, 1)]
    bounds = []
    for row in sync:
        sent, received, tick = row["sent_ns"], row["received_ns"], row["ticks"]
        if max(abs(sent - host[0]), abs(received - host[1])) > 200_000_000:
            continue
        lo = tick + min((host[0] - received) * r for r in rate)
        hi = tick + max((host[1] - sent) * r for r in rate)
        bounds.append((lo, hi))
    if not bounds:
        raise ValueError("No local DWT samples for USB arrival")
    lo, hi = max(row[0] for row in bounds), min(row[1] for row in bounds)
    if lo > hi:
        raise ValueError("DWT observations disagree within the requested clock tolerance")
    return [math.floor(lo), math.ceil(hi)]


def marker_counts(messages, elf, control):
    entry = messages.get("entry")
    if not entry or not entry["text"].startswith(MARKERS["entry"][0]):
        return None

    def words(key, size):
        values = [int(word, 16) for word in re.findall(
            r"\b[0-9A-F]{8}\b", messages[key]["text"])]
        if len(values) != size:
            raise ValueError(f"Malformed {key} message")
        return values

    entry_count, entry_print = words("entry", 2)
    pre_reset, post_reset, ram_done, memory_bytes = words("ram", 4)
    before_pi, loader_rom, loader_bytes = words("before_stage2_pi", 3)
    reset_elapsed = (pre_reset - entry_count) % phase.MOD
    before_print = (entry_print - entry_count) % phase.MOD
    if not before_print <= reset_elapsed or not post_reset <= ram_done <= before_pi <= elf[0]:
        raise ValueError("Unexpected ordering across the IPL3 Count restart")
    return dict(entry_raw=entry_count, entry_print_raw=entry_print, before_restart_raw=pre_reset,
                after_restart_raw=post_reset, after_ram_raw=ram_done, before_stage2_pi_raw=before_pi,
                stage2_rom=loader_rom, stage2_bytes=loader_bytes, memory_bytes=memory_bytes,
                entry_to_first_print=before_print, entry_to_restart_sample=reset_elapsed,
                restart_sample_to_ram=ram_done - post_reset,
                ram_to_before_stage2_pi=before_pi - ram_done,
                before_stage2_pi_to_elf=phase.diff(elf, [before_pi, before_pi]),
                entry_to_elf_excluding_restart_gap=[
                    reset_elapsed + t - post_reset for t in elf],
                elf_to_vi_enable=control)


def summarize(directory, tolerance_ppm=500):
    receipt = json.loads((directory / "receipt.json").read_bytes())

    def checked(name, key):
        raw = (directory / name).read_bytes()
        if sha256(raw).hexdigest() != receipt[key]:
            raise ValueError(f"Digest mismatch for {name}")
        return raw

    if not receipt["firmware_restored"]:
        raise ValueError("Receiver restoration did not complete")
    raw = checked("report.bin", "packet_sha256")
    wire = checked("report.wire", "wire_sha256")
    checked("board.txt", "board_log_sha256")
    clock = [json.loads(line) for line in checked("clock.jsonl", "clock_sha256").splitlines()]
    board = phase.board_trace(directory / "board.txt")
    data = phase.decode(raw)
    problems = phase.check(data)
    if problems or board["overflow"]:
        raise ValueError(f"Boot phase controls failed: {problems}, overflow {board['overflow']}")
    guest = phase.guest_summary(data)
    hz = receipt["board_hz"]
    external = phase.board_summary(data, guest, board, hz)
    if "legacy_p1_read_window" not in external or "clock_intercept_count" not in external:
        raise ValueError("Board Joybus trace failed to register")
    power = board["power_tick"]

    def milliseconds(ticks):
        return [t * 1e3 / hz for t in ticks]

    sync = [row for row in clock if row["kind"] == "clock"]
    taps = {row["offset"]: row for row in clock if row["kind"] == "usb"}
    if (not sync or not all(row["sent_ns"] <= row["received_ns"] for row in sync)
            or any(a["ticks"] >= b["ticks"] for a, b in zip(sync, sync[1:]))):
        raise ValueError("Missing clock calibration or unexpected DWT wrap")
    packets, messages = [], {}
    for offset, length, kind, payload in raw_frames(wire):
        tap = taps.pop(offset)
        if (tap["length"], tap["data_type"]) != (length, kind):
            raise ValueError("Clock log and raw wire frame differ")
        if kind == 2:
            packets.append(payload)
        if kind != 1:
            continue
        message = payload.decode("ascii").strip("\0\r\n ")
        for key, prefixes in MARKERS.items():
            if message.startswith(prefixes):
                if key in messages:
                    raise ValueError(f"Duplicate USB milestone {key}")
                host = [tap["readable_ns"], tap["received_ns"]]
                ticks = dwt_bracket(host, sync, hz, tolerance_ppm)
                messages[key] = dict(text=message, time_dwt=ticks,
                                     from_relay_ms=milliseconds(phase.diff(ticks, power)))
                break
    if packets != [raw] or taps:
        raise ValueError("Clocked raw wire does not reproduce guest packet")
    if messages and list(messages) != list(MARKERS):
        raise ValueError("Incomplete or unordered IPL3 landmarks")

    # Each known external transaction is contained in its matched CPU issue/IRQ
    # window. Register ELF to DWT using the first three real P1 transactions and
    # the independently measured late CPU-to-board ratio range.
    low_rate, high_rate = external["observed_rate_ratio_range"]
    elf_windows = [
        [start - row["rd_irq"][1] / low_rate, end - row["wr_issue"][0] / high_rate]
        for row, (start, end) in zip(data["joybus"][:3], external["joybus_gpio_windows_ticks"][:3],
                                     strict=True)
    ]
    elf_ticks = [max(row[0] for row in elf_windows), min(row[1] for row in elf_windows)]
    if elf_ticks[0] > elf_ticks[1]:
        raise ValueError("Joybus cannot align the ELF entry across the early observations")
    cpu = marker_counts(messages, data["elf"]["raw_count"], guest["phase_count"]["control_from_elf"])
    intervals = dict(relay_to_elf_ms=milliseconds(phase.diff(elf_ticks, power)),
                     relay_to_steady_video_ms=[t / 1e3 for t in external["steady_from_power_us"]])
    if messages:
        entry = messages["entry"]["time_dwt"]
        intervals.update(
            relay_to_ipl3_usb_ms=messages["entry"]["from_relay_ms"],
            ipl3_usb_to_ram_usb_ms=milliseconds(phase.diff(messages["ram"]["time_dwt"], entry)),
            ipl3_usb_to_elf_ms=milliseconds(phase.diff(elf_ticks, entry)))
    return dict(receipt=receipt, clock_tolerance_ppm=tolerance_ppm,
                clock_sample_count=len(sync), clock_round_trip_us=phase.extent([
                    (row["received_ns"] - row["sent_ns"]) / 1e3 for row in sync]),
                board_off_seconds=board["off_microseconds"] / 1e6,
                guest_elf=data["elf"], guest=guest, board=external,
                messages=messages, cpu_count=cpu, early_elapsed=intervals)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", nargs="+", type=Path)
    parser.add_argument("--clock-tolerance-ppm", type=float, default=500)
    args = parser.parse_args()
    if not 0 <= args.clock_tolerance_ppm <= 10_000:
        parser.error("invalid clock tolerance")
    print(json.dumps({str(path): summarize(path, args.clock_tolerance_ppm)
                      for path in args.capture}, indent=2))


if __name__ == "__main__":
    main()
