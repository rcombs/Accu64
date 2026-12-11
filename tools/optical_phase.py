"""Phase-aware recovery for a stationary packed optical grid."""

from array import array
from collections import deque
from itertools import combinations
import math
from statistics import median


class PhaseFrames:
    """Keep a bounded set of distinct samples from a single hue screen."""

    def __init__(self, width, height):
        self.width = width
        self.height = height
        self.frames = deque(maxlen=min(12, (64 << 20) // (3 * width * height)))

    def add(self, planes):
        if self.frames and planes[0] == self.frames[-1][0]:
            return
        self.frames.append(planes)

    def pair(self, geometry):
        if len(self.frames) < 3:
            return None
        x, y, sx, sy = geometry
        if min(sx, sy) < 2:
            return None
        frames = list(self.frames)
        # Use a sparse sample from all four bands. Stay away from the borders.
        indices = [int(y + sy * (25 + 52 * band + row)) * self.width + int(x + sx * col)
                   for band in range(4) for row in range(1, 47, 5) for col in range(16, 304, 2)]
        samples = [tuple(frame[0][i] for i in indices) for frame in frames]
        choice = opposite_pair(samples)
        return (frames[choice[0]], frames[choice[1]]) if choice else None


def opposite_pair(samples):
    n = len(samples)
    if n < 3:
        return None
    center = [sum(column) / n for column in zip(*samples, strict=True)]
    residuals = [tuple(v - mean for v, mean in zip(row, center, strict=True)) for row in samples]
    energies = [sum(v * v for v in row) for row in residuals]
    if not sum(energies):
        return None
    best = None
    for a, b in combinations(range(n), 2):
        similarity = sum(x * y for x, y in zip(residuals[a], residuals[b], strict=True))
        if similarity >= -.30 * math.sqrt(energies[a] * energies[b]):
            continue
        loss = energies[a] + energies[b] + 2 * similarity
        if best is None or loss < best[0]:
            best = (loss, a, b)
    return best[1:] if best else None


def average_frames(a, b):
    return tuple(bytes((x + y + 1) >> 1 for x, y in zip(p, q, strict=True)) for p, q in zip(a, b, strict=True))


def _frequency(delta, width, geometry):
    x, y, sx, sy = geometry
    first, last = int(x + sx * 24), int(x + sx * 296)
    lines = [delta[int(y + sy * r) * width + first:int(y + sy * r) * width + last:2]
             for r in range(32, 222, 11)]
    if sum(sum(v * v for v in line) for line in lines) < 9 * sum(map(len, lines)):
        return None

    def power(freq):
        cs = [math.cos(4 * math.pi * freq * i) for i in range(len(lines[0]))]
        ss = [math.sin(4 * math.pi * freq * i) for i in range(len(lines[0]))]
        return sum(sum(a * b for a, b in zip(line, cs))**2
                   + sum(a * b for a, b in zip(line, ss))**2 for line in lines)

    # The expected band scales with the captured width of a framebuffer pixel.
    low, high = 1 / (1.9 * sx), min(.24, 1 / (1.15 * sx))
    if high <= low:
        return None
    coarse = [(power(low + i * (high-low) / 96), low + i * (high-low) / 96) for i in range(97)]
    peak_power, peak = max(coarse)
    if peak_power < 4 * median(p for p, _ in coarse):
        return None
    return max((power(peak + i / 20000), peak + i / 20000) for i in range(-10, 11))[1]


def _fit(xs, ys):
    """Fit four quadratures with a small ridge term for sparse palette colors."""
    size = len(xs[0])
    a = [[sum(x[i] * x[j] for x in xs) + .07 * (i == j) for j in range(size)]
         + [sum(x[i] * y[j] for x, y in zip(xs, ys)) for j in range(4)] for i in range(size)]
    for j in range(size):
        k = max(range(j, size), key=lambda i: abs(a[i][j]))
        a[j], a[k] = a[k], a[j]
        divisor = a[j][j]
        a[j] = [v / divisor for v in a[j]]
        for i, row in enumerate(a):
            if i != j:
                factor = row[j]
                a[i] = [v - factor * p for v, p in zip(row, a[j])]
    return tuple(zip(*(row[size:] for row in a)))


def _error(measurement, features, model):
    return sum((actual - sum(x * b for x, b in zip(features, coeffs)))**2
               for actual, coeffs in zip(measurement, model))


class Carrier:
    """Measure luma leakage and calibrate its relation to the palette chroma."""

    def __init__(self, a, b, width, geometry, verified):
        # Signed half-difference leaves the moving carrier and removes the static scene.
        self.delta = array("f", ((x - y) * .5 for x, y in zip(a[0], b[0], strict=True)))
        self.width = width
        self.geometry = geometry
        self.frequency = _frequency(self.delta, width, geometry)
        self.verified = verified

    def _features(self):
        x0, y0, sx, sy = self.geometry
        cs = [math.cos(2 * math.pi * self.frequency * i) for i in range(self.width)]
        ss = [math.sin(2 * math.pi * self.frequency * i) for i in range(self.width)]
        nx, ny = max(5, round(2.5 * sx)), max(2, round(sy))
        for band in range(4):
            for row in range(24):
                y = int(y0 + sy * (25 + 52 * band + 2 * row) + .5) - ny // 2
                for half in range(100):
                    x = int(x0 + sx * (11.5 + 3 * half) + .5) - nx // 2
                    if x < 0 or x + nx > self.width or y < 0 or (y + ny) * self.width > len(self.delta):
                        raise ValueError("Carrier sample is outside the grid")
                    out = []
                    for first, end in ((0, ny // 2), (ny // 2, ny)):
                        a = b = 0
                        for yy in range(y + first, y + end):
                            for xx in range(x, x + nx):
                                d = self.delta[yy * self.width + xx]
                                a += d * cs[xx]
                                b += d * ss[xx]
                        out.extend((a / nx, b / nx))
                    yield out

    def scores(self, refs, colors, seed_colors):
        if self.frequency is None or not self.verified:
            return
        points = list(self._features())
        black = len(refs) - 1
        basis = [((u - 128) / 64, (v - 128) / 64) for _, u, v in refs]
        known = list(seed_colors)
        for i, symbol in self.verified.items():
            if i < len(known):
                known[i] = colors[symbol]

        def context(i, color, other=None):
            col, row = i % 100, i // 100 % 24
            left = known[(i - 1) // 2][(i-1) % 2] if col else black
            right = known[(i + 1) // 2][(i+1) % 2] if col < 99 else black
            if other is not None:
                if i % 2:
                    left = other
                else:
                    right = other
            top = known[(i - 100) // 2][i % 2] if row else black
            bottom = known[(i + 100) // 2][i % 2] if row < 23 else black
            return (1, *basis[color], *basis[left], *basis[right], *basis[top], *basis[bottom])

        for row in range(96):
            # Calibrate on checksummed cells where available. Else estimate the
            # row's phase using the wider color read as a noisy reference.
            indices = range(row * 100, row * 100 + 100)
            verified = [i for i in indices if i // 2 in self.verified]
            calibration = verified if len(verified) >= 36 else list(indices)
            models = []
            for fold in (0, 1):
                training = [i for i in calibration if (i // 2) % 2 != fold]
                testing = [i for i in calibration if (i // 2) % 2 == fold]
                if len(training) < 16 or len(testing) < 8:
                    models.append(None)
                    continue
                m = _fit([context(i, known[i // 2][i % 2]) for i in training], [points[i] for i in training])
                mean = [sum(points[i][j] for i in training) / len(training) for j in range(4)]
                signal = sum(sum((a - b)**2 for a, b in zip(points[i], mean)) for i in testing)
                error = sum(_error(points[i], context(i, known[i // 2][i % 2]), m) for i in testing)
                models.append(m if error < .9 * signal else None)
            for col in range(50):
                left = row * 100 + 2 * col
                m = models[col % 2]
                if m is None:
                    yield (0,) * len(colors)
                else:
                    yield tuple(_error(points[left], context(left, a, b), m)
                                + _error(points[left + 1], context(left + 1, b, a), m) for a, b in colors)
