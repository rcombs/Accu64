#include "vi_posted_ifetch_layout.h"

enum {
    VIF_ID = 2469, VIF_MAGIC = 0x56494631, /* VIF1 */
    VIF_FULL = 1, VIF_SPACING = 2, VIF_PHASES = 6, VIF_COMPACT_PHASES = 2,
    VIF_TRAINS = 4, VIF_PLANS = 1 + 2 * VIF_TRAINS,
    VIF_SINGLE_FIRST = 1, VIF_TRAIN_FIRST = VIF_SINGLE_FIRST + VIF_GAP + 1,
    VIF_LAST_FIRST = VIF_TRAIN_FIRST + VIF_GAP + 1,
    VIF_SPACING_PLANS = VIF_LAST_FIRST + VIF_GAP,
    VIF_ROWS = PASSES * VIF_PHASES * VIF_SPACING_PLANS * 2,
};

struct vif_work {
    uint32_t phase, invalidate, ri[4], beam[2], stamp[10], pre[3], post[3], control;
};
struct vif_row {
    uint32_t visit, plan, words, gap, cold, flags;
    uint32_t mi_before, mi_after, cause_before, cause_after;
    struct vif_work work;
};
struct vif_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, full;
    uint32_t entry, boundary, next, read, age, irq_mask, cpu_status;
    uint32_t saved[14], live[14], restored[14];
    struct mpt_state before, after;
    struct vif_row rows[];
};

#define VIF_LIVE (*(struct vif_work *)ACCU_SCRATCH(cop1_zero_live))
#define VIF_REPORT (*(struct vif_packet *)ACCU_SCRATCH(probe_packet))
#define VIF_TEXT __attribute__((section(".text.accu64.after_scopes.final.6.vi_posted_ifetch")))

_Static_assert(sizeof VIF_LIVE == VIF_WORK_BYTES && sizeof VIF_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct vif_work, stamp) == VIF_STAMP && offsetof(struct vif_work, pre) == VIF_PRE_TAGS &&
               offsetof(struct vif_work, post) == VIF_POST_TAGS && offsetof(struct vif_work, control) == VIF_CONTROL &&
               sizeof(struct vif_row) == 140 && offsetof(struct vif_packet, rows) == 324 &&
               sizeof VIF_REPORT + VIF_ROWS * sizeof(struct vif_row) <= ACCU_probe_packet_BYTES,
               "VIF1 packet and worker layout");
_Static_assert(VIF_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               VIF_OPEN_OFF + (9 + 6 + VIF_GAP) * 4 <= VIF_NEXT_OFF - 4 &&
               VIF_NEXT_OFF % 32 == 0 && VIF_DUMMY_OFF + 32 <= ACCU_cop1_zero_code_BYTES,
               "VIF1 opening, store slots and disjoint invalidation index");

extern const uint32_t vif_image[], vif_end[], vif_boundary[], vif_read[], vif_store[];
static const uint8_t vif_lengths[VIF_TRAINS] = {1, 4, 5, 6};

struct vif_plan {
    unsigned words, gap;
    bool last_only;
};

static struct vif_plan vif_schedule(unsigned parameter, unsigned plan)
{
    if (!plan)
        return (struct vif_plan){0};
    if (parameter != VIF_SPACING)
        return (struct vif_plan){vif_lengths[(plan - 1) % VIF_TRAINS], plan > VIF_TRAINS ? VIF_GAP : 0, false};
    if (plan < VIF_TRAIN_FIRST)
        return (struct vif_plan){1, plan - VIF_SINGLE_FIRST, false};
    if (plan < VIF_LAST_FIRST)
        return (struct vif_plan){4, plan - VIF_TRAIN_FIRST, false};
    /* At gap six this would duplicate the whole train's earliest visit. */
    return (struct vif_plan){4, plan - VIF_LAST_FIRST, true};
}

static void vif_install(struct vif_plan plan, unsigned bytes)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, vif_image, bytes);
    uint32_t *const boundary = image + (vif_boundary - vif_image);
    /* VR4300 UM §§4.9 and 11.3.3. Keep every observer and the refill
       boundary fixed while the VI stores occupy different NOP slots. */
    if (plan.last_only) {
        uint32_t *const first = boundary - VIF_GAP - 4;
        for (unsigned i = 0; i < 3; ++i)
            first[i] = vif_store[0];
        boundary[-1 - (int)plan.gap] = vif_store[0];
    } else {
        uint32_t *const stores = boundary - plan.gap - plan.words;
        for (unsigned i = 0; i < plan.words; ++i)
            stores[i] = vif_store[0];
    }
    accu_install_code((void *)VIF_CODE, image, bytes);
}

static unsigned vif_half(const uint32_t *count)
{
    return count[1] - count[0] - 1;
}

static int32_t vif_cycles(const uint32_t *start, unsigned first, const uint32_t *end)
{
    return (int32_t)(2 * (end[0] - start[first]) + vif_half(end) - vif_half(start));
}

static bool vif_hot_tag(uint32_t tag)
{
    return (tag & 0x0fffff80) == (((VIF_CODE & 0x1ffff000) >> 4) | 0x80);
}

static unsigned vif_inspect(const struct vif_row *r, uint32_t width, uint32_t control, uint32_t origin)
{
    const struct vif_work *const w = &r->work;
    const uint32_t *const c = w->stamp;
    unsigned bad = 0;
    if (vif_half(c) > 1 || c[2] - c[0] != 4 ||
        (2 * ((c[2] - origin) % 3) + vif_half(c)) % 6 != w->phase ||
        c[6] - c[4] != 3 || c[9] - c[7] != 3 || vif_half(c + 4) > 1 || vif_half(c + 7) > 1 ||
        c[3] - c[2] > 128 || c[4] - c[3] > 128 || c[9] - c[2] > 1024 ||
        w->control != control || vi[2] != width || vi[9] || vi[10] != EMPTY ||
        w->beam[0] > 524 || w->beam[1] > 524 || ((w->beam[0] | w->beam[1]) & 1))
        bad |= BAD_SAMPLE;

    const uint32_t age = c[2] - w->ri[1];
    if ((!w->ri[0] && !w->ri[1]) || (w->ri[2] & 0x30000) != 0x30000 ||
        w->ri[1] - w->ri[0] > 128 || age < VWT_AGE || age > VWT_AGE + 96 || w->ri[2] != w->ri[3])
        bad |= MPT_BAD_RI;
    if (!vif_hot_tag(w->pre[0]) || !vif_hot_tag(w->pre[2]) ||
        (r->cold ? (w->pre[1] & 0x80) != 0 : !vif_hot_tag(w->pre[1])) ||
        !vif_hot_tag(w->post[0]) || !vif_hot_tag(w->post[1]) || !vif_hot_tag(w->post[2]))
        bad |= MPT_BAD_TAG;
    if (r->mi_before != r->mi_after || r->cause_before != r->cause_after)
        bad |= BAD_IRQ;
    return bad;
}

static void vif_visit(struct vif_row *r, unsigned phase, unsigned invalidate, uint32_t width, uint32_t control)
{
    r->mi_before = *pending;
    r->cause_before = cause() & IP2;
    VIF_LIVE = (struct vif_work){
        .phase = phase, .invalidate = VIF_CODE + invalidate,
    };
    ((void (*)(struct vif_work *))VIF_CODE)(&VIF_LIVE);
    r->work = VIF_LIVE;
    r->mi_after = *pending;
    r->cause_after = cause() & IP2;
    r->flags = vif_inspect(r, width, control, 0);
}

static bool vif_match_arms(const struct vif_row *const *arms, unsigned count)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct vif_work *const w = &arms[i]->work;
        if (w->phase != arms[0]->work.phase || w->ri[2] != arms[0]->work.ri[2])
            return false;
        const uint32_t age = w->stamp[2] - w->ri[1], oldest = w->stamp[2] - w->ri[0];
        if (lo < age)
            lo = age;

        if (hi > oldest)
            hi = oldest;
    }
    return lo <= hi;
}

static bool vif_match(const struct vif_row *const arms[4])
{
    return vif_match_arms(arms, 4);
}

enum { VIF_SUCCESSOR, VIF_READ, VIF_TOTAL, VIF_WINDOWS };

struct vif_band { int16_t lo, hi; };

static void vif_intervals(const struct vif_row *r, int32_t windows[VIF_WINDOWS])
{
    const uint32_t *const c = r->work.stamp;
    windows[VIF_SUCCESSOR] = vif_cycles(c, 2, c + 4);
    windows[VIF_READ] = vif_cycles(c + 4, 2, c + 7);
    windows[VIF_TOTAL] = windows[VIF_SUCCESSOR] + 6 + windows[VIF_READ];
}

/* Absolute CPU-clock windows from both independent NTSC calibration boots.
   The dependency and closing stamps use the same PCs in all arms. */
static const struct vif_band vif_absolute[VIF_PLANS][2][VIF_WINDOWS] = {
    {{{16, 16}, {25, 26}, {47, 48}}, {{59, 60}, {25, 25}, {90, 91}}},
    {{{16, 16}, {25, 26}, {47, 48}}, {{59, 60}, {25, 25}, {90, 91}}},
    {{{16, 16}, {51, 52}, {73, 74}}, {{82, 83}, {25, 25}, {113, 114}}},
    {{{17, 18}, {59, 59}, {82, 83}}, {{92, 93}, {25, 25}, {123, 124}}},
    {{{27, 28}, {59, 59}, {92, 93}}, {{101, 102}, {25, 25}, {132, 133}}},
    {{{16, 16}, {25, 26}, {47, 48}}, {{59, 60}, {25, 25}, {90, 91}}},
    {{{16, 16}, {45, 46}, {67, 68}}, {{87, 88}, {25, 25}, {118, 119}}},
    {{{17, 18}, {53, 53}, {76, 77}}, {{96, 97}, {25, 25}, {127, 128}}},
    {{{27, 28}, {53, 53}, {86, 87}}, {{106, 107}, {25, 25}, {137, 138}}},
};

/* Compare the refill cost with and without the posted write under both video
 * conditions. Four measurements separate the interaction from the cost of either
 * change alone. */
static void vif_score_quartet(struct accu_result *result, const struct vif_row *const arms[4], unsigned plan)
{
    /* (Cold - hot) with stores, less (cold - hot) with identical NOP slots. */
    static const struct vif_band interaction[VIF_PLANS][VIF_WINDOWS] = {
        {{0, 0}, {0, 0}, {0, 0}},
        {{0, 0}, {0, 0}, {0, 0}},
        {{22, 24}, {-27, -25}, {-4, -1}},
        {{31, 32}, {-34, -33}, {-3, -1}},
        {{31, 31}, {-34, -33}, {-3, -2}},
        {{0, 0}, {0, 0}, {0, 0}},
        {{27, 29}, {-21, -19}, {7, 9}},
        {{35, 36}, {-28, -27}, {7, 9}},
        {{35, 36}, {-28, -27}, {7, 9}},
    };

    int32_t windows[4][VIF_WINDOWS];
    for (unsigned i = 0; i < 4; ++i)
        vif_intervals(arms[i], windows[i]);
    for (unsigned k = 0; k < VIF_WINDOWS; ++k) {
        const int32_t contrast = (windows[3][k] - windows[2][k]) - (windows[1][k] - windows[0][k]);
        const struct vif_band band = interaction[plan][k];
        accu_timing_check(result, contrast, band.lo, band.hi);
    }
}

static void vif_score(struct accu_result *result, struct vif_packet *p)
{
    const struct vif_row *cells[PASSES][VIF_PHASES][VIF_PLANS][2] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct vif_row *const r = &p->rows[i];
        cells[r->visit][r->work.phase][r->plan][r->cold] = r;
        int32_t windows[VIF_WINDOWS];
        vif_intervals(r, windows);
        for (unsigned k = 0; k < VIF_WINDOWS; ++k) {
            const struct vif_band band = vif_absolute[r->plan][r->cold][k];
            accu_timing_check(result, windows[k], band.lo, band.hi);
        }
    }

    for (unsigned v = 0; v < PASSES; ++v)
        for (unsigned phase = 0; phase < VIF_PHASES; ++phase)
            for (unsigned plan = 1; plan < VIF_PLANS; ++plan) {
                const struct vif_row *const arms[] = {cells[v][phase][0][0], cells[v][phase][0][1],
                                                     cells[v][phase][plan][0], cells[v][phase][plan][1]};
                if (vif_match(arms))
                    vif_score_quartet(result, arms, plan);
                else
                    p->flags |= BAD_FIT;
            }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static const struct vif_row *vif_spacing_cell(const struct vif_packet *p, unsigned visit,
                                             unsigned phase, unsigned plan, unsigned cold)
{
    const unsigned count = 2 * VIF_PHASES * VIF_SPACING_PLANS;
    const unsigned cell = 2 * (VIF_PHASES * plan + phase) + cold;
    return &p->rows[count * visit + (visit ? count - 1 - cell : cell)];
}

static void vif_score_spacing(struct accu_result *result, struct vif_packet *p)
{
    /* Physical calibration. Warm successor spans are 16 clocks in
       every arm. Each cold lower bound has one additional CPU phase. */
    static const uint8_t cold_start[VIF_SPACING_PLANS] = {
        59, 59, 63, 62, 61, 60, 59, 59, 82, 92, 91, 90, 89, 88, 87, 76, 87, 87, 87, 87, 87,
    };
    static const uint8_t hot_read[VIF_SPACING_PLANS] = {
        25, 25, 25, 25, 25, 25, 25, 25, 51, 50, 49, 48, 47, 46, 45, 45, 45, 45, 45, 45, 45,
    };
    static const struct vif_band successor_effect[VIF_SPACING_PLANS] = {
        {0, 0}, {0, 0}, {4, 5}, {3, 4}, {1, 3}, {1, 2}, {0, 1}, {0, 0},
        {22, 24}, {33, 33}, {31, 33}, {30, 32}, {30, 30}, {28, 30}, {27, 29},
        {16, 18}, {27, 29}, {27, 29}, {27, 29}, {27, 29}, {27, 29},
    };
    static const struct vif_band fixed_effect[VIF_GAP] = {
        {-6, -6}, {-6, -4}, {-5, -3}, {-3, -3}, {-3, -1}, {-2, 0},
    };

    for (unsigned i = 0; i < p->complete; ++i) {
        const struct vif_row *const r = &p->rows[i];
        const uint32_t *const stamp = r->work.stamp;
        int32_t windows[VIF_WINDOWS];
        vif_intervals(r, windows);
        const int start = r->cold ? cold_start[r->plan] : 16;
        const int read = r->cold ? 25 : hot_read[r->plan];
        accu_timing_check(result, windows[VIF_SUCCESSOR], start, start + r->cold);
        accu_timing_check(result, windows[VIF_READ], read, read + !r->cold);

        accu_timing_check(result, windows[VIF_TOTAL], start + 6 + read, start + 7 + read);
        /* Keep the result row in CPU clocks. The single boundary
           stamp resolves these two intervals only to whole Count. */
        accu_timing_check(result, 2 * (stamp[3] - stamp[2]),
                          2 * ((start - 1) / 2), 2 * ((start + r->cold) / 2));
        accu_timing_check(result, 2 * (stamp[4] - stamp[3]), 0, 2);
    }
    for (unsigned visit = 0; visit < PASSES; ++visit) {
        for (unsigned phase = 0; phase < VIF_PHASES; ++phase) {
            for (unsigned plan = 1; plan < VIF_SPACING_PLANS; ++plan) {
                const struct vif_row *const arms[] = {
                    vif_spacing_cell(p, visit, phase, 0, 0), vif_spacing_cell(p, visit, phase, 0, 1),
                    vif_spacing_cell(p, visit, phase, plan, 0), vif_spacing_cell(p, visit, phase, plan, 1),
                };
                if (!vif_match(arms)) {
                    p->flags |= BAD_FIT;
                    continue;
                }
                int32_t span[4][VIF_WINDOWS];
                for (unsigned k = 0; k < 4; ++k)
                    vif_intervals(arms[k], span[k]);
                const struct vif_band band = successor_effect[plan];
                const int32_t delta = (span[3][VIF_SUCCESSOR] - span[2][VIF_SUCCESSOR]) -
                                      (span[1][VIF_SUCCESSOR] - span[0][VIF_SUCCESSOR]);
                accu_timing_check(result, delta, band.lo, band.hi);
            }
            for (unsigned gap = 0; gap < VIF_GAP; ++gap) {
                const struct vif_row *const arms[] = {
                    vif_spacing_cell(p, visit, phase, VIF_TRAIN_FIRST + gap, 0),
                    vif_spacing_cell(p, visit, phase, VIF_TRAIN_FIRST + gap, 1),
                    vif_spacing_cell(p, visit, phase, VIF_LAST_FIRST + gap, 0),
                    vif_spacing_cell(p, visit, phase, VIF_LAST_FIRST + gap, 1),
                };
                if (!vif_match(arms)) {
                    p->flags |= BAD_FIT;
                    continue;
                }
                int32_t span[4][VIF_WINDOWS];
                for (unsigned k = 0; k < 4; ++k)
                    vif_intervals(arms[k], span[k]);
                const struct vif_band band = fixed_effect[gap];
                const int32_t delta = (span[3][VIF_SUCCESSOR] - span[2][VIF_SUCCESSOR]) -
                                      (span[1][VIF_SUCCESSOR] - span[0][VIF_SUCCESSOR]);
                accu_timing_check(result, delta, band.lo, band.hi);
                const int32_t total = (span[3][VIF_TOTAL] - span[2][VIF_TOTAL]) -
                                      (span[1][VIF_TOTAL] - span[0][VIF_TOTAL]);
                accu_timing_check(result, total, 0, 0);
            }
        }
    }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

#include "vi_posted_ifetch_redirect.inc"
#include "vi_posted_ifetch_hot.inc"

static void vif_restore(void)
{
    const struct vif_packet *const p = &VIF_REPORT;
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved[i])
            vi[i] = p->saved[i];
    vi[0] = p->saved[0];
    __asm__ volatile("sync" ::: "memory");
}

static void vif_capture(struct accu_result *result)
{
    struct vif_packet *const p = &VIF_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    mpt_state(&p->after);
    for (unsigned i = 0; i < 14; ++i) {
        p->restored[i] = vi[i];
        if (i != 4 && p->restored[i] != p->saved[i])
            p->flags |= BAD_RESTORE;
    }

    if (p->before.mi != p->after.mi || p->before.mask != p->after.mask || p->before.cause != p->after.cause)
        p->flags |= BAD_RESTORE;
    const bool redirect = p->full == VIR_FULL || p->full == VIR_COMPACT;
    const bool interleave = p->full == VIH_SCOPE;
    if (p->complete != p->expected)
        p->flags |= BAD_SAMPLE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags && p->complete == p->expected) {
            if (interleave)
                vih_score(result, p);
            else if (redirect)
                vir_score(result, p);
            else if (p->full == VIF_SPACING)
                vif_score_spacing(result, p);
            else
                vif_score(result, p);
        }
    }

    const unsigned size = interleave ? vih_append_witnesses(p) : redirect ? vir_append_witnesses(p) :
        offsetof(struct vif_packet, rows) + p->complete * sizeof(struct vif_row);
    accu_probe_capture(p->full == VIR_COMPACT ? VIR_ID : VIF_ID, p, size);
}

static void VIF_TEXT vif_run(struct accu_result *result, unsigned parameter)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    struct vif_packet *const p = &VIF_REPORT;
    const bool redirect = parameter == VIR_FULL || parameter == VIR_COMPACT;
    const bool interleave = parameter == VIH_SCOPE;

    const unsigned phases = parameter == VIR_COMPACT ? VIF_COMPACT_PHASES : VIF_PHASES;
    const unsigned plans = interleave ? VIH_PLANS : redirect ? VIR_PLANS :
                           parameter == VIF_SPACING ? VIF_SPACING_PLANS : VIF_PLANS;
    *p = (struct vif_packet){
        .magic = interleave ? VIH_MAGIC : VIF_MAGIC, .version = 1,
        .stride = sizeof(struct vif_row), .elapsed = TICKS_READ(),
        .expected = PASSES * plans * 2 * phases, .full = parameter, .entry = VIF_CODE, .age = VWT_AGE,
        .boundary = VIF_CODE + 4 * (interleave ? vih_boundary - vih_image :
                                   redirect ? vir_boundary - vir_image : vif_boundary - vif_image),
        .next = VIF_CODE + VIF_NEXT_OFF,
        .read = VIF_CODE + 4 * (interleave ? vih_read - vih_image :
                               redirect ? vir_read - vir_image : vif_read - vif_image),
        .irq_mask = *mask, .cpu_status = C0_STATUS(),
    };

    const unsigned bytes = 4 * (interleave ? vih_end - vih_image :
                               redirect ? vir_end - vir_image : vif_end - vif_image);
    if (!quiet() || !(*vrc_refresh & VRC_REFRESH_ENABLE) || bytes > ACCU_cop1_zero_code_BYTES) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(parameter == VIR_COMPACT ? VIR_ID : VIF_ID, p, offsetof(struct vif_packet, rows));
        return;
    }
    mpt_state(&p->before);
    for (unsigned i = 0; i < 14; ++i)
        p->saved[i] = vi[i];
    accu_on_cleanup(vif_restore);
    accu_after_cleanup(vif_capture);
    accu_vi_stop_scanout();

    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            vi[i] = i == 10 ? EMPTY : vwt_video[i];
    if (!accu_vi_start_scanout(VWT_PREPARED, 0, EMPTY) || *pending != p->before.mi) {
        p->flags = BAD_SETUP;
        return;
    }
    if (redirect || interleave)
        accu_vi_stop_scanout();

    for (unsigned i = 0; i < 14; ++i)
        p->live[i] = vi[i];

    if (interleave) {
        vih_collect(p, bytes);
        if (!quiet())
            p->flags |= BAD_SETUP;
        return;
    }
    if (redirect) {
        vir_collect(p, phases, bytes);
        if (!quiet())
            p->flags |= BAD_SETUP;
        return;
    }
    const unsigned visits = plans * phases * 2;
    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned i = 0; i < visits; ++i) {
            const unsigned cell = visit ? visits - i - 1 : i;
            const unsigned plan = cell / (2 * phases);
            const unsigned phase = (cell / 2 % phases) * (VIF_PHASES / phases);
            const struct vif_plan schedule = vif_schedule(parameter, plan);
            if (i % (2 * phases) == 0)
                vif_install(schedule, bytes);
            struct vif_row *const r = &p->rows[p->complete++];
            *r = (struct vif_row){.visit = visit, .plan = plan, .words = schedule.words,
                                  .gap = schedule.gap, .cold = cell % 2};
            vif_visit(r, phase, r->cold ? VIF_NEXT_OFF : VIF_DUMMY_OFF, 320, VWT_PREPARED);
            p->flags |= r->flags;
        }

    if (!quiet())
        p->flags |= BAD_SETUP;
}

static void VIF_TEXT vi_posted_ifetch(struct accu_result *result) { vif_run(result, accu_test_argument()); }
static void VIF_TEXT vi_posted_redirect(struct accu_result *result) { vif_run(result, VIR_COMPACT); }

static const struct accu_parameter_range vif_ranges[] = {
    {VIF_FULL, VIF_FULL, 1, "Six CPU issue phases"},
    {VIF_SPACING, VIF_SPACING, 1, "Store-to-refill spacing"},
    {VIR_FULL, VIR_FULL, 1, "Branch versus sequential refill"},
    {VIH_SCOPE, VIH_SCOPE, 1, "VI stores and hot D loads"},
};
static const struct accu_parameters vif_parameters = {
    .ranges = vif_ranges, .range_count = sizeof vif_ranges / sizeof vif_ranges[0],
};
const struct accu_test_meta accu_meta_2469 = {.parameters = &vif_parameters};

#undef VIF_TEXT
