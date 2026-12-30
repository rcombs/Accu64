#include "rdp/rdp_test.h"

enum {
    DHR_ID = 2413, DHR_MAGIC = 0x44485231, /* DHR1 */
    DHR_VICTIM = LRS_DEMAND + LRS_ALIAS,
};

enum { DHR_HIT, DHR_CLEAN, DHR_DIRTY, DHR_STATES };
enum {
    DHR_ALU, DHR_LW, DHR_FIRST, DHR_SW, DHR_SW_DEP, DHR_SW_LW, DHR_SW_DEP_LW,
    DHR_TRAIN_ALU, DHR_TRAIN_LW,
};
enum {
    DHR_SPILL_FIRST = (2 * RHT_GAPS + 1) * DHR_STATES,
    DHR_TRAIN_FIRST = DHR_SPILL_FIRST + 2 * 4 * 2,
    DHR_PHASES = 6, DHR_INCOMING = 2,
    DHR_SHORT_ROWS = DHR_TRAIN_FIRST * RHT_PHASES,
    DHR_TRAIN_CELL_ROWS = DHR_PHASES * DHR_INCOMING,
    DHR_VISIT_ROWS = DHR_SHORT_ROWS + 4 * DHR_TRAIN_CELL_ROWS,
    DHR_ROWS = RHT_REPEATS * DHR_VISIT_ROWS,
};

struct dhr_row {
    uint32_t visit, cell, line, phase, state, op, gap, flags;
    uint32_t clocks, first, ri[2], backing[4];
    struct rht_sample s;
};

struct dhr_packet {
    uint32_t magic, version, stride, count, complete, flags, elapsed;
    uint32_t code, body, close, demand, victim, hit, primer, scan, sp, before, after;
    uint32_t video[14];
    uint32_t phase_origin, rcp_origin;
    struct dhr_row rows[DHR_ROWS];
};

#define DHR_REPORT (*(struct dhr_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t dhr_image[], dhr_end[];
extern const uint32_t dhr_phase_image[], dhr_phase_end[];
_Static_assert(sizeof(struct dhr_row) == 208 && offsetof(struct dhr_packet, rows) == 136 &&
               sizeof DHR_REPORT + 64 <= ACCU_probe_packet_BYTES &&
               LRS_CODE + DHR_PHASE_CODE_BYTES <= LRS_LIVE &&
               DHR_VICTIM + 16 <= DATA_END && (DHR_VICTIM & D_INDEX) == (LRS_DEMAND & D_INDEX) &&
               (RHT_HIT & D_INDEX) == (LRS_DEMAND & D_INDEX) + 16,
               "DHR1 mailbox, conflicting replacement pair and disjoint resident operand");

static void dhr_select(struct dhr_row *r, unsigned visit, unsigned index)
{
    const unsigned ordinal = visit ? DHR_VISIT_ROWS - index - 1 : index;
    const bool train = ordinal >= DHR_SHORT_ROWS;
    const unsigned cell = train ? DHR_TRAIN_FIRST + (ordinal - DHR_SHORT_ROWS) / DHR_TRAIN_CELL_ROWS :
                                  ordinal / RHT_PHASES;
    *r = (struct dhr_row){.visit = visit, .cell = cell,
                         .phase = train ? (ordinal - DHR_SHORT_ROWS) % DHR_PHASES : ordinal % RHT_PHASES,
                         .line = train ? ((ordinal - DHR_SHORT_ROWS) / DHR_PHASES) % DHR_INCOMING : 0};
    if (cell < DHR_SPILL_FIRST) {
        const unsigned form = cell / DHR_STATES;
        r->state = cell % DHR_STATES;
        r->op = form / RHT_GAPS;
        r->gap = r->op == DHR_FIRST ? 0 : form % RHT_GAPS;
    } else if (cell < DHR_TRAIN_FIRST) {
        const unsigned form = (cell - DHR_SPILL_FIRST) / 2;
        r->state = (cell - DHR_SPILL_FIRST) % 2;
        r->op = DHR_SW + form % 4;
        r->gap = form < 4 ? 1 : 3;
    } else {
        r->state = DHR_CLEAN + (cell - DHR_TRAIN_FIRST) % 2;
        r->op = DHR_TRAIN_ALU + (cell - DHR_TRAIN_FIRST) / 2;
    }
}

static void dhr_install(const struct dhr_row *r)
{
    enum {
        LW_DEMAND = 0x8c880000, LW_HIT = 0x8cc90000, ALU_HIT = 0x00604825,
        SW_HIT = 0xacc20000, SW_HIT_DEP = 0xacc80000,
        SW_HIT_NEXT = 0xacc20004, SW_DEMAND = 0xac820000,
        ALIAS_POINTER = 0x248a2000, LW_ALIAS = 0x8d480000,
    };
    volatile uint32_t *const body = UncachedAddr((void *)(LRS_CODE + LRS_BODY_OFF));
    body[0] = LW_DEMAND;

    for (unsigned i = 1; i < LRS_BODY_CLOCKS; ++i)
        body[i] = 0;
    if (r->op == DHR_FIRST) {
        /* Independent cut using the original RHT1 3/3-clock Count reads. */
        body[1] = 0x40104800;
        body[4] = 0x40114800;
        body[7] = 0x40124800;
    } else if (r->op < DHR_FIRST) {
        body[1 + r->gap] = r->op == DHR_LW ? LW_HIT : ALU_HIT;
    } else if (r->op < DHR_TRAIN_ALU) {
        /* VR4300 §4.6.5 distinguishes load use from the §4.6.7 cache
           interlock. Keep producer, store and reload in distinct slots. */
        body[1 + r->gap] = (r->op - DHR_SW) % 2 ? SW_HIT_DEP : SW_HIT;
        if (r->op >= DHR_SW_LW)
            body[2 + r->gap] = LW_HIT;
    } else {
        const uint32_t hit = r->op == DHR_TRAIN_LW ? LW_HIT : ALU_HIT;
        const uint32_t store = r->state == DHR_DIRTY ? SW_DEMAND : SW_HIT_NEXT;
        const uint32_t train[] = {
            ALIAS_POINTER,
            LW_DEMAND, hit, store, LW_ALIAS, hit,
            LW_DEMAND, hit, store, LW_ALIAS, hit,
        };

        for (unsigned i = 0; i < sizeof train / sizeof *train; ++i)
            body[i] = train[i];
    }
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)(LRS_CODE + LRS_BODY_OFF), LRS_BODY_CLOCKS * 4);
}

static unsigned dhr_seed(const struct dhr_row *r)
{
    /* In either replacement arm the demand's tag was resident before
       the conflicting load displaced it. §4.9 describes deferred
       writeback of a dirty victim. Here the store is before the gate. */
    volatile uint32_t *const demand = (void *)LRS_DEMAND;
    volatile uint32_t *const victim = (void *)DHR_VICTIM;
    const uint32_t old_demand = *demand, old_victim = *victim;
    if (r->state == DHR_DIRTY && r->op < DHR_TRAIN_ALU)
        *victim = LRS_STORE_WORD;
    RHT_WORK.seed = r->state == DHR_HIT ? LRS_DEMAND : DHR_VICTIM;
    return old_demand == rht_seed(LRS_DEMAND, 0) && old_victim == rht_seed(DHR_VICTIM, 0) ? 0 : BAD_DATA;
}

static unsigned dhr_backing(struct dhr_row *r)
{
    const bool train = r->op >= DHR_TRAIN_ALU;
    const bool spill = r->op >= DHR_SW && !train;
    const bool dependent = spill && (r->op - DHR_SW) % 2;
    const unsigned changed = !train ? 0 : 1;
    const uintptr_t lines[] = {LRS_DEMAND, DHR_VICTIM, RHT_HIT};
    const uint32_t expected[] = {
        train && r->state == DHR_DIRTY ? LRS_STORE_WORD : rht_seed(LRS_DEMAND, 0),
        !train && r->state == DHR_DIRTY ? LRS_STORE_WORD : rht_seed(DHR_VICTIM, 0),
        spill ? (dependent ? rht_seed(LRS_DEMAND, 0) : LRS_STORE_WORD) :
                train && r->state == DHR_CLEAN ? LRS_STORE_WORD : rht_seed(RHT_HIT, changed),
    };

    /* The victim witness is already in backing memory after the worker's
       post-close SYNC. Flush only the separate resident line for its SW. */
    if (train || spill)
        data_cache_hit_writeback_invalidate((void *)RHT_HIT, 16);
    unsigned flags = 0;
    for (unsigned i = 0; i < sizeof lines / sizeof *lines; ++i) {
        volatile uint32_t *const backing = UncachedAddr((void *)lines[i]);
        const unsigned selected = i == 2 ? changed : 0;
        r->backing[i] = backing[selected];
        for (unsigned word = 0; word < 4; ++word) {
            if (backing[word] != (word == selected ? expected[i] : rht_seed(lines[i], word)))
                flags |= BAD_DATA;
        }

        if (expected[i] != rht_seed(lines[i], selected))
            backing[selected] = rht_seed(lines[i], selected);
    }
    r->backing[3] = *(volatile uint32_t *)UncachedAddr((void *)(LRS_DEMAND + LRS_PRIME));
    if (r->backing[3] != LRS_PRIME_WORD)
        flags |= BAD_DATA;
    __asm__ volatile("sync" ::: "memory");
    return flags;
}

static bool rht_refresh_aperture(const struct rht_sample *s)
{
    return (s->beam[0] ^ s->beam[1]) == 0x10000u && (s->beam[1] & 0x30000u) == 0x30000u &&
           !((s->beam[1] ^ s->beam[2]) & ~0x10000u) && s->edge[1] - s->edge[0] <= 128 &&
           s->prime[0] - (s->edge[1] + RHT_REFRESH_AGE - RHT_PRIME_LEAD) <= 32 &&
           s->stamp[2] - (s->edge[1] + RHT_REFRESH_AGE) <= 70 &&
           s->prime[1] - s->prime[0] <= 100 && s->stamp[2] - s->prime[1] <= RHT_PRIME_LEAD + 70;
}

static bool rht_stop_after_empty(uint32_t video[14])
{
    accu_vi_stop_scanout();
    for (unsigned i = 0; i < 14; ++i)
        video[i] = rht_vi[i];
    return !video[0] && !video[9] && video[10] == RHT_V_EMPTY;
}

static unsigned dhr_inspect(struct dhr_row *r)
{
    const struct rht_sample *const s = &r->s;
    const bool train = r->op >= DHR_TRAIN_ALU, spill_reload = r->op == DHR_SW_LW || r->op == DHR_SW_DEP_LW;
    unsigned flags = 0;
    /* TagLo reports either valid D state as 11 (VR4300 §5.4.8).
       The uncached canary after the timed interval witnesses writeback. */
    if (!tag_is(s->d_pre[0], r->state == DHR_HIT ? LRS_DEMAND : DHR_VICTIM, 0xc0) ||
        !tag_is(s->d_post[0], train ? DHR_VICTIM : LRS_DEMAND, 0xc0) ||
        !tag_is(s->d_pre[1], RHT_HIT, 0xc0) || !tag_is(s->d_post[1], RHT_HIT, 0xc0))
        flags |= BAD_TAG;
    for (unsigned i = 0; i < LRS_I_LINES; ++i) {
        const uintptr_t pc = LRS_CODE + LRS_FIRST_I_LINE + i * 32;
        if (!tag_is(s->i_pre[i], pc, 0x80) || !tag_is(s->i_post[i], pc, 0x80))
            flags |= BAD_TAG;
    }

    const uint32_t lead = rht_seed(train ? DHR_VICTIM : LRS_DEMAND, 0);
    const uint32_t successor = r->op < DHR_FIRST || train ? LRS_RESIDENT :
                               spill_reload ? (r->op == DHR_SW_DEP_LW ? lead : LRS_STORE_WORD) : RHT_SENTINEL;
    if (s->values[0] != lead || s->values[1] != successor ||
        s->values[2] != RHT_SENTINEL || s->values[3] != RHT_SENTINEL || s->prime[2] != LRS_PRIME_WORD)
        flags |= BAD_DATA;
    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    const unsigned phase = train ? 2 * ((s->stamp[2] - DHR_REPORT.rcp_origin) % 3) + half :
        accu_count_phase_unwrap(2 * (s->stamp[2] % 3) + half, s->stamp[2], DHR_REPORT.phase_origin) % 6;

    if (!accu_count_phase_cycles(s->stamp, &r->clocks) || phase != r->phase ||
        s->ordered - s->stamp[5] > 64)
        flags |= BAD_CLOCK;
    if (r->op == DHR_FIRST) {
        const uint32_t first[] = {s->stamp[0], s->stamp[1], s->stamp[2], s->first[0], s->first[1], s->first[2]};
        if (!accu_count_phase_cycles(first, &r->first) || r->clocks - r->first != 13)
            flags |= BAD_CLOCK;
    }
    if (train) {
        const uint32_t pre_half = s->first[1] - s->first[0] - 1;
        const unsigned incoming = 2 * ((s->first[2] - DHR_REPORT.rcp_origin) % 3) + pre_half;
        if (pre_half > 1 || s->first[2] - s->first[0] != 4 || incoming != r->line ||
            s->edge[0] - s->first[2] > RHT_WAIT_LIMIT + 128)
            flags |= BAD_CLOCK;
    }
    if (!rht_refresh_aperture(s))
        flags |= BAD_EDGE;

    if (!(r->ri[0] & 0x20000u) || ((r->ri[0] ^ r->ri[1]) & ~0x10000u))
        flags |= BAD_DEVICE;
    return flags | dhr_backing(r);
}

static unsigned dhr_isolated_cell(unsigned op, unsigned gap, unsigned state)
{
    return (op * RHT_GAPS + gap) * DHR_STATES + state;
}

static unsigned dhr_spill_cell(unsigned op, unsigned gap, unsigned state)
{
    return DHR_SPILL_FIRST + ((gap == 3 ? 4 : 0) + op - DHR_SW) * 2 + state;
}

static const struct dhr_row *dhr_at(unsigned visit, unsigned cell, unsigned incoming, unsigned phase)
{
    const unsigned ordinal = cell < DHR_TRAIN_FIRST ? cell * RHT_PHASES + phase :
        DHR_SHORT_ROWS + (cell - DHR_TRAIN_FIRST) * DHR_TRAIN_CELL_ROWS + incoming * DHR_PHASES + phase;
    const unsigned index = visit ? DHR_VISIT_ROWS - 1 - ordinal : ordinal;
    return &DHR_REPORT.rows[visit * DHR_VISIT_ROWS + index];
}

static bool dhr_contrast(struct accu_result *result, unsigned visit, const unsigned *cells,
                         unsigned arms, bool first, unsigned incoming, struct band bounds)
{
    const bool train = cells[0] >= DHR_TRAIN_FIRST;
    bool matched = true;
    for (unsigned phase = 0; phase < (train ? DHR_PHASES : RHT_PHASES); ++phase) {
        bool same_refresh = true;
        uint32_t lo = 0, hi = UINT32_MAX;
        int32_t delta = 0;
        const struct dhr_row *const base = dhr_at(visit, cells[0], incoming, phase);
        for (unsigned arm = 0; arm < arms; ++arm) {
            const struct dhr_row *const r = dhr_at(visit, cells[arm], incoming, phase);
            const uint32_t earliest = r->s.stamp[2] - r->s.edge[1];
            const uint32_t latest = r->s.stamp[2] - r->s.edge[0];
            if (earliest > lo)
                lo = earliest;
            if (latest < hi)
                hi = latest;
            const int32_t span = first ? r->first : r->clocks;
            delta += arm == 0 || arm == 3 ? span : -span;
            if (train && memcmp(base->s.beam, r->s.beam, sizeof r->s.beam))
                same_refresh = false;
        }

        if (lo <= hi && same_refresh) {
            accu_timing_check(result, delta, bounds.min, bounds.max);
        } else
            matched = false;
    }
    return matched;
}

static bool dhr_score_isolated(struct accu_result *result, unsigned visit)
{
    bool matched = true;
    const unsigned first[] = {dhr_isolated_cell(DHR_FIRST, 0, DHR_DIRTY),
                              dhr_isolated_cell(DHR_FIRST, 0, DHR_CLEAN)};
    matched &= dhr_contrast(result, visit, first, 2, true, 0, (struct band){0, 0});
    for (unsigned gap = 0; gap < RHT_GAPS; ++gap) {
        const int32_t recovery = gap < 3 ? 3 - gap : 0;
        const unsigned dirty_clean[] = {
            dhr_isolated_cell(DHR_LW, gap, DHR_DIRTY), dhr_isolated_cell(DHR_ALU, gap, DHR_DIRTY),
            dhr_isolated_cell(DHR_LW, gap, DHR_CLEAN), dhr_isolated_cell(DHR_ALU, gap, DHR_CLEAN),
        };
        matched &= dhr_contrast(result, visit, dirty_clean, 4, false, 0, (struct band){0, 0});

        for (unsigned state = DHR_CLEAN; state <= DHR_DIRTY; ++state) {
            const unsigned recovery_cells[] = {
                dhr_isolated_cell(DHR_LW, gap, state), dhr_isolated_cell(DHR_ALU, gap, state),
                dhr_isolated_cell(DHR_LW, gap, DHR_HIT), dhr_isolated_cell(DHR_ALU, gap, DHR_HIT),
            };
            matched &= dhr_contrast(result, visit, recovery_cells, 4, false, 0, (struct band){recovery, recovery});
        }
    }
    return matched;
}

static bool dhr_score_spill(struct accu_result *result, unsigned visit)
{
    bool matched = true;
    for (unsigned gap = 1; gap <= 3; gap += 2)
        for (unsigned state = DHR_HIT; state <= DHR_CLEAN; ++state) {
            for (unsigned store = DHR_SW; store <= DHR_SW_DEP; ++store) {
                const unsigned reload[] = {dhr_spill_cell(store + 2, gap, state), dhr_spill_cell(store, gap, state)};
                /* §4.6.7 predicts one PClock for adjacent resident SW/LW. */
                matched &= dhr_contrast(result, visit, reload, 2, false, 0, (struct band){1, 1});
            }
            for (unsigned store = DHR_SW; store <= DHR_SW_LW; store += 2) {
                const unsigned dependence[] = {dhr_spill_cell(store + 1, gap, state), dhr_spill_cell(store, gap, state)};
                matched &= dhr_contrast(result, visit, dependence, 2, false, 0, (struct band){0, 0});
            }
        }
    return matched;
}

/* The successor is resident. Extra time there reveals work that remained
 * outstanding after the dirty replacement returned. */
static void dhr_score(struct accu_result *result)
{
    /* The isolated and spill controls keep the original Count-half bands.
       The RHT1 clean control also admits a 50-clock lead. */
    for (unsigned i = 0; i < DHR_REPORT.complete; ++i) {
        const struct dhr_row *const r = &DHR_REPORT.rows[i];
        if (r->op == DHR_FIRST) {
            accu_timing_check(result, r->first, r->state == DHR_HIT ? 3 : 36, r->state == DHR_HIT ? 3 : 37);
        } else if (r->op < DHR_TRAIN_ALU) {
            const int32_t reload = r->op >= DHR_SW_LW;
            const int32_t recovery = r->state != DHR_HIT && r->op != DHR_ALU && r->gap < 3 ? 3 - r->gap : 0;
            const int32_t base = r->state == DHR_HIT ? 16 : 49;
            const int32_t span = base + recovery + reload;
            accu_timing_check(result, r->clocks, span, span + (r->state != DHR_HIT));
        } else {
            /* Count halves alone exchange spans between cold and warm
               runs. The witnessed DPC origin fixes all six train phases. */
            static const uint8_t train_clocks[2][2][DHR_PHASES] = {
                {{179, 180, 179, 179, 180, 179}, {197, 198, 197, 197, 198, 197}},
                {{185, 187, 186, 185, 187, 186}, {203, 204, 203, 203, 204, 203}},
            };
            const int32_t span = train_clocks[r->op - DHR_TRAIN_ALU][r->state - DHR_CLEAN][r->phase];
            accu_timing_check(result, r->clocks, span, span);
        }
    }

    for (unsigned visit = 0; visit < RHT_REPEATS; ++visit) {
        const unsigned train_alu[] = {DHR_TRAIN_FIRST + 1, DHR_TRAIN_FIRST};
        const unsigned train_lw[] = {DHR_TRAIN_FIRST + 3, DHR_TRAIN_FIRST + 2};
        bool matched = dhr_score_isolated(result, visit);
        matched &= dhr_score_spill(result, visit);
        for (unsigned incoming = 0; incoming < DHR_INCOMING; ++incoming) {
            matched &= dhr_contrast(result, visit, train_alu, 2, false, incoming, (struct band){18, 18});
            matched &= dhr_contrast(result, visit, train_lw, 2, false, incoming, (struct band){17, 18});
        }
        if (!matched) {
            accu_exact(result, BAD_EDGE, 0);
            return;
        }
    }
}

static void dhr_capture(struct accu_result *result)
{
    (void)result;
    DHR_REPORT.elapsed = TICKS_READ() - DHR_REPORT.elapsed;
    accu_probe_capture(DHR_ID, &DHR_REPORT, offsetof(struct dhr_packet, rows) +
                       DHR_REPORT.complete * sizeof(struct dhr_row));
}

static void dhr_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    uint32_t stack;
    asm volatile("move %0,$sp" : "=r"(stack));

    memset(&DHR_REPORT, 0, offsetof(struct dhr_packet, rows));
    DHR_REPORT.magic = DHR_MAGIC;
    DHR_REPORT.version = 4;
    DHR_REPORT.stride = sizeof(struct dhr_row);
    DHR_REPORT.count = DHR_ROWS;
    DHR_REPORT.elapsed = start;
    DHR_REPORT.code = LRS_CODE;
    DHR_REPORT.body = LRS_CODE + LRS_BODY_OFF;
    DHR_REPORT.close = LRS_CODE + RHT_CLOSE;
    DHR_REPORT.demand = LRS_DEMAND;
    DHR_REPORT.victim = DHR_VICTIM;
    DHR_REPORT.hit = RHT_HIT;
    DHR_REPORT.primer = LRS_DEMAND + LRS_PRIME;
    DHR_REPORT.scan = RHT_FB;
    DHR_REPORT.sp = stack;
    DHR_REPORT.phase_origin = start;

    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(dhr_capture);
    DHR_REPORT.before = accu_refresh_devices_busy();
    if (DHR_REPORT.before || 4 * (dhr_end - dhr_image) != LRS_CODE_BYTES ||
        4 * (dhr_phase_end - dhr_phase_image) != DHR_PHASE_CODE_BYTES || !rht_configure(RHT_FB)) {
        DHR_REPORT.flags = BAD_SETUP;
        goto done;
    }
    rht_prepare(RHT_FB);

    if (!rht_stop_after_empty(DHR_REPORT.video) || !accu_rdp_entry_phase(&DHR_REPORT.rcp_origin)) {
        DHR_REPORT.flags = BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)LRS_CODE, dhr_image, LRS_CODE_BYTES);
    bool installed_train = false;
    unsigned installed_cell = UINT32_MAX;
    for (unsigned visit = 0; visit < RHT_REPEATS; ++visit) {
        for (unsigned i = 0; i < DHR_VISIT_ROWS; ++i) {
            struct dhr_row *const r = &DHR_REPORT.rows[DHR_REPORT.complete++];
            dhr_select(r, visit, i);
            const bool train = r->op >= DHR_TRAIN_ALU;
            if (train != installed_train) {
                const uint32_t *const image = train ? dhr_phase_image : dhr_image;
                accu_install_code((void *)LRS_CODE, image, train ? DHR_PHASE_CODE_BYTES : LRS_CODE_BYTES);
                installed_train = train;
                installed_cell = UINT32_MAX;
            }
            if (r->cell != installed_cell) {
                dhr_install(r);
                installed_cell = r->cell;
            }
            RHT_WORK.line = r->line;
            RHT_WORK.s.prime[2] = train ? DHR_REPORT.rcp_origin : DHR_REPORT.phase_origin;
            r->flags = dhr_seed(r);
            r->ri[0] = *rht_ri;
            const unsigned phase = train ? r->phase : accu_count_phase_relative(r->phase, DHR_REPORT.phase_origin);
            const unsigned completed =
                ((unsigned (*)(const void *, struct rht_live *, const void *, unsigned))LRS_CODE)
                ((const void *)LRS_DEMAND, &RHT_WORK, (const void *)RHT_HIT, phase);
            r->ri[1] = *rht_ri;
            r->s = RHT_WORK.s;
            if (!completed) {
                r->flags |= BAD_EDGE;
                DHR_REPORT.flags |= r->flags;
                goto done;
            }
            r->flags |= dhr_inspect(r);
            DHR_REPORT.flags |= r->flags;
        }
    }

    const volatile uint32_t *const scan = UncachedAddr((void *)RHT_FB);
    if (scan[0] != RHT_COLOR || scan[RHT_SCAN_WORDS - 1] != RHT_COLOR)
        DHR_REPORT.flags |= BAD_DATA;
done:
    DHR_REPORT.after = accu_refresh_devices_busy();
    if (DHR_REPORT.after)
        DHR_REPORT.flags |= BAD_DEVICE;
    accu_exact(result, DHR_REPORT.flags, 0);
    if (!DHR_REPORT.flags) {
        accu_exact(result, DHR_REPORT.complete, DHR_ROWS);

        if (DHR_REPORT.complete == DHR_ROWS)
            dhr_score(result);
    }
}

#undef DHR_REPORT
