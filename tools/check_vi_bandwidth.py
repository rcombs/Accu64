#!/usr/bin/env python3
"""Decode #2717 VBC1 traces and compare stopped words without assuming group integrity."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from check_vi_replicate import REGISTERS, snapshot
from scope_mailbox import decode as decode_mailbox
from vi_line_buffer import cpu_group, predict

ID = 2717
READS = 320
HEADER = struct.Struct(">428I")
ROW = struct.Struct(">491I")


def age(count, origin):
    return (count - origin) & 0xFFFFFFFF


def source_word(index):
    low = 0 if index & 8192 else 255
    return 0x40000000 | ((index & 0x7F00) << 9) | ((low & 1) << 16) | ((index & 0xFF) << 8) | low


def source_address(word, frame):
    index = ((word >> 9) & 0x7F00) | ((word >> 8) & 0xFF)
    return frame + 4 * index if source_word(index) == word else None


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short VBC1 header")
    header = HEADER.unpack_from(raw)
    (magic, version, parameter, count, expected, stride, flags, owned, anchor, frame, load_pc,
     window, stamp_addr, width) = header[:14]
    if ((magic, version) != (0x56424331, 1) or parameter not in (3, 4) or expected != 56
            or count > expected or stride != ROW.size or width != 4 or len(raw) != HEADER.size + count * stride):
        raise ValueError("invalid VBC1 packet")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, parameter, 0):
        raise ValueError("VBC1 packet differs from its mailbox selection")
    rows = []
    for i in range(count):
        words = ROW.unpack_from(raw, HEADER.size + i * ROW.size)
        scenario, phase, loaded, origin, errors = words[:5]
        cell = i if parameter == 3 else expected - 1 - i
        index = min(cell, expected - 1 - cell)
        if (scenario, phase, loaded) != (index // 2, 2 if cell < expected // 2 else 5, index & 1):
            raise ValueError(f"unexpected VBC1 visit {i}")
        clock = words[147:171]
        edge = clock[5:7]
        stamps = words[171:] if loaded else ()
        intervals = [
            dict(index=k, delta=age(b, a), end_from_match=age(b, clock[18]),
                 end_from_edge=[age(b, edge[1]), age(b, edge[0])])
            for k, (a, b) in enumerate(zip(stamps, stamps[1:]), 1)
        ] if loaded and clock[13] == READS else []
        # The block-0 boundary interval is outside the archived post-head window.
        resolved = [item for item in intervals if item["delta"] >= 25 and 3150 < item["end_from_match"] < 5900]
        rows.append(dict(visit=i, scenario=scenario, phase=phase, loaded=loaded, origin=origin, flags=errors,
                         registers=dict(zip(REGISTERS[:-1], words[5:19], strict=True)),
                         line=snapshot(words[19:147]), onset=clock[0], completed=clock[13], load_xor=clock[14],
                         edge158=clock[3:5], edge160=edge, match160_open=clock[18], open=clock[7:10],
                         finish=clock[10], end=clock[11], beam=clock[12], ri=clock[15:17],
                         stamps=stamps, intervals=intervals, resolved=resolved))
    saved, restored = header[14:29], header[29:44]
    return dict(parameter=parameter, count=count, expected=expected, flags=flags, owned=owned, anchor=anchor,
                frame=frame, load_pc=load_pc, window=window, stamp_addr=stamp_addr, mailbox=mailbox, rows=rows,
                saved=dict(zip(REGISTERS, saved, strict=True)), restored=dict(zip(REGISTERS, restored, strict=True)),
                original=snapshot(header[44:172]), seed=snapshot(header[172:300]),
                restored_line=snapshot(header[300:428]))


def address_delta(observed, reference):
    return observed - reference if observed is not None and reference is not None else None


def compare(packet):
    seed = packet["seed"]["slots"]
    frame = packet["frame"]

    def read(address):
        word = (address - frame) // 4
        return cpu_group(source_word(word), source_word(word + 1))

    pairs = []
    for left, right in zip(packet["rows"][::2], packet["rows"][1::2]):
        quiet, loaded = (right, left) if left["loaded"] else (left, right)
        if not quiet["registers"]["ctrl"] or not loaded["registers"]["ctrl"]:
            continue
        registers = quiet["registers"]
        empty = registers["v_video"] >> 16 == registers["v_video"] & 0xFFFF
        model = predict(registers, read=read, previous=seed, schedule_line=None if empty else 0)
        expected = sum(item["base"] is not None and item["k"] > 0 for item in model.get("schedule", []))
        deficit = expected - len(loaded["resolved"])
        mode = (registers["ctrl"] >> 8) & 3
        integral_aa = mode == 0 and registers["y_scale"] == 0 and not empty
        roles = (
            ("center",) * 4 + ("previous",) * 4 + ("next",) * 4 + ("next2",) * 4,
            ("conditional",) * 16,
            ("center",) * 8 + ("next",) * 8,
            ("center",) * 16,
        )[mode]
        groups = []
        for group, reference in enumerate(model["sources"]):
            i = group * 4
            before, after = quiet["line"]["slots"][i:i + 4], loaded["line"]["slots"][i:i + 4]
            q_addresses = [source_address(word, frame) for word in before[:2]]
            l_addresses = [source_address(word, frame) for word in after[:2]]
            expected_pair = [reference, None if reference is None else reference + 4]
            reconstructed = None
            if integral_aa:
                reconstructed = seed[i:i + 4] if reference is None else read(reference - 32 * deficit)
            groups.append(dict(bank=group // 16, group=group % 16,
                               row_role=roles[group % 16] if reference is not None else "retained",
                               model_address=reference, quiet=before, loaded=after,
                               quiet_addresses=q_addresses, loaded_addresses=l_addresses,
                               quiet_displacement=[address_delta(a, b) for a, b in zip(q_addresses, expected_pair)],
                               loaded_displacement=[address_delta(a, b) for a, b in zip(l_addresses, expected_pair)],
                               paired_displacement=[address_delta(a, b) for a, b in zip(l_addresses, q_addresses)],
                               quiet_retained=before == seed[i:i + 4], loaded_retained=after == seed[i:i + 4],
                               reconstructed=tuple(reconstructed) == tuple(after) if reconstructed is not None else None))
        def opening(row):
            return [age(row["open"][0], row["edge160"][1]), age(row["open"][0], row["edge160"][0])]

        pairs.append(dict(scenario=quiet["scenario"], phase=quiet["phase"], quiet_visit=quiet["visit"],
                          loaded_visit=loaded["visit"], quiet_open=opening(quiet), loaded_open=opening(loaded),
                          dx=registers["x_scale"], y=registers["y_scale"] >> 16, mode=mode,
                          onset=loaded["onset"], origin=loaded["origin"], blank=empty,
                          expected=expected, resolved=len(loaded["resolved"]), deficit=deficit,
                          quiet_model_exact=tuple(model["slots"]) == tuple(quiet["line"]["slots"]),
                          loaded_model_exact=tuple(model["slots"]) == tuple(loaded["line"]["slots"]),
                          groups=groups))
    return pairs


def passed(packet):
    mailbox = packet["mailbox"]
    return (packet["count"] == packet["expected"] and not packet["flags"] and not packet["owned"]
            and (mailbox is None or mailbox["result"][0] == 1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
        pairs = compare(packet)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(f"VBC1 {packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    for row in packet["rows"]:
        if row["flags"]:
            print(f"  visit {row['visit']} scenario {row['scenario']} loaded {row['loaded']} flags {row['flags']:#x}")
    for pair in pairs:
        retained = Counter(group["bank"] for group in pair["groups"] if group["loaded_retained"])
        reconstructed = [group["reconstructed"] for group in pair["groups"] if group["reconstructed"] is not None]
        fit = f" fit {sum(reconstructed)}/32" if reconstructed else ""
        print(f"{pair['scenario']:>2} phase {pair['phase']} mode {pair['mode']} Y={pair['y']} DX={pair['dx']} "
              f"onset {pair['onset']} resolved {pair['resolved']}/{pair['expected']} "
              f"maps Q{int(pair['quiet_model_exact'])} L{int(pair['loaded_model_exact'])} "
              f"retained {retained[0]}/{retained[1]}{fit}")
    if args.json:
        args.json.write_text(json.dumps(dict(packet=packet, pairs=pairs), separators=(",", ":")) + "\n")
    return int(args.check and not passed(packet))


if __name__ == "__main__":
    raise SystemExit(main())
