"""Exercise capture scaling, margins, and checksum-preserving correction."""

import json
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

from tools import correct_screenshots, decode
from test_decode_video import frame, packet


@unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "requires FFmpeg")
class CorrectScreenshotsTests(unittest.TestCase):
    def write_frame(self, path, image):
        subprocess.run([
            "ffmpeg", "-nostdin", "-v", "error", "-f", "rawvideo", "-pixel_format", "gray",
            "-video_size", f"{image.width}x{image.height}", "-i", "-", "-frames:v", "1", str(path),
        ], input=image.data, check=True, capture_output=True)

    def test_large_bordered_and_legacy_captures(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            # Includes the former helper's failure: border width <95% of a
            # large frame. Also exercise a small non-square-pixel capture.
            for index, image in enumerate((frame(packet(), 6, 4, 40, 12),
                                           frame(packet(), 2, 1), frame(packet()))):
                source, output = root / f"source-{index}.png", root / f"output-{index}.png"
                self.write_frame(source, image)
                metadata = correct_screenshots.correct(source, output)
                self.assertEqual(metadata["results"], decode.decode(packet())["results"])
                corrected = correct_screenshots.read_image(output)
                self.assertEqual((corrected.width, corrected.height), (640, 480))
                self.assertEqual(decode.decode(decode.optical(corrected, *metadata["grid"])),
                                 decode.decode(packet()))

    def test_bad_packet_does_not_replace_existing_output(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            source, output = root / "bad.png", root / "existing.png"
            bad = bytearray(packet())
            bad[20] ^= 1
            self.write_frame(source, frame(bad))
            output.write_bytes(b"keep this file")
            with self.assertRaisesRegex(ValueError, "No checksummed optical grid"):
                correct_screenshots.correct(source, output)
            self.assertEqual(output.read_bytes(), b"keep this file")

    def test_directory_cli(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            for index in range(3):
                self.write_frame(root / f"console-screen-{index:02}.png", frame(packet()))
            script = Path(correct_screenshots.__file__)
            result = subprocess.run([
                sys.executable, str(script), str(root), "--output-dir", str(root / "normalized"),
            ], capture_output=True, text=True, check=True)
            self.assertEqual(len(json.loads(result.stdout)), 3)
            self.assertTrue((root / "normalized/console-timing.png").is_file())
