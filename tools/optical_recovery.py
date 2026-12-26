"""Combine multiple observations of a packed optical screen."""

from collections import Counter
from itertools import pairwise
import math
import zlib

if __package__:
    from . import decode
else:
    import decode


class RepeatedGrid:
    """Accumulate votes only across adjacent, similar packed frames."""

    def __init__(self):
        self.payload = None
        self.votes = []
        self.offset_count = 0
        self.range_start = None
        self.samples = 0
        self.first_second = None

    def same_screen(self, offsets, payload):
        if self.payload is None or len(offsets) != self.offset_count or len(payload) != len(self.payload):
            return False
        start = _range_start(offsets, payload)
        same_range = start is not None and self.range_start is not None
        if same_range and start != self.range_start:
            return False
        # Ignore common black symbols and compare the payload, including the
        # header of each individual packet. Adjacent pages can have the same
        # directory and similar padding.
        pairs = zip(self.payload[2 * self.offset_count:], payload[2 * self.offset_count:])
        active = different = 0
        for a, b in pairs:
            active += bool(a | b)
            different += a != b
        return different <= active * (.45 if same_range else .25)

    def add(self, offsets, payload, votes, second):
        if self.payload is None:
            self.offset_count = len(offsets)
            self.first_second = second
            self.votes = [list(v) for v in votes]
        else:
            for total, sample in zip(self.votes, votes, strict=True):
                for i, value in enumerate(sample):
                    total[i] += value
        self.payload = payload
        start = _range_start(offsets, payload)
        if start is not None:
            self.range_start = start
        self.samples += 1

    def pages(self):
        if self.samples < 2:
            return []
        bits = 4 if len(self.votes[0]) == 16 else 1
        per_byte = 8 // bits
        ranked = [sorted(enumerate(v), key=lambda item: item[1], reverse=True) for v in self.votes]
        payload = bytes(sum(ranked[i + j][0][0] << (8 - (j + 1) * bits) for j in range(per_byte))
                        for i in range(0, len(ranked), per_byte))
        offsets = [int.from_bytes(payload[i:i + 2], "big") for i in range(0, 2 * self.offset_count, 2)]
        try:
            original = decode.packed_payload_pages(offsets, payload)
        except ValueError:
            original = []
        if original and original[0].get("type") in ("summary", "trace_identity"):
            # The first suite grid can mix a summary with detail pages. Its
            # layout has no fixed detail-packet stride from the directory.
            return original
        pages = {page["page"]: page for page in original}
        if bits != 4:
            return list(pages.values())

        # Full main-suite packets occupy equal-sized slots. Check multiple
        # headers before using the stride to repair a damaged directory.
        stride = decode.HEADER.size + 10 * decode.RECORD.size + 4
        start = 2 * self.offset_count
        positions = range(start, start + self.offset_count * stride, stride)
        header_votes = Counter()
        for slot, offset in enumerate(positions):
            if payload[offset:offset + 6] == b"AC64\x01\x0a":
                _, _, _, page, count, gen = decode.HEADER.unpack_from(payload, offset)
                if slot <= page < count:
                    header_votes[page - slot, count, gen] += 1
        fixed = header_votes.most_common(1)
        if fixed and fixed[0][1] >= 2:
            first, count, generation = fixed[0][0]
            for slot, offset in enumerate(positions):
                page = first + slot
                if page in pages or page >= count:
                    continue
                # The only shortened main-suite packet is the last one.
                if offset + decode.HEADER.size > len(payload):
                    continue
                rows = payload[offset + 5] if page == count - 1 else 10
                end = offset + decode.HEADER.size + rows * decode.RECORD.size + 4
                if not 1 <= rows <= 10 or end > len(payload):
                    continue
                head = decode.HEADER.pack(b"AC64", 1, rows, page, count, generation)
                packet = head + payload[offset + len(head):end]
                evidence = ranked[2 * offset:2 * end]
                recovered = _recover_packet(packet, evidence, len(head))
                if not recovered:
                    recovered = _recover_packet(packet, evidence, len(head), redundant=True)
                if recovered:
                    pages[page] = recovered
            # If adjacent checksummed pages bracket a gap with exactly one ID
            # per row, use the catalog's increasing ID order as extra evidence.
            for before, after in pairwise(sorted(pages)):
                gap = after - before - 1
                if not gap or not first <= before < after < first + self.offset_count:
                    continue
                if "results" not in pages[before] or "results" not in pages[after]:
                    continue
                previous_id = pages[before]["results"][-1]["id"]
                next_id = pages[after]["results"][0]["id"]
                if next_id - previous_id != gap * 10 + 1:
                    continue
                for page in range(before + 1, after):
                    offset = positions[page - first]
                    head = decode.HEADER.pack(b"AC64", 1, 10, page, count, generation)
                    packet = bytearray(head + payload[offset + len(head):offset + stride])
                    evidence = ranked[2 * offset:2 * (offset + stride)]
                    for row in range(10):
                        test_id = previous_id + (page - before - 1) * 10 + row + 1
                        pos = len(head) + row * decode.RECORD.size
                        packet[pos:pos + 2] = test_id.to_bytes(2, "big")
                        for i in range(2 * pos, 2 * pos + 4):
                            digit = packet[i // 2] >> (4 * (1 - i % 2)) & 15
                            evidence[i] = [(digit, 1)]
                    recovered = _recover_packet(packet, evidence, len(head), redundant=True)
                    if recovered:
                        pages[page] = recovered
        else:
            # Variable-length packs, including cartridge-swap trace pages.
            limits = [*offsets, len(payload)]
            for offset, end in pairwise(limits):
                if not start <= offset < end <= len(payload):
                    continue
                packet_size = _packet_size(payload, offset)
                if packet_size is None or offset + packet_size > end:
                    continue
                end = offset + packet_size
                recovered = _recover_packet(payload[offset:end], ranked[2 * offset:2 * end], 0)
                if recovered and recovered.get("type") in ("summary", "trace_identity"):
                    return [recovered]
                if recovered:
                    pages.setdefault(recovered["page"], recovered)
        return list(pages.values())


def _range_start(offsets, payload):
    starts = Counter()
    first_magic = payload[offsets[0]:offsets[0] + 4] if offsets else b""
    preface = first_magic == b"AS64"
    for slot, offset in enumerate(offsets):
        if offset < 2 * len(offsets) or offset + decode.HEADER.size > len(payload):
            continue
        if payload[offset:offset + 4] == b"AT64":
            try:
                trace = decode.decode(payload[offset:offset + decode.PAGE_BYTES])
            except ValueError:
                continue
            starts[("trace", trace["id"], trace["crc32"], trace["bytes"], trace.get("chunk_bytes"), trace["page"] - slot)] += 1
            continue
        if payload[offset:offset + 4] == b"AI64":
            try:
                ident = decode.decode(payload[offset:offset + decode.PAGE_BYTES])
            except ValueError:
                continue
            starts[("trace_identity", ident["id"], ident["crc32"], ident["bytes"])] += 1
            continue
        magic, version, _, page, count, _ = decode.HEADER.unpack_from(payload, offset)
        if magic in (b"AC64", b"EE64", b"CH64") and version == 1 and slot - preface <= page < count:
            starts[("result", page - slot + preface, preface)] += 1
    common = starts.most_common(2)
    if common and (len(common) == 1 or common[0][1] > common[1][1]):
        return common[0][0]
    return None


def _packet_size(payload, offset):
    if offset + decode.HEADER.size > len(payload):
        return None
    if payload[offset:offset + 4] == b"AT64":
        version = payload[offset + 4]
        header = {1: decode.TRACE_HEADER, 2: decode.TRACE_HEADER_V2, 4: decode.TRACE_HEADER_V4}.get(version)
        if header is None or offset + header.size > len(payload):
            return None
        return header.size + payload[offset + (6 if version == 4 else 5)] + 4
    if payload[offset:offset + 4] == b"AI64":
        return decode.TRACE_IDENTITY_SIZES.get(payload[offset + 4])
    if payload[offset:offset + 4] == b"AS64":
        return decode.SUMMARY_SIZES.get(payload[offset + 4])
    magic, version, count, *_ = decode.HEADER.unpack_from(payload, offset)
    units = {b"AC64": (decode.RECORD.size, 10), b"EE64": (4, 38), b"CH64": (1, 64)}
    if version != 1 or magic not in units:
        return None
    unit, maximum = units[magic]
    if count > maximum or (not count and magic != b"CH64"):
        return None
    return decode.HEADER.size + unit * count + 4


def _syndrome(packet):
    return zlib.crc32(packet[:-4]) ^ int.from_bytes(packet[-4:], "big")


def _decode(packet):
    try:
        return decode.decode(packet)
    except ValueError:
        return None


def _recover_packet(packet, ranked, fixed_bytes, *, redundant=False):
    if result := _decode(packet):
        return result

    # CRC32 is linear under XOR differences. Search observed alternatives in
    # two bounded halves, including votes for the four transmitted CRC bytes.
    groups = _record_redundancy(packet) if redundant else []
    tied = {i for group in groups for i in group}
    groups.extend((i,) for i in range(2 * fixed_bytes, len(ranked)) if i not in tied)
    evidence = []
    baseline = bytearray(packet)
    for group in groups:
        if len(group) == 1:
            choices = ranked[group[0]]
        else:
            total = Counter()
            for i in group:
                total.update(dict(ranked[i]))
            choices = total.most_common()
            for i in group:
                shift = 4 * (1 - i % 2)
                baseline[i // 2] = (baseline[i // 2] & ~(15 << shift)) | (choices[0][0] << shift)
        evidence.append(choices)
    if baseline != packet and (result := _decode(baseline)):
        return result
    target = _syndrome(baseline)
    alternatives = []
    for group, choices in zip(groups, evidence, strict=True):
        (_, best), *rest = choices
        if not best:
            continue
        options = [(0, 0, ())]
        for digit, support in rest[:3]:
            if support < best * .035:
                continue
            variant = bytearray(baseline)
            edits = []
            for i in group:
                byte, shift = i // 2, 4 * (1 - i % 2)
                delta = ((baseline[byte] >> shift & 15) ^ digit) << shift
                variant[byte] ^= delta
                edits.append((byte, delta))
            options.append((math.log(best / support), target ^ _syndrome(variant), tuple(edits)))
        if len(options) > 1:
            alternatives.append(options)
    alternatives.sort(key=lambda options: options[1][0])
    alternatives = alternatives[:22]
    left = {}
    for cost, xor, edits in _search(alternatives[::2]):
        left.setdefault(xor, []).append((cost, edits))
    results = {}
    for cost, xor, edits in _search(alternatives[1::2]):
        for other_cost, other_edits in left.get(target ^ xor, ()):
            if cost + other_cost > 12:
                continue
            candidate = bytearray(baseline)
            for byte, delta in edits + other_edits:
                candidate[byte] ^= delta
            if result := _decode(candidate):
                results[bytes(candidate)] = result
    if len(results) == 1:
        return next(iter(results.values()))
    return None


def _record_redundancy(packet):
    """Try relationships among the three words of a result record."""
    groups = []
    for row in range(decode.HEADER.size, len(packet) - 4, decode.RECORD.size):
        kind = packet[row + 2]
        if kind in (3, 8):
            # Narrow timing ranges often share their high bytes with the
            # measurement. Treat that as a recoverable hypothesis, gated by CRC.
            high = 2 * (row + 3)
            for i in range(high, high + 6):
                groups.append((i, i + 8, i + 16))
            continue
        if kind not in (1, 2):
            continue
        expected = 2 * (row + 7)
        for i in range(expected, expected + 8):
            groups.append((i - 8, i, i + 8) if kind == 1 else (i, i + 8))
    return groups


def _search(alternatives):
    states = [(0, 0, ())]
    for options in alternatives:
        states = sorted((cost + extra, xor ^ delta, edits + change)
                        for cost, xor, edits in states
                        for extra, delta, change in options)[:512]
    return states
