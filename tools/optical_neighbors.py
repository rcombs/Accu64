"""Estimate the colors of packed hue cells with bleeding from their neighbors."""

from itertools import product


def _box(planes, width, height, geometry, x, y, across, down):
    x0, y0, sx, sy = geometry
    nx, ny = max(1, round(across * sx)), max(1, round(down * sy))
    left = int(x0 + sx * x + .5 * (nx % 2)) - nx // 2
    top = int(y0 + sy * y + .5 * (ny % 2)) - ny // 2
    if left < 0 or top < 0 or left + nx > width or top + ny > height:
        raise ValueError("Packed grid outside the frame")
    spans = [((top + row) * width + left, (top + row) * width + left + nx) for row in range(ny)]
    return tuple(sum(sum(plane[a:b]) for a, b in spans) / (nx * ny) for plane in planes)


def _blended_colors(refs, fraction):
    # Chroma spills farther than luma. True palette colors come from the
    # current frame's swatches, while these fractions model the sample aperture.
    weights = (.15 * fraction, .50 * fraction, .50 * fraction)
    return [[tuple(x + w * (y - x) for x, y, w in zip(own, other, weights, strict=True))
             for other in refs] for own in refs]


def _distance(a, b):
    return (a[0] - b[0])**2 + 2 * ((a[1] - b[1])**2 + (a[2] - b[2])**2)


def recover_payload(planes, width, height, geometry, centers, colors, seed, carrier=None):
    """Decode one frame using separate samples near each half-cell edge."""
    def sample(x, y, across, down):
        return _box(planes, width, height, geometry, x, y, across, down)

    refs = [sample(x, 19, 2.1, 1.25) for x in centers]
    black = len(refs)
    refs.append(sample(19, 19, 2.1, 1.25))
    seed_colors = [colors[i] for byte in seed for i in (byte >> 4, byte & 15)]
    horizontal = _blended_colors(refs, .65)
    vertical = _blended_colors(refs, 1)
    background = (black, black)
    strengths = (2, 8) if carrier else (0,)
    extras = iter(carrier.scores(refs, colors, seed_colors)) if carrier else iter(())
    results = [bytearray() for _ in strengths]
    for band, row, col in product(range(4), range(24), range(50)):
        index = (band * 24 + row) * 50 + col
        left = seed_colors[index - 1] if col else background
        right = seed_colors[index + 1] if col < 49 else background
        top = seed_colors[index - 50] if row else background
        bottom = seed_colors[index + 50] if row < 23 else background
        x, y = 11.5 + 6 * col, 25 + 52 * band + 2 * row
        left_costs, left_inner = _half_costs(sample, x, y, -1, (left[1], top[0], bottom[0]),
                                           refs, horizontal, vertical)
        right_costs, right_inner = _half_costs(sample, x + 3, y, 1, (right[0], top[1], bottom[1]),
                                             refs, horizontal, vertical)
        costs = [_pair_cost(pair, left_costs, right_costs, left_inner, right_inner, horizontal) for pair in colors]
        extra = next(extras, None)
        for strength, target in zip(strengths, results, strict=True):
            if extra is None:
                symbol = min(range(16), key=costs.__getitem__)
            else:
                symbol = min(range(16), key=lambda i: costs[i] + strength * extra[i])
            if index % 2:
                target[-1] |= symbol
            else:
                target.append(symbol << 4)
    return tuple(map(bytes, results)) if carrier else bytes(results[0])


def _half_costs(sample, x, y, side, neighbors, refs, horizontal, vertical):
    center = sample(x, y, 1.8, .75)
    outside = sample(x + side * .77, y, 1.15, .75)
    inside = sample(x - side * .77, y, 1.15, .75)
    upper = sample(x, y - .58, 1.8, .50)
    lower = sample(x, y + .58, 1.8, .50)
    outer, top, bottom = neighbors
    costs = [.6 * _distance(center, ref) + _distance(outside, horizontal[i][outer])
             + _distance(upper, vertical[i][top]) + _distance(lower, vertical[i][bottom])
             for i, ref in enumerate(refs)]
    return costs, inside


def _pair_cost(pair, left_costs, right_costs, left_inner, right_inner, horizontal):
    l, r = pair
    return (left_costs[l] + right_costs[r] + _distance(left_inner, horizontal[l][r])
            + _distance(right_inner, horizontal[r][l]))
