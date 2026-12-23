"""Reproduce the figures in docs/vi-output-blanking.md."""

import argparse
from pathlib import Path

import matplotlib
import numpy as np
import pandas as pd

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import MultipleLocator

DATA = Path(__file__).resolve().parents[1] / "docs/screenshots/vi/window-full.csv"
P = 1.10935
K = -123.50

ink = "#192c42"
muted = "#41576f"
blue = "#1662b3"
teal = "#008277"
red = "#ba4827"
grey = "#e1e7ee"
plt.rcParams.update(
    {
        "font.family": "DejaVu Sans",
        "axes.edgecolor": grey,
        "axes.spines.top": False,
        "axes.spines.right": False,
        "axes.grid": True,
        "axes.axisbelow": True,
        "grid.color": grey,
        "grid.linewidth": 0.65,
        "font.size": 10,
        "axes.labelcolor": muted,
        "xtick.color": muted,
        "ytick.color": muted,
        "text.color": ink,
        "axes.titlecolor": ink,
        "axes.titleweight": "bold",
        "axes.titlelocation": "left",
        "axes.titlepad": 12,
        "axes.labelpad": 6,
        "legend.frameon": False,
    }
)


def save(root, fig, name):
    fig.savefig(
        root / ("window-" + name + ".png"),
        dpi=155,
        facecolor="white",
        bbox_inches="tight",
        pad_inches=0.2,
    )
    plt.close(fig)


def setup(title, sub, h=8.6):
    fig, ax = plt.subplots(2, 2, figsize=(12, h))
    fig.subplots_adjust(top=1 - 1.29 / h, bottom=0.73 / h, wspace=0.25, hspace=0.5)
    fig.text(0.065, 1 - 0.31 / h, title, weight="bold", fontsize=18)
    fig.text(0.065, 1 - 0.64 / h, sub, fontsize=11, color=muted)
    return fig, ax.flatten()


def aperture(root, data):
    fig, (left, right, start, end) = setup(
        "Where does the active picture end?",
        "NTSC N64   /   720 × 240 samples   /   RGBA32 replicate   /   X increment 1024",
    )
    for top, bottom, key, fixed, edge, bounds, zoom, color in [
        (left, start, "s", "e", "L", (48, 160), (103, 112), blue),
        (right, end, "e", "s", "R", (670, 820), (752, 761), teal),
    ]:
        label = "Start S" if key == "s" else "End E"
        sweep = data[data.arg.str.startswith("6") & data[fixed].eq(600 if key == "s" else 200)]
        good = sweep[sweep.lock == "ok"]
        x = np.arange(*zoom, 0.1)
        y = K + P * (x + 7 if key == "s" else x)
        border = 0 if key == "s" else 719
        top.set(
            title=f"{label} near the frame boundary",
            xlim=(zoom[0] - 0.25, zoom[1] + 0.25),
            xlabel=label,
        )
        top.axhline(border, color=red, lw=1.3, label=f"Column {border}")
        top.plot(x, y, color=muted, ls="--", label="Predicted crossing")
        top.scatter(good[key], good[edge], color=color, label="Measured", zorder=3)
        top.set_ylim(min(y) - 0.5, max(y) + 0.5)
        top.set_ylabel("Half-height crossing (column)")
        top.xaxis.set_major_locator(MultipleLocator(1))
        top.legend(fontsize=9, loc="upper left" if key == "s" else "lower right")
        bottom.set(
            title=f"Signal quality across the {label[-1]} sweep",
            xlim=(bounds[0] - 3, bounds[1] + 3),
            xlabel=label,
        )
        bottom.set_ylabel("Bright band above black (luma)")
        for group, c, marker, legend in [
            (good, color, "o", "Readable"),
            (sweep[sweep.lock != "ok"], red, "x", "Weak or distorted"),
        ]:
            bottom.scatter(group[key], group.hi - group.lo, color=c, marker=marker, label=legend)
        bottom.set_ylim(-10, 180)
        bottom.legend(loc="center right" if key == "s" else "center left", fontsize=9)
    save(root, fig, "margins")


def scale(root, data):
    fig, (delay, edges, phase, pulse) = setup(
        "Seven source boundaries determine the visible width",
        "NTSC N64   /   RGBA32 replicate   /   S = 200, E = 600 except for the pulse test",
    )
    controls = data[data.arg.str.startswith("4") & data.lock.eq("ok")]
    zero = controls[controls.u == 0]
    x = np.arange(256, 1025)
    model = np.ceil(7168 / x)
    delay.set(title="Width lost at zero offset", xlabel="X increment", ylabel="Dots")
    delay.step(x, model, color=muted, where="post", label="Predicted")
    delay.scatter(zero.dx, zero.deficit, color=blue, zorder=3, label="Measured")
    delay.legend()
    edges.set(
        title="Motion relative to unit scale", xlabel="X increment", ylabel="Change in column"
    )
    base = zero[zero.dx == 1024]
    for name, color, label in (("L", blue, "Left"), ("R", teal, "Right")):
        edges.scatter(zero.dx, zero[name] - base[name].mean(), color=color, label=label)
    edges.legend()
    phase.set(
        title="A one-unit change in fractional offset",
        xlabel="X offset at increment 512",
        ylabel="Dots lost",
    )
    half = controls[(controls.dx == 512) & controls.u.isin([511, 512])]
    phase.scatter(half.u, half.deficit, color=blue, zorder=3)
    phase.set_xticks([511, 512])
    phase.set_xlim(510.5, 512.5)
    phase.set_ylim(12.6, 14.4)
    phase.set_yticks([13, 14])
    narrow = data[data.lock == "needs bracket"]
    pulse.set(
        title="First light at eight dots",
        xlabel="Programmed width at S = 320",
        ylabel="Area (dot equivalents)",
    )
    pulse.plot([7, 8, 9], [0, 1, 2], ls="--", color=muted, label="Ideal")
    pulse.scatter(narrow.w, narrow.pulse, color=teal, label="Measured", zorder=3)
    pulse.set_xticks([7, 8, 9])
    pulse.legend()
    save(root, fig, "scale")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="Directory for the PNG figures")
    args = parser.parse_args()
    data = pd.read_csv(DATA, dtype={"arg": str})
    args.output.mkdir(parents=True, exist_ok=True)
    aperture(args.output, data)
    scale(args.output, data)


if __name__ == "__main__":
    main()
