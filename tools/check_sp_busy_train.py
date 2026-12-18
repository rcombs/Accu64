#!/usr/bin/env python3
"""Decode SBT1 BUSY trains, single-word taps and Cause.IP2 brackets."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

ID = 2410
MAGIC = b"SBT1"
ROW_ID = 2411
ROW_MAGIC = b"SBQ1"
PRIME_FIELDS = ("prime_address", "prime_operation", "prime_lo", "prime_hi")
SCHEDULES = ("single", "before4", "before5", "before6", "twice", "dependent", "ready")
OBSERVERS = ("busy", "tail", "anchor")
HEADER = """magic version stride expected count flags source demand dmem code release load offer tap marker drain
    latency_before latency_after vi_control h_start v_start""".split()
ROW = """visit length cut schedule observer failed sampler refresh_before refresh_after beam_before beam_after
    edge_lo edge_hi bank_before bank_after release_lo release_hi load_lo load_hi cpu
    negative_lo negative_hi positive_lo positive_hi cause prime first second sample polls
    status pc mem dram rd pending ack hash""".split()
NO_SAMPLE = 0xffffffff
OLD = 0xc18bae2d
WAITS = (0, 4, 5, 6, 5, 5, 5)


def signed(a, b=0):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def words(raw, offset, names):
    reader = Struct(f">{len(names)}I")
    if offset + reader.size > len(raw):
        raise ValueError("truncated SBT1 packet")
    return dict(zip(names, reader.unpack_from(raw, offset), strict=True)), offset + reader.size


def key(r):
    base = tuple(r[k] for k in ("length", "cut", "schedule", "observer"))
    return base + tuple(r[k] for k in PRIME_FIELDS[:2] if k in r)


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
    p, offset = words(raw, 0, HEADER)
    magic = p["magic"].to_bytes(4, "big")
    row_prime = magic == ROW_MAGIC
    if p["version"] == 2:
        meta, offset = words(raw, offset, ("parameter",))
        p.update(meta)
    else:
        p["parameter"] = 0
    if (magic not in (MAGIC, ROW_MAGIC) or p["version"] not in (1, 2) or p["stride"] != 4 * len(ROW)
            or p["parameter"] not in (0, 1)
            or p["count"] > p["expected"] or p["expected"] > 640
            or row_prime and (p["version"] != 1 or p["expected"] not in (0, 588))
            or len(raw) != offset + p["count"] * (p["stride"] + (16 if row_prime else 0))):
        raise ValueError("unexpected SBT1 packet header")
    p["magic"] = magic.decode()
    p["rows"] = []
    for _ in range(p["count"]):
        r, offset = words(raw, offset, ROW)
        if r["observer"] >= len(OBSERVERS) or r["schedule"] >= len(SCHEDULES):
            raise ValueError("unknown SBT1 visit")
        r["kind"] = OBSERVERS[r["observer"]]
        r["prefix"] = SCHEDULES[r["schedule"]]
        r["preceding"] = [] if not WAITS[r["schedule"]] else [r["cut"] - WAITS[r["schedule"]]]
        if r["schedule"] == 4:
            r["preceding"].insert(0, r["cut"] - 10)
        observed = not r["sampler"] and r["positive_hi"] != 0 and not (r["failed"] & 1)
        r["busy"] = [r[k] for k in ("second", "first") if r[k] != NO_SAMPLE] if observed else []
        if observed and r["observer"] == 0:
            r["busy"].append(r["sample"])
        r["tail"] = None
        if observed and r["observer"] == 1 and not (r["failed"] & 32):
            r["tail"] = "old" if r["sample"] == OLD else "new"
        r["release_from_edge"] = [signed(r["release_lo"], r["edge_hi"]), signed(r["release_hi"], r["edge_lo"])]
        r["cpu_opening"] = [signed(r["load_lo"], r["release_hi"]), signed(r["load_lo"], r["release_lo"])]
        r["cpu_span"] = signed(r["load_hi"], r["load_lo"])
        r["marker_from_release"] = (
            [signed(r["negative_lo"], r["release_hi"]) if r["negative_hi"] else None,
             signed(r["positive_hi"], r["release_lo"])] if observed else None)
        p["rows"].append(r)
    if row_prime:
        for r in p["rows"]:
            prime, offset = words(raw, offset, PRIME_FIELDS)
            r.update(prime)
            r["prime_span"] = signed(r["prime_hi"], r["prime_lo"])
            r["prime_to_release"] = [signed(r["release_lo"], r["prime_hi"]), signed(r["release_hi"], r["prime_lo"])]
            r["prime_issue_to_release"] = [signed(r["release_lo"], r["prime_lo"]),
                                            signed(r["release_hi"], r["prime_lo"])]
            r["prime_return_to_release"] = [signed(r["release_lo"], r["prime_hi"]),
                                             signed(r["release_hi"], r["prime_hi"])]
    if info:
        if (info["status"] or info["id"] != (ROW_ID if row_prime else ID) or info["parameter"] != p["parameter"]
                or info["raw_magic"] != p["magic"]):
            raise ValueError("unexpected SBT1 cold mailbox")
        p["result"] = info["result"]
    return p


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def compare(p):
    index = {(r["visit"], *key(r)): r for r in p["rows"] if r["marker_from_release"]}
    for (visit, length, cut, schedule, observer, *prime), row in index.items():
        if not schedule or observer == 2:
            continue
        control = index.get((visit, length, cut, 6 if schedule == 5 else 0, observer, *prime))
        if control is None:
            continue
        a, b = row["marker_from_release"], control["marker_from_release"]
        result = {
            "visit": visit, "length": length, "cut": cut, "observer": row["kind"],
            "schedule": row["prefix"], "control": control["prefix"],
            "release_phase_overlap": overlaps(row["release_from_edge"], control["release_from_edge"]),
            "cpu_opening_overlap": overlaps(row["cpu_opening"], control["cpu_opening"]),
            "marker_difference": [a[0] - b[1] if a[0] is not None else None,
                                  a[1] - b[0] if b[0] is not None else None],
            "sample": [control["sample"], row["sample"]] if observer == 0 else [control["tail"], row["tail"]],
        }
        if prime:
            result.update(zip(PRIME_FIELDS[:2], prime, strict=True))
        yield result


def compare_primes(p):
    index = {(r["visit"], *key(r)): r for r in p["rows"] if r["marker_from_release"]}
    for (visit, length, cut, schedule, observer, address, operation), r in index.items():
        controls = []
        if address != p["source"]:
            controls.append(("address", p["source"], operation))
        if operation == 1:
            controls.append(("write_minus_read", address, 0))
        for comparison, base_address, base_operation in controls:
            a = index.get((visit, length, cut, schedule, observer, base_address, base_operation))
            if a is None:
                continue
            x, y = a["marker_from_release"], r["marker_from_release"]
            yield dict(visit=visit, length=length, cut=cut, observer=r["kind"], prefix=r["prefix"],
                       comparison=comparison, prime_address=address, prime_operation=operation,
                       release_overlap=overlaps(a["release_from_edge"], r["release_from_edge"]),
                       cpu_overlap=overlaps(a["cpu_opening"], r["cpu_opening"]),
                       prime_overlap=overlaps(a["prime_to_release"], r["prime_to_release"]),
                       prime_issue_overlap=overlaps(a["prime_issue_to_release"], r["prime_issue_to_release"]),
                       prime_return_overlap=overlaps(a["prime_return_to_release"], r["prime_return_to_release"]),
                       marker_difference=[y[0] - x[1] if y[0] is not None else None,
                                          y[1] - x[0] if x[0] is not None else None],
                       change=[a["busy"], r["busy"]] if observer == 0 else
                              [a["tail"], r["tail"]] if observer == 1 else [a["polls"], r["polls"]])


def check(p):
    result = p.get("result", [1, 0, 0, 0])
    if p["flags"] or not p["expected"] or p["count"] != p["expected"] or result[0] not in (1, 8):
        failed = [(i, r["failed"], r["sampler"]) for i, r in enumerate(p["rows"]) if r["failed"]]
        raise ValueError(f"SBT1 flags {p['flags']:#x}, {p['count']}/{p['expected']} visits, result {result}, failed {failed[:12]}")
    if result[0] == 8 and not signed(result[2]) <= signed(result[1]) <= signed(result[3]):
        raise ValueError(f"SBT1 timing verdict {result}")
    middle = p["count"] // 2
    if not middle or p["count"] % 2 or any(key(a) != key(b) or a["visit"] != 0 or b["visit"] != 1
          for a, b in zip(p["rows"][:middle], reversed(p["rows"][middle:]), strict=True)):
        raise ValueError("SBT1 visits are not reciprocal")
    if p["magic"] == ROW_MAGIC.decode():
        addresses = (p["source"], p["source"] ^ 0x800, p["source"] ^ 0x200000)
        treatments = [(address, operation) for operation in (0, 1) for address in addresses]
        for i in range(0, middle, len(treatments)):
            group = [key(r) for r in p["rows"][i:i + len(treatments)]]
            if group != [group[0][:4] + t for t in treatments]:
                raise ValueError(f"SBQ1 prime treatments do not match at row {i}")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    output = {}
    for name in args.packets:
        packet = decode(name.read_bytes())
        if args.check:
            check(packet)
        packet["comparison"] = list(compare(packet))
        if packet["magic"] == ROW_MAGIC.decode():
            packet["prime_comparison"] = list(compare_primes(packet))
        output[str(name)] = packet
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
