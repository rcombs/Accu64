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
    from .measure_vi_window import K, P, cross, read
else:
    from check_vi_output import decode
    from measure_vi_window import K, P, cross, read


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


def irq_rise(event):
    """Last low and first high IP2 sample in CPU clocks from open Count.

    The nine slots ending at close determine the half tick of open.
    At index zero the last low is slot 8 of the preceding 15-slot burst.
    """
    width = delta(event["close"], event["open"])
    samples = [bool(word & 1024) for word in event["rise"]]
    if width not in (4, 5) or not samples[-1] or samples != sorted(samples):
        raise ValueError("Expected an ordered interrupt burst")
    i = samples.index(True)
    phase = width - 4
    return (phase + (i if i else -7), phase + i + 1)


def irq_offer(event, origin):
    """CPU clock of the pre-SW stamp relative to a Count tick."""
    prior = delta(event["offer"], event["prior"])
    if prior > 1:
        raise ValueError("Nonadjacent offer stamps")
    return 2 * delta(event["offer"], origin) + 1 - prior


def irq_rate(packet):
    """Dots per CPU clock, measured between the two outer IRQ bursts."""
    visits = packet["visits"]
    first, last = (visits[i]["commit"]["open"] for i in (0, -1))
    return (len(visits) - 1) * 263 * 3094 / (8 * delta(last, first))


def irq_observations(visit, rate):
    ack, race, commit = (visit[k] for k in ("ack", "race", "commit"))
    # Extrapolate only six lines from the first observed rising edge.
    # A surviving interrupt means the acknowledgement came too early.
    shift = 4641 / rate - irq_offer(race, ack["open"])
    before = [round(x + shift, 4) for x in irq_rise(ack)]
    offer = irq_offer(commit, commit["open"])
    age = [offer - x for x in reversed(irq_rise(commit))]
    post = [bool(x & 1024) for x in ack["post"]]
    fall = None
    # Check the bracketing Count span before interpreting instruction
    # positions as clocks. Report an unresolved transition explicitly.
    if (delta(ack["end"], ack["offer"]) == 13 and post[0] and not post[-1]
            and post == sorted(post, reverse=True)):
        first = 16 + post.index(False)
        fall = [first - 1, first]
    return dict(ack_before_ip2=before, retained=bool(race["mi"] & 8),
                ack_to_fall=fall, commit_after_ip2=age)


def irq_phases(visit, origin):
    """Modulo-three phase labels within one hold, including across Count wrap."""
    return {k: irq_offer(visit[k], origin) % 3 for k in ("ack", "race", "commit")}


def irq_timings(packet):
    rate = irq_rate(packet)
    rows = [irq_observations(v, rate) for v in packet["visits"]]
    cleared = [v["ack_before_ip2"][0] for v in rows if not v["retained"]]
    retained = [v["ack_before_ip2"][1] for v in rows if v["retained"]]
    # One hold is shorter than a Count lap. The origin can rotate
    # between holds. Keep the observed distribution at each phase.
    origin = packet["visits"][0]["ack"]["open"]
    phases = {i: Counter() for i in range(3)}
    for visit, row in zip(packet["visits"], rows):
        fall = row["ack_to_fall"]
        phase = irq_phases(visit, origin)["ack"]
        phases[phase]["unresolved" if fall is None else "%d..%d" % tuple(fall)] += 1
    # An inverted pair contradicts a single constant cutoff. Do not
    # sort it or average away the contradictory observations.
    return {
        "visits": len(rows),
        "apparent_cpu_vi_ppm": (48681818 / (4 * 93750000 * rate) - 1) * 1e6,
        "cleared": len(cleared),
        "retained": len(retained),
        "ack_cutoff_cpu_clocks": [max(cleared, default=None), min(retained, default=None)],
        "ack_to_fall_cpu_clocks": dict(sum(phases.values(), Counter())),
        "ack_to_fall_by_phase": {i: dict(c) for i, c in phases.items()},
        "rise_width_cpu_clocks": dict(Counter(
            v["commit_after_ip2"][1] - v["commit_after_ip2"][0] for v in rows
        )),
    }


def timings(packet):
    if packet["format"] == "VOI1":
        return irq_timings(packet)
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
    if packet["format"] == "VOD1":
        # Delays and drift are observational. Each edge uses its own
        # measured gate offset, never a mean as an acceptance criterion.
        stamps = [(i, v, s) for v in visits for i, s in enumerate(v["stamps"])]
        offsets = [
            delta(s["offer"], v["hi"]) - packet["delay"] - i * 17875
            for i, v, s in stamps
        ]
        fences = [delta(s["fence"], s["offer"]) for _, _, s in stamps]
        result["gate_lateness"] = [min(offsets), max(offsets)]
        result["store_to_fence"] = [min(fences), max(fences)]
        return result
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


def deadline_tag(im, packet):
    """Read the ends of four lines as little-endian base-32 digits."""
    digits = []
    for row in im[94:98]:
        active = np.flatnonzero(row > 25)
        if not len(active):
            return None
        end = (active[-1] + 0.5 - K) / P
        digit = round((end - 430) / 8)
        if not 0 <= digit < 32 or abs(end - (430 + 8 * digit)) > 2:
            return None
        digits.append(digit)
    a, b, setting, parity = digits
    field = a + 32 * (b & 15)
    if (
        a ^ b ^ setting ^ parity != (0 if packet["format"] == "VOI1" else 31)
        or setting != packet["parameter"] & 31
        or b >> 4 != (packet["bpp"] == 32)
        or field >= len(packet["visits"])
    ):
        return None
    return field


def matches_end(line, end):
    active = np.flatnonzero(line > 25)
    return len(active) and abs(active[-1] + 0.5 - K - P * end) <= 2.5


def deadline_reference(im, packet, result):
    h = packet["programmed"][9]
    ends = (h & 1023) + np.arange(16) * packet["end_step"]
    # A row before each offer shows the original end. Sample well
    # beyond every short end but inside the common long window.
    previous = im[2:98:6]
    attempts = im[3:99:6]
    wide = packet["extended_window"] & 1023
    wins = attempts[:, 615:682].mean(axis=1) > 25
    result["extended_ends"] = ends[wins].tolist()

    # Check the actual edge on every row, including short lines. A
    # missing row must not be mistaken for a failed extension.
    offsets = []
    for line, attempt, end, win in zip(previous, attempts, ends, wins):
        if not matches_end(line, end) or not matches_end(attempt, wide if win else end):
            return dict(result, status="unexpected reference")
        c = round(K + P * end)
        mid = (line[c - 4 : c - 1].mean() + line[c + 2 : c + 5].mean()) / 2
        offsets.append((cross(line - mid, c, -1) - K) / P - end)
    if not np.isfinite(offsets).all():
        return dict(result, status="no reference crossing")
    # Sensitivity to the horizontal origin. Subtracting this offset
    # from both reported leads cancels K using only this field.
    result["reference_offset_dots"] = round(float(np.median(offsets)), 3)
    if wins.all() or not wins.any():
        return dict(result, status="outside end sweep")
    missed = int(max(ends[~wins]))
    won = int(min(ends[wins]))
    if missed >= won:
        return dict(result, status="nonmonotonic")
    result["end_bracket"] = [missed, won]
    return {"ends": ends, "wins": wins}


def deadline(im, packet):
    """Locate the H_VIDEO cutoff and pixel transition in the same field."""
    field = deadline_tag(im, packet)
    if field is None:
        return {"status": "unidentified field"}
    result = {"field": field}
    h = packet["programmed"][9]
    if packet["format"] == "VOD1":
        ref = deadline_reference(im, packet, result)
        if "status" in ref:
            return ref
        ends, wins = ref["ends"], ref["wins"]
        wide = packet["extended_window"] & 1023
    else:
        wide = h & 1023
    before, after = im[98:100]
    if not matches_end(before, wide) or not matches_end(after, wide):
        return dict(result, status="unexpected commit window")
    changed = intervals((before <= 100) & (after > 100))
    edges = commit_edges(before, after, changed, packet)
    if len(edges) != 1:
        return dict(result, status="no unique interior split")
    c = edges[0]["column"]
    mid = (before[c - 3 : c].mean() + after[c + 2 : c + 5].mean()) / 2
    dot = (cross(after - mid, c, 1) - K) / P
    if not np.isfinite(dot):
        return dict(result, status="no half-height crossing")

    result.update(status="ok", column=c, source_x=edges[0]["source_x"], dot=round(dot, 3))
    if packet["format"] == "VOI1":
        rate = irq_rate(packet)
        visit = packet["visits"][field]
        obs = irq_observations(visit, rate)
        result["phase"] = irq_phases(visit, packet["visits"][0]["ack"]["open"])
        result.update(obs)
        result["ip2_lead_dots"] = [
            round(dot - age * rate, 3) for age in reversed(obs["commit_after_ip2"])
        ]
        return result

    # Translate each end to the phase of the commit using the actual
    # issue stamps. No time from the capture device enters this estimate.
    visit = packet["visits"][field]
    stamps = visit["stamps"]
    first, last = packet["visits"][0], packet["visits"][-1]
    dots_per_tick = (len(packet["visits"]) - 1) * 263 * 3094 / (
        4 * delta(last["hi"], first["hi"])
    )
    shifted = [
        end + delta(stamps[16]["offer"], stamps[i]["offer"]) * dots_per_tick
        - (16 - i) * 4641.0
        for i, end in enumerate(ends)
    ]
    lo = max(v for v, win in zip(shifted, wins) if not win)
    hi = min(v for v, win in zip(shifted, wins) if win)
    if hi < lo:
        return dict(result, status="inconsistent timing")
    # Also keep the much coarser comparison with the CPU issue stamp,
    # assuming the CURRENT transition occurred in the observed bracket.
    # This retains the store path delay shared by the two registers.
    offer_lead = [
        dot + 16 * 4641 - delta(stamps[16]["offer"], visit[key]) * dots_per_tick
        for key in ("lo", "hi")
    ]
    return dict(
        result, corrected_end=[round(lo, 3), round(hi, 3)],
        lead_dots=[round(dot - hi, 3), round(dot - lo, 3)],
        offer_lead_dots=[round(v, 3) for v in offer_lead],
    )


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
    if kind in ("VOD1", "VOI1"):
        return deadline(im, packet)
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
        kind not in ("VOB1", "VOP1", "VOC1", "VOD1", "VOI1", "VOR1")
        or not packet["complete"]
        or not packet["checks"]
        or packet["failures"]
        or packet["fields_seen"] != 300
        or packet["video_owned"]
        or packet["rdp"]["claimed"]
    ):
        parser.error("Expected a completed, passing bank or timing packet")
    result = {"format": kind, "parameter": hex(packet["parameter"])}
    if kind in ("VOP1", "VOC1", "VOD1", "VOI1"):
        result.update(timings(packet))
    if kind == "VOR1":
        result.update(raster(packet))
    quiet = read(args.quiet) if args.quiet else None
    photos = result["photos"] = {}
    seen = {}
    for f in dict.fromkeys(args.photos):
        photo = picture(read(f), packet, quiet)
        if kind in ("VOD1", "VOI1") and photo["status"] == "ok":
            field = photo["field"]
            if field in seen:
                photo = dict(status="duplicate field", field=field, first=seen[field])
            else:
                seen[field] = str(f)
        photos[str(f)] = photo
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
