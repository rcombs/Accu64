"""Compare a native 2703 hold against the published H108 dx256 band stills.

Sample locations and RGB thresholds are calibrated for the documented
720x240 limited-range Rec. 601 path only. Use the codes to compare colors
and the RAW packet to compare actual 16-bit values.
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
PATTERNS = {
    0x110: "original-guards",
    0x111: "changed-guards",
    0x112: "primed",
    0x113: "direct",
    0x134: "green-guards",
    0x135: "magenta-guards",
    0x136: "lanes-full",
    0x137: "lanes-ascending",
    0x138: "lanes-descending",
}


def symbols(path):
    with Image.open(path) as im:
        if im.size != (720, 240):
            raise ValueError("Expected a native 720x240 still")
        rgb = np.asarray(im.convert("RGB"))
    centers = np.floor(298.2 + (np.arange(64) + 0.5) * 4.435).astype(int)
    samples = np.array([rgb[33:173, x - 1 : x + 2].mean(axis=(0, 1)) for x in centers])
    return (samples > [111, 93, 110]) @ [4, 2, 1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, help="RAW 2703 packet from the same hold")
    parser.add_argument("images", type=Path, nargs="+")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    name = PATTERNS.get(packet["parameter"])
    if (
        packet["format"] != "VRB1"
        or packet["id"] != 2703
        or name is None
        or not packet["complete"]
        or packet["failures"]
    ):
        parser.error("Expected a passing 2703 capture from 0x110–113 or 0x134–138")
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
