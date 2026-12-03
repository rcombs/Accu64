#!/usr/bin/env python3
"""Normalize console captures to 640x480 using their checksummed optical grids.

Requires ffmpeg and ffprobe. Run with a capture directory containing
console-screen-00.png through console-screen-02.png. JSON metadata goes to
stdout; corrected images go in the directory's corrected/ subdirectory.
"""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import tempfile

if __package__:
    from .decode_video import GrayFrame, decode_frame, grid_candidates
else:
    from decode_video import GrayFrame, decode_frame, grid_candidates


def read_image(path):
    info = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=width,height", "-of", "json", str(path),
    ]))["streams"][0]
    data = subprocess.check_output([
        "ffmpeg", "-nostdin", "-v", "error", "-noautorotate", "-i", str(path),
        "-map", "0:v:0", "-frames:v", "1", "-pix_fmt", "gray", "-f", "rawvideo", "-",
    ])
    if len(data) != info["width"] * info["height"]:
        raise ValueError(f"Incomplete image: {path}")
    return GrayFrame(data, info["width"], info["height"])


def correct(source, output):
    frame = read_image(source)
    for grid in grid_candidates(frame):
        try:
            original = decode_frame(frame, grid)
            break
        except ValueError:
            continue
    else:
        raise ValueError(f"No checksummed optical grid found in {source}")

    # A normalized grid has 6x6 cells and starts at (20, 356). Derive both
    # scales and the framebuffer origin instead of assuming a capture size.
    x, y, dx, dy = grid
    width, height = round(frame.width * 6 / dx), round(frame.height * 6 / dy)
    crop_x, crop_y = round(x * width / frame.width - 20), round(y * height / frame.height - 356)
    left, top = max(0, -crop_x), max(0, -crop_y)
    right, bottom = max(0, crop_x + 640 - width), max(0, crop_y + 480 - height)
    filters = (f"scale={width}:{height}:flags=area,"
               f"pad={width + left + right}:{height + top + bottom}:{left}:{top}:black,"
               f"crop=640:480:{crop_x + left}:{crop_y + top},setsar=1")
    output = Path(output)
    output_grid = (x * width / frame.width - crop_x, y * height / frame.height - crop_y,
                   dx * width / frame.width, dy * height / frame.height)
    # Keep an existing corrected image intact if rendering or decoding fails.
    with tempfile.TemporaryDirectory(dir=output.parent) as directory:
        temporary = Path(directory) / "corrected.png"
        subprocess.run([
            "ffmpeg", "-nostdin", "-v", "error", "-noautorotate", "-i", str(source),
            "-vf", filters, "-frames:v", "1", "-update", "1", str(temporary),
        ], check=True)
        if decode_frame(read_image(temporary), output_grid) != original:
            raise ValueError(f"Corrected optical packet differs from {source}")
        digest = sha256(temporary.read_bytes()).hexdigest()
        temporary.replace(output)
    return {"file": str(output), "grid": list(output_grid),
            "source_grid": list(grid), **original, "sha256": digest}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    out = args.output_dir or args.run / "corrected"
    try:
        out.mkdir(parents=True, exist_ok=True)
        names = ("summary", "results", "timing")
        result = [correct(args.run / f"console-screen-{index:02}.png", out / f"console-{name}.png")
                  for index, name in enumerate(names)]
    except (OSError, ValueError, IndexError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
