#!/usr/bin/env python3
"""Summarize the raw packet from Accu64's on-demand MI device map."""

import argparse
import collections
import itertools
import json
from pathlib import Path
import struct


WINDOW = 160
GUARD = 16
SPARE = 2
SLOTS = 4
HEADER = struct.Struct(">4s47I")
REPEAT = struct.Struct(f">6I{WINDOW}s")
DMA = struct.Struct(f">16I{5 * WINDOW}s")
ALIAS = struct.Struct(">HHI")
ALIAS_OFFSET = HEADER.size + (8 + 3 + 128 * 8 + 8) * REPEAT.size
VERDICTS = ("not sampled", "working", "ignored", "mirrored", "unverified",
            "register-only", "occupied", "refresh unverified")


def tags(slot):
    return bytes(0x10 + ((i // 4 + slot * 5 + (i % 4) * 3) & 31) for i in range(WINDOW))


def changes(image, seed):
    edited = [i for i, (actual, initial) in enumerate(zip(image, seed, strict=True)) if actual != initial]
    spans = []
    for _, group in itertools.groupby(enumerate(edited), key=lambda row: row[1] - row[0]):
        indices = [i for _, i in group]
        spans.append((indices[0] - GUARD, image[indices[0]:indices[-1] + 1].hex()))
    return spans


def elapsed(start, end):
    return (end - start) & 0xffffffff


def repeat_groups(packet, header_size, count, owner, trials):
    groups = collections.defaultdict(list)
    samples = []
    for i in range(count):
        width, lane, command, mode, start, end, image = REPEAT.unpack_from(
            packet, header_size + i * REPEAT.size)
        spans = changes(image, tags(owner))
        label = (width, lane, command & 127 if command else None)
        groups[tuple(spans)].append(label)
        if trials:
            samples.append(dict(width=width, lane=lane, code=label[-1], mode=mode,
                                issue_through_drain_count=elapsed(start, end), changes=spans))
    return dict(groups=[dict(changes=list(spans),
                             first_byte=spans[0][0] if spans else None,
                             last_byte=spans[-1][0] + len(spans[-1][1]) // 2 - 1 if spans else None,
                             trials=cases) for spans, cases in groups.items()],
                **({"repeat": samples} if trials else {}))


def dma_rows(packet, header_size, count, owner):
    rows = []
    for i in range(count):
        (client, lane, length, programmed, source, start_ram, start_source, end_ram, end_source,
         start_status, end_status, pending, start, issued, busy, idle, images) = DMA.unpack_from(
            packet, header_size + i * DMA.size)
        sampled = (end_status & 15 == 8 and bool(pending & 16)) if client == 4 else not end_status & 4
        windows = {}
        if sampled:
            windows["target"] = changes(images[:WINDOW], tags(owner))
            for slot in range(SLOTS):
                if slot != owner:
                    start_image = WINDOW * (slot + 1)
                    windows[f"slot_{slot}"] = changes(images[start_image:start_image + WINDOW], tags(slot))
        rows.append(dict(client=client, lane=lane, length=length, programmed=programmed, source=source,
                         start_ram=start_ram, start_source=start_source, end_ram=end_ram,
                         end_source=end_source, start_status=start_status, end_status=end_status,
                         pending=pending, issue_count=elapsed(start, issued),
                         drain_count=[elapsed(start, busy), elapsed(start, idle)], windows=windows))
    return rows


def decode(packet, trials=False):
    if packet.startswith(b"MRD1") and len(packet) >= 168:
        # The first scout format predates the refresh and spare checksum fields.
        header = struct.Struct(">4s41I")
    else:
        header = HEADER
    if len(packet) < header.size:
        raise ValueError("truncated device-map header")
    (magic, scope, physical, verdict, errors, refresh_before, refresh_after, count, alias_count,
     alias_trial, cpu_first_bad, got_word, restore_diff, source, *extra) = header.unpack_from(packet)
    if magic not in (b"MRD1", b"MRD2") or verdict >= len(VERDICTS):
        raise ValueError("invalid device-map header")

    phase, mapping = divmod(scope, 16)
    owner = SPARE if mapping else 0
    row_size, maximum = {3: (REPEAT.size, 1043), 4: (DMA.size, 15), 5: (DMA.size, 3)}.get(phase, (0, 0))
    alias_offset = ALIAS_OFFSET - HEADER.size + header.size
    expected = (alias_offset + alias_count * ALIAS.size if alias_count
                else header.size + count * row_size)
    if scope == 0x10 and magic == b"MRD2":
        expected += 4 * SLOTS * 4
    if count > maximum or alias_count > SLOTS * WINDOW or len(packet) != expected:
        raise ValueError("unexpected device-map packet size or sample count")

    chip_fields = ("type", "device_id_register", "mode", "manufacturer")
    identities = [dict(zip(chip_fields, extra[i:i + 4], strict=True)) for i in range(0, 28, 4)]
    decoded = dict(scope=f"{scope:02x}", physical=f"{physical:08x}", status=VERDICTS[verdict],
                   errors=errors, trials=count, refresh=[refresh_before, refresh_after],
                   installed=identities[:SLOTS], vacant=identities[4], moved=identities[5],
                   restored=identities[6], restore_difference_words=restore_diff, pi_rom_address=source)
    if len(extra) > 28:
        decoded["installed_refresh_row"] = extra[28:30]
        decoded["moved_refresh_row"] = extra[30:32]
        decoded["spare_crc32"] = extra[32:34]
    if scope == 0x10 and magic == b"MRD2":
        decoded["odd_selectors"] = [
            dict(zip(chip_fields, struct.unpack_from(">4I", packet, header.size + i * 16), strict=True))
            for i in range(SLOTS)
        ]
    if cpu_first_bad != 0xffffffff:
        decoded["first_normal_read_difference"] = (cpu_first_bad, got_word)
    if phase == 3:
        decoded.update(repeat_groups(packet, header.size, count, owner, trials))
    if phase in (4, 5):
        decoded["dma"] = dma_rows(packet, header.size, count, owner)
    if alias_count:
        decoded["alias_trial"] = alias_trial
        decoded["alias_bytes"] = [ALIAS.unpack_from(packet, alias_offset + i * ALIAS.size)
                                  for i in range(alias_count)]
    return decoded


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, help="report.bin extracted from the selected boot")
    parser.add_argument("--trials", action="store_true", help="include every repeat row and its Count bracket")
    args = parser.parse_args()
    try:
        decoded = decode(args.packet.read_bytes(), args.trials)
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(decoded, indent=2))
    return int(bool(decoded["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
