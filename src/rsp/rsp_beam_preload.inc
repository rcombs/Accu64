enum {
    BVP_LINES = 2, BVP_MODES = 2, BVP_PLACES = 2, BVP_OFFSETS = 5, BVP_STEP = 32,
    BVP_EXTENT = BVP_STEP * (BVP_OFFSETS / 2), BVP_EMPTY = 0x03ff0000,
    BVP_BASE_ORIGIN = BEAM_FULL_SCANOUT + BRR_ORIGIN_SHIFT,
    BVP_CENTER = BRR_ROW + BRR_PAGE - 16, BVP_ADJACENT = BRR_ROW - 256,
    BVP_MIN_ORIGIN = BVP_BASE_ORIGIN - BRR_PITCH - BVP_EXTENT,
    BVP_COHORT = BVP_LINES * BVP_OFFSETS * BVP_MODES * BBS_PHASES * BVP_PLACES,
};

struct bvp_row {
    struct bbr_row measure;
    uint32_t scanout, vertical, line;
};
struct bvp_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, load_pc, control, pitch, scale_x, scale_y, center_page, base_origin;
    uint32_t load[BVP_PLACES], park[2], windows[BVP_MODES];
    struct bvp_row row[BBS_VISITS * BVP_COHORT];
};
#define BVP_PACKET (*(struct bvp_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct bvp_packet, row) == 88 && sizeof(struct bvp_row) == 200 &&
               sizeof BVP_PACKET <= ACCU_probe_packet_BYTES, "BBR1 preload capture");
_Static_assert((unsigned)BVP_MIN_ORIGIN >= BEAM_FULL_LOAD &&
               BRR_ROW + BVP_EXTENT + 3 * BRR_PITCH <= BVP_CENTER - 4 &&
               BVP_ADJACENT + 8 <= BRR_ROW - BVP_EXTENT &&
               BEAM_FULL_SCANOUT + sizeof beam_counter_scanout + BRR_ORIGIN_SHIFT + BVP_EXTENT <= BEAM_FULL_SOURCE &&
               BVP_CENTER / BBS_BANK_BYTES == BVP_ADJACENT / BBS_BANK_BYTES &&
               (BVP_BASE_ORIGIN - BVP_MIN_ORIGIN) % 32 == 0,
               "Safe scanout, guard and CPU placements");

static unsigned bvp_scanout(unsigned line_index, unsigned offset)
{
    return BVP_BASE_ORIGIN - line_index * BRR_PITCH + offset * BVP_STEP - BVP_EXTENT;
}

static void bvp_seed(uint32_t *load)
{
    data_cache_hit_writeback_invalidate(load - 1, 3 * sizeof *load);
    volatile uint32_t *const word = UncachedAddr(load);
    word[-1] = bbs_ring_guard;
    word[0] = beam_cpu_value;
    word[1] = bbs_ring_guard;
}

static bool bvp_sample(struct bvp_row *row, const struct bvp_packet *p, uint32_t *image, size_t bytes,
                       const uint32_t *load)
{
    volatile const uint32_t *const park_scanout = (const void *)(uintptr_t)(0xa0000000u | p->park[0]);
    volatile const uint32_t *const park_other = (const void *)(uintptr_t)(0xa0000000u | p->park[1]);
    const uint32_t parked_scanout = *park_scanout;
    const uint32_t parked_other = *park_other;
    if (parked_scanout || parked_other != bbs_ring_guard)
        row->measure.sample.flags |= BBS_RING;
    const bool complete = bbr_sample_at(&row->measure, p->origin, image, bytes, load, 1, bbs_ring_guard,
                                       row->line, row->vertical);
    if (vi_control[1] != row->scanout || vi_control[2] != BBS_VI_WIDTH ||
        vi_control[12] != BBS_VI_X || vi_control[13] != BBS_VI_Y)
        row->measure.sample.flags |= BBS_DEVICE;
    return complete;
}

static void bvp_grade_rows(const struct bvp_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct bvp_row *const row = &p->row[i];
        const unsigned line = (row->line - BEAM_VISIBLE) / 2;
        const uint32_t boundary = BVP_BASE_ORIGIN - line * BRR_PITCH;
        const bool center = row->measure.sample.arm == BBS_IDLE;
        /* With V active and H closed the preceding source line's
           start changes pages at offset zero. Empty V saves neither. */
        const bool reuse = row->vertical == BBS_VI_V && center == (row->scanout >= boundary);
        const int32_t clocks = reuse ? 42 : 50;
        accu_timing_in_range(row->measure.cycles, clocks, clocks);
    }
}

static void bvp_grade(struct bvp_packet *p)
{
    enum { STRATUM = BVP_OFFSETS * BVP_MODES * BVP_PLACES };
    for (unsigned visit = 0; visit < BBS_VISITS; ++visit)
        for (unsigned line = 0; line < BVP_LINES; ++line)
            for (unsigned phase = 0; phase < BBS_PHASES; ++phase) {
                const struct bbr_row *rows[STRATUM];
                unsigned count = 0;
                for (unsigned i = 0; i < p->count; ++i) {
                    const struct bvp_row *const row = &p->row[i];
                    if (row->line == BEAM_VISIBLE + 2 * line && row->measure.sample.visit == visit &&
                        row->measure.sample.phase == 3 * phase)
                        rows[count++] = &row->measure;
                }
                if (count != STRATUM || !bbr_same_opening(rows, count))
                    p->flags |= BBS_MATCH;
            }
    if (!p->flags)
        bvp_grade_rows(p);
}

static void bvp_header(struct bvp_packet *p, unsigned profile, unsigned expected)
{
    memset(p, 0, offsetof(struct bvp_packet, row));
    p->magic = 0x42425231;
    p->version = 6;
    p->stride = sizeof *p->row;
    p->profile = profile;
    p->expected = expected;
    p->load_pc = (uintptr_t)bbs_worker + 4 * (accu_bbs_load - accu_bbs_worker);
    p->control = BBS_VI_CONTROL;
    p->pitch = BRR_PITCH;
    p->scale_x = BBS_VI_X;
    p->scale_y = BBS_VI_Y;
    p->center_page = BRR_ROW;
    p->base_origin = BVP_BASE_ORIGIN;
    p->load[0] = BVP_CENTER;
    p->load[1] = BVP_ADJACENT;
    p->park[0] = BEAM_FULL_SCANOUT;
    p->park[1] = BBS_OTHER_BANK + sizeof beam_load_words;
    p->windows[0] = BBS_VI_V;
    p->windows[1] = BVP_EMPTY;
}

static size_t bvp_compact(void *packet, uint32_t origin, uint32_t *image, size_t bytes, uint32_t *flags)
{
    const uint32_t start = TICKS_READ();
    struct bvp_packet *const p = packet;
    bvp_header(p, 0, 2);
    p->origin = origin;
    uint32_t *const guard = accu_expansion_workspace(BVP_CENTER - 4, 12);
    if (!guard) {
        p->flags = BBS_SETUP;
    } else {
        uint32_t *const load = guard + 1;
        bvp_seed(load);
        for (unsigned i = 0; i < p->expected; ++i) {
            struct bvp_row *const row = &p->row[p->count++];
            *row = (struct bvp_row){
                .measure = {.sample = {.spacing = BBR_GAP, .bytes_lo = -1, .bytes_hi = -1},
                            .prefix = 1, .mode = BBV_CLOSED, .pre_age = BBS_PRE_AGE},
                .scanout = bvp_scanout(0, i + 1), .vertical = BBS_VI_V, .line = BEAM_VISIBLE,
            };
            /* H closed and V active carry over from the preceding
               prefix. Change origin and visit the next 140→142 edge. */
            vi_control[1] = row->scanout;
            sync_access();
            const bool complete = bvp_sample(row, p, image, bytes, load);
            p->flags |= row->measure.sample.flags;
            if (!complete)
                break;
        }
    }
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        p->flags |= BBS_SETUP;
    if (!p->flags) {
        const struct bbr_row *const pair[] = {&p->row[0].measure, &p->row[1].measure};
        if (!bbr_same_opening(pair, 2))
            p->flags |= BBS_MATCH;
        else
            bvp_grade_rows(p);
    }
    *flags |= p->flags;
    return offsetof(struct bvp_packet, row) + p->count * sizeof *p->row;
}

static void bvp_profile(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    const size_t bytes = (accu_bbr_end - accu_bbs_worker) * sizeof(uint32_t);
    struct bvp_packet *const p = &BVP_PACKET;
    bvp_header(p, profile, BBS_VISITS * BVP_COHORT);
    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    uint32_t *const park = accu_expansion_workspace(BBS_OTHER_BANK - 4, sizeof beam_load_words + 8);
    uint32_t *ring[BVP_PLACES];
    if (!full || !park || !accu_guard_rcp_origin(&p->origin) || bytes > ACCU_cache_pressure_code_BYTES) {
        p->flags = BBS_SETUP;
        goto done;
    }
    for (unsigned place = 0; place < BVP_PLACES; ++place) {
        uint32_t *const guard = accu_expansion_workspace(p->load[place] - 4, 12);
        if (!guard) {
            p->flags = BBS_SETUP;
            goto done;
        }
        ring[place] = guard + 1;
    }
    uint32_t *const park_rings[BBV_PLACES] = {(uint32_t *)full, park + 1};
    if (!bbs_prepare_stopped(result, full, park_rings, BBV_PLACES, false)) {
        p->flags = BBS_SETUP;
        goto done;
    }
    /* Extend the black image on both sides for the shifted origins.
       Keep the parking words and the three modeled source lines quiet. */
    uint8_t *const head = full + (BVP_MIN_ORIGIN - BEAM_FULL_LOAD);
    uint8_t *const tail = full + (BEAM_FULL_SCANOUT - BEAM_FULL_LOAD) + sizeof beam_counter_scanout;
    memset(head, 0, BEAM_FULL_SCANOUT - BVP_MIN_ORIGIN);
    memset(tail, 0, BRR_ORIGIN_SHIFT + BVP_EXTENT);
    data_cache_hit_writeback(head, BEAM_FULL_SCANOUT - BVP_MIN_ORIGIN);
    data_cache_hit_writeback(tail, BRR_ORIGIN_SHIFT + BVP_EXTENT);
    for (unsigned place = 0; place < BVP_PLACES; ++place)
        bvp_seed(ring[place]);

    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    for (unsigned pass = 0; pass < BBS_VISITS; ++pass) {
        const unsigned visit = pass ^ (profile == BVP_REVERSE);
        for (unsigned i = 0; i < BVP_COHORT; ++i) {
            const unsigned slot = visit ? BVP_COHORT - 1 - i : i;
            const unsigned place = slot % BVP_PLACES, phase = slot / BVP_PLACES % BBS_PHASES;
            const unsigned group = slot / (BVP_PLACES * BBS_PHASES);
            const unsigned mode = group % BVP_MODES, offset = group / BVP_MODES % BVP_OFFSETS;
            const unsigned line = group / (BVP_MODES * BVP_OFFSETS);
            struct bvp_row *const row = &p->row[p->count++];
            *row = (struct bvp_row){
                .measure = {.sample = {.visit = visit, .phase = 3 * phase, .spacing = BBR_GAP,
                             .arm = place * BBS_ARMS, .bytes_lo = -1, .bytes_hi = -1},
                            .prefix = 1, .mode = BBV_CLOSED, .pre_age = BBS_PRE_AGE},
                .scanout = bvp_scanout(line, offset), .vertical = p->windows[mode], .line = BEAM_VISIBLE + 2 * line,
            };
            if (!i || vi_control[1] != row->scanout || vi_control[10] != row->vertical) {
                accu_vi_stop_scanout();
                vi_control[1] = row->scanout;
                if (!accu_vi_start_scanout(BBS_VI_CONTROL, 0, row->vertical)) {
                    row->measure.sample.flags |= BBS_SETUP;
                    p->flags |= BBS_SETUP;
                    goto done;
                }
            }
            const bool complete = bvp_sample(row, p, image, bytes, ring[place]);
            p->flags |= row->measure.sample.flags;
            if (!complete)
                goto done;
        }
    }
done:
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        p->flags |= BBS_SETUP;
    if (!p->flags)
        bvp_grade(p);
    accu_exact(result, p->flags, 0);
    accu_probe_capture(BBS_ID, p, offsetof(struct bvp_packet, row) + p->count * sizeof *p->row);
}

#undef BVP_PACKET
