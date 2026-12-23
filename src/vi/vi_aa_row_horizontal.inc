/* Parameter 5 scores the shape at distinct beam cuts in every window.
   All cuts are relative to the checked VI Cause compare aperture. */
enum {
    VRD_H_CENTER = 402, VRD_H_PERIOD = 123, VRD_H_LEFT = -12, VRD_H_RIGHT = 12,
    VRD_MISSED_WINDOW = 0x100, VRD_EXTRA_WINDOW = 0x200, VRD_BAD_PLATEAU = 0x400,
};

static int vrd_interior_cut(unsigned mode, int window, unsigned phase)
{
    /* Use the middle of the wide AA0 train. AA1/AA2 release earlier,
       and the opening moves later relative to the nominal centers. */
    if (mode == AA0)
        return 6;
    if (mode == AA1 && window == 0 && phase == 3)
        return -1;
    if (window == 0 || (mode == AA1 && window == 1) || (phase == 0 && window < 6))
        return 0;
    return 2;
}

static unsigned vrd_grade_cut(struct accu_result *result, unsigned mode, unsigned age,
                              unsigned phase, int open_hi, unsigned clocks)
{
    const int window = ((int)age - (VRD_H_CENTER + VRD_H_LEFT)) / VRD_H_PERIOD;
    const int center = VRD_H_CENTER + window * VRD_H_PERIOD;
    const int cut = (int)age - center;

    /* Every cut of each absent AA2 window must be quiet. The left
       flank stays quiet in all modes and AA1/AA2 end before the right one. */
    if (mode == CLOSED_AA2 || (mode == AA2 && window % 2) ||
        cut == VRD_H_LEFT || (mode != AA0 && cut == VRD_H_RIGHT)) {
        accu_timing_check(result, clocks, VAW_BASELINE, VAW_BASELINE);
        if (clocks == VAW_BASELINE)
            return 0;
        return clocks > VAW_BASELINE ? VRD_EXTRA_WINDOW : VRD_BAD_PLATEAU;
    }

    const bool interior = cut == vrd_interior_cut(mode, window, phase);
    if (clocks == VAW_BASELINE && !interior)
        return 0;

    static const struct {
        int peak, release;
    } limits[] = {
        [AA0] = {75, 67},
        [AA1] = {57, 49},
        [AA2] = {60, 52},
    };
    const int peak = limits[mode].peak;
    accu_timing_check(result, clocks, VAW_BASELINE + 1, peak);
    if (clocks == VAW_BASELINE)
        return VRD_MISSED_WINDOW;

    /* The Cause compare gives a seven-clock opening interval. Date each
       stalled return using its own aperture, as in VAW1. The calibrated
       release advances about one clock per window relative to the nominal
       123-Count centers. Keep VAW1's four-clock release allowance. */
    const int release = 2 * center + limits[mode].release + window;
    const int close_hi = open_hi + (int)clocks;
    const int close_lo = close_hi - 7;
    const int miss = close_lo > release ? close_lo - release
                   : close_hi < release ? close_hi - release : 0;
    accu_timing_check(result, miss, -4, 4);
    return (int)clocks <= VAW_BASELINE || (int)clocks > peak || miss < -4 || miss > 4
        ? VRD_BAD_PLATEAU : 0;
}
