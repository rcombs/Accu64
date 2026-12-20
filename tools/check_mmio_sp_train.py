#!/usr/bin/env python3
"""Decode #2433 MST packets and compare CPU accesses with autonomous SP DMA."""
import argparse
from collections import defaultdict
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_sp_short_packet import delta, common_interval
from scope_mailbox import decode as mailbox

HEADER = Struct(">13I")
ROW = Struct(">35I")
PAGE_HEADER = Struct(">4I")
PAGE_ROW = Struct(">40I")
GRANT_ROW = Struct(">42I")
FIELDS = """
address phase edge_lo edge_hi ri_lo ri_hi release_lo release_hi reserved_open reserved_close
value cause_before cause_after irq_lo irq_hi reserved_cause_lo reserved_cause_hi period
first_open first_close last_open last_close sum slip
visit direction target flags polls busy mi status cursor ri_after ack
""".split()
TARGETS = ("registers", "MI_INTR", "SP_STATUS", "DPC_CLOCK", "RDRAM")
PAGE_TARGETS = ("registers", "first_page", "last_page", "same_bank", "other_bank")
DIRECTIONS = ("parked", "incoming", "outgoing")
ARMS = tuple(product((160, 800), (24, 64), range(len(DIRECTIONS)), range(len(TARGETS))))
SINGLE_AGES = (28, 36, 42, 48, 56, 68, 92)
GRANT_AGES = (*range(40, 63, 2), 68)
GRANT_SHAPES = ((128, 0), (256, 0), (2048, 0), (256, 0x480))
PARAMETERS = {b"MST0": 0, b"MST1": 8, b"MST2": 9, b"MST3": 10, b"MST4": 0, b"MST5": 0, b"MST6": 11}


def interval(lo, hi, start, finish):
    def signed(a, b):
        return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000

    return [signed(lo, finish), signed(hi, start)]


def decode(data):
    if data[:4] == b"ASMB":
        receipt, data = mailbox(data)
        if (receipt["status"], receipt["id"], receipt["parameter"]) != (0, 2433, PARAMETERS.get(data[:4])):
            raise ValueError("Expected a #2433 MST mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated MST packet")
    magic, count, stride, flags, pc, offer_pc, dma, ram, length, samples, vi, h, v = HEADER.unpack_from(data)
    tag = magic.to_bytes(4, "big")
    compact = tag in (b"MST0", b"MST4", b"MST5")
    grant = tag == b"MST6"
    single = grant or tag in (b"MST3", b"MST5")
    placed = grant or tag in (b"MST2", b"MST3", b"MST4", b"MST5")
    targets = PAGE_TARGETS if placed else TARGETS
    layout = GRANT_ROW if grant else PAGE_ROW if placed else ROW
    fields = FIELDS + ("age prime_lo prime_hi first_word other_word".split() if placed else [])
    if grant:
        fields += ["bytes", "dma"]
        plan = tuple((160, 0, direction, target, age, length, dma + offset)
                     for (length, offset), age, direction, target in
                     product(GRANT_SHAPES, GRANT_AGES, range(len(DIRECTIONS)), (0, 4)))
    elif single:
        ages = (42, 56) if compact else SINGLE_AGES
        slots = (0, 4) if compact else range(len(targets))
        # Old MST3 reverses immediately after +92. Use the visit at the
        # branch point so partial failure captures also decode correctly.
        boundary = len(ages) * len(DIRECTIONS) * len(slots)
        offset = HEADER.size + PAGE_HEADER.size + boundary * layout.size
        if count > boundary and len(data) >= offset + layout.size:
            if layout.unpack_from(data, offset)[FIELDS.index("visit")] == 0:
                ages += (67, 69)
        plan = tuple((160, 0, direction, target, age) for age, direction, target in
                     product(ages, range(len(DIRECTIONS)), slots))
    elif placed:
        plan = tuple((*arm, 48) for arm in ARMS if not compact or arm[:2] == (160, 24))
    else:
        plan = tuple(arm for arm in ARMS if arm[0] == 160) if compact else ARMS
    expected = len(plan) * (1 if compact else 2)
    header_size = HEADER.size + (PAGE_HEADER.size if placed else 0)
    if (tag not in PARAMETERS or (stride, length, samples) != (layout.size, 0 if grant else 2048, 1 if single else 12) or
            count > expected or len(data) != header_size + count * stride or h):
        raise ValueError("Invalid MST packet shape")
    addresses = dict(zip(targets[1:], PAGE_HEADER.unpack_from(data, HEADER.size), strict=True)) if placed else {}
    selectors = ("phase", "period", "direction", "target") + (("age",) if placed else ())
    if grant:
        selectors += ("bytes", "dma")
    rows = []
    for index, words in enumerate(layout.iter_unpack(data[header_size:])):
        row = dict(zip(fields, words, strict=True))
        visit, arm = divmod(index, len(plan))
        want = plan[~arm if visit else arm]
        if visit != row["visit"] or want != tuple(row[k] for k in selectors):
            raise ValueError(f"Unexpected {tag.decode()} selectors at {index}")
        row["direction"] = DIRECTIONS[row["direction"]]
        row["target"] = targets[row["target"]]
        row["index"] = index
        if not row["flags"]:
            row["launch"] = interval(row["release_lo"], row["release_hi"], row["edge_lo"], row["edge_hi"])
            row["opening"] = interval(row["first_open"], row["first_open"], row["release_lo"], row["release_hi"])
            row["first_return"] = interval(row["first_close"], row["first_close"],
                                           row["release_lo"], row["release_hi"])
            row["last_opening"] = interval(row["last_open"], row["last_open"],
                                           row["release_lo"], row["release_hi"])
            row["return"] = interval(row["last_close"], row["last_close"], row["release_lo"], row["release_hi"])
            row["first_count"] = delta(row["first_close"], row["first_open"])
            row["last_count"] = delta(row["last_close"], row["last_open"])
            if placed:
                row["prime"] = interval(row["prime_lo"], row["prime_hi"], row["edge_lo"], row["edge_hi"])
                row["prime_close_age"] = interval(row["prime_hi"], row["prime_hi"],
                                                  row["release_lo"], row["release_hi"])
            row["elapsed"] = delta(row["last_close"], row["first_open"])
            row["start_to_start"] = delta(row["last_open"], row["first_open"])
            row["clocks_per_bracket"] = 2 * row["sum"] / samples
            # The final Count capture is after the train. The RSP-local
            # poll count is the independent uncensored completion witness.
            row["irq"] = interval(row["irq_lo"], row["irq_hi"], row["release_lo"], row["release_hi"])
            row["irq_before_train_close"] = bool(row["cause_after"] & 0x400)
        rows.append(row)
    return dict(profile=tag.decode(), sha256=sha256(data).hexdigest(), count=count, expected=expected, flags=flags,
                addresses=addresses,
                pc=pc, offer_pc=offer_pc, dma=dma, ram=ram, length=length, samples=samples, vi=[vi, h, v], rows=rows)


def pair(a, b):
    phase = dict(refresh=(a["ri_lo"], a["ri_hi"]) == (b["ri_lo"], b["ri_hi"]),
                 release=common_interval(a["launch"], b["launch"]),
                 first=common_interval(a["opening"], b["opening"]),
                 last=common_interval(a["return"], b["return"]))
    if "prime_close_age" in a:
        phase["prime_close"] = common_interval(a["prime_close_age"], b["prime_close_age"])
    return dict(row=a["index"], reference=b["index"], phase=phase,
                matched=phase["refresh"] and phase["release"] is not None and phase["first"] is not None,
                first_count=a["first_count"] - b["first_count"], last_count=a["last_count"] - b["last_count"],
                summed_read_count=a["sum"] - b["sum"], elapsed=a["elapsed"] - b["elapsed"],
                polls=a["polls"] - b["polls"])


def matched_quartet(rows):
    refresh = {(r["ri_lo"], r["ri_hi"]) for r in rows}
    return len(refresh) == 1 and all(max(r[field][0] for r in rows) <= min(r[field][1] for r in rows)
                                     for field in ("launch", "opening"))


def placement_contrast(live, solo, reference, reference_solo):
    return dict(live=pair(live, reference), parked=pair(solo, reference_solo),
                matched=matched_quartet((live, solo, reference, reference_solo)),
                cpu_interaction=(live["sum"] - solo["sum"]) - (reference["sum"] - reference_solo["sum"]),
                sp_polls=live["polls"] - reference["polls"])


def comparisons(rows, targets=TARGETS):
    groups = defaultdict(dict)
    for row in rows:
        if not row["flags"]:
            key = (row["visit"], row["phase"], row["period"], row.get("age", 48), row.get("bytes"), row.get("dma"))
            groups[key][row["direction"], row["target"]] = row
    result = []
    for (visit, phase, period, age, length, dma), group in sorted(groups.items()):
        for direction in DIRECTIONS[1:]:
            dry = group.get((direction, "registers"))
            if dry is None:
                continue
            for target in targets[1:]:
                live, solo = group.get((direction, target)), group.get(("parked", target))
                if live is not None and solo is not None:
                    entry = dict(visit=visit, phase=phase, period=period, age=age, direction=direction,
                                 target=target, sp=pair(live, dry), cpu=pair(live, solo))
                    if length is not None:
                        entry.update(bytes=length, dma=dma)
                    for ref in ("last_page", "other_bank"):
                        reference, baseline = group.get((direction, ref)), group.get(("parked", ref))
                        if reference is not None and baseline is not None:
                            entry[f"vs_{ref}"] = placement_contrast(live, solo, reference, baseline)
                    result.append(entry)
    return result


def descriptor_contrasts(rows, dma):
    """Difference of each configuration's own parked-subtracted LW and dry-subtracted polls."""
    groups = defaultdict(dict)
    for row in rows:
        if not row["flags"]:
            groups[row["visit"], row["age"]][row["bytes"], row["dma"], row["direction"], row["target"]] = row
    contrast = []
    for (visit, age), group in sorted(groups.items()):
        for direction in DIRECTIONS[1:]:
            for shape, control in (((256, dma), (128, dma)), ((2048, dma), (256, dma)),
                                   ((256, dma + 0x480), (256, dma))):
                def treatment(config):
                    return (group.get((*config, direction, "other_bank")),
                            group.get((*config, "parked", "other_bank")),
                            group.get((*config, direction, "registers")))

                live, parked, dry = treatment(shape)
                live_ref, parked_ref, dry_ref = treatment(control)
                if None in (live, parked, dry, live_ref, parked_ref, dry_ref):
                    continue
                contrast.append(dict(visit=visit, age=age, direction=direction, shape=shape, reference=control,
                                     cpu_matched=matched_quartet((live, parked, live_ref, parked_ref)),
                                     sp_matched=matched_quartet((live, dry, live_ref, dry_ref)),
                                     cpu_difference=(live["sum"] - parked["sum"]) -
                                                    (live_ref["sum"] - parked_ref["sum"]),
                                     sp_difference=(live["polls"] - dry["polls"]) -
                                                   (live_ref["polls"] - dry_ref["polls"])))
    return contrast


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    captures = [decode(p.read_bytes()) for p in args.packets]
    for capture in captures:
        capture["signed"] = comparisons(capture["rows"], PAGE_TARGETS if capture["addresses"] else TARGETS)
        if capture["profile"] == "MST6":
            capture["descriptor_contrasts"] = descriptor_contrasts(capture["rows"], capture["dma"])
    print(json.dumps(captures[0] if len(captures) == 1 else captures, indent=2))
    return int(args.check and any(c["flags"] or c["count"] != c["expected"] for c in captures))


if __name__ == "__main__":
    raise SystemExit(main())
