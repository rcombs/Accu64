#!/usr/bin/env python3
"""Collect checksummed Accu64 result pages from a video using FFmpeg.

Requires ffmpeg and ffprobe on PATH. Frames stream through memory; no images
are saved. Automatic grid detection uses the rectangular white border. For
cropped borders or unusual captures, specify --grid X Y DX DY in video pixels.
"""

import argparse
import json
import math
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zlib

if __package__:
    from . import decode as codec
else:
    import decode as codec


class GrayFrame:
    def __init__(self, data, width, height):
        self.data, self.width, self.height = data, width, height

    def convert(self, mode):
        return self

    def getpixel(self, position):
        x, y = position
        return self.data[y * self.width + x]


def grid_candidates(frame, *, fullscreen=False):
    """Infer cell edges/pitches from the 304 x 52 framebuffer-pixel border."""
    binary = frame.data.translate(bytes(255 if n >= 128 else 0 for n in range(256)))
    # The optical grid is below the text. Long white runs identify its borders.
    start = 0 if fullscreen else frame.width * (frame.height // 2)
    runs = re.finditer(b"\xff{%d,}" % max(100, frame.width // 4), binary[start:])
    lines = []
    for run in runs:
        y, x = divmod(start + run.start(), frame.width)
        length = run.end() - run.start()
        if x + length <= frame.width:
            lines.append((x, y, length))
    seen = set()
    for left, top, width in lines:
        for right_left, bottom, right_width in reversed(lines):
            height = bottom - top + 1
            if not width * 0.06 <= height <= width * 0.4:
                continue
            if abs(left - right_left) > 3 or abs(width - right_width) > 3:
                continue
            grid = (left + width * 2 / 304, top + height * 2 / 52,
                    width * 3 / 304, height * 3 / 52)
            rounded = tuple(round(n, 1) for n in grid)
            if rounded not in seen:
                seen.add(rounded)
                yield grid


def decode_frame(frame, grid):
    x, y, dx, dy = grid
    # Avoid sampling all 1,600 bits for borders or geometry that cannot match.
    if not (x >= 0 and y >= 0 and dx > 0 and dy > 0
            and x + codec.COLUMNS * dx <= frame.width
            and y + codec.ROWS * dy <= frame.height):
        raise ValueError("grid is outside the video frame")
    magic = 0
    for bit in range(32):
        magic = (magic << 1) | (frame.getpixel((int(x + (bit + 0.5) * dx),
                                               int(y + 0.5 * dy))) >= 128)
    if magic not in (0x41433634, 0x41533634, 0x41543634):  # AC64, AS64, AT64
        raise ValueError("grid magic not found")
    return codec.decode(codec.optical(frame, x, y, dx, dy))


def result_counts(rows):
    counts = dict.fromkeys(codec.SUMMARY_KINDS, 0)
    for row in rows:
        kind = row["kind"]
        if kind == "timing":
            kind = "timing_out" if row["outside"] else "timing_in"
        counts[kind] += 1
    return counts


class Collector:
    def __init__(self):
        self.batches = {}
        self.traces = {}

    def add(self, page, second):
        if page.get("type") == "trace":
            self.add_trace(page)
            return
        generation = page["generation"]
        batch = self.batches.setdefault(generation, {"generation": generation,
                                                    "pages": {}, "summary": None, "issues": []})
        if page.get("type") == "summary":
            previous = batch["summary"]
            if previous is None:
                batch["summary"] = page
            elif previous != page:
                self.issue(batch, "Conflicting summaries for the same generation")
            return
        previous = batch["pages"].get(page["page"])
        if previous is None:
            batch["pages"][page["page"]] = {"first_second": second, "last_second": second,
                                             "samples": 1, "data": page}
        elif previous["data"] != page:
            self.issue(batch, f"Conflicting data for page {page['page'] + 1}")
        else:
            previous["last_second"] = second
            previous["samples"] += 1

    @staticmethod
    def issue(batch, message):
        if message not in batch["issues"]:
            batch["issues"].append(message)

    def add_trace(self, page):
        key = (page["id"], page["crc32"], page["bytes"])
        trace = self.traces.setdefault(key, {"pages": {}, "expected_pages": page["pages"], "issues": []})
        if trace["pages"].setdefault(page["page"], page["payload"]) != page["payload"]:
            self.issue(trace, f"Conflicting data for chunk {page['page'] + 1}")

    def trace_report(self, directory):
        result = []
        for (test_id, crc, size), trace in sorted(self.traces.items()):
            expected = trace["expected_pages"]
            missing = sorted(set(range(expected)) - trace["pages"].keys())
            filename = None
            truncated = False
            if not missing:
                raw = b"".join(bytes.fromhex(trace["pages"][page]) for page in range(expected))
                is_text = raw.startswith(b"ACCU64/1 TRACE ")
                truncated = is_text and raw.endswith(b"ACCU64/1 TRACETRUNCATED\n")
                if len(raw) != size or zlib.crc32(raw) != crc:
                    self.issue(trace, "Reassembled trace checksum or byte count mismatch")
                elif not trace["issues"] and directory is not None:
                    directory.mkdir(parents=True, exist_ok=True)
                    suffix = "txt" if is_text else "bin"
                    filename = directory / f"trace-{test_id}-{crc:08x}.{suffix}"
                    if filename.exists() and filename.read_bytes() != raw:
                        raise ValueError(f"Existing trace differs: {filename}")
                    filename.write_bytes(raw)
            result.append({"id": test_id, "crc32": f"{crc:08x}", "bytes": size,
                           "expected_pages": expected, "missing_pages": missing,
                           "complete": not missing and not trace["issues"],
                           "truncated": truncated,
                           "issues": trace["issues"], "file": str(filename) if filename else None})
        return result

    def report(self):
        result = []
        for generation, batch in sorted(self.batches.items()):
            pages = [v for _, v in sorted(batch["pages"].items())]
            totals = {p["data"]["pages"] for p in pages}
            summary = batch["summary"]
            if summary:
                totals.add((summary["total"] + 9) // 10)
            if len(totals) > 1:
                self.issue(batch, "Advertised page counts disagree")
            expected = max(totals, default=0)
            missing = sorted(set(range(expected)) - batch["pages"].keys())
            rows = [r for p in pages for r in p["data"]["results"]]
            if len({r["id"] for r in rows}) != len(rows):
                self.issue(batch, "Test IDs repeat across pages")
            complete = expected > 0 and not missing
            counts = result_counts(rows)
            if complete and summary and (counts != summary["counts"] or len(rows) != summary["total"]):
                self.issue(batch, "Decoded rows disagree with the summary")
            result.append({"generation": generation, "complete": complete,
                           "consistent": not batch["issues"], "expected_pages": expected,
                           "missing_pages": missing, "counts": counts,
                           "issues": list(batch["issues"]), "summary": summary,
                           "outliers": [r for r in rows if r["kind"] in ("different", "fault")
                                        or r["kind"] == "timing" and r["outside"]],
                           "pages": pages})
        return result


def read_frame(stream, size):
    data = bytearray()
    while len(data) < size:
        chunk = stream.read(size - len(data))
        if not chunk:
            if data:
                raise ValueError("FFmpeg returned an incomplete frame")
            return None
        data.extend(chunk)
    return bytes(data)


def decode_video(source, fps=1, grid=None, *, trace_dir=None):
    probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0",
                            "-show_entries", "stream=width,height", "-of", "json", str(source)],
                           check=True, capture_output=True, text=True)
    streams = json.loads(probe.stdout)["streams"]
    if not streams:
        raise ValueError("source has no video stream")
    width, height = streams[0]["width"], streams[0]["height"]
    collector = Collector()
    frames = valid = 0
    cached_grid = grid
    trace_grids = stacked_grids(grid, 0) if grid and trace_dir is not None else []
    with tempfile.TemporaryFile() as errors:
        process = subprocess.Popen(["ffmpeg", "-nostdin", "-v", "error", "-noautorotate",
                                    "-i", str(source), "-map", "0:v:0", "-vf",
                                    f"fps={fps}:start_time=0", "-pix_fmt", "gray",
                                    "-f", "rawvideo", "-"], stdout=subprocess.PIPE, stderr=errors)
        try:
            while (data := read_frame(process.stdout, width * height)) is not None:
                frame = GrayFrame(data, width, height)
                trace_pages = set()
                trace_expected = 4
                candidates = trace_grids or ([cached_grid] if cached_grid else [])
                if grid is None:
                    # Reacquire after a crop, scale, or input-mode change.
                    candidates = iter_candidates(candidates, frame, fullscreen=trace_dir is not None)
                found = False
                for candidate in candidates:
                    try:
                        page = decode_frame(frame, candidate)
                    except ValueError:
                        continue
                    if page.get("type") == "trace":
                        if trace_dir is not None:
                            if not trace_pages:
                                trace_grids = stacked_grids(candidate, page["page"] % 4)
                                trace_expected = min(4, page["pages"] - page["page"] // 4 * 4)
                            collector.add(page, frames / fps)
                            trace_pages.add(page["page"])
                            if len(trace_pages) == trace_expected:
                                break
                        continue
                    if trace_pages:
                        continue
                    collector.add(page, frames / fps)
                    cached_grid = candidate
                    trace_grids = []
                    found = True
                    break
                if found or trace_pages:
                    valid += 1
                frames += 1
            if process.wait() != 0:
                errors.seek(0)
                raise ValueError("FFmpeg failed: " + errors.read().decode(errors="replace").strip())
        finally:
            process.stdout.close()
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
    return {"source": str(source), "width": width, "height": height, "sample_fps": fps,
            "sampled_frames": frames, "valid_frames": valid, "grid": cached_grid,
            "batches": collector.report(), "traces": collector.trace_report(trace_dir)}


def stacked_grids(grid, slot):
    x, y, dx, dy = grid
    return [(x, y + (i - slot) * (52 / 3) * dy, dx, dy) for i in range(4)]


def iter_candidates(cached, frame, *, fullscreen=False):
    yield from cached
    yield from grid_candidates(frame, fullscreen=fullscreen)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source")
    parser.add_argument("--output", "-o", type=Path, help="write JSON here instead of stdout")
    parser.add_argument("--fps", type=float, help="sample rate (default: 1, or 20 with --trace-dir)")
    parser.add_argument("--trace-dir", type=Path, help="write checksummed raw traces to this directory")
    parser.add_argument("--grid", type=float, nargs=4, metavar=("X", "Y", "DX", "DY"),
                        help="first cell's top-left edge and horizontal/vertical cell pitch")
    args = parser.parse_args()
    if args.fps is None:
        args.fps = 20 if args.trace_dir else 1
    if not math.isfinite(args.fps) or args.fps <= 0:
        parser.error("--fps must be finite and positive")
    if args.grid and (not all(math.isfinite(v) for v in args.grid)
                      or min(args.grid[:2]) < 0 or min(args.grid[2:]) <= 0):
        parser.error("--grid requires finite nonnegative coordinates and positive pitches")
    try:
        report = decode_video(args.source, args.fps, args.grid, trace_dir=args.trace_dir)
        output = json.dumps(report, indent=2) + "\n"
        if args.output:
            args.output.write_text(output)
        else:
            sys.stdout.write(output)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(2, f"{error}\n")
    for batch in report["batches"]:
        state = "complete" if batch["complete"] else "incomplete"
        print(f"Batch {batch['generation']}: {state}, {len(batch['pages'])}/"
              f"{batch['expected_pages']} pages, {len(batch['outliers'])} outliers, "
              f"{len(batch['issues'])} consistency issues", file=sys.stderr)
    if args.trace_dir is not None:
        for trace in report["traces"]:
            acquired = trace["expected_pages"] - len(trace["missing_pages"])
            print(f"Trace #{trace['id']} {trace['crc32']}: {acquired}/{trace['expected_pages']} chunks",
                  file=sys.stderr)
            if trace["truncated"]:
                print(f"Trace #{trace['id']} filled the ROM capture buffer", file=sys.stderr)
        if not report["traces"]:
            print("No checksummed Accu64 trace chunks found", file=sys.stderr)
        return 0 if report["traces"] and all(t["complete"] and not t["truncated"]
                                            for t in report["traces"]) else 1
    if not report["batches"]:
        print("No checksummed Accu64 pages found; try --grid or a higher --fps", file=sys.stderr)
    # Test failures are data, not decoding failures. Missing/conflicting pages are errors.
    return 0 if report["batches"] and all(b["complete"] and b["consistent"]
                                         for b in report["batches"]) else 1


if __name__ == "__main__":
    sys.exit(main())
