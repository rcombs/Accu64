"""Reproduce the figures in docs/vi-output-blanking.md."""

import argparse
from math import ceil
from pathlib import Path

import matplotlib
import numpy as np
import pandas as pd

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import MultipleLocator

DATA = Path(__file__).resolve().parents[1] / "docs/screenshots/vi/window-observations.csv"
P = 1.1093523254539734  # native samples per dot, measured on the pilot images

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
        root / ("window-" + name + ".png"), dpi=155, facecolor="white", bbox_inches="tight", pad_inches=0.2
    )
    plt.close(fig)


def setup(title, sub, h=8.6):
    fig, ax = plt.subplots(2, 2, figsize=(12, h))
    fig.subplots_adjust(top=1 - 1.29 / h, bottom=0.73 / h, wspace=0.25, hspace=0.5)
    fig.text(0.065, 1 - 0.31 / h, title, weight="bold", fontsize=18)
    fig.text(0.065, 1 - 0.64 / h, sub, fontsize=11, color=muted)
    return fig, ax.flatten()


def ranges(root, load):
    d = load("interior")
    fig, axes = setup(
        "Horizontal window motion on an NTSC N64",
        "RGBA32 replicate   /   X increment 1024   /   426 native captures including repeats and wide controls",
    )
    for ax, group, x, y, title, color in [
        (axes[0], "left", "s", "L", "A    Left edge with E fixed at 600", blue),
        (axes[1], "right", "e", "R", "B    Right edge with S fixed at 200", teal),
    ]:
        t = d[(d.group == group) & (d.s != 140)]
        ax.plot(t[x], t["pred" + y], color=ink, linewidth=1.15, zorder=1, label="1 dot per step")
        ax.scatter(t[x], t[y], s=17, c=color, label="Measured")
        ax.set(title=title, xlabel="Programmed " + x.upper() + " (dots)", ylabel="Capture column")
        ax.legend(loc="upper left", fontsize=9)
        ax.xaxis.set_major_locator(MultipleLocator(4))
    ax = axes[2]
    t = d[d.group.str.startswith("pan") & (d.s != 140)]
    for col, color, label in [
        ("L", blue, "Left edge"),
        ("R", teal, "Right edge"),
        ("a", red, "Source origin"),
    ]:
        base = t[t.s == 200][col].mean()
        ax.plot(t.s - 200, (t[col] - base) / P - (t.s - 200), ".", ms=5, color=color, label=label)
    ax.set(
        title="C    Translating both endpoints",
        xlabel="Window shift (dots)",
        ylabel="Shift error (dots)",
        ylim=(-0.16, 0.19),
    )
    ax.legend(loc="upper center", ncol=3, fontsize=8)
    ax = axes[3]
    for j, (s, e) in enumerate([(0, 0), (0, 1), (1, 0), (1, 1)]):
        a = d[(d.s % 2 == s) & (d.e % 2 == e)]
        for k, c in enumerate(["adj25", "adj50", "adj75"]):
            b = a[c]
            col = [red, blue, teal][k]
            ax.vlines(
                j + (k - 1) * 0.19,
                b.min(),
                b.max(),
                linewidth=7,
                color=col,
                alpha=0.85,
                label=["25%", "50%", "75%"][k] if j == 0 else None,
            )
    ax.axhline(7, ls="--", color=ink, lw=1)
    ax.set(
        title="D    Width lost by endpoint parity",
        xticks=range(4),
        xticklabels=["even / even", "even / odd", "odd / even", "odd / odd"],
        xlabel="S / E parity",
        ylabel="Corrected range (dots)",
        ylim=(6.62, 7.48),
        xlim=(-0.55, 3.55),
    )
    ax.legend(loc="upper center", fontsize=9, ncol=3)
    save(root, fig, "motion")


def evidence(root, load):
    fig, axes = setup(
        "The width loss follows the X increment",
        "NTSC N64   /   Predictions use the programmed window, X increment and starting phase",
    )
    d = load("steps")
    d = pd.concat([d[d.group == "inc"], load("identified")])
    t = d[(d.group == "inc") & (d.lock == "ok")]
    ax = axes[0]
    x = np.arange(256, 1025)
    ax.step(x, np.ceil(7168 / x), where="post", lw=1.3, color=ink, label="ceil(7168 / increment)")
    ax.scatter(t.dx, t.deficit, c=blue, s=23, label="Measured")
    ax.axhline(15, color=red, ls=":", lw=1, label="Fixed 15")
    ax.set(
        title="A    Scale sweep at zero offset",
        xlabel="X increment (1024 = unit scale)",
        ylabel="Width lost (dots)",
        xticks=[256, 384, 512, 640, 768, 896, 1024],
    )
    ax.legend(loc="upper right", fontsize=9)
    ax = axes[1]
    for k, c in zip([512, 768, 1024], [blue, teal, red]):
        t = d[(d.group == "offset") & (d.dx == k) & (d.u < 1024) & (d.lock == "ok")]
        x = np.arange(1024)
        ax.step(x, np.ceil((7168 - x) / k), where="post", lw=1.4, color=c)
        ax.scatter(t.u, t.deficit, c=c, s=21, label=f"Increment {k}")
    ax.set(
        title="B    Fractional starting phase",
        xlabel="Initial X fraction (1024ths)",
        ylabel="Width lost (dots)",
        xticks=[0, 256, 512, 768, 1023],
        ylim=(6.5, 16.5),
    )
    ax.legend(loc="upper center", ncol=3, fontsize=8)
    ax = axes[2]
    d = load("modes filters")
    t = d[d.group.str.startswith("aa") | (d.group == "reverse")]
    for bpp, c, off in [(16, blue, -0.085), (32, teal, 0.085)]:
        u = t[t.bpp == bpp]
        ax.scatter(u.aa + off, u.deficit, c=c, label=f"RGBA{bpp}", s=17, alpha=0.85)
    ax.set(
        title="C    Format and filter controls at unit scale",
        xlabel="VI AA mode",
        ylabel="Width lost (dots)",
        xticks=[0, 1, 2, 3],
        ylim=(6.945, 7.085),
        xlim=(-0.4, 3.4),
    )
    ax.axhline(7, ls="--", lw=1, c=ink)
    ax.legend(loc="upper center", ncol=2, fontsize=9)
    ax = axes[3]
    d = load("near far thresh")
    d = d[d.bpp == 32]
    for dx, c, fmt in [(1024, blue, "o"), (512, teal, "s"), (513, "#773f95", "x"), (511, red, "^")]:
        t = d[(d.dx == dx) & (d.w < 32) & (d.lock == "bracket")]
        x = np.arange(t.w.min(), t.w.max() + 1)
        ax.plot(x, np.maximum(0, x - ceil(7168 / dx)), color=c, lw=1.1, alpha=0.8)
        ax.scatter(t.w, t.pulse, s=21, color=c, marker=fmt, label=f"{dx}")
    ax.set(
        title="D    When the first light appears",
        xlabel="Programmed width (dots)",
        ylabel="Integrated luma (dot equivalents)",
        xticks=[4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24],
        ylim=(-0.8, 18),
    )
    ax.legend(loc="upper left", title="X increment", fontsize=9, title_fontsize=9)
    save(root, fig, "scale")


def limits(root, load):
    d = load("limit")
    fig, axes = plt.subplots(1, 2, figsize=(12, 4.4))
    fig.subplots_adjust(top=0.72, bottom=0.17, wspace=0.26)
    fig.text(0.065, 0.92, "Following the window beyond the captured picture", weight="bold", fontsize=17)
    fig.text(
        0.065,
        0.83,
        "Native sample positions   /   Open circles mark the frame boundary when an edge cannot be measured",
        fontsize=10,
        color=muted,
    )
    for ax, side, col, xkey, c, edge in zip(
        axes, ["left", "right"], ["L", "R"], ["s", "e"], [blue, teal], [0, 692]
    ):
        t = d[(d.group == "outer-" + side) & (d.s != 140 if side == "right" else d.e == 600)].sort_values(
            xkey
        )
        t = t[(t.s < 168) if side == "left" else (t.e > 660)]
        ax.plot(t[xkey], t["pred" + col], lw=1.2, c=ink, ls="--", label="Unclipped prediction")
        measured = t[t.lock.isin(["ok", "partial"])]
        ax.scatter(measured[xkey], measured[col], s=22, color=c, label="Measured")
        lost = t[t[col].isna() & t.lock.isin(["ok", "partial"])]
        ax.scatter(lost[xkey], np.full(len(lost), edge), facecolors="none", edgecolors=c, s=31)
        unresolved = t[~t.lock.isin(["ok", "partial"])]
        if len(unresolved):
            ax.axvspan(
                unresolved[xkey].min() - 2,
                unresolved[xkey].max() + 2,
                color=red,
                alpha=0.1,
                label="Unreliable picture",
            )
        ax.axhline(edge, color=ink, alpha=0.4, lw=1)
        ax.set(
            title=f"{side.title()} edge", xlabel=f"Programmed {xkey.upper()} (dots)", ylabel="Capture column"
        )
        ax.legend(loc="upper left", fontsize=8)
    save(root, fig, "aperture")


def margins(root, load):
    old = load("limit")
    full = pd.read_csv(DATA.with_name("window-full.csv"))
    fig, axes = plt.subplots(1, 2, figsize=(11.6, 4.7), sharey=True)
    fig.subplots_adjust(top=0.76, bottom=0.18, wspace=0.12)
    fig.text(0.09, 0.93, "Where the OBS crop hid the edges", weight="bold", fontsize=17)
    fig.text(
        0.09,
        0.845,
        "Each point marks a 50% luma crossing. Shading shows the area removed by the original filter.",
        fontsize=10,
        color=muted,
    )
    for ax, side, x, y, offset, end, margin, start, stop in [
        (axes[0], "left", "s", "L", 7, 0, 13, 120, 100),
        (axes[1], "right", "e", "R", 0, 719, 14, 740, 764),
    ]:
        sign = 1 if side == "left" else -1

        fixed = "e" if x == "s" else "s"
        value = 600 if x == "s" else 200
        original = old[(old.group == "outer-" + side) & (old[fixed] == value) & (old.lock == "ok")]
        rerun = full[(full[fixed] == value) & (full.lock == "ok") & (full.dx == 1024)]
        t = np.array([start, stop])
        ax.axhspan(0, margin, color=teal, alpha=0.09)
        ax.axhline(margin, color=teal, lw=1, ls=":")
        ax.axhline(0, color=ink, lw=1)
        ax.plot(t, sign * (-123.50 + P * (t + offset) - end), lw=1.2, c=muted, ls="--", label="Prediction")
        ax.scatter(
            original[x],
            sign * (original[y] + 13 - end),
            s=100,
            facecolors="none",
            edgecolors=blue,
            linewidths=1.6,
            label="Original crop",
        )
        ax.scatter(rerun[x], sign * (rerun[y] - end), s=21, color=teal, label="Full input", zorder=4)
        ax.text(
            0.045,
            2.5,
            f"{margin} restored columns",
            transform=ax.get_yaxis_transform(),
            color=teal,
            fontsize=9,
        )
        ax.set(
            title=side.title() + " edge",
            xlabel="Programmed " + x.upper() + " (dots)",
            xlim=(start + sign, stop - sign),
            ylim=(-6, 25),
        )
        ax.xaxis.set_major_locator(MultipleLocator(4))
    axes[0].set_ylabel("Distance inside full picture (samples)")
    axes[0].legend(loc="upper right", fontsize=9)
    save(root, fig, "margins")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="Directory for the PNG figures")
    args = parser.parse_args()
    data = pd.read_csv(DATA)

    def load(names):
        return data[data.series.isin(names.split())]

    args.output.mkdir(parents=True, exist_ok=True)
    for plot in (ranges, evidence, limits, margins):
        plot(args.output, load)


if __name__ == "__main__":
    main()
