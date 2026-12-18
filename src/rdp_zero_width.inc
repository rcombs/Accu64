#define ZERO_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.zero_width")))
#define ZERO_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.zero_width")))

enum {
    ZERO_COINCIDENT, ZERO_COVERED, ZERO_NOP, ZERO_COMPARE_OFF, ZERO_ARMS,
    ZERO_HEIGHTS = 3, ZERO_VISITS = 2, ZERO_WINDOWS = 2,
    ZERO_PER_VISIT = ZERO_HEIGHTS * ZERO_ARMS * ZERO_WINDOWS,
    ZERO_MAGIC = 0x5a574531, ZERO_WIDTH = 16, ZERO_SURFACE_ROWS = 126,
    ZERO_WORDS = WIDTH * ZERO_SURFACE_ROWS / 2, ZERO_Z_COMPARE = 0x10,
};
static const uint32_t zero_heights[ZERO_HEIGHTS] ZERO_DATA = {16, 64, 108};
static const uint32_t zero_covered_hashes[ZERO_HEIGHTS] ZERO_DATA = {
    0xaf2cf655, 0x5816b8c5, 0xd89568cd,
};

/* Rounded cold-pilot observations. Each pair is terminal CURRENT, then
 * raw MI.DP. Each height contains H_START zero and visible scanout. */
static const uint32_t zero_centers[ZERO_ARMS][ZERO_HEIGHTS][ZERO_WINDOWS][2] ZERO_DATA = {
    [ZERO_COINCIDENT] = {
        {{15150, 16425}, {16975, 18410}},
        {{56180, 61170}, {63150, 68795}},
        {{93775, 102125}, {105430, 114785}},
    },
    [ZERO_COVERED] = {
        {{22050, 24010}, {25450, 27640}},
        {{84980, 92600}, {98400, 107200}},
        {{142190, 155020}, {164760, 179310}},
    },
    [ZERO_NOP] = {
        {{1165, 1205}, {1405, 1455}},
        {{1165, 1205}, {1405, 1455}},
        {{1165, 1205}, {1405, 1455}},
    },
    [ZERO_COMPARE_OFF] = {
        {{8360, 9095}, {9625, 10475}},
        {{29180, 31750}, {33950, 36850}},
        {{48360, 52570}, {56500, 61510}},
    },
};

struct zero_trial {
    uint32_t sequence, height, arm, horizontal, failed, command_hash;
    struct blend_launch launch;
    struct bracket fetched, dp;
    struct sample terminal;
    uint32_t vi, sp, ai_len, ai_status, pi, si, mi_before;
    uint32_t h_after, origin_after, v_after, beam_after, ack;
    uint32_t color_hash, depth_hash, color[2], depth[2], guards[2];
};

struct zero_report {
    uint32_t magic, rows, completed, failed, launch_pc, color, depth, command;
    uint32_t line, age, surface_rows, width, draws, list_bytes, mode[BLEND_SCAN_REGS];
    struct zero_trial trials[ZERO_VISITS][ZERO_HEIGHTS][ZERO_ARMS][ZERO_WINDOWS];
};

_Static_assert(sizeof(struct zero_trial) == 192 && offsetof(struct zero_report, trials) == 112,
               "ZWE1 packet layout");
_Static_assert((ZERO_WORDS + 1) * 4 < COMMANDS - COLOR &&
               DEPTH + (ZERO_WORDS + 1) * 4 <= ACCU_blend_zero_workspace_BYTES,
               "Tall surfaces and their guards must fit at the existing addresses");
ACCU_SCRATCH_CHECK(blend_zero_workspace, ACCU_blend_zero_workspace_BYTES, ACCU_OPAQUE_ALIGN);
_Static_assert(Y_TOP + 108 < ZERO_SURFACE_ROWS, "Keep an untouched bottom border");

static struct zero_report zero_layout ACCU_TRACE_LAYOUT;
static struct zero_report *zero_report;
#define zero_trace (*zero_report)

ZERO_CODE static void build_zero_width_list(struct zero_trial *run)
{
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    blend_preamble(&p, run->arm == ZERO_COMPARE_OFF ? BLEND_MODE & ~ZERO_Z_COMPARE : BLEND_MODE);

    const uint32_t bottom = (Y_TOP + run->height) * 4;
    const uint32_t width = run->arm == ZERO_COVERED ? ZERO_WIDTH : 0;
    for (unsigned i = 0; i < BLEND_DRAWS; ++i) {
        const uint32_t triangle[TRIANGLE_WORDS] = {
            [0] = 0x0f800000 | bottom,
            [1] = (bottom << 16) | (Y_TOP * 4),
            [2] = X << 16, [4] = X << 16, [6] = (X + width) << 16,
            [7] = 0u - (width << 16) / run->height,
            [8] = 0x00ff00ff, [9] = 0x00ff00ff,
            [25] = 0x40000000,
            [40] = (0x20000u - i * 0x800u) << 13,
        };
        if (run->arm == ZERO_NOP)
            memset(p, 0, sizeof triangle);
        else
            memcpy(p, triangle, sizeof triangle);
        p += TRIANGLE_WORDS;
    }
    command(&p, 0xe9000000, 0);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);

    const volatile uint32_t *const list = UncachedAddr(base);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < p - base; ++i)
        hash = (hash ^ list[i]) * 16777619u;
    run->command_hash = hash;
}

ZERO_CODE static void zero_width_surfaces(struct zero_trial *run)
{
    const volatile uint32_t *const color = UncachedAddr(area(COLOR));
    const volatile uint32_t *const depth = UncachedAddr(area(DEPTH));
    const unsigned samples[] = {
        (Y_TOP * WIDTH + X + 2) / 2,
        ((Y_TOP + run->height / 2) * WIDTH + X + 2) / 2,
    };
    for (unsigned i = 0; i < 2; ++i) {
        run->color[i] = color[samples[i]];
        run->depth[i] = depth[samples[i]];
        if (run->color[i] != (run->arm == ZERO_COVERED ? paint[0] : clear_color) ||
            run->depth[i] != clear_depth)
            run->failed |= DRAW;
    }

    uint32_t ch = 2166136261u, dh = ch;
    for (unsigned i = 0; i < ZERO_WORDS; ++i) {
        const uint32_t c = color[i], z = depth[i];
        const unsigned row = i / (WIDTH / 2), x = 2 * (i % (WIDTH / 2));
        const bool inside = run->arm == ZERO_COVERED && row >= Y_TOP && row < Y_TOP + run->height &&
                            x >= X && x < X + ZERO_WIDTH;
        if ((!inside && c != clear_color) || z != clear_depth)
            run->failed |= DRAW;
        ch = (ch ^ c) * 16777619u;
        dh = (dh ^ z) * 16777619u;
    }
    run->color_hash = ch;
    run->depth_hash = dh;
    run->guards[0] = color[ZERO_WORDS];
    run->guards[1] = depth[ZERO_WORDS];
    if (run->guards[0] != guard || run->guards[1] != guard)
        run->failed |= GUARDS;
}

ZERO_CODE static bool measure_zero_width(struct zero_trial *run)
{
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < BLEND_SCAN_REGS; ++i)
        if (i != 4)
            vi[i] = zero_trace.mode[i];
    if (!accu_vi_start_scanout(zero_trace.mode[0], run->horizontal, zero_trace.mode[10]) ||
        !blend_scan_quiet() || !prime_depth_rows(clear_depth, ZERO_SURFACE_ROWS)) {
        run->failed |= SETUP;
        return false;
    }
    build_zero_width_list(run);

    const uint32_t end = zero_trace.command + zero_trace.list_bytes;
    struct bulk_trial poll = {.end = end};
    /* Exercise both the negative and positive poll paths before offering END. */
    poll_bulk(&poll, TICKS_READ(), 0);
    poll.end = dpc[DPC_CURRENT];
    poll_bulk(&poll, TICKS_READ(), 0);
    poll.end = end;
    poll.fetched = poll.dp = (struct bracket){0};

    run->vi = vi[0];
    run->sp = *sp_status;
    run->ai_len = ai[1];
    run->ai_status = ai[3];
    run->pi = *blend_pi;
    run->si = *blend_si;
    run->mi_before = *mi_interrupt;
    if (run->vi != BLEND_SCAN_CONTROL || (run->sp & 15u) != 1 || run->ai_len ||
        (run->ai_status & 0xc0000000u) || ((run->pi | run->si) & 3u) || (run->mi_before & MI_DP))
        run->failed |= SETUP;

    struct blend_launch *const live = (void *)ACCU_SCRATCH(blend_scanout_live);
    *live = (struct blend_launch){.from = zero_trace.command, .end = end};
    inflight = true;
    ((void (*)(struct blend_launch *))ACCU_SCRATCH(blend_scanout_code))(live);
    const uint32_t start = live->offer_lo;
    if (!live->line) {
        run->failed |= SCHEDULE;
        return false;
    }
    poll_bulk(&poll, start, END_LIMIT);
    run->terminal = observe(start);
    run->fetched = poll.fetched;
    run->dp = poll.dp;
    run->launch = *live;
    const struct blend_launch *const l = &run->launch;
    if ((l->previous & 0x3fe) != BLEND_HALF_LINE - 2 || (l->line & 0x3fe) != BLEND_HALF_LINE ||
        (l->beam_before & 0x3fe) != BLEND_HALF_LINE || (l->beam_after & 0x3fe) != BLEND_HALF_LINE ||
        l->offer_lo - l->edge_hi < BLEND_OFFER_AGE || l->offer_lo - l->edge_hi >= BLEND_OFFER_AGE + 96 ||
        l->offer_hi - l->offer_lo > 64 || l->edge_hi - l->edge_lo > 128)
        run->failed |= SCHEDULE;

    run->beam_after = vi[4];
    if (run->dp.hi) {
        *mi_mode = CLEAR_DP;
        dma_barrier();
    }
    run->ack = *mi_interrupt;
    run->h_after = vi[9];
    run->origin_after = vi[1];
    run->v_after = vi[10];
    if (!run->fetched.hi || !run->dp.hi || run->terminal.end != end || run->terminal.current != end ||
        (run->terminal.status & (DPC_BUSY | FREEZE)) || !(run->terminal.mi & MI_DP) || (run->ack & MI_DP)) {
        run->failed |= COMPLETION;
        return false;
    }
    inflight = false;
    if (run->dp.hi < run->fetched.lo || !blend_scan_quiet() || run->h_after != run->horizontal ||
        run->origin_after != zero_trace.mode[1] || run->v_after != zero_trace.mode[10])
        run->failed |= GUARDS;
    zero_width_surfaces(run);
    return true;
}

static inline struct bracket zero_elapsed(const struct zero_trial *run, struct bracket event)
{
    return (struct bracket){event.lo - (run->launch.offer_hi - run->launch.offer_lo), event.hi};
}

ZERO_CODE static void score_zero_width_arm(struct zero_trial *run, unsigned height, unsigned window)
{
    const uint32_t expected_color = run->arm == ZERO_COVERED ? zero_covered_hashes[height] : 0x396d10c5;
    if (run->color_hash != expected_color || run->depth_hash != 0x3e559dc5)
        run->failed |= DRAW;

    const struct bracket events[] = {run->fetched, run->dp};
    for (unsigned i = 0; i < sizeof events / sizeof *events; ++i) {
        const struct bracket actual = zero_elapsed(run, events[i]);
        const uint32_t center = zero_centers[run->arm][height][window][i];
        const uint32_t tolerance = run->arm == ZERO_NOP ? 220 : 400 + center / 100;
        if ((!accu_timing_at_least(actual.lo, center - tolerance) ||
             !accu_timing_at_most(actual.hi, center + tolerance)))
            run->failed |= BLEND_TIMING;
    }
    zero_trace.failed |= run->failed;
}

ZERO_CODE static void score_zero_width(void)
{
    for (unsigned visit = 0; visit < ZERO_VISITS; ++visit) {
        uint32_t age_lo = 0, age_hi = UINT32_MAX;
        for (unsigned h = 0; h < ZERO_HEIGHTS; ++h)
            for (unsigned arm = 0; arm < ZERO_ARMS; ++arm) {
                struct zero_trial *pair = zero_trace.trials[visit][h][arm];
                if (pair[0].command_hash != pair[1].command_hash ||
                    pair[0].color_hash != pair[1].color_hash || pair[0].depth_hash != pair[1].depth_hash)
                    zero_trace.failed |= DRAW;
                for (unsigned window = 0; window < ZERO_WINDOWS; ++window) {
                    score_zero_width_arm(&pair[window], h, window);
                    const struct blend_launch *const l = &pair[window].launch;
                    const uint32_t lo = l->offer_lo - l->edge_hi, hi = l->offer_hi - l->edge_lo;
                    if (lo > age_lo)
                        age_lo = lo;
                    if (hi < age_hi)
                        age_hi = hi;
                }
            }
        if (age_lo > age_hi)
            zero_trace.failed |= BLEND_SCAN_PHASE_BAD;
    }
}

ZERO_CODE static void blend_zero_width_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || !blend_scan_quiet()) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    accu_probe_save_video();
    if (!prepare(result))
        return;
    accu_on_cleanup(blend_scan_restore);
    const uint32_t mode[BLEND_SCAN_REGS] = {
        BLEND_SCAN_CONTROL, bus(ACCU_SCRATCH(beam_counter_scanout)), 320, 1023, 0,
        0x03e52239, 525, 3093, 0x0c150c15, 0, BLEND_SCAN_V, 0x000e0204, 0x200, 0x400,
    };
    zero_report = accu_trace_work(&zero_layout, sizeof zero_layout);
    memset(&zero_trace, 0, sizeof zero_trace);
    zero_trace.magic = ZERO_MAGIC;
    zero_trace.rows = ZERO_VISITS * ZERO_PER_VISIT;
    zero_trace.launch_pc = (uintptr_t)ACCU_SCRATCH(blend_scanout_code);
    zero_trace.color = bus(area(COLOR));
    zero_trace.depth = bus(area(DEPTH));
    zero_trace.command = bus(area(COMMANDS));
    zero_trace.line = BLEND_HALF_LINE;
    zero_trace.age = BLEND_OFFER_AGE;
    zero_trace.surface_rows = ZERO_SURFACE_ROWS;
    zero_trace.width = ZERO_WIDTH;
    zero_trace.draws = BLEND_DRAWS;
    zero_trace.list_bytes = (BLEND_SETUP + 1) * 8 + BLEND_DRAWS * TRIANGLE_WORDS * 4;
    memcpy(zero_trace.mode, mode, sizeof mode);

    memset(ACCU_SCRATCH(beam_counter_scanout), 0, ACCU_beam_counter_scanout_BYTES);
    data_cache_hit_writeback(ACCU_SCRATCH(beam_counter_scanout), ACCU_beam_counter_scanout_BYTES);
    accu_install_code(ACCU_SCRATCH(blend_scanout_code), accu_blend_scanout_launch, BLEND_LAUNCH_CODE_BYTES);
    data_cache_hit_writeback_invalidate(area(DEPTH), (ZERO_WORDS + 1) * 4);
    ((volatile uint32_t *)UncachedAddr(area(COLOR)))[ZERO_WORDS] = guard;
    ((volatile uint32_t *)UncachedAddr(area(DEPTH)))[ZERO_WORDS] = guard;
    for (unsigned v = 0; v < ZERO_VISITS; ++v)
        for (unsigned i = 0; i < ZERO_PER_VISIT; ++i) {
            const unsigned slot = v ? ZERO_PER_VISIT - i - 1 : i;
            const unsigned h = slot / (ZERO_ARMS * ZERO_WINDOWS);
            const unsigned arm = slot / ZERO_WINDOWS % ZERO_ARMS;
            const unsigned window = slot % ZERO_WINDOWS;
            struct zero_trial *const run = &zero_trace.trials[v][h][arm][window];
            run->sequence = v * ZERO_PER_VISIT + i + 1;
            run->height = zero_heights[h];
            run->arm = arm;
            run->horizontal = window ? BLEND_SCAN_H : 0;
            const bool complete = measure_zero_width(run);
            zero_trace.failed |= run->failed;
            if (!complete)
                goto done;
            ++zero_trace.completed;
        }
    score_zero_width();
done:
    accu_probe_capture(RDP_BLEND_FIFO_ID, &zero_trace, sizeof zero_trace);
    accu_exact_scored(result, zero_trace.failed, BLEND_TIMING);
}
