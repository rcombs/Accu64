"""Measure the full and cropped VI window captures in docs/vi-output-blanking.md.

The aperture, vertical origin, pulse gain and sample pitch are specific
to the documented path. A result describes a still, never a ROM verdict.
"""

import argparse
import json
from math import ceil
from pathlib import Path

import numpy as np
from PIL import Image

if __package__:
    from .check_vi_output import decode
else:
    from check_vi_output import decode

# Original pilot calibration in samples of the cropped picture.
P = 1.1093523254539734
K = -136.50


def read(f):
    return np.asarray(Image.open(f).convert("RGB"), float) @ np.array([0.299, 0.587, 0.114])


def zig(a):
    return np.nonzero((a[1:] > 0) != (a[:-1] > 0))[0]


def cross(a, x, sign=0):
    i = zig(a)
    if sign:
        i = i[sign * (a[i + 1] - a[i]) > 0]
    if len(i) == 0:
        return np.nan
    i = i[np.argmin(abs(i + 0.5 - x))]
    return i + a[i] / (a[i] - a[i + 1]) if abs(i + 0.5 - x) < 6 else np.nan


def fit_gray(d, L, R, level):
    """Identify each interior transition by its bit and the higher Gray bits."""
    peaks = []
    for k in range(2, len(d)):
        for i in zig(d[k]):
            if not L + 4 < i < R - 5 or abs(d[k, i + 1] - d[k, i]) < level * 0.14:
                continue
            g = sum(int(d[j, i] > 0) << j for j in range(k + 1, len(d)))
            for shift in (1, 2, 4, 8):
                g ^= g >> shift
            peaks.append((((g >> (k + 1)) << (k + 1)) + (1 << k), i + d[k, i] / (d[k, i] - d[k, i + 1])))
    x, y = np.array(peaks).T
    if len(x) < 3:
        raise ValueError("Too few Gray transitions")
    good = np.ones(len(x), bool)
    for _ in range(6):
        if good.sum() < 3:
            raise ValueError("Unstable Gray fit")
        b, a = np.polyfit(x[good], y[good], 1)
        res = y - a - b * x
        good = abs(res) < max(0.55, 3.5 * np.median(abs(res)))
    return a, b, len(x), good.sum(), np.std(res[good]), np.max(abs(res[good]))


def measure(img, y=-7, scale=False):
    def band(start, n):
        return img[y + start : y + start + n].mean(axis=0)

    flat = band(29, 12)
    black = band(46, 4)
    lo = np.median(black)
    hi = np.percentile(flat, 80)
    half = (lo + hi) / 2
    left, right = np.where(flat > half)[0][[0, -1]]
    L = cross(flat - half, left, 1) if left else np.nan
    R = cross(flat - half, right, -1) if right < len(flat) - 1 else np.nan
    d = np.array([band(70 + 14 * k, 3) - band(77 + 14 * k, 3) for k in range(10)])
    a, b, n, good, err, worst = fit_gray(d, left, right, hi - lo)
    tagbits = band(15, 8)[
        np.clip(
            np.round(a + b * (np.arange(26.5, 84, 5) if scale else np.arange(29, 144, 10))).astype(int),
            0,
            len(flat) - 1,
        )
    ]
    tag = sum(1 << k for k, v in enumerate(tagbits) if v > half)
    return {
        "lo": lo,
        "hi": hi,
        "L": L,
        "R": R,
        "a": a,
        "b": b,
        "n": n,
        "good": good,
        "rms": err,
        "worst": worst,
        "tag": tag - 2560,
        "first": (L - a) / b,
        "last": (R - a) / b - 1,
    }


def analyze(path, window):
    im = read(path)
    # OBS removed 13 left, 14 right and 8 above and below in the original
    # study. Keep the same source rows for all measurements in both views.
    if im.shape == (240, 720):
        intercept, y = K + 13, 1
    elif im.shape == (224, 693):
        intercept, y = K, -7
    else:
        raise ValueError("Expected an unscaled 720x240 or 693x224 still")
    s, e, dx, phase = (window[k] for k in ("start", "end", "dx", "offset"))
    w = e - s
    d = ceil((7168 - phase % 1024) / dx)
    origin = intercept + P * s
    state = {
        "s": s,
        "e": e,
        "w": w,
        "dx": dx,
        "u": phase,
        "expected": window["tag"],
        "predL": origin + P * d,
        "predR": intercept + P * e,
        "predWidth": max(w - d, 0),
    }
    pattern = window["pattern"]
    if pattern in (2, 3):
        if pattern == 3 or w < 32:
            locs = [320, 321, 448, 449] if pattern == 3 else [s]
            vals = []
            for start in locs:
                c = round(intercept + P * (start + d))
                luma = im[y + 39 : y + 217].mean(axis=0)
                bg = np.mean(np.r_[luma[c - 35 : c - 9], luma[c + 28 : c + 54]])
                a = luma[c - 6 : c + 26] - bg
                vals.append((sum(a) / (P * 161), max(a), bg))
            state.update(
                lock="black" if pattern == 3 else "needs bracket",
                pulse=max(z[0] for z in vals),
                peak=max(z[1] for z in vals),
                bg=vals[0][2],
                floor=max(abs(z[0]) for z in vals),
            )
            if pattern == 2:
                state.update(
                    L=cross(luma - bg - 80.5, c, 1), R=cross(luma - bg - 80.5, intercept + P * e, -1)
                )
                if np.isfinite(state["L"] + state["R"]):
                    state["width"] = (state["R"] - state["L"]) / P
            return state
        f = im[y + 57 : y + 207].mean(axis=0)
        L = cross(f - 81, origin + P * d, 1)
        R = cross(f - 81, intercept + P * e, -1)
        tagbits = im[y + 15 : y + 23].mean(axis=0)[
            np.rint(origin + P * (np.arange(29, 144, 10) + 4) * 1024 / dx).astype(int)
        ]
        tag = sum(1 << k for k, v in enumerate(tagbits) if v > 81) - 2560
        state.update(
            lock="ok" if tag == window["tag"] else "id",
            tag=tag,
            L=L,
            R=R,
            deficit=w - (R - L) / P,
            hi=np.percentile(f, 80),
        )
        return state
    try:
        z = measure(im, y=y, scale=pattern == 1)
        L, R = z["L"], z["R"]
        lo, hi = z["lo"], z["hi"]
        amp = hi - lo
        state.update(
            z,
            lock="ok" if window["tag"] == z["tag"] else "id",
            width=(R - L) / P,
            deficit=w - (R - L) / P,
            cutL=(L - origin) / P,
            cutR=e - (R - intercept) / P,
        )
        if amp < 90:
            state["lock"] = "low"
            return state

        def band(start, n):
            return im[y + start : y + start + n].mean(axis=0)

        flat = band(29, 12)
        norm = band(210, 6)
        inv = band(220, 6)
        if np.isnan(L):
            clipped = "both" if np.isnan(R) else "left"
        else:
            clipped = "right" if np.isnan(R) else "none"
        state.update(tagBits=12, clipped=clipped)
        if np.isnan(L):
            loc = np.rint(z["a"] + z["b"] * np.arange(29, 144, 10)).astype(int)
            mask = sum(1 << k for k, v in enumerate(loc) if 3 <= v < len(flat) - 3)
            state["tagBits"] = mask.bit_count()
            state["lock"] = (
                ("ok" if mask == 4095 else "partial")
                if (z["tag"] + 2560) & mask == (window["tag"] + 2560) & mask and state["tagBits"] >= 5
                else "id"
            )
        limit = min(len(flat) - 2, R if np.isfinite(R) else np.inf)
        for t in [25, 50, 75]:
            v = lo + amp * t / 100
            l = cross(flat - v, L, 1)
            rr = cross(flat - v, R, -1)
            state["raw" + str(t)] = w - (rr - l) / P
            if z["a"] + 128 * z["b"] < limit - 4:
                a = z["a"] + 64 * z["b"]
                b = z["a"] + 128 * z["b"]
                rise = (cross(norm - v, a, 1) - a + cross(inv - v, b, 1) - b) / 2
                fall = (cross(norm - v, b, -1) - b + cross(inv - v, a, -1) - a) / 2
                state["rise" + str(t)] = rise
                state["fall" + str(t)] = fall
                state["adj" + str(t)] = w - (rr - fall - l + rise) / P
        for sign, k, pos in [(1, "L", L), (-1, "R", R)]:
            if not np.isfinite(pos):
                continue
            values = np.array([cross(line - lo - amp * 0.5, pos, sign) for line in im[y + 29 : y + 41]])
            state[k + "lineRange"] = np.ptp(values)
        if (
            (s < 168 or e > 660)
            and state["lock"] in ["ok", "partial"]
            and (amp < 150 or max(state.get("LlineRange", 0), state.get("RlineRange", 0)) > 0.4)
        ):
            state["lock"] = "distorted"
        data = np.array([band(70 + 14 * k, 3) - band(77 + 14 * k, 3) for k in range(10)])
        # Sample half a dot inside each crossing. When the crossing is
        # missing, identify only the sample at the picture boundary.
        samples = [
            ("xFirst", L + P / 2) if np.isfinite(L) else ("xLeftBorder", 0),
            ("xLast", R - P / 2) if np.isfinite(R) else ("xRightBorder", len(flat) - 1),
        ]
        for key, coord in samples:
            vals = np.array([np.interp(coord, np.arange(len(flat)), bit) for bit in data])
            g = sum(int(v > 0) << i for i, v in enumerate(vals))
            for sh in (1, 2, 4, 8):
                g ^= g >> sh
            state[key] = g
            state[key + "Contrast"] = min(abs(vals)) / amp
    except (IndexError, ValueError, np.linalg.LinAlgError):
        state["lock"] = "fit"
    return state


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, help="RAW VHW2 packet from the same hold")
    parser.add_argument("images", type=Path, nargs="+")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if (
        packet["format"] != "VHW2"
        or not packet["complete"]
        or packet["failures"]
        or not packet["programmed"][12] & 4095
    ):
        parser.error("Expected a completed, passing VHW2 packet")
    for path in args.images:
        result = analyze(path, packet["window"])
        # Missing edge crossings (clipped picture) have no numerical value.
        row = {k: (None if isinstance(v, float) and not np.isfinite(v) else v) for k, v in result.items()}
        print(json.dumps(dict(image=str(path), **row), default=lambda x: x.item(), allow_nan=False))


if __name__ == "__main__":
    main()
