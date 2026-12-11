"""Sample a self-identifying Accu64 hue or binary grid."""

from math import exp, sqrt
from statistics import median

if __package__:
    from . import optical_neighbors
else:
    import optical_neighbors


BRIGHT = bytes(int(n >= 144) for n in range(256))
CAPACITY = {False: 1200, True: 2400}


def _edge(values, pos, threshold):
    a, b = values[pos - 1:pos + 1]
    if a == b:
        raise ValueError("Packed grid border has no contrast")
    return pos - 0.5 + (threshold - a) / (b - a)


def _geometry(luma, width, height):
    bright = luma.translate(BRIGHT)
    coverage = [bright.count(1, y * width, (y + 1) * width) for y in range(height)]
    rows = [y for y, count in enumerate(coverage) if count > width * 0.55]
    if len(rows) < 2 or rows[0] < 2:
        raise ValueError("Packed grid borders missing")
    # Fit the long horizontal borders at both ends and interpolate their edges.
    edges = []
    for y in rows[:3] + rows[-3:]:
        data = luma[y * width:(y + 1) * width]
        mask = bright[y * width:(y + 1) * width]
        left, right = mask.find(b"\1"), mask.rfind(b"\1") + 1
        if left <= 0 or right >= width:
            continue
        threshold = (median(data[left:right]) + median(data[:left] + data[right:])) / 2
        while left and data[left - 1] >= threshold:
            left -= 1
        while right < width and data[right] >= threshold:
            right += 1
        if 0 < left < right < width:
            edges.append((_edge(data, left, threshold), _edge(data, right, threshold)))
    if not edges:
        raise ValueError("Packed grid side borders missing")
    left, right = (median(edge) for edge in zip(*edges))
    start, stop = (rows[0], rows[-1] + 1)
    # Stay in the border's center and avoid the header swatches above it.
    a, b = (int(left + (right - left) * (x - 8) / 304) for x in (108, 130))

    def row_level(y):
        return median(luma[y * width + a:y * width + b])

    top_levels = [row_level(y) for y in range(start - 2, start + 1)]
    top_level = (top_levels[0] + top_levels[2]) / 2
    top = start - 2 + _edge(top_levels, 1 if top_levels[1] >= top_level else 2, top_level)
    if stop + 1 < height:
        levels = [row_level(y) for y in range(stop - 1, stop + 2)]
        level = (levels[0] + levels[2]) / 2
        bottom = stop - 1 + _edge(levels, 2 if levels[1] >= level else 1, level)
    else:
        # A capture may end on the last white line. Look near the expected
        # dividers, since binary payload rows can be almost entirely white.
        span = stop - start
        dividers = []
        for quarter in (1, 3):
            center = start + span * quarter / 4 - .5
            near = [y for y in rows if abs(y - center) <= span * .04]
            if not near:
                raise ValueError("Cropped packed grid dividers missing")
            strongest = max(coverage[y] for y in near)
            dividers.append(median(y for y in near if coverage[y] >= strongest - width * .02))
        bottom = top + (dividers[1] - dividers[0]) * 2
    sx, sy = (right - left) / 304, (bottom - top) / 208
    if not (sx >= .65 and sy >= .65 and .4 < sx / sy < 3):
        raise ValueError("Invalid packed grid dimensions")
    return left - 8 * sx, top - 22 * sy, sx, sy


def _samples(x, y, dx, dy, width, height, geometry):
    x0, y0, sx, sy = geometry
    # Floor at pixel boundaries. Several samples may land on the same input
    # pixel when the capture has approximately one line per framebuffer row.
    xs = [int(x0 + sx * (x + f * dx)) for f in (-1, 0, 1)]
    ys = [int(y0 + sy * (y + f * dy)) for f in (-1, 0, 1)]
    if xs[0] < 0 or xs[-1] >= width or ys[0] < 0 or ys[-1] >= height:
        raise ValueError("Packed grid outside the frame")
    return [yy * width + xx for yy in ys for xx in xs]


def _wide_samples(x, y, width, height, geometry):
    x0, y0, sx, sy = geometry
    # Average within the middle of one 3-pixel half. The wider horizontal
    # aperture suppresses short-period stripes without crossing its edges.
    span = max(1, round(1.8 * sx))
    left = int(x0 + sx * x + .5 * (span % 2)) - span // 2
    ys = [int(y0 + sy * (y + d)) for d in (-.29, 0, .29)]
    if left < 0 or left + span > width or ys[0] < 0 or ys[-1] >= height:
        raise ValueError("Packed grid outside the frame")
    return [yy * width + xx for yy in ys for xx in range(left, left + span)]


def unpack(planes, width, height, *, votes=None, wide=False, full=False, seed=None, carrier=None):
    """Read the header, palette, and packed bytes from planar full-range YCbCr."""
    luma, cb, cr = planes
    geometry = _geometry(luma, width, height)

    def indices(x, y, dx, dy):
        return _samples(x, y, dx, dy, width, height, geometry)

    def sample(plane, offsets):
        return sum(plane[i] for i in offsets) / len(offsets)

    header_bits = [sample(luma, indices(13 + i * 6, 19, .8, .8)) for i in range(16)]
    white = header_bits[0]
    black = header_bits[1]
    if white - black < 48:
        raise ValueError("Packed grid header preamble missing")
    word = 0
    for bit in header_bits:
        word = word << 1 | (bit >= (white + black) / 2)
    remainder = word
    for bit in range(15, 5, -1):
        if remainder & (1 << bit):
            remainder ^= 0x43 << (bit - 6)
    hue, count = bool(word & 0x800), word >> 6 & 0x1f
    prefix = word >> 12
    purple_zero = prefix == 0x8 and hue
    grouped = prefix in (0x8, 0x9) and hue
    black_zero = grouped or (prefix == 0xb and hue)
    if remainder or (prefix != 0xa and not black_zero) or not count:
        raise ValueError("Invalid packed grid header")
    if wide and (not hue or geometry[2] < 2):
        raise ValueError("Wide sampling requires an upscaled hue grid")

    if grouped:
        centers = (255.5, 190.5, 218.5, 232.5, 269.5, 153.5, 204.5, 139.5)
        aperture = 2.5
    elif black_zero:
        centers = [137 + i * 9 for i in range(8)]
        aperture = 1.2
    else:
        centers = [141 + i * 21 for i in range(8 if hue else 2)]
        aperture = 2.5

    pairs = [(i & 7, (i & 3) | ((i & 8) >> 1)) for i in range(16)] if hue else []
    if black_zero:
        pairs[0] = (8, 8)
    if purple_zero:
        pairs[2] = (0, 0)

    if seed is not None:
        if not hue or min(geometry[2:]) < 2 or len(seed) != CAPACITY[True]:
            raise ValueError("Neighbor sampling requires a full upscaled hue grid")
        payload = optical_neighbors.recover_payload(planes, width, height, geometry, centers, pairs, seed, carrier)

        def unpack_seed(data):
            offsets = [int.from_bytes(data[i:i + 2], 'big') for i in range(0, 2 * count, 2)]
            return offsets, data

        return tuple(map(unpack_seed, payload)) if carrier else unpack_seed(payload)

    swatches = [indices(x, 19, aperture, 1.5) for x in centers]
    if hue:
        refs = [tuple(sample(plane, loc) for plane in planes) for loc in swatches]
        if black_zero:
            loc = indices(19, 19, .8, .8)
            refs.append((black, sample(cb, loc), sample(cr, loc)))
        colors = []
        halves = []
        for a, b in pairs:
            left, right = refs[a], refs[b]
            halves.append((left, right))
            colors.append((left[0], right[0], (left[1] + right[1]) / 2, (left[2] + right[2]) / 2))
    else:
        threshold = sum(sample(luma, loc) for loc in swatches) / 2

    result = bytearray()
    pitch, bits = (6, 4) if hue else (3, 1)
    value = used = 0
    limit = CAPACITY[hue]
    for band in range(4):
        for row in range(24):
            y = 25 + 52 * band + 2 * row
            for col in range(300 // pitch):
                x = 11.5 + pitch * col
                if hue:
                    if wide:
                        left = _wide_samples(x, y, width, height, geometry)
                        right = _wide_samples(x + 3, y, width, height, geometry)
                    else:
                        left, right = indices(x, y, .29, .29), indices(x + 3, y, .29, .29)
                    l, r = sample(luma, left), sample(luma, right)
                    u, v = sample(cb, left + right), sample(cr, left + right)
                    symbol = min(range(16), key=lambda i: (l-colors[i][0])**2 + (r-colors[i][1])**2
                                 + 2 * ((u-colors[i][2])**2 + (v-colors[i][3])**2))
                    if votes is not None:
                        # Whole-cell chroma tolerates horizontal bleed. Separate
                        # halves retain more information in sharper captures.
                        votes.append(_hue_votes(planes, indices, sample, x, y, colors, halves))
                else:
                    symbol = sample(luma, indices(x, y, .435, .29)) >= threshold
                    if votes is not None:
                        votes.append((1 - symbol, symbol))
                value = value << bits | symbol
                used += bits
                if used == 8:
                    result.append(value)
                    used = value = 0
                    if len(result) == 2 * count:
                        offsets = [int.from_bytes(result[i:i + 2], 'big') for i in range(0, 2 * count, 2)]
                        if votes is None and not full:
                            limit = min(limit, max(offsets) + 200)
                    if len(result) >= limit:
                        return offsets, bytes(result)
    return offsets, bytes(result)


def _hue_votes(planes, indices, sample, x, y, colors, halves):
    votes = [0] * 16
    for dx in (0, .63, -.63):
        left = indices(x - dx, y, .29, .29)
        right = indices(x + 3 + dx, y, .29, .29)
        l, lu, lv = (sample(plane, left) for plane in planes)
        r, ru, rv = (sample(plane, right) for plane in planes)
        u, v = (lu + ru) / 2, (lv + rv) / 2
        luma = [(l - a)**2 + (r - b)**2 for a, b, _, _ in colors]
        mixed = [2 * ((u - c)**2 + (v - d)**2) for _, _, c, d in colors]
        split = [(lu - a[1])**2 + (lv - a[2])**2 + (ru - b[1])**2 + (rv - b[2])**2
                 for a, b in halves]
        for chroma in (mixed, split):
            for weight in (.15, .5, 1, 2):
                ranked = sorted((luma[n] + weight * chroma[n], n) for n in range(16))
                distance, best = ranked[0]
                votes[best] += 1
                for alternate, symbol in ranked[1:4]:
                    margin = (sqrt(alternate) - sqrt(distance)) / (1 + sqrt(distance))
                    votes[symbol] += .22 * exp(-3 * margin)
    return votes
