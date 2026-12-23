#include "rsp_mi_store_layout.h"

enum { MIS_ID = 2682, MIS_MAGIC = 0x4d495331 }; /* MIS1 */
enum {
    MIS2_MAGIC = 0x4d495332, MIS2_FORWARD = 3, MIS2_REVERSE = 4,
    MIS2_SIGNAL_STEPS = 15, MIS2_SIGNAL_FIRST = -7,
    MIS2_FIRST_SLOT = 25, MIS2_SLOTS = 2, MIS2_DMEM_STEPS = 25, MIS2_DMEM_CUT = 56,
    MIS2_PER_PHASE = 2 * (MIS2_SIGNAL_STEPS + 1) + MIS2_SLOTS * MIS2_DMEM_STEPS,
    MIS2_ROWS = PHASES * MIS2_PER_PHASE,
};
enum mis_target { MIS_VERSION, MIS_INTR, MIS_VI_WIDTH, MIS_SAMPLE };
enum mis_arm { MIS_ISOLATED, MIS_SHAM, MIS_SIGNAL, MIS_INERT, MIS_CALIBRATE, MIS_CLEAR };
static const struct mis_case { uint8_t target, cut; } mis_cases[] = {
    {MIS_VERSION, 0}, {MIS_VERSION, 1}, {MIS_VERSION, 2}, {MIS_VERSION, 4}, {MIS_VERSION, 8},
    {MIS_VERSION, 12}, {MIS_VERSION, 18}, {MIS_VERSION, 24}, {MIS_VERSION, 30}, {MIS_VERSION, 36},
    {MIS_VERSION, 48}, {MIS_VERSION, 60},
    {MIS_INTR, 0}, {MIS_INTR, 18}, {MIS_INTR, 36}, {MIS_INTR, 60},
    {MIS_VI_WIDTH, 0}, {MIS_VI_WIDTH, 18}, {MIS_VI_WIDTH, 36}, {MIS_VI_WIDTH, 60},
};
static const unsigned mis_anchors[] = {22, 26, 30, 34};
static const unsigned mis_cal_cuts[] = {0, 12, 24, 36, 48, 60};
enum {
    MIS_CASES = sizeof mis_cases / sizeof *mis_cases, MIS_ANCHORS = sizeof mis_anchors / sizeof *mis_anchors,
    MIS_CAL_CUTS = sizeof mis_cal_cuts / sizeof *mis_cal_cuts,
    MIS_ROWS = PHASES * (MIS_CASES * 5 + 6 + MIS_ANCHORS * MIS_CAL_CUTS), MIS_DEFAULT = 264,
    MIS_BITS = (PSO_SAMPLE_COUNT + 31) / 32, MIS_NOMINAL_READ = 224,
    MIS_RI_BANK = 1u << 16, MIS_ANCHOR_MAX_AGE = 160, MIS_ANCHOR_POLL_MAX = 128,
    MIS_WINDOW_MAX = 1400, MIS_BAD_REFRESH = 64,
};

struct mis_clock { struct clock common; uint32_t opened, issued, value, ri_edge[3]; };
struct mis_row {
    uint32_t phase, target, cut, prefix, arm, sample, flags, edge, first_bad, bad_value;
    uint32_t before_sp, after_sp, before_mi, after_mi, begin, end, guard[3], samples[MIS_BITS];
    struct mis_clock clock;
};
struct mis2_row { struct mis_row base; int32_t adjustment; uint32_t settled; };
struct mis_report {
    uint32_t magic, version, stride, count, expected, flags, profile, elapsed;
    uint32_t code, release, prefix, signal, probe, imem, dmem, samples;
    union {
        struct mis_row rows[MIS_ROWS];
        struct mis2_row edge_rows[MIS2_ROWS];
    };
};
#define MIS_REPORT (*(struct mis_report *)ACCU_SCRATCH(probe_packet))
#define MIS_LIVE (*(struct mis_clock *)ACCU_SCRATCH(cop1_zero_live))
_Static_assert(offsetof(struct mis_clock, opened) == MIS_OPEN && offsetof(struct mis_clock, issued) == MIS_ISSUE &&
               offsetof(struct mis_clock, value) == MIS_VALUE && offsetof(struct mis_clock, ri_edge) == MIS_RI_EDGE &&
               sizeof MIS_LIVE <= ACCU_cop1_zero_live_BYTES && sizeof(struct mis_row) == 168 &&
               sizeof(struct mis2_row) == 176 && MIS2_DMEM_CUT > 2 && MIS2_DMEM_CUT <= MIS_CUT_MAX &&
               offsetof(struct mis_report, rows) == 64 && sizeof MIS_REPORT <= ACCU_probe_packet_BYTES &&
               ACCU_refresh_field_code_OFFSET + MIS_CODE_BYTES <= ACCU_mult_div_code_OFFSET,
               "MIS1 copied worker, live state and packet layout");

extern const uint32_t pso_signal_value[], pso_warm_end[], pso_cpu_runway[], pso_hot_branch[], pso_hot[];
extern const uint32_t mis_tail[], mis_tail_end[], mis_anchor[], mis_anchor_jump[], mis_anchor_end[];

static bool mis_signals(const struct mis_row *r)
{
    return r->arm == MIS_SIGNAL || r->arm == MIS_SHAM;
}

static unsigned mis_target_address(const struct mis_row *r)
{
    switch (r->target) {
    case MIS_VERSION: return 0xa4300004u;
    case MIS_INTR: return 0xa4300008u;
    case MIS_VI_WIDTH: return 0xa4400008u;
    default: return 0xa4000000u + PSO_SAMPLES + 4 * r->sample;
    }
}

static uint32_t mis_jump(unsigned from, unsigned to)
{
    return 0x10000000u | ((to - from - 1) & 0xffffu);
}

static void mis_install(const struct mis_row *r, int runway_adjustment, bool fine)
{
    /* Copy PSO1 through the original SET_SIG0 slot. Every matched arm
       keeps the release, prefix and signal PCs and the warm footprint. */
    uint32_t image[MIS_CODE_BYTES / 4] = {0};
    const unsigned signal = pso_signal - pso_cpu;
    const unsigned probe = signal + 1 + r->cut;
    const unsigned tail = signal + 1 + MIS_PROBE_WORDS;
    const unsigned anchor = tail + (mis_tail_end - mis_tail);
    memcpy(image, pso_cpu, (signal + 1) * sizeof *image);
    memcpy(image + tail, mis_tail, (mis_tail_end - mis_tail) * sizeof *image);
    memcpy(image + anchor, mis_anchor, (mis_anchor_end - mis_anchor) * sizeof *image);
    image[pso_warm_end - pso_cpu] = (image[pso_warm_end - pso_cpu] & 0xffff0000u) | MIS_CODE_BYTES;
    image[pso_hot_branch - pso_cpu] = mis_jump(pso_hot_branch - pso_cpu, anchor);
    const unsigned leave_anchor = anchor + (mis_anchor_jump - mis_anchor);
    image[leave_anchor] = mis_jump(leave_anchor, pso_hot - pso_cpu);
    if (r->prefix) {
        image[signal - 2] = *pso_vi_store;
        image[signal - 1] = *pso_vi_store;
    }
    if (r->arm == MIS_INERT)
        image[pso_signal_value - pso_cpu] &= 0xffff0000u; /* Inert SP_STATUS write. */
    if (r->arm == MIS_ISOLATED || r->arm == MIS_CALIBRATE || r->arm == MIS_CLEAR)
        image[signal] = 0;
    if (fine) {
        /* Eight three-clock countdown trips plus the initializer and
           taken branch/delay slot consume 27 clocks (VR4300 UM §4.9).
           Vary the skipped NOPs to move release-to-probe by one clock
           without moving either MMIO PC or the prewarmed code range. */
        const unsigned runway = pso_cpu_runway - pso_cpu;
        image[runway] = 0x24070008u;     /* ADDIU a3, zero, 8. */
        image[runway + 1] = 0x24e7ffffu; /* ADDIU a3, a3, -1. */
        image[runway + 2] = 0x14e0fffeu; /* BNE a3, zero, runway + 1. */
        image[runway + 4] = mis_jump(runway + 4, runway + (unsigned)(27 - runway_adjustment));
    } else if (runway_adjustment <= -2) {
        const unsigned runway = pso_cpu_runway - pso_cpu;
        image[runway] = mis_jump(runway, runway - runway_adjustment);
    } else if (runway_adjustment > 0) {
        /* Lengthen the calibration runway with a register-only loop.
           Four replaced NOPs take 1 + 3 * iterations clocks. */
        const unsigned runway = pso_cpu_runway - pso_cpu;
        const unsigned iterations = 1 + (runway_adjustment + 2) / 3;
        image[runway] = 0x24070000u | iterations; /* ADDIU a3, zero, iterations. */
        image[runway + 1] = 0x24e7ffffu;         /* ADDIU a3, a3, -1. */
        image[runway + 2] = 0x14e0fffeu;         /* BNE a3, zero, runway + 1. */
    }

    /* The adjacent LW uses the real next instruction slot. Its opening
       is witnessed in the matched sham, which stamps at that same PC.
       Later cuts have room for a Count stamp just before the read. */
    const bool sham = r->arm == MIS_SHAM || r->arm == MIS_CLEAR;
    if (fine && r->arm == MIS_CALIBRATE) {
        /* Back-to-back Count reads identify the half at the single
           following LW. Both stamps and the consumed word stay live. */
        image[probe - 2] = 0x40044800u; /* MFC0 a0, Count. */
        image[probe - 1] = 0x40064800u; /* MFC0 a2, Count. */
    } else if (r->cut >= 2) {
        image[signal + 1] = 0x40064800u; /* MFC0 a2, Count after the store. */
    }
    if (r->cut && !(fine && r->arm == MIS_CALIBRATE))
        image[probe - 1] = 0x40044800u; /* MFC0 a0, Count before the read. */
    image[probe] = sham ? (r->cut ? 0 : 0x40044800u) : 0x8e620000u; /* LW v0, 0(s3). */
    image[probe + 1] = sham ? 0 : 0x00401025u; /* Wait for v0. */
    image[probe + 2] = mis_jump(probe + 2, tail);
    image[probe + 3] = 0x400f4800u; /* MFC0 t7, Count before the closing triplet. */
    accu_install_code((void *)(uintptr_t)PSO_CODE, image, sizeof image);
}

static int mis_close(const struct mis_row *r)
{
    /* Count ticks at half the CPU rate. Three-clock spacing in each
       triplet recovers the half-clock at its first sample. */
    const uint32_t *const c = r->clock.common.stamp;
    return 2 * (int)(c[7] - c[2]) + (int)(c[8] - c[7]) - (int)(c[1] - c[0]);
}

static int mis_open_lo(const struct mis_row *r)
{
    const uint32_t *const c = r->clock.common.stamp;
    return 2 * (int)(r->clock.opened - c[2]) - (int)(c[1] - c[0] - 1) + (r->cut ? 1 : 0);
}

static int mis_prefix_age(const struct mis_row *r)
{
    const uint32_t *const c = r->clock.common.stamp;
    return 2 * (int)(c[6] - c[2]) + (int)(c[5] - c[4]) - (int)(c[1] - c[0]);
}

static int mis_issue_after_prefix(const struct mis_row *r)
{
    const uint32_t *const c = r->clock.common.stamp;
    return 2 * (int)(r->clock.issued - c[6]) - (int)(c[5] - c[4] - 1);
}

static void mis_read_samples(struct mis_row *r, uint32_t other)
{
    r->edge = r->first_bad = SAMPLES;
    for (unsigned i = 0; i < SAMPLES; ++i) {
        const uint32_t value = dmem[PSO_SAMPLES / 4 + i];
        const bool seen = !!(value & SP_STATUS_SIG0);
        if (seen) {
            if (r->edge == SAMPLES)
                r->edge = i;
            r->samples[i / 32] |= 1u << (i % 32);
        }
        if ((value & (CHECK_BITS & ~SP_STATUS_SIG0)) != other ||
            (seen && !mis_signals(r)) || (!seen && r->edge < i)) {
            if (r->first_bad == SAMPLES) {
                r->first_bad = i;
                r->bad_value = value;
            }
            r->flags |= BAD_SAMPLE;
        }
    }
    if (mis_signals(r) && (!r->edge || r->edge == SAMPLES))
        r->flags |= BAD_SAMPLE;
}

static void mis_visit(struct mis_row *r, int runway_adjustment, bool fine)
{
    *sp_status = STOP;
    *pc = PSO_IMEM;
    dmem[PSO_BEGIN / 4] = dmem[PSO_END / 4] = SENTINEL;
    dmem[PSO_BEGIN / 4 - 2] = dmem[PSO_SAMPLES / 4 - 1] = SENTINEL;
    dmem[PSO_SAMPLES / 4 + SAMPLES] = ~SENTINEL;
    for (unsigned i = 0; i < SAMPLES; ++i)
        dmem[PSO_SAMPLES / 4 + i] = SENTINEL;
    mis_install(r, runway_adjustment, fine);
    MIS_LIVE = (struct mis_clock){.common = {.phase = r->phase, .ram = mis_target_address(r)}};
    sync_bus();

    /* Sample device state outside the copied worker. Its prologue has
       loaded the probe address and warmed all of the I-cache lines by
       the phase gate. Between release and return, stamps stay in registers. */
    const struct state before = state();
    r->before_sp = before.sp;
    r->before_mi = before.mi;
    if (!quiet(&before) || (before.sp & (CHECK_BITS & (~SIGNAL_BITS | SP_STATUS_SIG0))) != SP_STATUS_HALTED ||
        sp[5] || sp[6]) {
        r->flags = BAD_SETUP;
        return;
    }
    ((void (*)(struct mis_clock *))(uintptr_t)PSO_CODE)(&MIS_LIVE);
    r->clock = MIS_LIVE;
    const struct state after = state();
    r->after_sp = after.sp;
    r->after_mi = after.mi;

    const uint32_t other = before.sp & (SIGNAL_BITS & ~SP_STATUS_SIG0);
    const unsigned terminal = other | SP_STATUS_HALTED | SP_STATUS_BROKE | (mis_signals(r) ? SP_STATUS_SIG0 : 0);
    r->begin = dmem[PSO_BEGIN / 4];
    r->end = dmem[PSO_END / 4];
    r->guard[0] = dmem[PSO_BEGIN / 4 - 2];
    r->guard[1] = dmem[PSO_SAMPLES / 4 - 1];
    r->guard[2] = dmem[PSO_SAMPLES / 4 + SAMPLES];
    if ((after.sp & CHECK_BITS) != terminal || r->begin != PSO_BEGIN_WORD || r->end != PSO_END_WORD)
        r->flags |= BAD_COMPLETION;
    if (!quiet(&after) || before.mi != after.mi)
        r->flags |= BAD_DEVICE;
    if (r->guard[0] != SENTINEL || r->guard[1] != SENTINEL || r->guard[2] != ~SENTINEL)
        r->flags |= BAD_DATA;
    mis_read_samples(r, other);

    const uint32_t *const edge = r->clock.ri_edge;
    const uint32_t launch_age = r->clock.common.stamp[2] - edge[1];
    /* Stock NTSC blanking gives about 2979 Count between BANK edges.
       Bound the scored window well inside that interval. Endpoint parity
       confirms the sampled bank, while elapsed Count bounds the aperture. */
    if (edge[1] - edge[0] > MIS_ANCHOR_POLL_MAX || launch_age < MIS_ANCHOR_SETTLE ||
        launch_age > MIS_ANCHOR_MAX_AGE || r->clock.common.stamp[10] - edge[1] > MIS_WINDOW_MAX ||
        ((before.ri ^ edge[2]) & ~MIS_RI_BANK) || after.ri != edge[2])
        r->flags |= MIS_BAD_REFRESH;
    if (!sample_clock_valid(&r->clock.common, r->phase) ||
        (r->cut && (mis_open_lo(r) <= 0 || mis_open_lo(r) >= mis_close(r))))
        r->flags |= BAD_CLOCK;
    const uint32_t expected = r->target == MIS_VERSION ? 0x02020102 : r->target == MIS_INTR ? before.mi :
                              r->target == MIS_VI_WIDTH ? PSO_WIDTH : other;
    if (r->target == MIS_SAMPLE) {
        if (r->clock.value != SENTINEL && (r->clock.value & CHECK_BITS) != expected)
            r->flags |= BAD_DATA;
    } else if (r->arm != MIS_SHAM && r->arm != MIS_CLEAR && r->clock.value != expected) {
        r->flags |= BAD_DATA;
    }
    if (!(after.sp & SP_STATUS_HALTED)) {
        *sp_status = STOP;
        sync_bus();
    }
}

static const struct mis_row *mis_add(struct mis_report *p, unsigned phase, unsigned target, unsigned cut,
                                     unsigned prefix, unsigned arm, unsigned sample, int runway_adjustment)
{
    struct mis_row *const r = &p->rows[p->count++];
    *r = (struct mis_row){.phase = phase, .target = target, .cut = cut, .prefix = prefix,
                         .arm = arm, .sample = sample};
    mis_visit(r, runway_adjustment, false);
    p->flags |= r->flags;
    return r;
}

static void mis_phase(struct mis_report *p, unsigned phase, bool full, bool reverse)
{
    const bool secondary = phase == 0 || phase == 1 || phase == 4;
    for (unsigned i = 0; i < MIS_CASES && !p->flags; ++i) {
        const struct mis_case c = mis_cases[reverse ? MIS_CASES - 1 - i : i];
        const bool compact = c.target == MIS_VERSION ?
            c.cut == 0 || c.cut == 4 || c.cut == 18 || c.cut == 24 || c.cut == 36 || c.cut == 60 :
            secondary && (c.cut == 0 || c.cut == 60);
        if (!full && !compact)
            continue;
        mis_add(p, phase, c.target, c.cut, 0, MIS_ISOLATED, 0, 0);
        for (unsigned prefix = 0; prefix < 2 && !p->flags; ++prefix) {
            mis_add(p, phase, c.target, c.cut, prefix, MIS_SHAM, 0, 0);
            if (!p->flags)
                mis_add(p, phase, c.target, c.cut, prefix, MIS_SIGNAL, 0, 0);
        }
    }
    if (!full && !secondary)
        return;
    for (unsigned j = 0; j < 3 && !p->flags; ++j) {
        const unsigned cut = j == 0 ? 0 : j == 1 ? 18 : MIS_CUT_MAX;
        if (full || j != 1)
            for (unsigned prefix = 0; prefix < 2 && !p->flags; ++prefix)
                mis_add(p, phase, MIS_VERSION, cut, prefix, MIS_INERT, 0, 0);
    }
    for (unsigned j = 0; j < MIS_ANCHORS && !p->flags; ++j) {
        if (!full && !(j & 1))
            continue;
        bool empty = false, written = false;
        for (unsigned k = 0; k < MIS_CAL_CUTS && !p->flags; ++k) {
            if (!full && k != 0 && k != MIS_CAL_CUTS - 1)
                continue;
            /* Sample one DMEM word in a separate, signal-free arm. Move
               the CPU read relative to the same CLEAR_HALT at the same PC. */
            const unsigned sample = mis_anchors[j], age = 6 * sample + mis_cal_cuts[k];
            const struct mis_row *const r = mis_add(p, phase, MIS_SAMPLE, MIS_CUT_MAX, 0, MIS_CALIBRATE,
                                                     sample, (int)age - MIS_NOMINAL_READ);
            empty |= r->clock.value == SENTINEL;
            written |= r->clock.value != SENTINEL;
        }
        if (!empty || !written)
            p->flags |= BAD_CLOCK;
    }
}

static unsigned mis_inert_slot(unsigned cut)
{
    return cut == 0 ? 0 : cut == MIS_CUT_MAX ? 2 : 1;
}

static void mis_score(const struct mis_report *p)
{
    const struct mis_row *signaled[PHASES][3][2] = {0};
    /* CPU clocks and RSP sample indices remain distinct in the packet.
       The common row compares margins in normalized ppm. */
    accu_timing_relative();
    for (unsigned i = 0; i < p->count;) {
        const struct mis_row *const base = &p->rows[i];
        if (base->arm == MIS_CALIBRATE) {
            ++i;
            continue;
        }
        if (base->arm == MIS_INERT) {
            const struct mis_row *const paired = signaled[base->phase][mis_inert_slot(base->cut)][base->prefix];
            accu_timing_in_range(mis_prefix_age(base), 155, 155);
            if (base->cut >= 2)
                accu_timing_in_range(mis_issue_after_prefix(base), 9, 10);
            accu_timing_in_range(mis_close(base) - mis_close(paired), -2, 2);
            ++i;
            continue;
        }

        const struct mis_row *const sham[2] = {base + 1, base + 3};
        const struct mis_row *const signal[2] = {base + 2, base + 4};
        const int base_open = base->cut ? mis_open_lo(base) : mis_prefix_age(base) + 10;
        const bool external = base->target == MIS_VI_WIDTH;
        accu_timing_in_range(mis_prefix_age(base), 155, 155);
        accu_timing_in_range(mis_close(base) - base_open, external ? 23 : 13, external ? 29 : 18);
        accu_timing_in_range(sham[0]->edge, 25, 27);
        accu_timing_in_range((int)sham[1]->edge - (int)sham[0]->edge, 3, 4);

        for (unsigned prefix = 0; prefix < 2; ++prefix) {
            const struct mis_row *const r = signal[prefix];
            const int open = mis_open_lo(base->cut ? r : sham[prefix]);
            accu_timing_in_range(mis_prefix_age(sham[prefix]), 155, 155);
            accu_timing_in_range(mis_prefix_age(r), 155, 155);
            accu_timing_in_range(open - base_open, -1, 1);
            if (base->cut >= 2) {
                accu_timing_in_range(mis_issue_after_prefix(r), 9, 10);
                accu_timing_in_range(mis_issue_after_prefix(sham[prefix]), 9, 10);
            }

            /* The early penalty tapers with the cut and is gone in the
               drained control. At cut zero the matched sham supplies
               the opening. Compare the closing stamps at fixed PCs. */
            const int low = (external ? 3 : 7) + (prefix ? 19 : 0) - (int)base->cut;
            const int high = (external ? 7 : 11) + (prefix ? 19 : 0) - (int)base->cut;
            accu_timing_in_range(mis_close(r) - mis_close(base), low > 0 ? low : -1, high > 1 ? high : 1);
            accu_timing_in_range((int)r->edge - (int)sham[prefix]->edge, 0, 0);
            if (base->target == MIS_VERSION && (base->cut == 0 || base->cut == 18 || base->cut == MIS_CUT_MAX))
                signaled[r->phase][mis_inert_slot(r->cut)][prefix] = r;
        }
        i += 5;
    }
}

#include "rsp_signal_sample_phase.inc"

static void mis_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct mis_report *const p = &MIS_REPORT;
    const unsigned profile = accu_test_argument();
    const bool fine = profile >= MIS2_FORWARD, full = profile != 0;
    const bool reverse = profile == 2 || profile == MIS2_REVERSE;
    memset(p, 0, offsetof(struct mis_report, rows));
    p->magic = fine ? MIS2_MAGIC : MIS_MAGIC;
    p->version = fine ? 3 : 2;
    p->stride = fine ? sizeof(struct mis2_row) : sizeof(struct mis_row);
    p->profile = profile;
    p->expected = fine ? MIS2_ROWS : full ? MIS_ROWS : MIS_DEFAULT;
    p->elapsed = TICKS_READ();
    p->code = PSO_CODE;
    p->release = PSO_CODE + 4 * (pso_release - pso_cpu);
    p->prefix = PSO_CODE + 4 * (pso_prefix - pso_cpu);
    p->signal = PSO_CODE + 4 * (pso_signal - pso_cpu);
    p->probe = p->signal + 4 * (fine ? MIS2_DMEM_CUT + 1 : 1);
    p->imem = PSO_IMEM;
    p->dmem = PSO_SAMPLES;
    p->samples = SAMPLES;
    const size_t words = (pso_signal - pso_cpu) + 1 + MIS_PROBE_WORDS + (mis_tail_end - mis_tail) +
                         (mis_anchor_end - mis_anchor);
    const size_t rsp_words = pso_rsp_end - pso_rsp;
    if (words * 4 > MIS_CODE_BYTES || PSO_IMEM + 4 * rsp_words > 4096 || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
    } else {
        vi[2] = PSO_WIDTH;
        for (unsigned i = 0; i < rsp_words; ++i)
            imem[PSO_IMEM / 4 + i] = pso_rsp[i];
        sync_bus();
        if (fine)
            mis2_sweep(p, reverse);
        else
            for (unsigned i = 0; i < PHASES && !p->flags; ++i)
                mis_phase(p, reverse ? PHASES - 1 - i : i, full, reverse);
    }
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        if (fine) {
            mis2_score(p);
            if (p->flags)
                accu_exact(result, p->flags, 0);
        } else {
            mis_score(p);
        }
    }
    accu_probe_capture(MIS_ID, p, offsetof(struct mis_report, rows) + p->count * p->stride);
}

static const struct accu_parameter_range mis_ranges[] = {
    {1, 2, 1, "Full sweep, forward or reverse"},
    {MIS2_FORWARD, MIS2_REVERSE, 1, "Single-clock signal and DMEM sweep, forward or reverse"},
};
static const struct accu_parameters mis_parameters = {
    .ranges = mis_ranges, .range_count = sizeof mis_ranges / sizeof *mis_ranges,
};
const struct accu_test_meta accu_mis_meta = {.parameters = &mis_parameters};

#undef MIS_REPORT
#undef MIS_LIVE
