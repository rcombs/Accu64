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
    from .optical_calibration import HueTraceCalibration
    from .optical_phase import Carrier, PhaseFrames, average_frames
    from .optical_recovery import RepeatedGrid, _packet_size
else:
    import decode as codec
    from optical_calibration import HueTraceCalibration
    from optical_phase import Carrier, PhaseFrames, average_frames
    from optical_recovery import RepeatedGrid, _packet_size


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
    # Also look near the top for vertically stacked legacy grids.
    runs = re.finditer(b"\xff{%d,}" % max(100, frame.width // 4), binary)
    lines = []
    for run in runs:
        y, x = divmod(run.start(), frame.width)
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
    return codec.optical_page(frame, *grid)


def result_counts(rows):
    counts = dict.fromkeys(codec.SUMMARY_KINDS, 0)
    for row in rows:
        kind = row["kind"]
        if row.get("expected_exception"):
            counts["expected_fault"] += 1
        if row.get("exact") == "match":
            counts["match"] += 1
        if kind == "timing":
            kind = "timing_out" if row["outside"] else "timing_in"
        counts[kind] += 1
    return counts


class Collector:
    def __init__(self):
        self.batches = {}
        self.traces = {}
        self.trace_identities = {}

    def add(self, page, second):
        if page.get("type") == "trace_identity":
            key = (page["id"], page["crc32"], page["bytes"])
            identities = self.trace_identities.setdefault(key, [])
            if page["identity"] not in identities:
                identities.append(page["identity"])
            return
        if page.get("type") == "trace":
            self.add_trace(page, second)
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

    def add_trace(self, page, second=None):
        key = (page["id"], page["crc32"], page["bytes"], page.get("chunk_bytes", 178),
               page.get("encoded_bytes", page["bytes"]), page.get("encoding", "raw"))
        trace = self.traces.setdefault(key, {"pages": {}, "expected_pages": page["pages"], "issues": []})
        if second is not None:
            trace["first_video_second"] = min(trace.get("first_video_second", second), second)
            trace["last_video_second"] = max(trace.get("last_video_second", second), second)
        if trace["pages"].setdefault(page["page"], page["payload"]) != page["payload"]:
            self.issue(trace, f"Conflicting data for chunk {page['page'] + 1}")

    def trace_report(self, directory):
        result = []
        for (test_id, crc, size, chunk_bytes, encoded_size, encoding), trace in sorted(self.traces.items()):
            expected = trace["expected_pages"]
            missing = sorted(set(range(expected)) - trace["pages"].keys())
            filename = None
            truncated = False
            recorder = None
            if not missing:
                raw = b"".join(bytes.fromhex(trace["pages"][page]) for page in range(expected))
                if len(raw) != encoded_size:
                    self.issue(trace, "Encoded trace byte count mismatch")
                if encoding == "lz":
                    try:
                        raw = codec.inflate_trace(raw, size)
                    except ValueError as error:
                        self.issue(trace, str(error))
                is_text = raw.startswith(b"ACCU64/1 TRACE ")
                truncated = is_text and raw.endswith(b"ACCU64/1 TRACETRUNCATED\n")
                if len(raw) != size or zlib.crc32(raw) != crc:
                    self.issue(trace, "Reassembled trace checksum or byte count mismatch")
                elif raw.startswith(b"VDR1") or (raw.startswith(b"ASMB") and raw[64:68] == b"VDR1"):
                    if __package__:
                        from .check_vi_clock_recorder import summary as recorder_summary
                    else:
                        from check_vi_clock_recorder import summary as recorder_summary
                    try:
                        recorder = recorder_summary(raw)
                    except ValueError as error:
                        self.issue(trace, str(error))
                if not trace["issues"] and directory is not None:
                    directory.mkdir(parents=True, exist_ok=True)
                    suffix = "txt" if is_text else "bin"
                    filename = directory / f"trace-{test_id}-{crc:08x}.{suffix}"
                    if filename.exists() and filename.read_bytes() != raw:
                        raise ValueError(f"Existing trace differs: {filename}")
                    filename.write_bytes(raw)
            entry = {"id": test_id, "crc32": f"{crc:08x}", "bytes": size,
                           "chunk_bytes": chunk_bytes, "encoded_bytes": encoded_size, "encoding": encoding, "expected_pages": expected, "missing_pages": missing,
                           "complete": not missing and not trace["issues"],
                           "truncated": truncated,
                           "issues": trace["issues"], "file": str(filename) if filename else None}
            if recorder is not None:
                entry["clock_recorder"] = recorder
                entry["first_video_second"] = trace.get("first_video_second")
                entry["last_video_second"] = trace.get("last_video_second")
            identities = self.trace_identities.get((test_id, crc, size), [])
            if len(identities) == 1:
                entry["identity"] = identities[0]
            elif identities:
                entry["identities"] = identities
            result.append(entry)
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
            rows = [r for p in pages for r in p["data"].get("results", ())]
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


def video_frames(source, pixels, *, fps=None, window=None):
    command = ["ffmpeg", "-nostdin", "-v", "error", "-noautorotate"]
    if window is not None:
        first, last = window
        command.extend(("-ss", str(first)))
    command.extend(("-i", str(source), "-map", "0:v:0"))
    if window is not None:
        command.extend(("-t", str(last - first)))
    if fps is not None:
        command.extend(("-vf", f"fps={fps}:start_time=0"))
    with tempfile.TemporaryFile() as errors:
        process = subprocess.Popen([*command, "-pix_fmt", "yuvj444p", "-f", "rawvideo", "-"],
                                   stdout=subprocess.PIPE, stderr=errors)
        try:
            while (data := read_frame(process.stdout, 3 * pixels)) is not None:
                yield data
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


def decode_video(source, fps=1, grid=None, *, trace_dir=None, recover=False, datamatrix=False):
    probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0",
                            "-show_entries", "stream=width,height", "-of", "json", str(source)],
                           check=True, capture_output=True, text=True)
    streams = json.loads(probe.stdout)["streams"]
    if not streams:
        raise ValueError("source has no video stream")
    width, height = streams[0]["width"], streams[0]["height"]
    if datamatrix:
        try:
            from PIL import Image
            import zxingcpp  # noqa: F401
        except ImportError as exc:
            raise ValueError("Install Pillow and zxing-cpp for Data Matrix video") from exc
    collector = Collector()
    frames = valid = 0
    cached_grid = grid
    trace_grids = stacked_grids(grid, 0) if grid and trace_dir is not None else []
    repeated = RepeatedGrid()
    phase = PhaseFrames(width, height)
    screen_pages = {}
    calibration = HueTraceCalibration() if recover and trace_dir is not None else None

    def finish_screen():
        nonlocal repeated, phase
        candidates = repeated.pages()
        seen = screen_pages.keys() | {page_key(p) for p in candidates}
        if len(seen) < repeated.offset_count and phase.frames:
            candidates.extend(phase_pages(phase, [*screen_pages.values(), *candidates], repeated.offset_count))
        for page in candidates:
            previous = None
            if "page" in page and page.get("type") != "trace":
                batch = collector.batches.get(page["generation"])
                previous = batch["pages"].get(page["page"]) if batch else None
                if previous and previous["data"] == page:
                    continue
            collector.add(page, repeated.first_second)
            if "page" in page and page.get("type") != "trace" and previous is None:
                record = collector.batches[page["generation"]]["pages"][page["page"]]
                record["recovery_samples"] = repeated.samples
        repeated = RepeatedGrid()
        phase = PhaseFrames(width, height)
        screen_pages.clear()
    pixels = width * height
    for data in video_frames(source, pixels, fps=fps):
        luma = data[:pixels]
        if datamatrix:
            try:
                decoded = codec.photograph(Image.frombytes("L", (width, height), luma))
            except ValueError:
                pass
            else:
                for page in decoded if isinstance(decoded, list) else [decoded]:
                    collector.add(page, frames / fps)
                valid += 1
            frames += 1
            continue
        if grid is None:
            try:
                planes = (luma, data[pixels:2 * pixels], data[2 * pixels:])
                if recover:
                    votes = []
                    offsets, payload = codec.optical_grid.unpack(planes, width, height, votes=votes)
                    if not repeated.same_screen(offsets, payload):
                        finish_screen()
                    repeated.add(offsets, payload, votes, frames / fps)
                    if len(votes[0]) == 16:
                        phase.add(planes)
                        if calibration is not None:
                            calibration.observe(offsets, payload, frames / fps)
                    pages = recovery_frame_pages(planes, width, height, offsets, payload)
                    screen_pages.update((page_key(p), p) for p in pages)
                    if len(screen_pages) >= len(offsets):
                        phase.frames.clear()
                else:
                    pages = codec.packed_optical_pages(planes, width, height)
            except ValueError:
                pass
            else:
                for page in pages:
                    collector.add(page, frames / fps)
                valid += 1
                frames += 1
                continue
        frame = GrayFrame(luma, width, height)
        trace_pages = set()
        trace_expected = 4
        candidates = [*trace_grids, *([cached_grid] if cached_grid else [])]
        if grid is None:
            # Reacquire after a crop, scale, or input-mode change.
            candidates = iter_candidates(candidates, frame, fullscreen=trace_dir is not None)
        detected = {}
        best_count = 0
        for candidate in candidates:
            try:
                pages = codec.optical_pages(frame, *candidate)
            except ValueError:
                continue
            if pages[0].get("type") == "trace":
                if trace_dir is not None:
                    page = pages[0]
                    if not trace_pages:
                        trace_grids = stacked_grids(candidate, page["page"] % 4)
                        trace_expected = min(4, page["pages"] - page["page"] // 4 * 4)
                    collector.add(page, frames / fps)
                    trace_pages.add(page["page"])
                    if len(trace_pages) == trace_expected:
                        break
                continue
            if len(pages) > best_count:
                cached_grid = candidate
                best_count = len(pages)
            anchor = pages[0]
            if anchor.get("type") in ("summary", "trace_identity"):
                detected = {None: anchor}
                break
            for page in pages:
                detected.setdefault((page["generation"], page["page"]), page)
            start = anchor["page"] // codec.GRID_STACK_PAGES * codec.GRID_STACK_PAGES
            count = min(codec.GRID_STACK_PAGES, anchor["pages"] - start)
            if all((anchor["generation"], i) in detected for i in range(start, start + count)):
                break
        if recover and (detected or trace_pages) and repeated.samples:
            finish_screen()
        if detected:
            for page in detected.values():
                collector.add(page, frames / fps)
        if detected or trace_pages:
            valid += 1
        frames += 1
    if recover:
        finish_screen()
    if calibration is not None:
        def native_frames(first, last):
            return video_frames(source, pixels, window=(first, last))

        for chunk in calibration.recover(collector.traces, native_frames, width, height, fps):
            collector.add_trace(chunk)
    trace_headers = [
        {"id": test_id, "crc32": f"{crc:08x}", "bytes": size, "identity": identity}
        for (test_id, crc, size), identities in sorted(collector.trace_identities.items())
        for identity in identities
    ]
    return {"source": str(source), "width": width, "height": height, "sample_fps": fps,
            "sampled_frames": frames, "valid_frames": valid, "grid": cached_grid,
            "batches": collector.report(), "traces": collector.trace_report(trace_dir),
            "trace_headers": trace_headers}


def recovery_frame_pages(planes, width, height, offsets, payload):
    try:
        pages = codec.packed_payload_pages(offsets, payload)
    except ValueError:
        pages = []
    if len(pages) < len(offsets):
        try:
            wide_offsets, seed = codec.optical_grid.unpack(planes, width, height, wide=True, full=True)
        except ValueError:
            seed = None
        else:
            merge_packed_pages(pages, wide_offsets, seed)
        if seed is not None and len(pages) < len(offsets):
            try:
                parts = codec.optical_grid.unpack(planes, width, height, seed=seed)
            except ValueError:
                pass
            else:
                merge_packed_pages(pages, *parts)
    if not pages:
        raise ValueError("No checksummed packets in packed grid")
    return pages


def page_key(page):
    if page.get("type") == "trace_identity":
        return ("trace_identity", page["id"], page["crc32"], page["bytes"])
    if page.get("type") == "trace":
        return ("trace", page["id"], page["crc32"], page["bytes"], page.get("chunk_bytes"), page["page"])
    return ("result", page["generation"], page.get("page"))


def phase_pages(phase, previous, count):
    """Use two exposures of a stationary screen, only accepting valid packets."""
    width, height = phase.width, phase.height
    try:
        geometry = codec.optical_grid._geometry(phase.frames[0][0], width, height)
        pair = phase.pair(geometry)
        if not pair:
            return []
        # A change of framing can preserve packet identity while making an
        # unregistered pixel average invalid.
        for frame in pair:
            other = codec.optical_grid._geometry(frame[0], width, height)
            if (abs(other[0]-geometry[0]) + abs(other[1]-geometry[1])
                    + 320 * abs(other[2]-geometry[2]) + 240 * abs(other[3]-geometry[3])) > 1.5:
                return []
        average = average_frames(*pair)
        narrow = codec.optical_grid.unpack(average, width, height)
        wide = codec.optical_grid.unpack(average, width, height, wide=True, full=True)
        neighbor = codec.optical_grid.unpack(average, width, height, seed=wide[1])
    except ValueError:
        return []
    pages = []
    verified = {}
    for offsets, payload in (narrow, wide, neighbor):
        merge_packed_pages(pages, offsets, payload)
        for offset in offsets:
            if not 2 * len(offsets) <= offset < len(payload):
                continue
            size = _packet_size(payload, offset)
            if size is None or offset + size > len(payload):
                continue
            try:
                codec.decode(payload[offset:offset + size])
            except ValueError:
                continue
            for i, byte in enumerate(payload[offset:offset + size], 2 * offset):
                verified[2*i], verified[2*i+1] = byte >> 4, byte & 15
    if len({page_key(p) for p in (*previous, *pages)}) < count and verified:
        carrier = Carrier(*pair, width, geometry, verified)
        if carrier.frequency is not None:
            try:
                for alternate in codec.optical_grid.unpack(average, width, height, seed=wide[1], carrier=carrier):
                    merge_packed_pages(pages, *alternate)
            except ValueError:
                pass
    return pages


def merge_packed_pages(pages, offsets, payload):
    try:
        alternate = codec.packed_payload_pages(offsets, payload)
    except ValueError:
        return
    pages.extend(page for page in alternate if page not in pages)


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
    parser.add_argument("--trace-dir", type=Path, help="also write checksummed raw traces to this directory")
    parser.add_argument("--grid", type=float, nargs=4, metavar=("X", "Y", "DX", "DY"),
                        help="first cell's top-left edge and horizontal/vertical cell pitch")
    parser.add_argument("--datamatrix", action="store_true", help="decode Data Matrix video instead of grids")
    parser.add_argument("--recover", action="store_true",
                        help="combine samples of the same packed screen and recover checksummed pages")
    args = parser.parse_args()
    if args.fps is None:
        args.fps = 20 if args.trace_dir else 1
    if not math.isfinite(args.fps) or args.fps <= 0:
        parser.error("--fps must be finite and positive")
    if args.grid and (not all(math.isfinite(v) for v in args.grid)
                      or min(args.grid[:2]) < 0 or min(args.grid[2:]) <= 0):
        parser.error("--grid requires finite nonnegative coordinates and positive pitches")
    if args.datamatrix and (args.grid or args.recover):
        parser.error("--datamatrix cannot be combined with --grid or --recover")
    if args.grid and args.recover:
        parser.error("--recover requires automatic packed grid detection")
    try:
        report = decode_video(args.source, args.fps, args.grid, trace_dir=args.trace_dir, recover=args.recover, datamatrix=args.datamatrix)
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
