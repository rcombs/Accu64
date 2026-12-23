"""Measure VI bank and CPU pressure experiments on the documented 720x240 path.

The ROM verifies the fixture. These diagnostics describe images and stored
words, without inferring a pixel verdict from a stopped map.
"""

import argparse
import json
from collections import Counter
from pathlib import Path

import numpy as np

if __package__:
    from .check_vi_output import decode
    from .measure_vi_window import K, P, read
else:
    from check_vi_output import decode
    from measure_vi_window import K, P, read


def bank_pattern(x, arg, phase):
    word = (x + phase) % 64
    bank = word // 32 ^ ((arg >> 2) & 1)
    byte = np.where(bank, 0x2C, 0xD2)
    return np.where((byte >> (word % 32 // 4)) & 1, 224, 32)


def memory_pattern(x, arg):
    h = ((x // 4) * 0x9E3779B9) & 0xFFFFFFFF
    g = 40 + 56 * ((h ^ (h >> 13)) >> 30)
    return 248 - g if arg & 2 else g


def correlate(lines, patterns):
    """Pearson correlation for each line against each possible starting phase."""

    def normalize(rows):
        centered = rows - rows.mean(axis=1, keepdims=True)
        return centered / np.linalg.norm(centered, axis=1, keepdims=True)

    return normalize(lines) @ normalize(patterns).T


def banks(im, arg):
    # At dx=512, X=3 begins at S+14. Stay inside the captured aperture.
    x = np.arange(4, 313)
    columns = np.rint(K + P * (108 + 8 + 2 * x + 1)).astype(int)
    if arg & 8:
        # [37,511) gives 237 active lines beginning at capture row 1.
        im = im[1:238]
    else:
        if np.max(np.delete(im, 63, axis=0)) > 60:
            return {"lock": "unexpected picture outside row 63"}
        im = im[63:64]
    lines = im[:, columns]
    if lines.std(axis=1).min() < 20:
        return {"lock": "low contrast or missing lines"}
    cyclic = np.stack([bank_pattern(x, arg, phase) for phase in range(64)])
    source = memory_pattern(x, arg)
    scores = correlate(lines, np.vstack((cyclic, source)))
    expected = cyclic[32] if arg & 1 else source
    best = Counter(map(int, scores.argmax(axis=1)))
    return {
        "lock": "contrast present",
        "lines": len(lines),
        "best_model_counts": {
            "memory" if i == 64 else f"bank offset {i}": n for i, n in best.items()
        },
        "min_correlation": float(scores[:, 32 if arg & 1 else 64].min()),
        "different_threshold_codes": int(
            np.count_nonzero((lines > 100) != (expected > 124))
        ),
    }


def delta(a, b):
    return (a - b) & 0xFFFFFFFF


def lags(visit, dx):
    """Signed byte lags from the nominal center/previous/next row slots in #2717."""
    for i, word in enumerate(visit["line"]):
        lane = i % 64 // 16
        if lane == 3 or i % 4 >= 2:
            continue
        # Source tags have odd green. Untouched seeds have even green
        # and carry no source coordinate, even if alpha looks like a tag.
        if not word & 0x10000:
            yield None
            continue
        actual = (
            ((word >> 1) & 15)
            | ((word >> 20) & 0x70)
            | ((((word >> 8) - (word >> 16) + 1) & 15) << 7)
        )
        first = (552 if dx == 896 else 312) + (i // 64) * 8
        expected = 512 + first + (0, -320, 320)[lane] + (i % 16 // 4) * 2 + i % 4
        yield 4 * (expected - actual)


def lag_range(visit, dx):
    values = list(lags(visit, dx))
    if None in values:
        return None
    return min(values), max(values)


def timings(packet):
    visits = packet["visits"]
    first, last = visits[0], visits[-1]
    span = delta(last["hi"], first["hi"])
    ticks = (len(visits) - 1) * 263 * 3094 * 46875000 / 48681818
    result = {
        "visits": len(visits),
        "apparent_cpu_vi_ppm": (span / ticks - 1) * 1e6,
        "cpu_vi_ppm_bounds": [
            (d / ticks - 1) * 1e6
            for d in (delta(last["lo"], first["hi"]), delta(last["hi"], first["lo"]))
        ],
    }
    keys = (
        ("open0", "finish")
        if packet["format"] == "VOP1"
        else ("first", "last", "fence")
    )
    for key in keys:
        result[key] = [
            min(delta(v[key], v["hi"]) for v in visits),
            max(delta(v[key], v["lo"]) for v in visits),
        ]
    if packet["format"] == "VOP1":
        dx = packet["programmed"][12]
        ranges = Counter()
        for v in visits:
            if "line" in v:
                extent = lag_range(v, dx)
                ranges[
                    "seed present" if extent is None else f"{extent[0]}..{extent[1]}"
                ] += 1
        result["lag_ranges_bytes"] = dict(ranges)
        # Do not hide other writes behind a uniform lag on the 48 data words.
        result["changed_spare_slots"] = dict(
            Counter(
                i
                for v in visits
                if "line" in v
                for i, word in enumerate(v["line"])
                if i % 64 >= 48 and word != packet["banks"]["prepared"][i]
            )
        )
        result["phase"] = packet["phase"]
        result["port"] = packet["port"]
        if packet["port"] == 2:
            result["port_reads"] = dict(
                Counter(
                    f"{addr:08x} {value:08x}"
                    for addr, value in (
                        v["port_reads"] for v in visits if "port_reads" in v
                    )
                )
            )
    else:
        address = packet["target_address"]
        result["target"] = dict(
            Counter(
                " ".join(f"{x:08x}" for x in v["line"][address : address + 4])
                for v in visits
            )
        )
    return result


def raster(packet):
    op = packet["operation"]
    samples = np.asarray(packet["visits"], dtype=np.uint32).reshape((-1, 5))
    result = {
        "actions": len(samples),
        "max_count": int((samples[:, 1] - samples[:, 0]).max()),
    }
    for bit, key in enumerate(("address", "data")):
        if op & (1 << bit):
            result[key] = dict(Counter(f"{v:08x}" for v in samples[:, 2 + bit]))
    return result


def intervals(mask, start=0):
    edges = np.flatnonzero(np.diff(np.r_[False, mask, False])) + start
    return edges.reshape((-1, 2)).tolist()


def commit_edges(before, after, changed, packet):
    """Estimate interior splits only. A whole bright bank gives no deadline."""
    start = packet["programmed"][9] >> 16
    step = 1024 / packet["programmed"][12]
    left = K + P * (start + 7 * step)
    elapsed = packet["delay"] * 48681818 / (4 * 46875000)
    edges = []
    for c, end in changed:
        # Require dark samples on both lines before the new edge. Exclude
        # the window opening and small threshold fringes at bank boundaries.
        if end - c < 3 or c < left + 3 or c < 3:
            continue
        if max(before[c - 3 : c].max(), after[c - 3 : c].max()) > 100:
            continue
        dot = (c - 0.5 - K) / P
        edges.append({
            "column": c,
            "source_x": round((dot - start) / step - 4),
            "dots_after_requested_delay": round(dot - elapsed, 2),
        })
    return edges


def marker(line, packet):
    """Only associate an intact, high-contrast prefix with a visit."""
    start = packet["programmed"][9] >> 16
    dx = packet["programmed"][12]
    pitch = P * 1024 / dx
    origin = K + P * start + 4 * pitch
    columns = np.rint(
        origin + pitch * (20 + np.arange(16) * 8)[:, None] + [-1, 0, 1]
    ).astype(int)
    if columns.min() < 0:
        return {"marker": "clipped"}
    values = line[columns].mean(axis=1)
    code = sum(1 << i for i, v in enumerate(values) if v > 100)
    field = code & 511
    result = {"code": f"{code:04x}"}
    if (
        min(abs(values - 100)) < 40
        or code >> 9 != 64 + (packet["parameter"] & 31)
        or field >= len(packet["visits"])
    ):
        result["marker"] = "ambiguous"
        return result
    visit = packet["visits"][field]
    result.update(
        field=field, opening=[delta(visit["open0"], visit[k]) for k in ("hi", "lo")]
    )
    if "line" in visit:
        result["lag_bytes"] = lag_range(visit, dx)
    return result


def displacement(quiet, line, start, stop):
    """Fit a quiet prefix and translated suffix. Exclude code and aperture edges."""
    x = np.arange(len(line))
    error = (quiet - line) ** 2
    best = (error[start:stop].sum(), 0, start)
    for step in range(-150, 501):
        shifted = np.interp(x - step / 5, x, quiet)
        difference = np.cumsum((shifted - line) ** 2 - error)
        cut = start + np.argmax(difference[start - 1 : stop - 80])
        best = min(
            best,
            (
                error[start:stop].sum() + difference[stop - 1] - difference[cut - 1],
                step,
                cut,
            ),
        )
    _, step, cut = best
    shift = step / 5
    model = np.interp(x - shift, x, quiet)
    model[:cut] = quiet[:cut]
    changed = np.flatnonzero(np.abs(line - quiet)[start:stop] > 15) + start
    return {
        "columns": [start, stop],
        "changed_extent": [int(changed[0]), int(changed[-1])] if len(changed) else None,
        "split": int(cut) if shift else None,
        "shift_samples": shift,
        "shift_dots": shift / P,
        "rms_quiet": float(np.sqrt(error[start:stop].mean())),
        "rms_fit": float(np.sqrt(((model - line)[start:stop] ** 2).mean())),
    }


def block_paths(quiet, loaded, distance):
    """Match interior eight-pixel cells without assuming the final stored lag.

    Consume the next source cell, or show an older cell without advancing.
    Equal intensities can hide a stall. Preserve each possible final lag
    and the union of positions for each event at that lag.
    """
    states = {0: (1, [])}
    # The quiet trace starts at cell 18, immediately after the marker.
    # The loaded trace begins at 24 so both lookbacks have a reference.
    for cell, sample in enumerate(loaded, 24):
        following = {}
        for lag, (count, positions) in states.items():
            for stall in (0, 1):
                source = cell - lag - distance * stall
                # Cells 2..17 carry unrelated hold and field IDs.
                if source < 18 or abs(quiet[source - 18] - sample) > 15:
                    continue
                new_lag = lag + stall
                path = positions + ([{cell}] if stall else [])
                if new_lag in following:
                    n, others = following[new_lag]
                    path = [a | b for a, b in zip(path, others)]
                else:
                    n = 0
                following[new_lag] = (n + count, path)
        if not following:
            return {"first_incompatible_cell": cell}
        states = following
    return {
        "by_lag_blocks": {
            lag: {"paths": count, "possible_positions": [sorted(s) for s in positions]}
            for lag, (count, positions) in states.items()
        }
    }


def pressure_blocks(quiet, loaded, start):
    """Compare the centers of complete dx=896 cells on this capture path."""
    pitch = 8 * P * 1024 / 896
    # Measured origin is half a cell after H start. Skip the clipped
    # head and final partial cell. Reference indices below 18 are unused.
    centers = np.rint(K + P * start + pitch * (np.arange(69) + 1)).astype(int)
    taps = centers[18:, None] + np.arange(-2, 3)
    q = quiet[taps].mean(axis=1)
    y = loaded[taps[6:]].mean(axis=1)
    return {
        "repeat_previous": block_paths(q, y, 1),
        "two_back": block_paths(q, y, 2),
    }


def picture(im, packet, quiet=None):
    if im.shape != (240, 720) or (quiet is not None and quiet.shape != im.shape):
        raise ValueError("Expected native 720x240 captures")
    kind, arg = packet["format"], packet["parameter"]
    if kind == "VOB1" and arg < 0x820:
        return banks(im, arg)
    if kind == "VOP1":
        if any(
            np.max(np.delete(photo, 63, axis=0)) > 60 or photo[63].std() < 20
            for photo in (im, quiet)
            if photo is not None
        ):
            return {"lock": "missing or displaced single line"}
        result = marker(im[63], packet)
        if quiet is not None:
            start = packet["programmed"][9] >> 16
            dx = packet["programmed"][12]
            # Stay past the prefix, including the possible displacement of
            # the marker under long bursts. Leave at least 80 tail samples.
            skip = 224 if packet["visits"][0]["count"] == 320 and dx == 896 else 160
            left = round(K + P * (start + skip * 1024 / dx))
            right = min(im.shape[1] - 3, round(K + P * (start + 640)) - 6)
            result["fit"] = displacement(quiet[63], im[63], left, right)
            if dx == 896 and start in (76, 108):
                result["blocks"] = pressure_blocks(quiet[63], im[63], start)
        return result
    # Active rows start at row 1 for both the short and moving patterns.
    rows = packet["height"] + 1
    result = {
        "bright_center_rows": intervals(im[:rows, 408:458].mean(axis=1) > 100),
        "bright_last_line": intervals(im[rows - 1] > 100),
    }
    if kind == "VOC1":
        # The same port selection can be visible several times per line.
        # Keep every interval, including the ones bright before the offer.
        before, after = im[rows - 2 : rows]
        result["bright_previous_line"] = intervals(before > 100)
        result["newly_bright"] = intervals((before <= 100) & (after > 100))
        if 0xA20 <= arg < 0xA30 or arg >= 0xA50:
            result["interior_splits"] = commit_edges(
                before, after, result["newly_bright"], packet
            )
    if quiet is not None:
        diff = np.abs(im[1:rows] - quiet[1:rows])
        result.update(
            mean_absolute_difference=float(diff.mean()),
            maximum_difference=float(diff.max()),
        )
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, help="RAW packet from this hold")
    parser.add_argument("photos", nargs="*", type=Path)
    parser.add_argument(
        "--quiet", type=Path, help="Matched reference at the same scale and window"
    )
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    kind = packet["format"]
    if (
        kind not in ("VOB1", "VOP1", "VOC1", "VOR1")
        or not packet["complete"]
        or not packet["checks"]
        or packet["failures"]
        or packet["fields_seen"] != 300
        or packet["video_owned"]
        or packet["rdp"]["claimed"]
    ):
        parser.error("Expected a completed, passing bank or timing packet")
    result = {"format": kind, "parameter": hex(packet["parameter"])}
    if kind in ("VOP1", "VOC1"):
        result.update(timings(packet))
    if kind == "VOR1":
        result.update(raster(packet))
    quiet = read(args.quiet) if args.quiet else None
    result["photos"] = {str(f): picture(read(f), packet, quiet) for f in args.photos}
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
