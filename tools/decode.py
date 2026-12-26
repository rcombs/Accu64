#!/usr/bin/env python3
"""Read a checksummed Accu64 result page from an image or a RAM export."""

import argparse
import json
import re
import struct
from pathlib import Path
import zlib

if __package__:
    from . import optical_grid
else:
    import optical_grid


COLUMNS, ROWS = 100, 16
PAGE_BYTES = COLUMNS * ROWS // 8
GRID_STACK_PAGES = 4
GRID_STACK_STEP = 52 / 3  # Grid height and border in units of the cell pitch.
HEADER = struct.Struct(">4sBBHHI")
TRACE_HEADER = struct.Struct(">4sBBHHHHI")
TRACE_HEADER_V2 = struct.Struct(">4sBBIIHII")
TRACE_HEADER_V4 = struct.Struct(">4sBBBIIHIII")
TRACE_CHUNK_V4 = 136
TRACE_CHUNK = PAGE_BYTES - TRACE_HEADER.size - 4
SUMMARY_HEADER = struct.Struct(">4sBIH9H")
SUMMARY_BUILD_BYTES = 14
IDENTITY = struct.Struct(">14s8I8B")
TRACE_IDENTITY_HEADER = struct.Struct(">4sBHII")
IDENTITY_WORD = struct.Struct(">I")
TRACE_IDENTITY_SIZES = {1: TRACE_IDENTITY_HEADER.size + IDENTITY.size + 4,
                        2: TRACE_IDENTITY_HEADER.size + IDENTITY.size + IDENTITY_WORD.size + 4,
                        3: TRACE_IDENTITY_HEADER.size + IDENTITY.size + 2 * IDENTITY_WORD.size + 4}
SUMMARY_SIZES = {1: SUMMARY_HEADER.size + 4, 2: SUMMARY_HEADER.size + SUMMARY_BUILD_BYTES + 4,
                 3: SUMMARY_HEADER.size + SUMMARY_BUILD_BYTES + 4,
                 4: SUMMARY_HEADER.size + IDENTITY.size + 4,
                 5: SUMMARY_HEADER.size + IDENTITY.size + IDENTITY_WORD.size + 4,
                 6: SUMMARY_HEADER.size + IDENTITY.size + 2 * IDENTITY_WORD.size + 4,
                 7: SUMMARY_HEADER.size + SUMMARY_BUILD_BYTES + 4,
                 8: SUMMARY_HEADER.size + IDENTITY.size + 2 * IDENTITY_WORD.size + 4}
RAM_HEADER = struct.Struct(">4sIII")
RECORD = struct.Struct(">HBIII")
KINDS = ("pending", "match", "different", "timing", "observed", "skipped", "fault", "expected_fault", "timing_match",
         "match_expected", "timing_match_expected")
SUMMARY_KINDS = ("match", "different", "timing_in", "timing_out", "observed", "skipped",
                 "expected_fault", "fault", "pending")
TEST_POLICY_PATH = Path(__file__).resolve().parent / "data/test_policy.json"
SIGNED_OBSERVATIONS = frozenset(
    row["id"] for row in json.loads(TEST_POLICY_PATH.read_text())["tests"]
    if row.get("signed_observation")
)


def signed(value):
    return value - (1 << 32) if value & (1 << 31) else value


def decode(packet):
    if packet[:4] == b"AS64":
        return _decode_summary(packet)
    if packet[:4] == b"AT64":
        return _decode_trace(packet)
    if packet[:4] == b"AI64":
        return _decode_trace_identity(packet)
    return _decode_detail(packet)


def _build_label(build):
    build = build.rstrip(b"\0")
    if not re.fullmatch(rb"Git [0-9a-f]{7,10}|CRC [0-9A-F]{8}", build):
        raise ValueError("Invalid Accu64 build identifier")
    return build.decode("ascii")


def _decode_identity(packet):
    (build, crc1, crc2, ram_bytes, signature, usb_status, hardware_revision,
     firmware_version, firmware_revision, usb_cart, tv_type, reset_type,
     controller_mask, *controller_styles) = IDENTITY.unpack_from(packet)
    if controller_mask & ~0xf:
        raise ValueError("Invalid Accu64 controller mask")
    def available(word):
        return word if word != 0xffffffff else None

    identity = {"build": _build_label(build), "rom_crc1": f"{crc1:08x}",
            "rom_crc2": f"{crc2:08x}", "ram_bytes": ram_bytes, "tv_type": tv_type,
            "reset_type": reset_type, "controller_mask": controller_mask,
            "controller_styles": controller_styles,
            "flashcart": {"signature": f"{signature:08x}", "usb_family": usb_cart,
                          "usb_status": available(usb_status),
                          "hardware_revision": available(hardware_revision),
                          "firmware_version": available(firmware_version),
                          "firmware_revision": available(firmware_revision)}}
    for index, name in enumerate(("cpu_prid", "cpu_fcr0"), 1):
        if len(packet) >= IDENTITY.size + index * IDENTITY_WORD.size:
            identity[name], = IDENTITY_WORD.unpack_from(packet, IDENTITY.size + (index - 1) * IDENTITY_WORD.size)
    return identity


def _decode_trace_identity(packet):
    if len(packet) < TRACE_IDENTITY_HEADER.size:
        raise ValueError("Incomplete Accu64 trace identity")
    _, version, test_id, size, crc = TRACE_IDENTITY_HEADER.unpack_from(packet)
    packet_size = TRACE_IDENTITY_SIZES.get(version)
    if packet_size is None or not test_id or not size:
        raise ValueError("Invalid Accu64 trace identity")
    if len(packet) < packet_size:
        raise ValueError("Incomplete Accu64 trace identity")
    end = packet_size - 4
    if zlib.crc32(packet[:end]) != int.from_bytes(packet[end:end + 4], "big"):
        raise ValueError("Accu64 trace identity checksum mismatch")
    return {"type": "trace_identity", "id": test_id, "bytes": size, "crc32": crc,
            "identity": _decode_identity(packet[TRACE_IDENTITY_HEADER.size:end])}


def _decode_trace(packet):
    if len(packet) < TRACE_HEADER.size + 4:
        raise ValueError("Incomplete Accu64 trace chunk")
    version = packet[4]
    header = {1: TRACE_HEADER, 2: TRACE_HEADER_V2, 4: TRACE_HEADER_V4}.get(version)
    if header is None or len(packet) < header.size + 4:
        raise ValueError("Unsupported or incomplete Accu64 trace chunk")
    values = header.unpack_from(packet)
    if version == 4:
        _, version, flags, count, page, pages, test_id, encoded_size, size, checksum = values
        chunk = TRACE_CHUNK_V4
    else:
        _, version, count, page, pages, test_id, size, checksum = values
        flags, encoded_size = 0, size
        chunk = PAGE_BYTES - header.size - 4
    if (not test_id or not size or flags not in (0, 1) or not 0 <= page < pages
            or (not flags and encoded_size != size)
            or (flags and not 0 < encoded_size < size)
            or pages != (encoded_size + chunk - 1) // chunk
            or count != min(chunk, encoded_size - page * chunk)):
        raise ValueError("Invalid Accu64 trace chunk geometry")
    end = header.size + count
    if len(packet) < end + 4 or zlib.crc32(packet[:end]) != int.from_bytes(packet[end:end + 4], "big"):
        raise ValueError("Accu64 trace chunk checksum mismatch")
    return {"type": "trace", "id": test_id, "page": page, "pages": pages,
            "bytes": size, "encoded_bytes": encoded_size, "encoding": "lz" if flags else "raw",
            "crc32": checksum, "chunk_bytes": chunk, "payload": packet[header.size:end].hex()}


def inflate_trace(encoded, expected):
    """Expand a complete v4 stream, bounded by its advertised original size."""
    output = bytearray()
    at = 0
    while at < len(encoded):
        token = encoded[at]
        at += 1
        if token < 128:
            count = token + 1
            if at + count > len(encoded) or len(output) + count > expected:
                raise ValueError("Invalid compressed trace literal")
            output.extend(encoded[at:at + count])
            at += count
        else:
            count = (token & 127) + 3
            if at + 2 > len(encoded):
                raise ValueError("Incomplete compressed trace match")
            distance = int.from_bytes(encoded[at:at + 2], "big")
            at += 2
            if not 0 < distance <= len(output) or len(output) + count > expected:
                raise ValueError("Invalid compressed trace match")
            for _ in range(count):
                output.append(output[-distance])
    if len(output) != expected:
        raise ValueError("Invalid decompressed trace length")
    return bytes(output)


def _decode_summary(packet):
    if len(packet) != PAGE_BYTES:
        raise ValueError("Invalid Accu64 summary page size")
    _, version, generation, total, *counts = SUMMARY_HEADER.unpack_from(packet)
    if version not in SUMMARY_SIZES:
        raise ValueError("Unsupported Accu64 summary version")
    end = SUMMARY_SIZES[version] - 4
    if zlib.crc32(packet[:end]) != int.from_bytes(packet[end:end + 4], "big"):
        raise ValueError("Accu64 summary checksum mismatch")
    overlap = sum(counts) - total
    max_overlap = min(counts[0], counts[2] + counts[3])
    if version >= 7:
        max_overlap += min(counts[0], counts[6])
    if any(count > total for count in counts) or (version < 3 and overlap != 0) or not 0 <= overlap <= max_overlap:
        raise ValueError("Accu64 summary counts do not sum to total or valid mixed assessments")
    summary = {"type": "summary", "generation": generation, "total": total,
               "counts": dict(zip(SUMMARY_KINDS, counts, strict=True))}
    if version in (4, 5, 6, 8):
        summary["identity"] = _decode_identity(packet[SUMMARY_HEADER.size:end])
        summary["build"] = summary["identity"]["build"]
    elif version >= 2:
        summary["build"] = _build_label(packet[SUMMARY_HEADER.size:end])
    return summary


def _decode_detail(packet):
    if len(packet) < HEADER.size + 4:
        raise ValueError("Incomplete Accu64 packet")
    magic, version, count, page, pages, generation = HEADER.unpack_from(packet)
    if magic == b"CH64":
        end = HEADER.size + count
        if version != 1 or not 0 < page < pages or count not in (0, 64):
            raise ValueError("Invalid cartridge header page")
        if len(packet) < end + 4 or zlib.crc32(packet[:end]) != int.from_bytes(packet[end:end+4], "big"):
            raise ValueError("Cartridge header page checksum mismatch")
        header = packet[HEADER.size:end]
        cartridge = None
        if header:
            if header[0] != 0x80:
                raise ValueError("Invalid cartridge ROM header")
            cartridge = {
                "title": _cart_label(header[0x20:0x34]),
                "product_code": _cart_label(header[0x3b:0x3f]),
                "region_code": _cart_label(header[0x3e:0x3f]),
                "revision": header[0x3f],
                "crc1": f"{int.from_bytes(header[0x10:0x14], 'big'):08x}",
                "crc2": f"{int.from_bytes(header[0x14:0x18], 'big'):08x}",
            }
        return {"page": page, "pages": pages, "generation": generation, "cartridge": cartridge}
    if magic == b"EE64":
        end = HEADER.size + count * 4
        if version != 1 or not 0 < page < pages or not 1 <= count <= 38:
            raise ValueError("Invalid EEPROM trace page header")
        if len(packet) < end + 4 or zlib.crc32(packet[:end]) != int.from_bytes(packet[end:end+4], "big"):
            raise ValueError("EEPROM trace page checksum mismatch")
        trace = decode_eeprom_words(struct.unpack_from(f">{count}I", packet, HEADER.size))
        return {"page": page, "pages": pages, "generation": generation, "trace": trace}
    if magic == b"AS64":
        raise ValueError("Accu64 summary pages cannot be part of a RAM export")
    if magic != b"AC64" or version != 1:
        raise ValueError("Accu64 version 1 magic is missing")
    if not 1 <= count <= 10 or not 0 <= page < pages:
        raise ValueError("Invalid page geometry")
    payload_end = HEADER.size + RECORD.size * count
    if (len(packet) < payload_end + 4
            or zlib.crc32(packet[:payload_end]) != int.from_bytes(packet[payload_end:payload_end + 4], "big")):
        raise ValueError("Accu64 page checksum mismatch")

    results = []
    ids = set()
    for test_id, kind, value, lower, upper in RECORD.iter_unpack(packet[HEADER.size:payload_end]):
        if not test_id or test_id in ids or kind >= len(KINDS):
            raise ValueError("Invalid or duplicate test record")
        ids.add(test_id)
        row = {"id": test_id, "kind": KINDS[kind], "value": value}
        if kind in (9, 10):
            row["expected_exception"] = True
        if kind == 9:
            row["kind"] = "match"
        if kind in (3, 8, 10):
            row["kind"] = "timing"
            if kind in (8, 10):
                row["exact"] = "match"
            value, lower, upper = map(signed, (value, lower, upper))
            if lower > upper:
                raise ValueError("Invalid timing bounds")
            outside = value - lower if value < lower else value - upper if value > upper else 0
            row.update(value=value, lower=lower, upper=upper,
                       from_center=value - (lower + (upper - lower) // 2), outside=outside)
        elif kind in (6, 7):
            row.update(cause=value, epc=lower, bad_vaddr=upper)
        elif kind in (1, 2, 9):
            row.update(expected=lower)
        elif kind == 4 and (lower or upper or test_id in SIGNED_OBSERVATIONS):
            if test_id in SIGNED_OBSERVATIONS:
                value, lower, upper = map(signed, (value, lower, upper))
            if not lower <= value <= upper:
                raise ValueError("Invalid observed interval")
            row.update(value=value, observed_lower=lower, observed_upper=upper)
        results.append(row)
    return {"page": page, "pages": pages, "generation": generation, "results": results}


def _cart_label(field):
    return "".join(chr(byte) if 0x20 <= byte <= 0x7e else "?"
                   for byte in field.split(b"\0", 1)[0]).rstrip(" ")


def decode_eeprom_words(words):
    """Decode an EE64 payload or the hexadecimal words of a USB EEPTRACE line."""
    if len(words) < 3:
        raise ValueError("Incomplete EEPROM trace")
    kind, test_id, capacity = words[:3]
    trace = {"id": test_id, "capacity_blocks": capacity}

    def block(index):
        return f"{words[index]:08x}{words[index + 1]:08x}"

    def raw(index, size):
        return {"flags": words[index] >> 24, "reply": f"{words[index] & 0xffffff:0{size*2}x}"}

    def brackets(offset, names):
        return {name: list(words[offset + i * 2:offset + (i + 1) * 2])
                for i, name in enumerate(names)}

    if kind == 0 and ((len(words) == 22 and test_id in (585, 596, 597)) or
                      (len(words) == 38 and test_id == 585)):
        flags = words[5]
        trace.update(type="readiness", trial=words[3], gap_count=words[4],
                     padded=bool(flags & 1), write_accepted=bool(flags & 2),
                     busy_observed=bool(flags & 4), ready_observed=bool(flags & 8),
                     polls=words[6], busy_polls=words[7],
                     lower_count=signed(words[8]) if flags & 4 else None,
                     upper_count=signed(words[9]) if flags & 8 else None,
                     write_ack=raw(10, 1), first_status=raw(11, 3),
                     last_busy=raw(12, 3), first_ready=raw(13, 3),
                     anchors=brackets(14, ("write_wr_issue", "write_rd_irq",
                                          "last_busy_wr_issue", "first_ready_rd_irq")))
        if len(words) == 38:
            address_and_attempt = words[22]
            trace["restoration"] = decode_eeprom_words(
                (3, test_id, capacity, address_and_attempt & 255, address_and_attempt >> 8, *words[23:]))
    elif kind == 1 and len(words) in (35, 38) and (test_id, words[3]) in ((596, 4), (597, 5)):
        flags = words[4]
        names = ("write_wr_issue", "write_rd_irq", "before_wr_issue", "before_rd_irq",
                 "probe_wr_issue", "probe_rd_irq", "post_first_wr_issue", "post_first_rd_irq",
                 "post_last_busy_wr_issue", "post_first_ready_rd_irq")
        trace.update(type="busy_probe", opcode=words[3], write_accepted=bool(flags & 1),
                     before_valid=bool(flags & 2), busy_before=bool(flags & 4),
                     attempted=bool(flags & 8), si_complete=bool(flags & 16),
                     ready_after=bool(flags & 32), write_ack=raw(5, 1), before=raw(6, 3),
                     probe_flags=words[7], probe_reply=(
                         f"{words[8]:08x}{words[9]:08x}" if words[3] == 4 else f"{words[9]:02x}"),
                     post_polls=words[10], post_busy_polls=words[11],
                     post_first=raw(12, 3), post_last_busy=raw(13, 3), post_ready=raw(14, 3),
                     anchors=brackets(15, names))
        if len(words) == 38:
            trace.update(control=bool(words[35]), target_block=words[36], delay_ms=words[37])
            anchors = trace["anchors"]
            lower = (anchors["post_last_busy_wr_issue"][0] if words[11]
                     else anchors["before_wr_issue"][0] if flags & 4 else None)
            # If the pre-probe status was already ready, it is the first-ready
            # observation of the initial write, even if the probe starts another.
            upper = (anchors["before_rd_irq"][1] if flags & 2 and not flags & 4
                     else anchors["post_first_ready_rd_irq"][1] if flags & 32 else None)
            if flags & 2 and not flags & 4:
                lower = None
            ack_lo, ack_hi = anchors["write_rd_irq"]
            second_accepted = words[3] == 5 and (flags & 24) == 24 and words[7] == 1 and words[9] == 0
            if second_accepted and flags & 4:
                lower = anchors["before_wr_issue"][0]
            trace.update(lower_count=None if lower is None else signed((lower - ack_hi) & 0xffffffff),
                         upper_count=None if upper is None else signed((upper - ack_lo) & 0xffffffff),
                         second_write_accepted=second_accepted)
    elif kind == 2 and len(words) in (23, 37) and test_id in (596, 597):
        trace.update(type="busy_readback", late_delay_us=words[6], targets=[
            {"block": words[3 + i], "original": block(7 + i * 2), "payload": block(11 + i * 2),
             "first_ready": block(15 + i * 2) if words[5] & (1 << i) else None,
             "late": block(19 + i * 2) if words[5] & (4 << i) else None}
            for i in range(2)
        ])
        if len(words) == 37:
            trace.update(control=bool(words[36]), probe_target=words[23], initial_payload=block(11),
                         probe_payload=block(13) if test_id == 597 and not words[36] else None)
            for i, target in enumerate(trace["targets"]):
                target.pop("payload")
                target["initial_payload"] = block(11) if i == 0 else None
                target["probe_payload"] = trace["probe_payload"] if target["block"] == words[23] else None
                for phase_index, phase in enumerate(("first_ready", "late")):
                    offset = 24 + 3 * (phase_index * 2 + i)
                    flags, issue, irq = words[offset:offset + 3]
                    target[phase + "_transfer"] = (
                        {"flags": flags & 255, "si_complete": bool(flags & 256),
                         "wr_issue_lo": issue, "rd_irq_hi": irq,
                         "reply": block(15 + 4 * phase_index + 2*i)}
                        if flags or issue or irq else None)
    elif kind == 3 and test_id == 585 and (
            (len(words) == 38 and words[3] in (0x2f, 0x34)) or
            (len(words) == 20 and words[3] in range(0x2f, 0x38, 2))) and words[4] in (1, 2):
        first, attempt, flags, steps, masks = words[3:8]
        step_names = ("untouched", "already_matched", "rewritten", "ready_before_failed",
                      "read_before_failed", "write_ack_failed", "ready_after_failed",
                      "read_after_failed", "rewrite_readback_mismatch")
        blocks = []
        for i in range((len(words) - 8) // 6):
            address = first + i
            guard = address in (0x2f, 0x38)
            index = address - 0x30
            original_hi, original_lo, after_hi, after_lo, paced_hi, paced_lo = words[8+i*6:14+i*6]
            original = f"{original_hi:08x}{original_lo:08x}"
            after = f"{after_hi:08x}{after_lo:08x}" if flags & (1 << (address - 0x2f)) else None
            block = {"block": address, "guard": guard, "original": original,
                     "after_restore": after, "matches_original": None if after is None else after == original}
            if not guard:
                step = (steps >> (4 * index)) & 15
                if step >= len(step_names):
                    raise ValueError("Invalid restoration step")
                block.update(restore_step=step_names[step], dirty_before=bool(masks & (1 << (8 + index))),
                             dirty_after=bool(masks & (1 << (16 + index))),
                             paced_readback=f"{paced_hi:08x}{paced_lo:08x}" if masks & (1 << index) else None)
            blocks.append(block)
        trace.update(type="restoration", attempt=attempt, si_idle=bool(flags & (1 << 10)), blocks=blocks)
    elif kind == 4 and 15 <= len(words) <= 37 and (len(words) - 4) % 11 == 0 and words[3] < 3:
        types = ("first_divergence", "writeback_trace", "address_boundary_reads")
        phases = ("backup", "before_restore", "after_restore", "final_verification",
                  "paced_readback", "read_only_backup", "address_boundary", "writeback_verification",
                  "backup_recheck", "single_write_readback")
        records = []
        for i in range(4, len(words), 11):
            header, flags, _ = words[i:i + 3]
            phase = (header >> 16) & 255
            if phase >= len(phases):
                raise ValueError("Invalid EEPROM diagnostic phase")
            wrote = bool(header & (1 << 24))
            reads = [{"prefill": fill, "reply": block(i + 5 + j*2),
                      "flags": (flags >> (8*j)) & 255, "si_complete": bool(flags & (1 << (16+j)))}
                     for j, fill in enumerate(("ffffffffffffffff", "0055aa0000aa5500"))]
            records.append({"block": header & 255, "order": (header >> 8) & 255, "phase": phases[phase],
                            "reads": reads if flags else [], "sent": block(i + 3) if wrote else None,
                            "expected": block(i + 9) if header & (1 << 25) else None,
                            "write_ack": raw(i + 2, 1) if wrote else None})
        trace.update(type=types[words[3]], records=records)
    elif kind == 5 and test_id == 591 and 7 <= len(words) <= 37 and len(words) % 2:
        start, backed_up = words[3:5]
        blocks = [block(i) for i in range(5, len(words), 2)]
        if start + len(blocks) > backed_up or backed_up > capacity:
            raise ValueError("Invalid EEPROM backup extent")
        trace.update(type="save_backup", start_block=start, backed_up_blocks=backed_up, blocks=blocks)
    elif kind == 6 and test_id == 585 and 18 <= len(words) <= 34 and len(words) == 18 + 2 * words[7]:
        reverse, checked, busy, elapsed, _, wait_us = words[3:9]
        trace.update(type="paced_series", reverse=bool(reverse), wait_us=wait_us, elapsed_count=elapsed,
                     boundaries=[{"order": i, "valid": bool(checked & (1 << i)),
                                  "busy": bool(busy & (1 << i)), "status": raw(9 + i, 3)} for i in range(9)],
                     writes=[{"block": (0x37 - i if reverse else 0x30 + i), "order": i,
                              "ack": raw(18 + i*2, 1), "wait_end_count": words[19 + i*2]}
                             for i in range(words[7])])
    else:
        raise ValueError("Invalid EEPROM trace record")
    return trace


def decode_export(data):
    """Decode contiguous pages from the symbol accu_export in RDRAM byte order."""
    if len(data) < PAGE_BYTES:
        raise ValueError("Export has no complete pages")
    first = _decode_detail(data[:PAGE_BYTES])
    pages = first["pages"]
    if len(data) < pages * PAGE_BYTES:
        raise ValueError("Export is truncated")
    results = [_decode_detail(data[i * PAGE_BYTES:(i + 1) * PAGE_BYTES]) for i in range(pages)]
    if any(p["page"] != i or p["pages"] != pages or p["generation"] != first["generation"]
           for i, p in enumerate(results)):
        raise ValueError("Export mixes pages or batch generations")
    if "results" not in first:
        raise ValueError("Export must begin with a result page")
    ids = [row["id"] for p in results for row in p.get("results", ())]
    if len(ids) != len(set(ids)):
        raise ValueError("Export repeats test IDs")
    if any(p["trace"]["id"] not in ids for p in results if "trace" in p):
        raise ValueError("EEPROM trace has no matching result")
    if sum("cartridge" in p for p in results) > 1:
        raise ValueError("Export repeats cartridge headers")
    return results


def decode_block(data):
    """Decode the complete object beginning at the accu_export ELF symbol."""
    if len(data) < RAM_HEADER.size:
        raise ValueError("Missing RDRAM export header")
    ready, version, generation, count = RAM_HEADER.unpack_from(data)
    if ready != b"AC64" or version not in (1, 2):
        raise ValueError("RDRAM export is incomplete")
    start = RAM_HEADER.size
    if version == 2:
        summary = _decode_summary(data[start:start + PAGE_BYTES])
        if "identity" not in summary or summary["generation"] != generation:
            raise ValueError("RDRAM header and summary disagree")
        start += PAGE_BYTES
    pages = decode_export(data[start:])
    if len(pages) != count or pages[0]["generation"] != generation:
        raise ValueError("RDRAM header and pages disagree")
    if version == 2:
        if sum(len(p["results"]) for p in pages) != summary["total"]:
            raise ValueError("RDRAM summary and pages disagree")
        pages[0]["identity"] = summary["identity"]
    return pages


def optical(image, x=10, y=178, dx=3.0, dy=3.0):
    """Sample the interior of each cell. x/y specify the first cell's edge."""
    gray = image.convert("L")
    result = bytearray(PAGE_BYTES)
    if not (dx > 0 and dy > 0 and 0 <= x and 0 <= y
            and x + dx * COLUMNS <= gray.width and y + dy * ROWS <= gray.height):
        raise ValueError("Optical grid is outside the image")
    for bit in range(COLUMNS * ROWS):
        px = int(x + (bit % COLUMNS + 0.5) * dx)
        py = int(y + (bit // COLUMNS + 0.5) * dy)
        if gray.getpixel((px, py)) >= 128:
            result[bit // 8] |= 0x80 >> (bit % 8)
    return bytes(result)


def optical_page(gray, x, y, dx, dy):
    """Reject non-packet geometry before sampling the full grid."""
    if not (dx > 0 and dy > 0 and 0 <= x and 0 <= y
            and x + dx * COLUMNS <= gray.width and y + dy * ROWS <= gray.height):
        raise ValueError("Optical grid is outside the image")
    magic = 0
    for bit in range(32):
        magic = (magic << 1) | (gray.getpixel((int(x + (bit + 0.5) * dx),
                                              int(y + 0.5 * dy))) >= 128)
    if magic.to_bytes(4, "big") not in (b"AC64", b"AS64", b"AT64", b"AI64", b"EE64", b"CH64"):
        raise ValueError("Optical grid magic not found")
    return decode(optical(gray, x, y, dx, dy))


def optical_pages(image, x=10, y=178, dx=3.0, dy=3.0):
    """Decode a standard grid and any vertically adjacent pages from the same screen."""
    gray = image.convert("L")
    try:
        anchor = optical_page(gray, x, y, dx, dy)
    except ValueError as error:
        anchor = None
        anchor_error = error
    if anchor is not None and anchor.get("type") in ("summary", "trace", "trace_identity"):
        return [anchor]

    pages = {anchor["page"]: anchor} if anchor is not None else {}
    for slot in range(1 - GRID_STACK_PAGES, GRID_STACK_PAGES):
        if slot == 0:
            continue
        try:
            page = optical_page(gray, x, y + slot * GRID_STACK_STEP * dy, dx, dy)
        except ValueError:
            continue
        if page.get("type") in ("summary", "trace", "trace_identity"):
            continue
        if anchor is None:
            anchor = page
        if page["generation"] != anchor["generation"] or page["pages"] != anchor["pages"]:
            raise ValueError("Optical grids disagree on generation or page count")
        if pages.setdefault(page["page"], page) != page:
            raise ValueError("Optical grids disagree on page contents")
    if not pages:
        raise anchor_error
    return [page for _, page in sorted(pages.items())]


def packed_optical_pages(planes, width, height):
    offsets, payload = optical_grid.unpack(planes, width, height)
    return packed_payload_pages(offsets, payload)


def packed_payload_pages(offsets, payload, *, directory_bytes=None):
    pages = []
    group = None
    summary = None
    if directory_bytes is None:
        directory_bytes = 2 * len(offsets)
    for slot, offset in enumerate(offsets):
        if not directory_bytes <= offset < len(payload):
            continue
        packet = payload[offset:offset + PAGE_BYTES]
        magic = packet[:4]
        if magic not in (b"AC64", b"AS64", b"AT64", b"AI64", b"EE64", b"CH64"):
            continue
        if (magic == b"AS64" and slot != 0) or (magic == b"AI64" and len(offsets) != 1):
            continue
        try:
            if magic == b"AS64":
                summary = decode(packet.ljust(PAGE_BYTES, b"\0"))
                continue
            page = decode(packet)
        except ValueError:
            continue
        if magic == b"AI64":
            return [page]
        identity = (("trace", page["id"], page["crc32"], page["bytes"], page["pages"], page["page"] - slot)
                    if page.get("type") == "trace" else
                    ("result", page["generation"], page["pages"], page["page"] - slot))
        if group is not None and identity != group:
            raise ValueError("Packed grid packets disagree on generation or page range")
        group = identity
        pages.append(page)
    if not pages:
        if summary is None:
            raise ValueError("No checksummed packets in packed grid")
    if summary is not None:
        if pages and (group[0] != "result" or group[1] != summary["generation"] or group[3] != -1):
            raise ValueError("Packed summary and result pages disagree")
        pages.insert(0, summary)
    return pages


def photograph(image):
    """Locate an ECC200 Data Matrix and validate its binary Accu64 payload."""
    try:
        import zxingcpp
    except ImportError as exc:
        raise ValueError("Install zxing-cpp to decode Data Matrix photographs") from exc
    for symbol in zxingcpp.read_barcodes(image.convert("L"), formats=zxingcpp.BarcodeFormat.DataMatrix):
        packet = symbol.bytes
        if packet[:4] == b"AS64":
            if len(packet) < 5 or len(packet) != SUMMARY_SIZES.get(packet[4]):
                raise ValueError("Invalid Accu64 Data Matrix summary size")
            return decode(packet.ljust(PAGE_BYTES, b"\0"))
        if packet[:4] in (b"AC64", b"AT64", b"AI64", b"EE64", b"CH64"):
            return decode(packet)
    raise ValueError("No Accu64 Data Matrix found in image")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--raw-page", action="store_true")
    group.add_argument("--ram-export", action="store_true")
    group.add_argument("--ram-block", action="store_true")
    group.add_argument("--datamatrix", action="store_true",
                       help="Locate and decode a photo-mode Data Matrix (requires zxing-cpp)")
    parser.add_argument("--x", type=float)
    parser.add_argument("--y", type=float)
    parser.add_argument("--dx", type=float)
    parser.add_argument("--dy", type=float)
    args = parser.parse_args()
    try:
        if args.ram_block:
            result = decode_block(args.source.read_bytes())
        elif args.ram_export:
            result = decode_export(args.source.read_bytes())
        elif args.raw_page:
            result = decode(args.source.read_bytes())
        else:
            try:
                from PIL import Image
            except ImportError:
                parser.error("Install Pillow to decode image files")
            from PIL import ImageOps
            with Image.open(args.source) as image:
                image = ImageOps.exif_transpose(image)
                if args.datamatrix:
                    result = photograph(image)
                else:
                    geometry = (args.x, args.y, args.dx, args.dy)
                    if all(value is None for value in geometry):
                        planes = tuple(plane.tobytes() for plane in image.convert("YCbCr").split())
                        try:
                            pages = packed_optical_pages(planes, *image.size)
                        except ValueError as packed_error:
                            try:
                                pages = optical_pages(image)
                            except ValueError:
                                raise packed_error from None
                    else:
                        legacy = tuple(default if value is None else value
                                       for value, default in zip(geometry, (10, 178, 3, 3)))
                        pages = optical_pages(image, *legacy)
                    result = pages[0] if len(pages) == 1 else pages
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
