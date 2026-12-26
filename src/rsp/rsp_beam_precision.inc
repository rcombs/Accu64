enum { BBR_MIDDLE_AGE = 379, BBR_LATE_AGE = 397, BBR_CADENCE_PREFIX = 11 };
static const uint16_t bbr_ages[] = {365, BBR_MIDDLE_AGE, 391, BBR_LATE_AGE};
static const struct { uint8_t prefix, gap; } bbr_precise_cuts[] = {
    {1, 1}, {2, 1}, {6, 1}, {7, 1}, {10, 1}, {11, 1}, {12, 1}, {27, 1}, {28, 1}, {29, 1}, {36, 1},
    {10, 0}, {11, 0}, {12, 0}, {10, 3}, {11, 3}, {12, 3},
};
enum {
    BBR_PRECISE_AGES = sizeof bbr_ages / sizeof *bbr_ages,
    BBR_PRECISE_CUTS = sizeof bbr_precise_cuts / sizeof *bbr_precise_cuts,
    BBR_PRECISE_MODE_ROWS = BBS_PHASES * BBR_PRECISE_AGES * BBR_PRECISE_CUTS * BBV_PLACES,
    BBR_PRECISE_ROWS = BBR_MODES * BBR_PRECISE_MODE_ROWS,
};

struct bbr_precise_row {
    struct bbr_row measure;
    struct bbr_cause cause;
};
struct bbr_precise_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, line, load_pc, scanout, control, vertical, horizontal, gap, ring[BBV_PLACES];
    struct bbr_precise_row rows[BBR_PRECISE_ROWS];
};

_Static_assert(BBR_PRECISE_LINE == BEAM_VISIBLE && BBR_EDGE_AGE == sizeof(struct bbr_live) &&
               offsetof(struct bbr_cause, current_lo) == BBR_CURRENT_LO - BBR_EDGE_AGE &&
               offsetof(struct bbr_cause, rise) == BBR_CAUSE_RISE - BBR_EDGE_AGE &&
               BBR_EDGE_AGE + sizeof(struct bbr_cause) <= ACCU_cache_pressure_live_BYTES &&
               offsetof(struct bbr_precise_packet, rows) == 72 && sizeof(struct bbr_precise_row) == 208 &&
               sizeof(struct bbr_precise_packet) <= ACCU_probe_packet_BYTES,
               "Precise parked-SP sampler and packet placement");

static uint32_t bbr_precise_saved_mi;

static void bbr_precise_restore(void)
{
    vi_control[4] = 0;
    uint32_t commands = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        commands |= (bbr_precise_saved_mi & (1u << bit) ? 2u : 1u) << (2 * bit);
    *mi_mask = commands;
    bbs_restore();
}

static void bbr_mask_precise(void)
{
    bbr_precise_saved_mi = *mi_mask;
    accu_on_cleanup(bbr_precise_restore);
    *mi_mask = 0x555;
}

static bool bbr_prepare_precise(struct accu_result *result, uint32_t *origin, uint32_t *ring[BBV_PLACES], bool reverse)
{
    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    const uint32_t rings[] = {BEAM_FULL_LOAD, BBS_OTHER_BANK};
    if (!full || !accu_guard_rcp_origin(origin))
        return false;
    for (unsigned place = 0; place < BBV_PLACES; ++place) {
        uint32_t *const guard = accu_expansion_workspace(rings[place] - 4, sizeof beam_load_words + 8);
        if (!guard)
            return false;
        ring[place] = guard + 1;
    }
    if (!bbs_prepare_stopped(result, full, ring, BBV_PLACES, false))
        return false;
    bbr_mask_precise();
    vi_control[3] = BEAM_VISIBLE;
    return accu_vi_start_scanout(BBS_VI_CONTROL, reverse ? 0 : BBS_VI_H, BBS_VI_V);
}

static void bbr_precise_score(struct bbr_precise_packet *p)
{
    const bool reverse = p->profile == BBR_PRECISE_REVERSE;
    const struct bbr_row *cadence[BBS_PHASES][2 * BBV_PLACES * BBR_MODES] = {0};
    for (unsigned i = 0; i < BBR_PRECISE_MODE_ROWS; ++i) {
        const struct bbr_row *const first = &p->rows[i].measure;
        const struct bbr_row *const second = &p->rows[i + BBR_PRECISE_MODE_ROWS].measure;
        const struct bbr_row *const pair[] = {first, second};
        if (!bbr_same_opening(pair, 2)) {
            p->flags |= BBS_MATCH;
            continue;
        }
        const struct bbr_row *const visible = reverse ? second : first;
        const struct bbr_row *const closed = reverse ? first : second;
        const unsigned idle = cadence_closed_cycles(closed->prefix, closed->sample.spacing);
        accu_timing_in_range(closed->cycles, idle, idle);
        const int32_t excess = (int32_t)visible->cycles - (int32_t)closed->cycles;
        const unsigned gap = visible->sample.spacing;
        if (visible->prefix == 1) {
            /* The early and middle openings precede the first-read
               stall. The upper cut exercises the stalled first read. */
            if (visible->pre_age <= BBR_MIDDLE_AGE)
                accu_timing_in_range(excess, 0, 0);
            else if (visible->pre_age == BBR_LATE_AGE)
                accu_timing_in_range(excess, 26, 47);
        } else if (visible->pre_age == BBR_MIDDLE_AGE) {
            if (visible->prefix == 2)
                accu_timing_in_range(excess, 14, 36);
            if (visible->prefix == BBR_CADENCE_PREFIX && gap != BBR_GAP) {
                const unsigned phase = visible->sample.phase / 3;
                const unsigned place = visible->sample.arm / BBS_ARMS;
                const unsigned slot = ((gap == 3) * BBV_PLACES + place) * BBR_MODES;
                cadence[phase][slot] = visible;
                cadence[phase][slot + 1] = closed;
            }
        }
    }
    for (unsigned phase = 0; phase < BBS_PHASES; ++phase) {
        const struct bbr_row *const *const rows = cadence[phase];
        bool complete = true;
        for (unsigned i = 0; i < sizeof cadence[phase] / sizeof *rows; ++i)
            complete &= rows[i] != NULL;
        if (!complete || !bbr_same_opening(rows, sizeof cadence[phase] / sizeof *rows)) {
            p->flags |= BBS_MATCH;
            continue;
        }
        int32_t bank[2];
        for (unsigned gap = 0; gap < 2; ++gap) {
            const struct bbr_row *const *const pair = &rows[gap * BBV_PLACES * BBR_MODES];
            bank[gap] = ((int32_t)pair[0]->cycles - (int32_t)pair[1]->cycles) -
                        ((int32_t)pair[2]->cycles - (int32_t)pair[3]->cycles);
        }
        /* At the middle opening, increasing the gap moves more of
           the 11-load visible excess to the same-bank ring. */
        accu_timing_in_range(bank[1] - bank[0], 24, INT32_MAX);
    }
}

static void bbr_precision_profile(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    const bool reverse = profile == BBR_PRECISE_REVERSE;
    const size_t bytes = (accu_bbr_precise_end - accu_bbs_worker) * sizeof(uint32_t);
    struct bbr_precise_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct bbr_precise_packet){.magic = 0x42425231, /* BBR1 */
        .version = 6, .stride = sizeof p->rows[0], .profile = profile, .expected = BBR_PRECISE_ROWS,
        .line = BEAM_VISIBLE, .load_pc = (uintptr_t)bbs_worker + 4 * (accu_bbs_load - accu_bbs_worker),
        .scanout = BEAM_FULL_SCANOUT, .control = BBS_VI_CONTROL, .vertical = BBS_VI_V,
        .horizontal = BBS_VI_H, .gap = BBR_GAP, .ring = {BEAM_FULL_LOAD, BBS_OTHER_BANK},
    };

    uint32_t *ring[BBV_PLACES];
    if (bytes > ACCU_cache_pressure_code_BYTES || !bbr_prepare_precise(result, &p->origin, ring, reverse))
        goto done;

    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    for (unsigned i = 0; i < BBR_PRECISE_ROWS; ++i) {
        const unsigned slot = reverse ? BBR_PRECISE_ROWS - 1 - i : i;
        const unsigned place = slot % BBV_PLACES;
        const unsigned cut = slot / BBV_PLACES % BBR_PRECISE_CUTS;
        const unsigned age = slot / (BBV_PLACES * BBR_PRECISE_CUTS) % BBR_PRECISE_AGES;
        const unsigned phase = 3 * (slot / (BBV_PLACES * BBR_PRECISE_CUTS * BBR_PRECISE_AGES) % BBS_PHASES);
        const unsigned mode = BBV_VISIBLE + slot / BBR_PRECISE_MODE_ROWS;
        struct bbr_precise_row *const row = &p->rows[p->count++];
        *row = (struct bbr_precise_row){.measure = {
            .sample = {.visit = reverse, .phase = phase, .spacing = bbr_precise_cuts[cut].gap, .arm = place * BBS_ARMS,
                       .bytes_lo = -1, .bytes_hi = -1},
            .prefix = bbr_precise_cuts[cut].prefix, .mode = mode, .pre_age = bbr_ages[age],
        }};
        const uint32_t horizontal = mode == BBV_VISIBLE ? BBS_VI_H : 0;
        const bool complete = bbr_sample_anchored(&row->measure, p->origin, image, bytes, ring[place], 1024,
                                                   place ? bbs_ring_guard : 0,
                                                   BEAM_VISIBLE, BBS_VI_V, horizontal, false, &row->cause);
        p->flags |= row->measure.sample.flags;
        if (!complete)
            goto done;
    }
done:
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        p->flags |= BBS_SETUP;
    if (!p->flags)
        bbr_precise_score(p);
    accu_exact(result, p->flags, 0);
    accu_probe_capture(BBS_ID, p, offsetof(struct bbr_precise_packet, rows) + p->count * sizeof p->rows[0]);
}

/* Hold the load cadence fixed while shifting the CPU opening around
   the first and later-read boundaries. The unrolled Cause samples
   provide a per-visit reference in CPU clocks. */
static const uint16_t bbr_high_ages[] = {359, 362, 365, 368, 371, 379, 385, 388, 391, 394, 397};
static const uint8_t bbr_high_prefixes[] = {2, 27, 28, 29, 1, 2};
enum {
    BBR_HIGH_AGES = sizeof bbr_high_ages / sizeof *bbr_high_ages,
    BBR_HIGH_ROWS = BBR_MODES * BBV_PLACES * (BBS_PHASES * (5 * 4 + 6 * 2) + 4 * (4 + 2)),
    /* Extend the installed observer up to its live record. The
       original code base and read loop keep their cache indices. */
    BBR_HIGH_CODE_BYTES = ACCU_cache_pressure_live_OFFSET - ACCU_cache_pressure_code_OFFSET,
};
struct bbr_high_trace {
    uint32_t stamp[2], previous[2], ip2[BBR_HIGH_SAMPLES];
};
struct bbr_high_row {
    struct bbr_precise_row precise;
    struct bbr_high_trace trace;
};
struct bbr_high_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, line, load_pc, scanout, control, vertical, horizontal, gap, ring[BBV_PLACES];
    struct bbr_high_row rows[BBR_HIGH_ROWS];
};
#define BBR_HIGH_LIVE (*(struct bbr_high_trace *)(ACCU_SCRATCH(cache_pressure_live) + BBR_HIGH_STAMP))
_Static_assert(offsetof(struct bbr_high_trace, previous) == BBR_HIGH_PREVIOUS - BBR_HIGH_STAMP &&
               offsetof(struct bbr_high_trace, ip2) == BBR_HIGH_CAUSE - BBR_HIGH_STAMP &&
               BBR_HIGH_STAMP + sizeof(struct bbr_high_trace) <= ACCU_cache_pressure_live_BYTES &&
               offsetof(struct bbr_high_packet, rows) == 72 && sizeof(struct bbr_high_row) == 308 &&
               sizeof(struct bbr_high_packet) <= ACCU_probe_packet_BYTES, "First-high trace and packet placement");

static bool bbr_check_high(const struct bbr_row *row, const struct bbr_cause *cause, const struct bbr_high_trace *t)
{
    uint32_t bits = 0;
    for (unsigned i = 0; i < BBR_HIGH_SAMPLES; ++i)
        bits |= ((t->ip2[i] >> 10) & 1) << i;
    const unsigned half = t->stamp[1] - t->stamp[0] - 1;
    const unsigned previous_half = t->previous[1] - t->previous[0] - 1;
    if (half > 1 || previous_half > 1 || !bits || (bits & 1) || bits + (bits & -bits) != (1u << BBR_HIGH_SAMPLES))
        return false;
    const unsigned index = __builtin_ctz(bits);
    const unsigned first = half + 4 + index;
    /* The previous IRQ poll posts its first Count stamp three clocks
       after the winning Cause read. Its interval spans six CPU clocks. */
    const int line = 2 * (int)(t->stamp[0] - t->previous[0]) + (int)(first + 3) - (int)previous_half;
    const struct bbs_live *const s = &row->sample.sample;
    return line <= BBR_LINE_CLOCKS + BBR_LINE_SLACK && line + 5 >= BBR_LINE_CLOCKS - BBR_LINE_SLACK &&
           s->beam_lo == t->stamp[0] + (first - 1) / 2 && s->beam_hi == t->stamp[0] + first / 2 &&
           cause->clear == t->ip2[index - 1] && cause->rise == t->ip2[index];
}

static bool bbr_sample_high(struct bbr_row *row, uint32_t origin, uint32_t *image, size_t bytes,
                            const uint32_t *ring, unsigned words, uint32_t trailing, uint32_t horizontal,
                            struct bbr_cause *cause, struct bbr_high_trace *trace)
{
    BBR_HIGH_LIVE = (struct bbr_high_trace){0};
    const bool complete = bbr_sample_with_edge(row, origin, image, bytes, ring, words, trailing,
                                               BEAM_VISIBLE, BBS_VI_V, horizontal, false, cause, BBR_EDGE_HIGH);
    *trace = BBR_HIGH_LIVE;
    if (complete && !bbr_check_high(row, cause, trace))
        row->sample.flags |= BBS_PHASE;
    return complete;
}

static void bbr_high_profile(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    const bool reverse = profile == BBR_HIGH_REVERSE;
    const size_t bytes = (accu_bbr_high_end - accu_bbs_worker) * sizeof(uint32_t);
    struct bbr_high_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct bbr_high_packet){.magic = 0x42425231,
        .version = 7, .stride = sizeof p->rows[0], .profile = profile, .expected = BBR_HIGH_ROWS,
        .line = BEAM_VISIBLE, .load_pc = (uintptr_t)bbs_worker + 4 * (accu_bbs_load - accu_bbs_worker),
        .scanout = BEAM_FULL_SCANOUT, .control = BBS_VI_CONTROL, .vertical = BBS_VI_V,
        .horizontal = BBS_VI_H, .gap = BBR_GAP, .ring = {BEAM_FULL_LOAD, BBS_OTHER_BANK},
    };
    uint32_t *ring[BBV_PLACES];
    if (bytes > BBR_HIGH_CODE_BYTES || !bbr_prepare_precise(result, &p->origin, ring, reverse))
        goto done;
    uint32_t image[BBR_HIGH_CODE_BYTES / sizeof(uint32_t)];
    for (unsigned m = 0; m < BBR_MODES; ++m) {
        const unsigned mode = BBV_VISIBLE + (m ^ reverse);
        const uint32_t horizontal = mode == BBV_VISIBLE ? BBS_VI_H : 0;
        for (unsigned a = 0; a < BBR_HIGH_AGES; ++a) {
            const unsigned age = bbr_high_ages[reverse ? BBR_HIGH_AGES - 1 - a : a];
            const bool later = age >= 379;
            const bool center = age == 365 || age == 391;
            const unsigned cuts = later ? 2 : 4;
            for (unsigned f = 0; f < 6; ++f) {
                const unsigned phase = reverse ? 5 - f : f;
                if (!center && phase != 0 && phase != 3)
                    continue;
                for (unsigned c = 0; c < cuts; ++c) {
                    const unsigned prefix = bbr_high_prefixes[4 * later + (reverse ? cuts - 1 - c : c)];
                    for (unsigned r = 0; r < BBV_PLACES; ++r) {
                        const unsigned place = r ^ reverse;
                        struct bbr_high_row *const row = &p->rows[p->count++];
                        row->precise = (struct bbr_precise_row){.measure = {
                            .sample = {.visit = reverse, .phase = phase, .spacing = BBR_GAP,
                                       .arm = place * BBS_ARMS, .bytes_lo = -1, .bytes_hi = -1},
                            .prefix = prefix, .mode = mode, .pre_age = age,
                        }};
                        struct bbr_row *const sample = &row->precise.measure;
                        const bool complete = bbr_sample_high(sample, p->origin, image, bytes, ring[place], 1024,
                                                             place ? bbs_ring_guard : 0, horizontal,
                                                             &row->precise.cause, &row->trace);
                        p->flags |= sample->sample.flags;
                        if (!complete)
                            goto done;
                    }
                }
            }
        }
    }
done:
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        p->flags |= BBS_SETUP;
    if (!p->flags) {
        for (unsigned i = 0; i < p->count; ++i) {
            const struct bbr_row *const row = &p->rows[i].precise.measure;
            /* DPC phases 0 and 3 share the original 50-clock first
               return. The other phases remove one clock from its
               opening interval and retain the 45-clock cadence. */
            const unsigned idle = cadence_closed_cycles(row->prefix, BBR_GAP) - (row->sample.phase % 3 != 0);
            if (row->mode == BBV_CLOSED || (row->pre_age == BBR_MIDDLE_AGE && row->prefix == 1)) {
                accu_timing_in_range(row->cycles, idle, idle);
            } else if (row->pre_age == BBR_LATE_AGE && row->prefix == 1) {
                accu_timing_in_range(row->cycles, idle + 26, idle + 47);
            }
        }
    }
    accu_exact(result, p->flags, 0);
    accu_probe_capture(BBS_ID, p, offsetof(struct bbr_high_packet, rows) + p->count * sizeof p->rows[0]);
}
#undef BBR_HIGH_LIVE
