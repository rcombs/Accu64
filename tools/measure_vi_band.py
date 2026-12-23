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


def symbols(path):
    with Image.open(path) as im:
        rgb = np.asarray(im.convert("RGB"))
        if im.size == (720, 240):
            # Match the coordinate system of the published reference images.
            rgb = rgb[8:232, 13:706]
        elif im.size != (693, 224):
            raise ValueError("Expected an unscaled 720x240 or 693x224 still")
    centers = np.floor(285.2 + (np.arange(64) + 0.5) * 4.435).astype(int)
    samples = np.array([rgb[25:165, x - 1 : x + 2].mean(axis=(0, 1)) for x in centers])
    return (samples > [111, 93, 110]) @ [4, 2, 1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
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
        print(
            json.dumps(
                {
                    "image": str(path),
                    "reference": name,
                    "symbols": "".join(map(str, actual)),
                    "changed_source_x": changed.tolist(),
                }
            )
        )


if __name__ == "__main__":
    main()
