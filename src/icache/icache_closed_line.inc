#define ICL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.102.icache_closed_line")))
#define ICL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.102.icache_closed_line")))

enum {
    ICL_MAGIC = 0x49434c31, /* ICL1 */
    ICL_MODES = 2, ICL_FIRST_LINE = 64, ICL_LINE_STRIDE = 6, ICL_PHASE_GAP = 8,
    ICL_DEFAULT_COMPARE_PROFILE = 31,
    ICL_MI_VI = 8, ICL_MI_MASK_ONLY_VI = 0x595,
    ICL_RI_ENABLE = 1u << 17, ICL_RI_BANK = 1u << 16,
    ICL_BAD_TAG = 16,
};

enum {
    ICL_NEAR_PRE, ICL_EDGE_PRE, ICL_EDGE_POST, ICL_POST, ICL_LATE,
    ICL_LATE_OFFSET, ICL_CROSS_TRAIN, ICL_CLEAR_TRAIN, ICL_PHASES
};

struct icl_gate {
    uint32_t age, lead, pairs, entry;
};

/* These are programmed offsets from the anchor's high stamp. The packet
   also retains the read brackets and the actual Count opening. */
static const struct icl_gate icl_gates[ICL_PHASES] ICL_DATA = {
    [ICL_NEAR_PRE]    = {2856, 2, 1, 0},
    /* Keep the demand pair close to the service window even when the
       preceding CURRENT observation places the launch early. */
    [ICL_EDGE_PRE]    = {2948, 2, 1, 0},
    [ICL_EDGE_POST]   = {   0, 0, 1, 0},
    [ICL_POST]        = {  48, 0, 1, 0},
    [ICL_LATE]        = { 768, 0, 1, 0},
    [ICL_LATE_OFFSET] = { 768, 0, 1, 2},
    [ICL_CROSS_TRAIN] = {2536, 2, 16, 0},
    [ICL_CLEAR_TRAIN] = { 768, 0, 16, 0},
};

enum {
    ICL_MODE_ROWS = ICL_PHASES * IDL_MAIN_PLACEMENTS * PLACEMENTS,
    ICL_ROWS = VISITS * ICL_MODES * ICL_MODE_ROWS,
};

struct icl_sample {
    struct cut cut;
    uint32_t age, anchor, gate_lo, gate_hi, tag_a, tag_b;
};

struct icl_edge {
    uint32_t previous, line, lo, hi;
};

struct icl_row {
    uint32_t visit, mode, placement, phase, collide, line, a_pc, b_pc, flags;
    struct icl_sample sample;
    struct icl_edge edge, next;
    uint32_t ri_before, ri_after;
};

struct icl_report {
    uint32_t magic, version, count, flags, stride, runner, open, pair, close, scan, tv, modes;
    struct devices state[VISITS][ICL_MODES][2];
    struct icl_row row[];
};

enum { ICL_DEFAULT_BYTES = sizeof(struct icl_report) + ICL_ROWS * sizeof(struct icl_row) };

_Static_assert(sizeof(struct icl_sample) == ICL_SAMPLE_BYTES &&
               offsetof(struct icl_sample, tag_a) == ICL_TAG_A &&
               sizeof(struct icl_row) == 140 && offsetof(struct icl_report, row) == 688 &&
               (unsigned)ICL_DEFAULT_BYTES <= ACCU_probe_packet_BYTES, "Closed-line packet and runner ABI");
_Static_assert(IC_INDEX(idr_runner) + ICL_DEFAULT_RUNNER_BYTES <= IC_INDEX(idr_a),
               "Closed-line compare poll must stay resident beside helper A");

extern const uint32_t icl_runner[], icl_open[], icl_pair[], icl_close[];
typedef unsigned (*icl_run)(uintptr_t, uintptr_t, unsigned, struct icl_sample *);
static volatile uint32_t *const icl_mi_intr = (void *)0xa4300008;
static void icl_enable_compare(bool refresh_gate);

static ICL_CODE void icl_helpers(unsigned entry, bool install, uint32_t *flags)
{
    void *const a = ACCU_SCRATCH(idr_a);
    const unsigned bytes = IDR_HELPER_BYTES;
    if (install)
        accu_install_code(a, a_images[entry], bytes);
    else if (!code_intact(a, a_images[entry], bytes))
        *flags |= BAD_CODE;
    for (unsigned d = 0; d < IDL_MAIN_PLACEMENTS; ++d)
        for (unsigned b = 0; b < PLACEMENTS; ++b) {
            void *const dest = accu_scratch + b_offsets[d][b];
            if (install)
                accu_install_code(dest, b_images[entry], bytes);
            else if (!code_intact(dest, b_images[entry], bytes))
                *flags |= BAD_CODE;
        }
}

/* A post-loop observer only. If the timed body crossed the edge, a
   reported next-line bracket is still obtained in the same field. */
static ICL_CODE bool icl_next_edge(unsigned line, struct icl_edge *edge)
{
    uint32_t previous = UINT32_MAX, previous_lo = 0;
    const uint32_t begin = TICKS_READ();
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t current = vi[4], hi = TICKS_READ();
        if (current == line && previous == line - 2) {
            *edge = (struct icl_edge){previous, current, previous_lo, hi};
            return hi - previous_lo <= 128;
        }
        if (current >= line && current < line + 8)
            return false;
        previous = current;
        previous_lo = lo;
    } while (TICKS_READ() - begin < 8000);
    return false;
}

static ICL_CODE unsigned icl_visit(struct icl_row *r, unsigned index, icl_run run)
{
    const struct icl_gate *const gate = &icl_gates[r->phase];
    const unsigned byte = entry_bytes[gate->entry];
    /* Leave room to check and reinstall the helper images between
       phase groups before the next pair starts polling its anchor. */
    r->line = ICL_FIRST_LINE + ICL_LINE_STRIDE * index + ICL_PHASE_GAP * r->phase;
    r->a_pc = (uintptr_t)ACCU_SCRATCH(idr_a) + byte;
    r->b_pc = (uintptr_t)accu_scratch + b_offsets[r->placement][r->collide] + byte;
    struct icl_sample *const s = &r->sample;
    s->anchor = r->line - gate->lead;
    s->age = gate->age;
    const bool compare = r->phase == ICL_EDGE_POST;
    if (compare) {
        vi[3] = s->anchor;
        vi[4] = 0;
        __asm__ volatile("sync" ::: "memory");
    }
    r->ri_before = *(volatile uint32_t *)0xa4700010u;
    if (run(r->a_pc, r->b_pc, gate->pairs | 0x100, s))
        return BAD_PHASE;

    const struct cut *const c = &s->cut;
    unsigned failed = 0;
    const uint32_t launch = c->open - c->beam_hi;
    const bool launch_ok = compare ?
        ((*icl_mi_intr & ICL_MI_VI) && c->beam_hi - c->beam_lo <= 8 &&
         launch >= ICL_POST_COMPARE_DELAY + 3 && launch <= ICL_POST_COMPARE_DELAY + 4) :
        c->open - s->gate_hi <= 16;
    if (c->previous != s->anchor - 2 || c->beam != s->anchor ||
        c->beam_hi - c->beam_lo > 128 ||
        s->gate_lo - c->beam_hi < s->age || s->gate_lo - c->beam_hi > s->age + 12 ||
        !launch_ok || c->after_count - c->close > 128 || c->open == c->close ||
        (c->after != s->anchor && c->after != r->line))
        failed |= BAD_PHASE;
    if (!gate->lead) {
        r->edge = (struct icl_edge){c->previous, c->beam, c->beam_lo, c->beam_hi};
    } else if (c->after == s->anchor) {
        if (!icl_next_edge(r->line, &r->edge))
            r->edge = (struct icl_edge){0};
    }
    if (!icl_next_edge(r->line + 2, &r->next))
        failed |= BAD_PHASE;
    r->ri_after = *(volatile uint32_t *)0xa4700010u;
    if (!(r->ri_before & ICL_RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~ICL_RI_BANK))
        failed |= BAD_DEVICE;
    if (c->a != gate->pairs || c->b != gate->pairs)
        failed |= BAD_RETURN;
    const uint32_t a_tag = ((r->collide ? r->b_pc : r->a_pc) & 0x00fff000u) >> 4;
    const uint32_t b_tag = (r->b_pc & 0x00fff000u) >> 4;
    if ((s->tag_a & 0xffffff80u) != (a_tag | 0x80u) ||
        (s->tag_b & 0xffffff80u) != (b_tag | 0x80u))
        failed |= ICL_BAD_TAG;
    return failed;
}

struct icl_age {
    int32_t lo, hi;
};

static ICL_CODE struct icl_age icl_edge_age(const struct icl_row *r, uint32_t stamp)
{
    if (r->edge.line == r->line)
        return (struct icl_age){(int32_t)(stamp - r->edge.hi), (int32_t)(stamp - r->edge.lo)};

    const struct cut *const c = &r->sample.cut;
    /* A missed edge lies midway between its two observed neighbors in
       the same field. Leave room for Count rounding in either direction. */
    const int32_t lo = (int32_t)(stamp - c->beam_hi) + (int32_t)(stamp - r->next.hi);
    const int32_t hi = (int32_t)(stamp - c->beam_lo) + (int32_t)(stamp - r->next.lo);
    return (struct icl_age){lo / 2 - 1, hi / 2 + 1};
}

static inline const struct icl_row *
icl_row(const struct icl_report *p, unsigned visit, unsigned mode, unsigned placement,
        unsigned phase, unsigned collide)
{
    const unsigned group = visit * ICL_MODES + (mode ^ visit);
    const unsigned cell = (phase * IDL_MAIN_PLACEMENTS + placement) * PLACEMENTS + (collide ^ visit);
    return &p->row[group * ICL_MODE_ROWS + cell];
}

static ICL_CODE int32_t icl_phase_uncertainty(const struct icl_report *p, unsigned visit,
                                             unsigned placement, unsigned phase)
{
    struct icl_age common = {INT32_MIN, INT32_MAX};
    int32_t widest = 0;
    for (unsigned mode = 0; mode < ICL_MODES; ++mode)
        for (unsigned collide = 0; collide < PLACEMENTS; ++collide) {
            const struct icl_row *const r = icl_row(p, visit, mode, placement, phase, collide);
            const struct icl_age start = icl_edge_age(r, r->sample.cut.open);
            if (start.lo > common.lo)
                common.lo = start.lo;
            if (start.hi < common.hi)
                common.hi = start.hi;
            if (start.hi - start.lo > widest)
                widest = start.hi - start.lo;
        }
    return common.lo <= common.hi ? (widest + 1) / 2 : -1;
}

static inline int32_t icl_elapsed(const struct icl_row *r)
{
    return (int32_t)(r->sample.cut.close - r->sample.cut.open);
}

static ICL_CODE int32_t icl_penalty(const struct icl_report *p, unsigned visit,
                                   unsigned mode, unsigned placement, unsigned phase)
{
    return icl_elapsed(icl_row(p, visit, mode, placement, phase, 1)) -
           icl_elapsed(icl_row(p, visit, mode, placement, phase, 0));
}

static ICL_CODE bool icl_coverage(const struct icl_report *p)
{
    for (unsigned placement = 0; placement < IDL_MAIN_PLACEMENTS; ++placement)
        for (unsigned phase = 0; phase < ICL_PHASES; ++phase) {
            bool matched = false;
            for (unsigned visit = 0; visit < VISITS; ++visit)
                matched |= icl_phase_uncertainty(p, visit, placement, phase) >= 0;
            if (!matched)
                return false;
        }

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned mode = 0; mode < ICL_MODES; ++mode)
            for (unsigned placement = 0; placement < IDL_MAIN_PLACEMENTS; ++placement) {
                const struct icl_row *const cross = icl_row(p, visit, mode, placement, ICL_CROSS_TRAIN, 1);
                const struct icl_age start = icl_edge_age(cross, cross->sample.cut.open);
                const struct icl_age end = icl_edge_age(cross, cross->sample.cut.close);
                const struct icl_row *const clear = icl_row(p, visit, mode, placement, ICL_CLEAR_TRAIN, 1);
                if (start.hi >= 0 || end.lo <= 0 || clear->sample.cut.after != clear->line)
                    return false;
            }
    return true;
}

struct icl_band {
    int16_t lo, hi;
};

struct icl_contrast_bands {
    struct icl_band empty, passing, vertical;
};

/* The cold scouts qualified the relocated and late penalties on both
   placements. Near the edge, retain the larger allowance for variation in
   the actual opening within a VI_CURRENT bracket. All bounds are Count. */
static const struct icl_band icl_late[IDL_MAIN_PLACEMENTS][2] ICL_DATA = {
    {{49, 52}, {799, 803}},
    {{45, 49}, {706, 709}},
};

static const struct icl_contrast_bands icl_bands[IDL_MAIN_PLACEMENTS][ICL_PHASES] ICL_DATA = {
    {
        [ICL_NEAR_PRE]    = {{-3, 3}, {-3, 3}, {-3, 3}},
        [ICL_EDGE_PRE]    = {{21, 41}, {37, 59}},
        /* The verification boots retained +2..+21 for empty V and
           +8..+36 for passing minus empty in the same opening brackets. */
        [ICL_EDGE_POST]   = {{ 0, 23}, {23, 45}},
        [ICL_POST]        = {{-3, 3}, {-3, 3}, {-3, 3}},
        /* The continuous-beam captures resolve passing-V increments
           through +63. */
        [ICL_CROSS_TRAIN] = {{17, 49}, {38, 71}},
    },
    {
        [ICL_NEAR_PRE]    = {{-3, 3}, {-3, 3}, {-3, 3}},
        [ICL_EDGE_PRE]    = {{18, 42}, {37, 65}},
        [ICL_EDGE_POST]   = {{-4, 20}, {20, 45}},
        [ICL_POST]        = {{-3, 3}, {-3, 3}, {-3, 3}},
        [ICL_CROSS_TRAIN] = {{14, 46}, {43, 73}},
    },
};

static ICL_CODE void icl_score(struct accu_result *result, const struct icl_report *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct icl_row *const r = &p->row[i];
        if (!r->collide) {
            /* IDL1's hit path is 11 PClock cycles per pair plus three
               cycles between Count reads (two PClock cycles per Count). */
            const unsigned cycles = 11 * icl_gates[r->phase].pairs + 3;
            accu_timing_check(result, r->sample.cut.close - r->sample.cut.open,
                              cycles / 2, (cycles + 1) / 2);
        }
    }

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned placement = 0; placement < IDL_MAIN_PLACEMENTS; ++placement)
            for (unsigned phase = 0; phase < ICL_PHASES; ++phase) {
                const int32_t uncertainty = icl_phase_uncertainty(p, visit, placement, phase);
                if (uncertainty < 0)
                    continue;
                const int32_t empty = icl_penalty(p, visit, 0, placement, phase);
                const int32_t passing = icl_penalty(p, visit, 1, placement, phase);
                if (phase == ICL_LATE || phase == ICL_LATE_OFFSET || phase == ICL_CLEAR_TRAIN) {
                    const struct icl_band band = icl_late[placement][phase == ICL_CLEAR_TRAIN];
                    accu_timing_check(result, empty, band.lo, band.hi);
                    accu_timing_check(result, passing, band.lo, band.hi);
                } else {
                    const unsigned baseline = phase == ICL_CROSS_TRAIN ? ICL_CLEAR_TRAIN : ICL_LATE;
                    const int32_t empty_base = icl_penalty(p, visit, 0, placement, baseline);
                    const int32_t passing_base = icl_penalty(p, visit, 1, placement, baseline);
                    const struct icl_contrast_bands *const band = &icl_bands[placement][phase];
                    const bool edge = phase == ICL_EDGE_PRE || phase == ICL_EDGE_POST || phase == ICL_CROSS_TRAIN;
                    const int32_t radius = edge ? uncertainty : 0;
                    int32_t empty_min = band->empty.lo - radius;
                    /* A single early pair can miss the refresh grant,
                       even within the same Count bracket. A crossing
                       train must witness extra service with V empty. */
                    if (phase == ICL_EDGE_PRE)
                        empty_min = -2;
                    if (phase == ICL_CROSS_TRAIN && empty_min < 5)
                        empty_min = 5;
                    accu_timing_check(result, empty - empty_base, empty_min, band->empty.hi + radius);
                    accu_timing_check(result, passing - passing_base,
                                      band->passing.lo - radius, band->passing.hi + radius);
                    /* Active service moves rapidly inside the public beam
                       bracket. Grade a positive vertical contribution
                       there, within the two mode bands and their measured
                       launch uncertainty. The flanks retain tight bands. */
                    const int32_t v_lo = edge ? 1 : band->vertical.lo;
                    const int32_t v_hi = edge ? band->passing.hi + radius - empty_min + 2
                                              : band->vertical.hi;
                    accu_timing_check(result, passing - empty, v_lo, v_hi);
                }
            }
}

static ICL_CODE bool icl_wait_line(uint32_t line)
{
    const uint32_t start = TICKS_READ();
    do {
        if (vi[4] == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(22));
    return false;
}

static ICL_CODE bool icl_select_vertical(uint32_t vertical)
{
    if (vi[10] == vertical)
        return true;

    /* Match the settled closed-H gate: write outside the passing
       window and allow a complete field before the next demand. */
    if (!icl_wait_line(522))
        return false;
    vi[10] = vertical;
    __asm__ volatile("sync" ::: "memory");
    return icl_wait_line(0) && icl_wait_line(522) && vi[10] == vertical && vi[9] == 0;
}

void ICL_CODE accu_icache_closed_line(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    struct icl_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const code = ACCU_SCRATCH(idr_runner);
    void *const plane = ACCU_SCRATCH(timed_scanout);
    memset(p, 0, ICL_DEFAULT_BYTES);
    p->magic = ICL_MAGIC;
    p->version = ICL_DEFAULT_COMPARE_PROFILE;
    p->stride = sizeof(struct icl_row);
    p->runner = (uintptr_t)code;
    p->open = p->runner + ((uintptr_t)icl_open - (uintptr_t)icl_runner);
    p->pair = p->runner + ((uintptr_t)icl_pair - (uintptr_t)icl_runner);
    p->close = p->runner + ((uintptr_t)icl_close - (uintptr_t)icl_runner);
    p->scan = PhysicalAddr(plane);
    p->tv = get_tv_type();
    p->modes = ICL_MODES;
    accu_install_code(code, icl_runner, ICL_DEFAULT_RUNNER_BYTES);
    data_cache_hit_writeback_invalidate(plane, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        pixels[i] = SCAN_WORD;
    __asm__ volatile("sync" ::: "memory");
    if (!video(false, p->scan)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    icl_enable_compare(false);
    /* video() already crossed an empty field before stopping the beam.
       Resume that closed geometry without another field restart. */
    vi[0] = VISIBLE;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned pass = 0; pass < ICL_MODES; ++pass) {
            const unsigned mode = pass ^ visit;
            const uint32_t vertical = mode ? WINDOW_V : EMPTY_V;
            if (!icl_select_vertical(vertical)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            struct devices *const state = p->state[visit][mode];
            snapshot(&state[0]);
            if (!(state[0].refresh & ICL_RI_ENABLE)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            const uint32_t status = C0_STATUS();
            C0_WRITE_STATUS(status & ~1u);
            for (unsigned phase = 0; phase < ICL_PHASES; ++phase) {
                const unsigned entry = icl_gates[phase].entry;
                icl_helpers(entry, true, &p->flags);
                for (unsigned placement = 0; placement < IDL_MAIN_PLACEMENTS; ++placement)
                    for (unsigned arm = 0; arm < PLACEMENTS; ++arm) {
                        struct icl_row *const r = &p->row[p->count++];
                        r->visit = visit;
                        r->mode = mode;
                        r->placement = placement;
                        r->phase = phase;
                        r->collide = arm ^ visit;
                        const unsigned slot = (p->count - 1) % ICL_MODE_ROWS;
                        r->flags = icl_visit(r, slot, (icl_run)code);
                        if (slot && r->sample.cut.open - (r - 1)->next.hi > TICKS_FROM_MS(2))
                            r->flags |= BAD_PHASE;
                        p->flags |= r->flags;
                        if (r->flags && !r->sample.cut.beam) {
                            C0_WRITE_STATUS(status);
                            goto finish;
                        }
                    }
                icl_helpers(entry, false, &p->flags);
            }
            C0_WRITE_STATUS(status);
            snapshot(&state[1]);
            for (unsigned i = 0; i < 2; ++i) {
                /* Reuse IDL1's quiet-client checks after verifying H is closed. */
                struct devices d = state[i];
                if (d.h_start != 0)
                    p->flags |= BAD_DEVICE;
                d.h_start = WINDOW_H;
                if (!device_window_ok(&d, true, p->scan, vertical))
                    p->flags |= BAD_DEVICE;
            }
            if ((state[0].refresh ^ state[1].refresh) & ~ICL_RI_BANK)
                p->flags |= BAD_DEVICE;
        }
    if (!code_intact(code, icl_runner, ICL_DEFAULT_RUNNER_BYTES))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        if (pixels[i] != SCAN_WORD) {
            p->flags |= BAD_CODE;
            break;
        }
finish:
    if (p->count != ICL_ROWS || (!p->flags && !icl_coverage(p)))
        p->flags |= BAD_PHASE;
    const size_t bytes = offsetof(struct icl_report, row) + p->count * sizeof(struct icl_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        icl_score(result, p);
}

#undef ICL_DATA
#undef ICL_CODE
