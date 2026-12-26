"""Compare the RSA1 rate prefilter with exhaustive common-epoch search."""

import unittest

from check_ri_strobe_admission import BANK, SCALE, TRAIN, WITHHELD, Visit, drift_bounds, fit, fit_models
from test_run_options import run_c


def training():
    for bank in range(2):
        for residue in range(3):
            for new in (False, True):
                offset = 5 if new else -5
                value = BANK if new == bool(bank) else 0
                yield Visit(0, 0, TRAIN, bank, offset, 0, 0, (residue * 2,), value, 0, 0, 0, 0)


class StrobeDrift(unittest.TestCase):
    def test_model_set_matches_unrestricted_search(self):
        visits = list(training())
        visits.append(Visit(1, 0, WITHHELD, 0, -10, 0, 0, (0,), 0, 0, 0, 0, 0))
        lines = (-10, -7, -4, 0, 1290, 1291, 1293, 1296)
        for drift in (-39, 0, 41):
            ordinary = [(line, line * drift - 105, line * drift + 116) for line in lines]
            expected = fit_models(ordinary, visits, range(-SCALE, SCALE + 1))
            self.assertTrue(expected)
            for first, last in ((False, False), (True, False), (False, True), (True, True)):
                limits = [(line, lo - 800000, hi + 800000)
                          if (i == 0 and first) or (i == len(lines) - 1 and last)
                          else (line, lo, hi)
                          for i, (line, lo, hi) in enumerate(ordinary)]
                with self.subTest(drift=drift, wide_first=first, wide_last=last):
                    brute = fit_models(limits, visits, range(-SCALE, SCALE + 1))
                    self.assertEqual(brute, expected)
                    self.assertEqual(fit(limits, visits), brute)

    def test_integer_boundaries_and_budget(self):
        self.assertEqual(drift_bounds([(0, 0, 0), (3, -8, -4)]), (-2, -2))
        self.assertEqual(drift_bounds([(0, 0, 0), (3, 4, 8)]), (2, 2))
        self.assertIsNone(drift_bounds([(0, 0, 0), (3, -8, -7)]))
        self.assertEqual(drift_bounds([(0, 0, 0), (1, 0, 767)]), (0, 767))
        self.assertIsNone(drift_bounds([(0, 0, 0), (1, 0, 768)]))
        self.assertIsNone(drift_bounds([(0, 0, 0), (1, SCALE + 1, SCALE + 1)]))

    def test_cartridge_drift_bounds(self):
        run_c(r'''
#include "rdram/ri_strobe_drift.h"
#include <assert.h>

static void compare(const struct rsa_clock_anchor *anchors, size_t count)
{
    int32_t expected_lo = 0, expected_hi = 0;
    unsigned feasible = 0;
    for (int32_t rate = -RSA_DRIFT_SCALE; rate <= RSA_DRIFT_SCALE; ++rate) {
        int64_t lo = INT64_MIN, hi = INT64_MAX;
        for (size_t i = 0; i < count; ++i) {
            const int64_t shift = (int64_t)anchors[i].line * rate;
            if (anchors[i].lo - shift > lo)
                lo = anchors[i].lo - shift;
            if (anchors[i].hi - shift < hi)
                hi = anchors[i].hi - shift;
        }
        if (lo <= hi) {
            if (!feasible)
                expected_lo = rate;
            expected_hi = rate;
            ++feasible;
        }
    }
    int32_t lo, hi;
    const bool fits = feasible && feasible <= RSA_FIT_CAPACITY;
    assert(rsa_drift_bounds(anchors, count, &lo, &hi) == fits);
    if (fits) {
        assert(lo == expected_lo && hi == expected_hi);
        assert(hi - lo + 1 == (int32_t)feasible);
    }
}

int main(void)
{
    struct rsa_clock_anchor small[] = {{0, 0, 0}, {3, -8, -4}};
    compare(small, 2);
    small[1] = (struct rsa_clock_anchor){3, 4, 8};
    compare(small, 2);
    small[1] = (struct rsa_clock_anchor){3, -8, -7};
    compare(small, 2);
    small[1] = (struct rsa_clock_anchor){1, 0, 767};
    compare(small, 2);
    small[1].hi = 768;
    compare(small, 2);
    small[0] = (struct rsa_clock_anchor){0, INT32_MIN, INT32_MIN};
    small[1] = (struct rsa_clock_anchor){1, INT32_MAX, INT32_MAX};
    compare(small, 2);
    for (int32_t rate = -143; rate <= 153; rate += 37) {
        struct rsa_clock_anchor anchors[] = {
            {-9, -9 * rate, -9 * rate + 203},
            {-7, -7 * rate - 101, -7 * rate + 237},
            {-4, -4 * rate - 205, -4 * rate + 157},
            {0, -121, 185},
            {1280, 1280 * rate - 161, 1280 * rate + 314},
            {1281, 1281 * rate - 211, 1281 * rate + 178},
            {1283, 1283 * rate - 180, 1283 * rate + 149},
            {1286, 1286 * rate - 91, 1286 * rate + 247},
        };
        compare(anchors, 8);
        anchors[0].lo -= 800000;
        anchors[0].hi += 800000;
        compare(anchors, 8);
        anchors[7].lo -= 800000;
        anchors[7].hi += 800000;
        compare(anchors, 8);
    }
    return 0;
}
''', [])
