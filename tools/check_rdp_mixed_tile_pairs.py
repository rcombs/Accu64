#!/usr/bin/env python3
"""Decode #1510 PTP2 and compute signed contrasts at common apertures."""
import argparse
import json
from pathlib import Path
import struct


HEADER = """
magic version completed errors stride count command end texture color scan
sp_source sp_dest sampler groups group_bytes texture_bytes dxt rounds descriptors
pace rsp_pc command_hash texture_hash scan_hash cpu_demand cpu_victim cpu_lines
cpu_start cpu_step
""".split()
ROW = """
visit arm observer slot errors
end release_value age address mask value beam_before beam_after edge_lo edge_hi
offer_lo offer_hi release_lo release_hi negative_lo negative_value negative_hi
sample_lo sample_value sample_hi beam cpu_seed cpu_pointer cpu_first_lo cpu_first_hi
cpu_last_lo cpu_last_hi cpu_open_tag cpu_close_tag
ri_before ri_after tmem_before tmem_after final_start final_end final_current
dpc_status raw_mi ack_mi sp_status sp_address sp_read_len sp_write_len reads writes
sum dma_errors write_hash color_hash touched red_tiles green_tiles texture_hash
command_hash control origin width h_start v_start x_scale y_scale ai_len ai_status
pi_status si_status
""".split()
ARM = ("parked", "local", "mixed", "warm_parked", "clean_parked", "warm_mixed", "clean_mixed")
OBSERVER = ("current", "terminal", "mi_dp", "sp_round")
AGES = (768, 3072, 16000, 32000, 48000, 60000)


def count_delta(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def bracket(row, first, last, base):
    return [count_delta(row[first], row[f"{base}_hi"]),
            count_delta(row[last], row[f"{base}_lo"])]


def shared(intervals):
    result = [max(a for a, _ in intervals), min(b for _, b in intervals)]
    return result if result[0] <= result[1] else None


def slot_keys():
    for arm in range(len(ARM)):
        first = len(AGES) - 2 if arm >= 3 else 0
        for slot in range(first, len(AGES)):
            yield arm, 0, slot
        yield arm, 1, len(AGES)
        yield arm, 2, len(AGES) + 1
        if arm in (1, 2):
            for slot in range(4):
                yield arm, 3, slot


def decode(raw):
    header_fmt = struct.Struct(f">{len(HEADER)}I")
    row_fmt = struct.Struct(f">{len(ROW)}I")
    if len(raw) < header_fmt.size:
        raise ValueError("Short PTP2 header")
    header = dict(zip(HEADER, header_fmt.unpack_from(raw)))
    keys = list(slot_keys())
    if (header["magic"], header["version"], header["stride"], header["count"]) != (
        0x50545032, 1, row_fmt.size, 2 * len(keys)
    ):
        raise ValueError("Wrong PTP2 magic, version, stride or visit count")
    completed = header["completed"]
    if completed > header["count"] or len(raw) != header_fmt.size + completed * row_fmt.size:
        raise ValueError("Wrong PTP2 payload length")
    rows = []
    for index, values in enumerate(row_fmt.iter_unpack(raw[header_fmt.size:])):
        row = dict(zip(ROW, values))
        visit, offset = divmod(index, len(keys))
        expected = keys[offset] if visit == 0 else keys[-offset - 1]
        actual = row["arm"], row["observer"], row["slot"]
        if row["visit"] != visit or actual != expected:
            raise ValueError(f"Unexpected PTP2 visit order at row {index}")
        row["arm_name"] = ARM[row["arm"]]
        row["observer_name"] = OBSERVER[row["observer"]]
        if row["offer_hi"]:
            row["offer_from_edge"] = bracket(row, "offer_lo", "offer_hi", "edge")
            row["release_from_end"] = bracket(row, "release_lo", "release_hi", "offer")
            row["sample_from_end"] = bracket(row, "sample_lo", "sample_hi", "offer")
            if row["observer"] == 0:
                row["cursor_bytes"] = row["sample_value"] - header["command"]
            else:
                row["event_from_end"] = bracket(row, "negative_lo", "sample_hi", "offer")
            row["tmem_ticks"] = (row["tmem_after"] - row["tmem_before"]) & 0xffffff
            if row["cpu_seed"]:
                row["cpu_first_from_end"] = bracket(row, "cpu_first_lo", "cpu_first_hi", "offer")
                row["cpu_last_from_end"] = bracket(row, "cpu_last_lo", "cpu_last_hi", "offer")
                row["cpu_first_span"] = count_delta(row["cpu_first_hi"], row["cpu_first_lo"])
                row["cpu_last_span"] = count_delta(row["cpu_last_hi"], row["cpu_last_lo"])
        rows.append(row)
    return {**header, "rows": rows, "contrasts": contrasts(rows)}


def contrasts(rows):
    by_cut = {(r["visit"], r["observer"], r["slot"], r["arm"]): r for r in rows}
    treatments = {
        "local_minus_parked": {0: -1, 1: 1},
        "mixed_minus_parked": {0: -1, 2: 1},
        "mixed_minus_local": {1: -1, 2: 1},
        "clean_minus_warm_parked": {3: -1, 4: 1},
        "clean_minus_warm_mixed": {5: -1, 6: 1},
        "clean_by_mixed_interaction": {3: 1, 4: -1, 5: -1, 6: 1},
    }
    reports = []
    for visit, observer, slot in sorted({key[:3] for key in by_cut if key[1] < 3}):
        for name, coefficients in treatments.items():
            pair = [by_cut.get((visit, observer, slot, arm)) for arm in coefficients]
            if any(r is None or r["errors"] or not r["offer_hi"] for r in pair):
                continue
            offer = shared([r["offer_from_edge"] for r in pair])
            release = shared([r["release_from_end"] for r in pair])
            sample = shared([r["sample_from_end"] for r in pair]) if observer == 0 else None
            first = shared([r["cpu_first_from_end"] for r in pair]) if pair[0]["cpu_seed"] else None
            phase_matched = bool(offer and release and (not pair[0]["cpu_seed"] or first) and
                                 (observer != 0 or (sample and len({r["beam"] & 0x3ff for r in pair}) == 1)))
            result = dict(visit=visit, observer=OBSERVER[observer], slot=slot, contrast=name,
                          offer_overlap=offer, release_overlap=release, sample_overlap=sample,
                          first_cpu_overlap=first, phase_matched=phase_matched,
                          ri_before=[r["ri_before"] for r in pair], beams=[r["beam"] for r in pair])
            if observer == 0:
                result["signed_bytes"] = sum(c * r["cursor_bytes"] for c, r in zip(coefficients.values(), pair))
            else:
                lower = upper = 0
                for c, r in zip(coefficients.values(), pair):
                    a, b = r["event_from_end"]
                    lower += a if c == 1 else -b
                    upper += b if c == 1 else -a
                result["signed_count"] = [lower, upper]
            reports.append(result)
    return reports


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(data, indent=2))
    return int(data["errors"] != 0 or data["completed"] != data["count"])


if __name__ == "__main__":
    raise SystemExit(main())
