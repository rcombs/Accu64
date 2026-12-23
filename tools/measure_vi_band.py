"""Compare a native 2703 hold against the four published retained-band stills.

Sample locations and RGB thresholds are calibrated for the documented
720x240 input and its 693x224 crop. They summarize colors for comparison between captures.
Use the RAW packet to compare actual 16-bit values.
"""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

if __package__:
    from .check_vi_output import decode
else:
    from check_vi_output import decode

REFERENCE = Path(__file__).resolve().parents[1] / "docs/screenshots/vi-replicate"
PATTERNS = ("original-guards", "changed-guards", "primed", "direct")


def ycbcr(kr, kb):
    """RGB to Y', Cb and Cr, omitting common offsets and range scaling."""
    y = np.array([kr, 1 - kr - kb, kb])
    return np.array([y, ([0, 0, 1] - y) / (2 - 2 * kb), ([1, 0, 0] - y) / (2 - 2 * kr)])


def symbols(path, *, rec601=False):
    with Image.open(path) as im:
        rgb = np.asarray(im.convert("RGB"))
        if im.size == (720, 240):
            # Match the coordinate system of the published reference images.
            rgb = rgb[8:232, 13:706]
        elif im.size != (693, 224):
            raise ValueError("Expected an unscaled 720x240 or 693x224 still")
    centers = np.floor(285.2 + (np.arange(64) + 0.5) * 4.435).astype(int)
    samples = np.array([rgb[25:165, x - 1 : x + 2] for x in centers])
    if rec601:
        # Estimate how the original 709 decoder would have displayed the
        # same Y'CbCr. Clipping in the saved RGB image is irreversible.
        transform = np.linalg.solve(ycbcr(0.2126, 0.0722), ycbcr(0.299, 0.114))
        samples = np.clip(samples @ transform.T, 0, 255)
    return (samples.mean(axis=(1, 2)) > [111, 93, 110]) @ [4, 2, 1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rec601", action="store_true", help="Also compare a 601 input in the old 709 matrix")
    parser.add_argument("packet", type=Path, help="RAW 2703 packet from the same hold")
    parser.add_argument("images", type=Path, nargs="+")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    index = packet["parameter"] - 0x110
    if (
        packet["format"] != "VRB1"
        or packet["id"] != 2703
        or not 0 <= index < len(PATTERNS)
        or not packet["complete"]
        or packet["failures"]
    ):
        parser.error("Expected a completed, passing 2703 capture with parameter 00000110 through 00000113")
    name = PATTERNS[index]
    reference = symbols(REFERENCE / (name + ".png"))
    for path in args.images:
        actual = symbols(path)
        changed = np.flatnonzero(reference != actual) + 64
        result = {
            "image": str(path),
            "reference": name,
            "symbols": "".join(map(str, actual)),
            "changed_source_x": changed.tolist(),
        }
        if args.rec601:
            estimate = symbols(path, rec601=True)
            result["estimated_709_changed_source_x"] = (np.flatnonzero(reference != estimate) + 64).tolist()
        print(json.dumps(result))


if __name__ == "__main__":
    main()
