enum {
    MDS_MAGIC = 0x4d445331, /* MDS1 */
    MDS_MAX_GAP = 6, MDS_BLANK_PAIRS = MDS_MAX_GAP + 1, MDS_PAIRS = MDS_BLANK_PAIRS + 2,
    MDS_CELLS = MDS_PAIRS * 2, MDS_VISITS = MAX_REPEATS * MDS_CELLS,
    MDS_CLOCK = 1 << 14, MDS_LOAD_CONTRAST = 1 << 15, MDS_CURSOR_CONTRAST = 1 << 16,
};

struct mds_row {
    uint32_t visit, gap, visible, running, ri[2];
    struct mds_clock clock[MAX_PROGRESS_SAMPLES];
    struct max_trial trial;
};

struct mds_packet {
    uint32_t magic, version, stride, count, expected, flags, elapsed, cpu, code, load, dp_start, dp_end;
    struct dmem_bw_geometry geometry;
    struct mds_row rows[MDS_VISITS];
    struct mds_row live;
};

#define MDS_REPORT (*(struct mds_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t accu_max_spacing[], accu_max_spacing_end[], accu_max_spacing_load[], accu_max_spacing_back[];

_Static_assert(offsetof(struct mds_packet, rows) == 72 && sizeof(struct mds_row) == 984 &&
               sizeof(MDS_REPORT) <= ACCU_probe_packet_BYTES &&
               ACCU_probe_packet_OFFSET + sizeof(MDS_REPORT) <= ACCU_max_cpu_words_OFFSET,
               "Spacing packet and live observer fit below the CPU ring");

static void mds_install(unsigned gap)
{
    uint32_t image[MDS_IMAGE_BYTES / sizeof(uint32_t)];
    memcpy(image, accu_max_spacing, sizeof image);
    uint32_t *const back = &image[accu_max_spacing_back - accu_max_spacing];
    /* Keep the back branch and consumer at the same PCs. Move the target
       back one instruction per extra clock within the warmed NOP line. */
    *back = (*back & 0xffff0000u) | (uint16_t)(*back - gap);
    accu_install_code(MAX_TRAIN_CODE, image, sizeof image);
}

static __attribute__((noinline)) bool mds_trial(struct mds_row *row, const struct dmem_bw_video *v,
                                               const struct dmem_bw_geometry *g)
{
    const unsigned arm = MAX_CPU | (row->visible ? MAX_VI : 0) | (row->running ? 0 : MAX_PARK_SP);
    return max_trial_body(&row->trial, v, g, max_cpu_words, arm, MAX_PROGRESS_SAMPLES, NULL, false, row->clock, false);
}

static unsigned mds_checks(const struct mds_row *row)
{
    const struct max_trial *const t = &row->trial;
    unsigned flags = t->failed;
    if (!(row->ri[0] & MAX_REFRESH_ENABLE) || ((row->ri[0] ^ row->ri[1]) & ~(uint32_t)MAX_REFRESH_BANK))
        flags |= MAX_REFRESH;
    for (unsigned i = 0; i < MAX_PROGRESS_SAMPLES; ++i) {
        const struct mds_clock *const c = &row->clock[i];
        const struct max_edge *const e = &t->points[i];
        const uint32_t previous = i ? t->points[i - 1].hi : t->release_hi;
        const uint32_t deadline = t->release_lo + max_targets[i];
        if (c->open < previous || c->open >= deadline || c->close < deadline || c->close > e->lo ||
            c->loads != e->loads || c->checksum != e->checksum)
            flags |= MDS_CLOCK;
        if (!max_phase(t, e, max_targets[i]) || (i == 0 && (e->vi & 0x3fe) != 194) ||
            (i == MAX_CONTRAST_POINT && (e->vi & 0x3fe) != MAX_CONTRAST_PHASE))
            flags |= MAX_PHASE_CONTRAST;
        if (row->running && e->first < 0)
            flags |= MAX_PROGRESS;
    }
    return flags;
}

static bool mds_matched(const struct mds_row *a, const struct mds_row *b, unsigned point)
{
    const struct max_edge *const x = &a->trial.points[point], *const y = &b->trial.points[point];
    return !((x->vi ^ y->vi) & 0x3feu) &&
           x->lo - a->trial.release_hi <= y->hi - b->trial.release_lo &&
           y->lo - b->trial.release_hi <= x->hi - a->trial.release_lo;
}

static unsigned mds_blank_contrast(const struct mds_row *reference, const struct mds_row *live)
{
    const unsigned point = MAX_CONTRAST_POINT;
    if (!mds_matched(reference, live, point))
        return MAX_PHASE_CONTRAST;

    const struct max_edge *const base = &reference->trial.points[point], *const run = &live->trial.points[point];
    const int loads = (int)run->loads - (int)base->loads;
    /* For independent reads, the entire difference interval runs
       from new-first minus old-last to new-last minus old-first. */
    const int first = run->first - base->last, last = run->last - base->first;
    const bool step = live->gap == 1;
    unsigned flags = 0;
    if (!accu_timing_in_range(loads, step ? -32 : -8, step ? -15 : 8))
        flags |= MDS_LOAD_CONTRAST;
    /* Subtract the first train, whose opening follows SP release.
       The plateau measures service between the existing checkpoints. */
    const int between = (int)run->loads - (int)live->trial.points[0].loads;
    if (!accu_timing_in_range(between, 1138, 1158))
        flags |= MDS_LOAD_CONTRAST;
    const bool lower = accu_timing_at_least(first, step ? 768 : -1536);
    const bool upper = accu_timing_at_most(last, step ? 3904 : 1536);
    if (!lower || !upper)
        flags |= MDS_CURSOR_CONTRAST;
    return flags;
}

static unsigned mds_score(struct mds_packet *p)
{
    /* Console envelopes at the two MDV1 checkpoints. Margin covers
       variation in the loop opening and refresh phase and the whole
       cursor read bracket. CPU loads and SP bytes are graded separately. */
    static const struct {
        int idle_lo, idle_hi, live_lo, live_hi, bytes_lo, bytes_hi;
    } bands[2][MDS_PAIRS] = {
        {
            {164, 192, 92, 117, 24900, 29600},
            {162, 186, 91, 114, 24900, 29600},
            {162, 186, 91, 114, 24900, 29600},
            {157, 179, 91, 114, 24900, 29600},
            {152, 174, 91, 114, 24900, 29600},
            {152, 174, 91, 114, 24900, 29600},
            {147, 169, 91, 114, 24900, 29600},
            {148, 174, 85, 110, 19400, 24100},
            {132, 157, 82, 106, 19800, 24300},
        },
        {
            {2100, 2240, 1225, 1330, 309000, 326000},
            {2050, 2160, 1205, 1295, 312000, 327000},
            {2050, 2160, 1205, 1295, 312000, 327000},
            {1990, 2090, 1205, 1295, 312000, 327000},
            {1920, 2030, 1205, 1295, 312000, 327000},
            {1920, 2030, 1205, 1295, 312000, 327000},
            {1865, 1970, 1205, 1295, 312000, 327000},
            {1885, 2035, 1135, 1240, 255000, 270500},
            {1750, 1875, 1115, 1210, 257000, 272500},
        },
    };
    const unsigned cuts[] = {0, MAX_CONTRAST_POINT};
    unsigned flags = 0;
    for (unsigned visit = 0; visit < MAX_REPEATS; ++visit) {
        const struct mds_row *previous = NULL, *plateau = NULL;
        for (unsigned pair = 0; pair < MDS_PAIRS; ++pair) {
            const unsigned cell = pair * 2;
            const unsigned first = visit * MDS_CELLS + (visit ? MDS_CELLS - 2 - cell : cell);
            struct mds_row *const dry = &p->rows[first + visit];
            struct mds_row *const live = &p->rows[first + !visit];
            for (unsigned cut = 0; cut < sizeof cuts / sizeof *cuts; ++cut) {
                const unsigned point = cuts[cut];
                const struct max_edge *const idle = &dry->trial.points[point];
                const struct max_edge *const run = &live->trial.points[point];
                const typeof(bands[0][0]) *const b = &bands[cut][pair];
                if (!mds_matched(dry, live, point))
                    live->trial.failed |= MAX_PHASE_CONTRAST;
                if (!accu_timing_in_range(idle->loads, b->idle_lo, b->idle_hi))
                    dry->trial.failed |= MAX_LOAD_BAND;
                if (!accu_timing_in_range(run->loads, b->live_lo, b->live_hi))
                    live->trial.failed |= MAX_LOAD_BAND;
                const bool lower = accu_timing_at_least(run->first, b->bytes_lo);
                const bool upper = accu_timing_at_most(run->last, b->bytes_hi);
                if (!lower || !upper)
                    live->trial.failed |= MAX_CURSOR_BAND;
            }
            if (pair == 1) {
                live->trial.failed |= mds_blank_contrast(previous, live);
                plateau = live;
            } else if (pair > 1 && pair < MDS_BLANK_PAIRS) {
                if (!mds_matched(previous, live, MAX_CONTRAST_POINT))
                    live->trial.failed |= MAX_PHASE_CONTRAST;
                live->trial.failed |= mds_blank_contrast(plateau, live);
            }
            previous = live;
            flags |= dry->trial.failed | live->trial.failed;
        }
    }
    return flags;
}

static void mds_capture(struct accu_result *result)
{
    (void)result;
    struct mds_packet *const p = &MDS_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(DMEM_BW_MAX_ID, p, offsetof(struct mds_packet, rows) + p->count * sizeof *p->rows);
}

static __attribute__((cold, noinline)) void max_spacing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000 || *bw_ai || (bw_ai[2] & 0x80000000u)) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!max_claim(result))
        return;

    struct mds_packet *const p = &MDS_REPORT;
    memset(p, 0, offsetof(struct mds_packet, rows));
    p->magic = MDS_MAGIC;
    p->version = 1;
    p->stride = sizeof *p->rows;
    p->expected = MDS_VISITS;
    p->elapsed = TICKS_READ();
    p->cpu = PhysicalAddr(max_cpu_words);
    p->code = (uintptr_t)MAX_TRAIN_CODE;
    p->load = p->code + sizeof(uint32_t) * (accu_max_spacing_load - accu_max_spacing);
    accu_after_cleanup(mds_capture);
    if (accu_max_spacing_end - accu_max_spacing != MDS_IMAGE_BYTES / sizeof(uint32_t) ||
        !accu_dmem_bw_max_prepare(&p->geometry) || p->geometry.source != ACCU_EXPANSION_BASE) {
        p->flags = MAX_SETUP;
        goto done;
    }

    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, true);
    p->dp_start = video.start;
    p->dp_end = video.end;
    for (unsigned i = 0; i < MAX_READ_WORDS; ++i)
        max_cpu_words[i] = read_value;
    data_cache_hit_writeback(max_cpu_words, sizeof(uint32_t) * MAX_READ_WORDS);
    if (!setup_vi(&video, true, true) || !wait_line(2) || !wait_line(0)) {
        p->flags = MAX_SETUP;
        goto done;
    }

    volatile const uint32_t *const ri = (void *)0xa4700010u;
    unsigned installed_gap = ~0u;
    for (unsigned visit = 0; visit < MAX_REPEATS; ++visit)
        for (unsigned step = 0; step < MDS_CELLS; ++step) {
            const unsigned cell = visit ? MDS_CELLS - 1 - step : step;
            const unsigned pair = cell / 2;
            const bool visible = pair >= MDS_BLANK_PAIRS;
            const unsigned gap = visible ? (pair - MDS_BLANK_PAIRS) * MDS_MAX_GAP : pair;
            if (gap != installed_gap) {
                mds_install(gap);
                installed_gap = gap;
            }
            /* Every visit uses the same RDRAM addresses for live state.
               Copy the record to its export slot after the last cut. */
            struct mds_row *const row = &p->live;
            *row = (struct mds_row){.visit = visit, .gap = gap, .visible = visible, .running = cell & 1};
            row->ri[0] = *ri;
            const bool drained = mds_trial(row, &video, &p->geometry);
            row->ri[1] = *ri;
            row->trial.failed = mds_checks(row);
            p->flags |= row->trial.failed;
            p->rows[p->count++] = *row;
            if (!drained)
                goto done;
        }

    const volatile uint32_t *const backing = UncachedAddr(max_cpu_words);
    for (unsigned i = 0; i < MAX_READ_WORDS; ++i)
        if (backing[i] != read_value)
            p->flags |= MAX_CPU_DATA;

done:
    if (!p->flags && p->count == p->expected)
        p->flags |= mds_score(p);
    accu_exact_scored(result, p->flags, MAX_CURSOR_BAND | MAX_LOAD_BAND |
                      MDS_LOAD_CONTRAST | MDS_CURSOR_CONTRAST);
}
