"""Per-visit RAM service at the calibrated RRA1 and RMB1 addresses.

All age and service arithmetic uses half CPU clocks. Intervals are half-open.
The register and successor apertures are translations of the same observation.
"""

PHASE_CORRECTION = (0, -1, 1)
RCP_SLOT = 3
REFRESH_GROUP_BITS = (0xaa00, 0x5500)  # Indexed by the BANK bit after refresh.
# The original RRA1/RMB1 recordings used a dirty group-2 trace page.
# Their packets did not capture the mask at the timed opportunity.
LEGACY_TRACE_DIRTY = 0x0400
RI_ARMS = ("RI_REFRESH", "RI_SELECT", "RI_BANK_STATUS")
VI_ARM = "VI_CONTROL"


def refresh_hold(new_bank, dirty_mask):
    """Return the observed RAM hold in RCP clocks for this dirty mask."""
    return 56 if dirty_mask & REFRESH_GROUP_BITS[new_bank] else 54


def skipped_slots(clocks, phase, base):
    """Invert ceil((base + 3 * slots - correction) / 2), including parity."""
    slots, remainder = divmod(2 * clocks + PHASE_CORRECTION[phase % 3] - base, RCP_SLOT)
    return slots if slots >= 0 and remainder != 2 else None


def age_windows(hold, slots):
    """Return the ages of a single RAM issue that yield the observed slot count."""
    if slots == 0:
        return [(None, 0), (RCP_SLOT * hold, None)]
    if not 0 < slots <= hold:
        return []
    start = RCP_SLOT * (hold - slots)
    return [(start, start + RCP_SLOT)]


def covered_width(age, windows):
    """Measure the intersection with disjoint allowed windows."""
    lo, hi = age
    covered = 0
    for start, end in windows:
        a = lo if start is None else max(lo, start)
        b = hi if end is None else min(hi, end)
        covered += max(0, b - a)
    return covered


def verdict(age, covered):
    if age[0] >= age[1]:
        raise ValueError("Empty RAM opportunity interval")
    if not covered:
        return "contradiction"
    return "contained" if covered == age[1] - age[0] else "ambiguous"


def single_access(age, new_bank, slots, *, dirty_mask=LEGACY_TRACE_DIRTY):
    return verdict(age, covered_width(age, age_windows(refresh_hold(new_bank, dirty_mask), slots)))


def register_regions(arm):
    """Split corrected register age where a predecessor changes RAM admission."""
    if arm not in RI_ARMS and arm != VI_ARM:
        yield None, None, 0, False
        return

    yield None, -18, 0, False
    for slot in range(-6, -3):
        yield RCP_SLOT * slot, RCP_SLOT * (slot + 1), slot + 7, False
    if arm in RI_ARMS:
        yield -9, 0, 0, True
    else:
        for slot in range(-3, 0):
            yield RCP_SLOT * slot, RCP_SLOT * (slot + 1), slot + 3, False
    yield 0, None, 0, False


def successor_access(age, arm, new_bank, gap, reg_phase, ram_phase, retained, slots,
                     *, dirty_mask=LEGACY_TRACE_DIRTY):
    """Check BANK and RAM against one register age. A sham successor has no RAM slots."""
    hold = refresh_hold(new_bank, dirty_mask)
    shift = PHASE_CORRECTION[reg_phase % 3] + 2 * gap - PHASE_CORRECTION[ram_phase % 3]
    lo, hi = age
    covered = 0
    for start, end, extension, suppressed in register_regions(arm):
        a = lo if start is None else max(lo, start)
        b = hi if end is None else min(hi, end)
        if a >= b or retained != suppressed:
            continue
        if slots is None or suppressed:
            if slots is None or slots == 0:
                covered += b - a
            continue
        covered += covered_width((a + shift, b + shift), age_windows(hold + extension, slots))
    return verdict(age, covered)
