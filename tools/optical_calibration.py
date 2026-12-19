"""Recover packed Hue trace chunks using verified colors from the grid itself."""

from collections import Counter, defaultdict, deque
from dataclasses import dataclass
import math
import zlib

try:
    import numpy as np
except ImportError:
    np = None

if __package__:
    from . import decode, optical_grid
    from .optical_recovery import _recover_packet
else:
    import decode
    import optical_grid
    from optical_recovery import _recover_packet


HEADER = decode.TRACE_HEADER_V4
CHUNK = decode.TRACE_CHUNK_V4
SLOT = HEADER.size + CHUNK + 4
HUE_CAPACITY = optical_grid.CAPACITY[True]
SLOTS = HUE_CAPACITY // (SLOT + 2)
MAX_EXPOSURES = 12


@dataclass(frozen=True)
class TraceLayout:
    test_id: int
    checksum: int
    size: int
    encoded_size: int
    compressed: bool
    pages: int

    @property
    def identity(self):
        return self.test_id, self.size, self.pages

    def header(self, page):
        count = min(CHUNK, self.encoded_size - page * CHUNK)
        return HEADER.pack(b"AT64", 4, self.compressed, count, page, self.pages,
                           self.test_id, self.encoded_size, self.size, self.checksum)


def screen_headers(offsets, payload):
    """Find slot-aligned v4 headers even when their chunk CRC cannot be read."""
    if len(payload) != HUE_CAPACITY or not 1 <= len(offsets) <= SLOTS:
        return
    directory = 2 * len(offsets)
    for slot, offset in enumerate(offsets):
        if offset != directory + SLOT * slot or payload[offset:offset + 5] != b"AT64\x04":
            continue
        _, _, _, _, page, pages, test_id, encoded, size, checksum = HEADER.unpack_from(payload, offset)
        start = page - slot
        if test_id and size and 0 <= start <= page < pages and start % SLOTS == 0:
            if len(offsets) == min(SLOTS, pages - start):
                yield (test_id, size, pages), start, encoded, checksum


class HueTraceCalibration:
    """Keep timestamps only, then resample the incomplete trace at source cadence."""

    def __init__(self):
        self.windows = {}

    def observe(self, offsets, payload, second):
        if np is None:
            return
        for identity, _, _, _ in screen_headers(offsets, payload):
            first, _ = self.windows.get(identity, (second, second))
            self.windows[identity] = first, second

    def recover(self, traces, read_frames, width, height, fps):
        if not self.windows:
            return
        for (test_id, checksum, size, chunk_size, encoded_size, encoding), trace in traces.items():
            pages = trace["expected_pages"]
            layout = TraceLayout(test_id, checksum, size, encoded_size, encoding == "lz", pages)
            if (chunk_size != CHUNK or len(trace["pages"]) == pages or trace["issues"]
                    or layout.identity not in self.windows):
                continue
            first, last = self.windows[layout.identity]
            # A packed screen usually lasts about a quarter second. Include
            # enough context for screens with no legible initial header.
            padding = max(2 / fps, math.ceil(pages / SLOTS) / 4)
            groups = sample_trace(read_frames(max(0, first - padding), last + padding),
                                  width, height, layout)
            known = {page: bytes.fromhex(payload) for page, payload in trace["pages"].items()}
            yield from calibrate(groups, layout, known)


class ScreenSamples:
    """Keep the full mean and the last few exposures' features."""

    def __init__(self):
        self.total = None
        self.count = 0
        self.recent = deque(maxlen=5)

    def add(self, cells):
        center, profile, wide = average_colors(cells)
        exposure = np.column_stack((center, profile, wide))
        if self.total is None:
            self.total = exposure.copy()
        else:
            self.total += exposure
        self.count += 1
        self.recent.append(exposure)

    def mean(self, late):
        return np.mean(self.recent, axis=0) if late else self.total / self.count


def sample_trace(frames, width, height, layout):
    groups = defaultdict(ScreenSamples)
    pixels = width * height
    for frame in frames:
        planes = tuple(frame[i * pixels:(i + 1) * pixels] for i in range(3))
        try:
            offsets, payload = optical_grid.unpack(planes, width, height, full=True)
        except ValueError:
            continue
        starts = Counter()
        for identity, start, encoded, checksum in screen_headers(offsets, payload):
            if identity == layout.identity:
                starts[start] += 1 + (encoded == layout.encoded_size) + (checksum == layout.checksum)
        ranked = starts.most_common(2)
        if not ranked or (len(ranked) == 2 and ranked[0][1] == ranked[1][1]):
            continue
        start = ranked[0][0]
        if groups[start].count < MAX_EXPOSURES:
            groups[start].add(sample_cells(frame, width, height, planes[0]))
    return groups


def sample_cells(frame, width, height, luma):
    x0, y0, sx, sy = optical_grid._geometry(luma, width, height)
    cells = np.arange(2 * HUE_CAPACITY)
    x = 11.5 + cells % 50 * 6
    y = 25 + cells // 1200 * 52 + cells // 50 % 24 * 2
    across = np.concatenate((np.linspace(-1.3, 1.3, 9), np.linspace(1.7, 4.3, 9)))
    down = np.array([-.8, -.55, -.3, 0, .3, .55, .8])
    ix = (x0 + sx * (x[:, None] + across)).astype(np.intp)
    iy = (y0 + sy * (y[:, None] + down)).astype(np.intp)
    raw = np.frombuffer(frame, dtype=np.uint8).reshape(3, height, width)
    return raw[:, iy[:, :, None], ix[:, None, :]].transpose(1, 0, 2, 3)


def digits(data):
    data = np.frombuffer(data, dtype=np.uint8)
    return np.column_stack((data >> 4, data & 15)).ravel()


def labels(layout, start, known):
    """Label only verified payloads and bytes implied by verified trace metadata."""
    result = np.full(2 * HUE_CAPACITY, -1, dtype=np.int8)
    count = min(SLOTS, layout.pages - start)
    directory = 2 * count
    for slot, page in enumerate(range(start, start + count)):
        offset = directory + SLOT * slot
        result[4 * slot:4 * slot + 4] = digits(offset.to_bytes(2, "big"))
        data = layout.header(page)
        if page in known:
            data += known[page]
            data += zlib.crc32(data).to_bytes(4, "big")
        result[2 * offset:2 * (offset + len(data))] = digits(data)
    last = start + count - 1
    end = directory + (count - 1) * SLOT + HEADER.size + min(CHUNK, layout.encoded_size - last * CHUNK) + 4
    result[2 * end:] = 0
    return result


def average_colors(cells):
    # Keep the two halves separate. Small central samples avoid most of
    # the bleed from the adjoining row and adjacent half-cell.
    middle = cells[:, :, 2:5, [3, 4, 5, 12, 13, 14]]
    center = middle.reshape(-1, 3, 3, 2, 3).mean(axis=(2, 4), dtype=np.float32).reshape(-1, 6)
    profile = cells.reshape(-1, 3, 7, 2, 3, 3).mean(axis=(2, 5), dtype=np.float32).reshape(-1, 18)
    wide = cells.reshape(-1, 3, 7, 2, 9).mean(axis=(2, 4), dtype=np.float32).reshape(-1, 6)
    return center, profile, wide


def cell_features(average, neighbors):
    if not neighbors:
        return average[:, :6]
    interior = average[:, 6:24]
    wide = average[:, 24:].reshape(96, 50, 6)
    # Include the adjacent colors so the fit can account for their bleed.
    padded = np.pad(wide, ((1, 1), (1, 1), (0, 0)), mode="edge")
    edges = (padded[:-2, 1:-1], padded[2:, 1:-1], padded[1:-1, :-2], padded[1:-1, 2:])
    return np.column_stack((interior, *(edge.reshape(-1, 6) for edge in edges))).astype(np.float64)


def color_weights(training, target, samples, per_color):
    counts = np.bincount(target, minlength=16)
    if min(counts) < 2:
        return None
    means = np.stack([training[target == color].mean(axis=0) for color in range(16)])
    residual = training - means[target]
    shared = np.atleast_2d(np.cov(residual, rowvar=False))
    ridge = max(0.01, .06 * np.diag(shared).mean())
    eye = np.eye(len(shared)) * ridge
    distance = np.empty((len(samples), 16))
    for color in range(16):
        error = samples - means[color]
        covariance = shared
        if per_color:
            covariance = .8 * np.cov(residual[target == color], rowvar=False) + .2 * shared
        covariance = covariance + eye
        distance[:, color] = (np.linalg.solve(covariance, error.T).T * error).sum(axis=1)
        distance[:, color] += np.log(np.linalg.eigvalsh(covariance)).sum()
    distance -= distance.min(axis=1, keepdims=True)
    return np.exp(-.5 * np.minimum(distance, 80))


def calibrate(groups, layout, known):
    recovered = {}
    for late, neighbors in ((False, False), (False, True), (True, True)):
        features = {start: cell_features(samples.mean(late), neighbors)
                    for start, samples in groups.items()}
        # Refresh labels after successful passes. They include the
        # independently checksummed chunks from earlier fits.
        truth = {start: labels(layout, start, known | {p: bytes.fromhex(v["payload"])
                                                     for p, v in recovered.items()})
                 for start in groups}
        for start, grid in features.items():
            end = min(start + SLOTS, layout.pages)
            missing = set(range(start, end)) - known.keys() - recovered.keys()
            if not missing:
                continue
            for holdout, per_color in ((True, False), (False, False), (False, True)):
                sources = [key for key in features if not holdout or key != start]
                if not sources:
                    continue
                training = np.concatenate([features[key][truth[key] >= 0] for key in sources])
                target = np.concatenate([truth[key][truth[key] >= 0] for key in sources])
                weights = color_weights(training, target, grid, per_color)
                if weights is None:
                    continue
                for page in sorted(missing):
                    header = layout.header(page)
                    offset = 2 * (end - start) + SLOT * (page - start)
                    length = len(header) + min(CHUNK, layout.encoded_size - page * CHUNK) + 4
                    region = weights[2 * offset:2 * (offset + length)]
                    predictions = region.argmax(axis=1)[2 * len(header):]
                    tail = bytes((predictions[::2] * 16 + predictions[1::2]).astype(np.uint8))
                    ranked = [sorted(enumerate(row), key=lambda item: item[1], reverse=True) for row in region]
                    if chunk := _recover_packet(header + tail, ranked, len(header)):
                        recovered[page] = chunk
                missing -= recovered.keys()
                if not missing:
                    break

    if len(known) + len(recovered) != layout.pages:
        return ()
    parts = known | {page: bytes.fromhex(chunk["payload"]) for page, chunk in recovered.items()}
    raw = b"".join(parts[page] for page in range(layout.pages))
    if len(raw) != layout.encoded_size:
        return ()
    try:
        raw = decode.inflate_trace(raw, layout.size) if layout.compressed else raw
    except ValueError:
        return ()
    if len(raw) != layout.size or zlib.crc32(raw) != layout.checksum:
        return ()
    return recovered.values()
