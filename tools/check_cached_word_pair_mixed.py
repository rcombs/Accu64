#!/usr/bin/env python3
"""Check single mixed-hit load pairs and report signed timing comparisons."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_cached_word_pair import BASE, GUARD, OTHER_LINE, devices
else:
    from check_cached_word_pair import BASE, GUARD, OTHER_LINE, devices

HEADER, ROW = struct.Struct(">45I"), struct.Struct(">37I")
MODES, VISITS = ("quiet", "queued"), range(8)
STATES = ("both_hit", "first_clean", "first_dirty", "second_clean", "second_dirty")
SCHEDULES = (("independent", "adjacent"), ("independent", "spaced"),
             ("dependent", "adjacent"), ("dependent", "spaced"))
ADDRESSES = (BASE, BASE + 32, BASE + 0x2000, BASE + 0x2020, 0x8002a000, 0x30020)
KEYS = ("mode", "visit", "residency", "dependency", "spacing")
UPDATED = 0x37a8bf40


def elapsed(end, start):
    return ((end - start + 0x80000000) & 0xffffffff) - 0x80000000


def relative(stamp, bracket):
    return [elapsed(stamp, bound) for bound in reversed(bracket)]


def intersect(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def opening(a, b):
    if a["mode"] == b["mode"] == "quiet":
        return dict(matched=True)
    beam = intersect(a["beam_phase"], b["beam_phase"])
    pcm = intersect(a["pcm_age"], b["pcm_age"])
    lengths = [a["before"]["length"], b["before"]["length"]]
    return dict(matched=beam is not None and pcm is not None and lengths[0] == lengths[1],
                beam=beam, pcm_age=pcm, ai_lengths=lengths)


def sample(words):
    lo, hi, beam, status, length, confirmed, mi = words
    return dict(count=[lo, hi], beam=beam, status=status, length=length, confirmed=confirmed, mi=mi)


def check_audio(s, queued):
    flags = 0x40000000 if queued else 0
    return (0 < elapsed(*reversed(s["count"])) < 512 and
            (s["status"] & 0xc0000000) == (s["confirmed"] & 0xc0000000) == flags and
            bool(s["mi"] & 4) == queued and
            (0 < s["length"] <= 512 and s["length"] % 8 == 0 if queued else s["length"] == 0))


def valid_physical_tags(addresses):
    return [((address & 0x1ffff000) >> 4) | 0x80 for address in addresses]


def decode_row(words, key, addresses=ADDRESSES):
    mode, _, state, _, _ = key
    failed = words[0]
    beam_count, beam_values = list(words[1:3]), list(words[3:5])
    submit = list(words[5:7])
    before, after = sample(words[7:14]), sample(words[14:21])
    deadline, start, end, consumed, first, second, combined = words[21:28]
    tags_before, tags_after = list(words[28:30]), list(words[30:32])
    backing_before, backing_after, errors = list(words[32:34]), list(words[34:36]), words[36]
    if failed or errors or (first, second, combined) != (addresses[1], OTHER_LINE, addresses[1] ^ OTHER_LINE):
        raise ValueError(f"{key}: loaded values, scratch guards or backing checks ({failed:#x}, {errors})")

    expected_before = list(addresses[:2])
    expected_after = [GUARD ^ 0x800, GUARD ^ 0x808]
    expected_backing = expected_after.copy()
    if state != "both_hit":
        index = int(state.startswith("second"))
        expected_before[index] = addresses[2 + index]
        expected_after[index] = UPDATED
        if state.endswith("clean"):
            expected_backing[index] = UPDATED

    # The valid bit and physical tag establish residency. The uncached
    # words establish dirty state and publication without a tag-state model.
    if ([t & 0xffffff80 for t in tags_before] != valid_physical_tags(expected_before) or
            [t & 0xffffff80 for t in tags_after] != valid_physical_tags(addresses[:2]) or
            backing_before != expected_backing or backing_after != expected_after):
        raise ValueError(f"{key}: cache tag, victim preparation or writeback witness")

    pair_count, consumed_count = elapsed(end, start), elapsed(consumed, start)
    queued = mode == "queued"
    if (not 0 < pair_count < consumed_count < 512 or not 0 <= elapsed(start, deadline) < 64 or
            not 0 <= elapsed(start, before["count"][1]) < 2048 or
            not 0 <= elapsed(after["count"][0], consumed) < 512):
        raise ValueError(f"{key}: timing chronology")
    if not check_audio(before, queued) or not check_audio(after, queued):
        raise ValueError(f"{key}: AI state")
    if queued:
        if ([b & 0x3fe for b in beam_values] != [114, 116] or
                not 0 < elapsed(*reversed(beam_count)) < 256 or
                elapsed(deadline, beam_count[1]) != 1024 or
                not 0 < elapsed(*reversed(submit)) < 256 or
                not 0 < elapsed(beam_count[0], submit[1]) < 32768 or
                any(s["beam"] & 0x3fe != 116 for s in (before, after)) or after["length"] > before["length"]):
            raise ValueError(f"{key}: beam transition, launch phase or AI progression")
    elif any(beam_count + beam_values + submit):
        raise ValueError(f"{key}: quiet arm recorded a beam gate or AI submission")

    return dict(zip(KEYS, key, strict=True), deadline=deadline, stamps=[start, end, consumed],
                pair_count=pair_count, consumed_count=consumed_count,
                beam=dict(count=beam_count, values=beam_values), submit=submit,
                beam_phase=relative(start, beam_count) if queued else None,
                pcm_age=relative(start, submit) if queued else None, before=before, after=after,
                loaded=[first, second], combined=combined, tags_before=tags_before,
                tags_after=tags_after, backing_before=backing_before, backing_after=backing_after)


def contrast(name, a, b):
    return dict(name=name, mode=a["mode"], visit=a["visit"],
                treatment=[a[k] for k in KEYS[2:]], control=[b[k] for k in KEYS[2:]],
                opening=opening(a, b), signed={k: a[k] - b[k] for k in ("pair_count", "consumed_count")})


def contrasts(rows):
    result = []
    for mode, visit in product(MODES, VISITS):
        for state in STATES:
            for dependency in ("independent", "dependent"):
                a, b = (rows[mode, visit, state, dependency, spacing] for spacing in ("adjacent", "spaced"))
                result.append(contrast("adjacent_minus_spaced", a, b))
            for spacing in ("adjacent", "spaced"):
                a, b = (rows[mode, visit, state, dep, spacing] for dep in ("dependent", "independent"))
                result.append(contrast("dependent_minus_independent", a, b))
        for dependency, spacing in SCHEDULES:
            hit, first_clean, first_dirty, second_clean, second_dirty = (
                rows[mode, visit, state, dependency, spacing] for state in STATES)
            for label, a, b in (
                ("miss_minus_both_hit", first_clean, hit), ("miss_minus_both_hit", second_clean, hit),
                ("miss_minus_both_hit", first_dirty, hit), ("miss_minus_both_hit", second_dirty, hit),
                ("dirty_minus_clean", first_dirty, first_clean), ("dirty_minus_clean", second_dirty, second_clean),
                ("first_minus_second_miss", first_clean, second_clean),
                ("first_minus_second_miss", first_dirty, second_dirty),
            ):
                result.append(contrast(label, a, b))
    return result


def decode(raw):
    keys = tuple((mode, visit, state, *schedule)
                 for mode, visit, state, schedule in product(MODES, VISITS, STATES, SCHEDULES))
    if len(raw) != HEADER.size + len(keys) * ROW.size:
        raise ValueError(f"Unexpected mixed load-pair packet size {len(raw)}")
    header = HEADER.unpack_from(raw)
    if header[:7] != (0x4357504d, 1, 1, 0, 1, len(keys), 0):
        raise ValueError(f"Invalid mixed load-pair setup {header[3]:#x}, {header[5]}/{len(keys)} arms, PCM errors {header[6]}")
    addresses = header[7:13]
    if addresses not in (ADDRESSES, tuple(a + 0x180000 for a in ADDRESSES)) or header[13:19] != (0, 0, 0x03ff0000, 0x13016, 0, 0x002501ff):
        raise ValueError("Cache placement or VI setup")
    before, after = devices(header[19:32]), devices(header[32:45])
    if any(before[k] != after[k] for k in ("start", "end", "current")):
        raise ValueError("DPC command range changed")
    rows = {key: decode_row(words, key, addresses)
            for key, words in zip(keys, ROW.iter_unpack(raw[HEADER.size:]), strict=True)}
    return dict(sha256=sha256(raw).hexdigest(), completed=len(rows), addresses=addresses,
                video=header[13:19], before=before, after=after, rows=rows, contrasts=contrasts(rows))


def contrast_key(row):
    return row["name"], row["mode"], *row["treatment"], *row["control"]


def compare(data, refs):
    reference_bands = {}
    for ref in refs:
        for row in ref["contrasts"]:
            if row["opening"]["matched"]:
                key = contrast_key(row)
                values = reference_bands.setdefault(key, {k: [] for k in row["signed"]})
                for metric, value in row["signed"].items():
                    values[metric].append(value)
    for row in data["contrasts"]:
        band = reference_bands.get(contrast_key(row))
        if band and row["opening"]["matched"]:
            row["console_band"] = {k: [min(v), max(v)] for k, v in band.items()}
    differences = [row for row in data["contrasts"] if "console_band" in row and any(
        not low <= row["signed"][metric] <= high for metric, (low, high) in row["console_band"].items())]
    against = {}
    for ref in refs:
        against[ref["sha256"]] = [
            dict(zip(KEYS, key, strict=True), opening=opening(row, ref["rows"][key]),
                 signed={k: row[k] - ref["rows"][key][k] for k in ("pair_count", "consumed_count")})
            for key, row in data["rows"].items()
        ]
    return against, differences


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--check-reference", action="store_true", help="require the reciprocal console contrast bands")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        refs = [decode(ref.read_bytes()) for ref in args.reference]
        if args.check_reference and len({ref["sha256"] for ref in refs}) < 2:
            raise ValueError("--check-reference requires two distinct cold reference packets")
        data["against"], data["reference_issues"] = compare(data, refs)
        data["rows"] = list(data["rows"].values())
        if args.json:
            args.json.write_text(json.dumps(data, indent=2) + "\n")
        matched = sum(r["opening"]["matched"] for r in data["contrasts"])
        print(f"{data['completed']} functional arms, {matched}/{len(data['contrasts'])} matched contrasts, "
              f"{len(data['reference_issues'])} console reference differences")
        if args.check_reference and data["reference_issues"]:
            raise ValueError(str(data["reference_issues"][:8]))
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
