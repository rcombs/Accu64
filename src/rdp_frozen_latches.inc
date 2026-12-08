/* Healthy mapped command custody and pending writes before FREEZE clears. */
enum { LATCH_SHAM, LATCH_OVERWRITE, LATCH_REPLACE, LATCH_MODES };
enum {
    BEFORE_PENDING, AFTER_START1, AFTER_END1, LATCH_SP_RAW, LATCH_SP_ACK,
    AFTER_WRITEBACK, AFTER_START2, AFTER_END2, LATCH_HELD, AFTER_THAW,
    LATCH_DP_RAW, LATCH_DP_ACK, LATCH_DRAINED, LATCH_DONE, LATCH_EDGES
};
enum {
    LATCH_MAGIC = 0x46524c31, LATCH_REPEATS = 2, MARK_WORDS = 4,
    NEW_FIRST = 0x3a173a17, NEW_LAST = 0x07c107c1, SURFACE_GUARD = 0x7a017a01,
    LATCH_WORDS = 14, LATE_FILL_OFFSET = 0x100, FILL_COLOR_WORD = 9
};
static const uint32_t latch_colors[] = {0x32953295, QUEUE_MARK, 0x6b5d6b5d};

struct latch_edge {
    struct queue_sample queue;
    uint32_t hi, marker[3];
};
struct latch_trial {
    uint32_t valid, failed, mode, base, limit, start1, start2, end1, end2;
    uint32_t early_offset, late_offset, early_source, late_source, rewrite_lo, rewrite_hi;
    uint32_t thaw_lo, thaw_hi, irq_lo, irq_hi, guards;
    struct latch_edge edge[LATCH_EDGES];
};
struct latch_packet {
    uint32_t magic, version, ready, count, failed;
    struct latch_trial trial[LATCH_REPEATS][LATCH_MODES];
};
struct latch_surface {
    _Alignas(16) uint32_t guard_before[MARK_WORDS];
    uint32_t pixel[MARK_WORDS];
    uint32_t guard_after[MARK_WORDS];
};
struct latch_storage {
    struct latch_packet packet;
    _Alignas(64) uint32_t commands[3][LATCH_WORDS];
    _Alignas(64) struct latch_surface surface[3];
};
#define latch_storage (*(struct latch_storage *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof latch_storage <= ACCU_probe_packet_BYTES, "Frozen latch storage");
_Static_assert(sizeof(struct latch_edge) == 60 && sizeof(struct latch_trial) == 920, "Frozen latch wire format");

static volatile const struct latch_surface *latch_pixels(void)
{
    return UncachedAddr(latch_storage.surface);
}

static void latch_sample(struct latch_trial *r, unsigned edge, uint32_t epoch)
{
    struct latch_edge *const s = &r->edge[edge];
    read_queue_sample(&s->queue, epoch);
    const volatile struct latch_surface *const surface = latch_pixels();
    for (unsigned i = 0; i < 3; ++i)
        s->marker[i] = surface[i].pixel[0];
    s->hi = TICKS_READ() - epoch;
    r->valid |= 1u << edge;
}

static void build_latch_fill(uint32_t *commands, uint32_t *target, uint32_t x,
                             uint32_t color, bool full_sync)
{
    const uint32_t block[LATCH_WORDS] = {
        0xe7000000, 0, 0xff180003, bus(target), 0xed000000, 0x00010004,
        0xef300000, 0, 0xf7000000, color, 0xf6000000 | x, x,
        full_sync ? 0xe9000000 : 0, 0,
    };
    memcpy(commands, block, sizeof block);
}

static void build_latch_primary(struct latch_trial *r)
{
    memset(frozen_primary, 0, sizeof frozen_primary);
    build_latch_fill(frozen_primary, marks, 0, FIRST_MARK, false);
    build_latch_fill(frozen_primary + LATE_FILL_OFFSET / 4, marks, 0x8000, LAST_MARK, false);
    data_cache_hit_writeback(frozen_primary, sizeof frozen_primary);
    r->early_offset = FILL_COLOR_WORD * 4;
    r->late_offset = LATE_FILL_OFFSET + FILL_COLOR_WORD * 4;
}

static void build_latch_successor(struct latch_trial *r)
{
    const unsigned sync_block = r->mode == LATCH_REPLACE ? 1 : 2;
    for (unsigned i = 0; i < 3; ++i) {
        struct latch_surface *const s = &latch_storage.surface[i];
        for (unsigned word = 0; word < MARK_WORDS; ++word) {
            s->guard_before[word] = s->guard_after[word] = SURFACE_GUARD;
            s->pixel[word] = PREFILL;
        }
        /* The first marker identifies S1. The next two identify the short and
         * long endpoints. Both possible STARTs begin at a complete setup. */
        build_latch_fill(latch_storage.commands[i], s->pixel, 0, latch_colors[i], i == sync_block);
    }
    data_cache_hit_writeback_invalidate(latch_storage.surface, sizeof latch_storage.surface);
    data_cache_hit_writeback(latch_storage.commands, sizeof latch_storage.commands);
    r->start1 = bus(latch_storage.commands[0]);
    r->start2 = bus(latch_storage.commands[1]);
    r->end2 = bus(latch_storage.commands[2]);
    r->end1 = r->start1 + sizeof latch_storage.commands;
}

static bool latch_prefill(const struct latch_edge *s)
{
    return s->queue.before == PREFILL && s->queue.after == PREFILL &&
           s->marker[0] == PREFILL && s->marker[1] == PREFILL && s->marker[2] == PREFILL;
}

static void latch_check_held(struct latch_trial *r)
{
    for (unsigned i = BEFORE_PENDING; i <= LATCH_HELD; ++i) {
        if (!(r->valid & (1u << i)))
            continue;
        const struct latch_edge *s = &r->edge[i];
        const uint32_t mi = i == LATCH_SP_RAW ? QUEUE_MI_SP : 0;
        const uint32_t pending = i == BEFORE_PENDING ? 0 : i == AFTER_START1 ? START_VALID : PENDING;
        if (s->queue.current != r->base + HEALTHY_CURRENT)
            r->failed |= BAD_CURRENT;
        if ((s->queue.status & (PENDING | FREEZE_BIT)) != (pending | FREEZE_BIT) ||
            (s->queue.mi & MI_SP_DP) != mi)
            r->failed |= BAD_HOLD;
        if (s->queue.before != PREFILL || s->queue.after != PREFILL ||
            (s->hi && !latch_prefill(s)))
            r->failed |= BAD_FROZEN_MARK;
        if (i >= AFTER_START1 &&
            (s->queue.start != r->start1 || s->queue.end != (i == AFTER_START1 ? r->limit :
             r->mode == LATCH_REPLACE && i >= AFTER_END2 ? r->end2 : r->end1)))
            r->failed |= BAD_OFFER;
    }
}

static void latch_wait_drain(struct latch_trial *r, uint32_t epoch)
{
    const uint32_t limit = TICKS_FROM_MS(15);
    while (TICKS_READ() - epoch - r->thaw_hi < limit) {
        const uint32_t before = TICKS_READ() - epoch;
        if (!(r->valid & (1u << LATCH_DP_RAW))) {
            if (*mi_interrupt & MI_DP) {
                r->irq_hi = TICKS_READ() - epoch;
                latch_sample(r, LATCH_DP_RAW, epoch);
                *mi_mode = 0x800;
                dma_barrier();
                latch_sample(r, LATCH_DP_ACK, epoch);
            } else {
                r->irq_lo = before;
            }
        }
        const uint32_t current = dpc[DPC_CURRENT];
        if (r->irq_hi && (current == r->end1 || current == r->end2) &&
            !(dpc[DPC_STATUS] & (DPC_BUSY | PIPE_BUSY | FREEZE_BIT)))
            break;
    }
    queue_wait(HOLD_COUNT);
    latch_sample(r, LATCH_DRAINED, epoch);
    *mi_mode = 0x800;
    dma_barrier();
    latch_sample(r, LATCH_DONE, epoch);
}

static void run_latch_trial(struct latch_trial *r, unsigned mode)
{
    struct frozen_run old = {0};
    const uint32_t epoch = TICKS_READ();
    r->mode = mode;
    if (!queue_prime(&old, false, epoch)) {
        r->failed = BAD_PRIME;
        return;
    }
    r->base = old.base;
    r->limit = old.end;
    build_latch_successor(r);
    build_latch_primary(r);

    dpc[DPC_STATUS] = FREEZE_SET_CMD;
    queue_issue(r->base, r->limit);
    queue_wait(HOLD_COUNT);
    latch_sample(r, BEFORE_PENDING, epoch);
    dpc[DPC_START] = r->start1;
    dma_barrier();
    latch_sample(r, AFTER_START1, epoch);
    dpc[DPC_END] = r->end1;
    dma_barrier();
    latch_sample(r, AFTER_END1, epoch);
    queue_sp(&old, epoch);
    r->failed |= old.failed;
    r->edge[LATCH_SP_RAW].queue = old.edge[RAW_SP];
    r->edge[LATCH_SP_ACK].queue = old.edge[SP_ACK];
    r->valid |= (1u << LATCH_SP_RAW) | (1u << LATCH_SP_ACK);

    volatile uint32_t *const primary = UncachedAddr(frozen_primary);
    const uint32_t first = mode == LATCH_OVERWRITE ? NEW_FIRST : FIRST_MARK;
    const uint32_t last = mode == LATCH_OVERWRITE ? NEW_LAST : LAST_MARK;
    r->rewrite_lo = TICKS_READ() - epoch;
    primary[r->early_offset / 4] = first;
    primary[r->late_offset / 4] = last;
    dma_barrier();
    r->rewrite_hi = TICKS_READ() - epoch;
    r->early_source = primary[r->early_offset / 4];
    r->late_source = primary[r->late_offset / 4];
    latch_sample(r, AFTER_WRITEBACK, epoch);

    if (mode == LATCH_REPLACE) {
        dpc[DPC_START] = r->start2;
        dma_barrier();
        latch_sample(r, AFTER_START2, epoch);
        dpc[DPC_END] = r->end2;
        dma_barrier();
        latch_sample(r, AFTER_END2, epoch);
    }
    queue_wait(HOLD_COUNT);
    latch_sample(r, LATCH_HELD, epoch);
    r->thaw_lo = TICKS_READ() - epoch;
    dpc[DPC_STATUS] = FREEZE_CLEAR_CMD;
    dma_barrier();
    r->thaw_hi = TICKS_READ() - epoch;
    latch_sample(r, AFTER_THAW, epoch);
    latch_wait_drain(r, epoch);

    latch_check_held(r);
    const struct latch_edge *const end = &r->edge[LATCH_DRAINED];
    const struct latch_edge *const done = &r->edge[LATCH_DONE];
    if (!r->irq_hi || !(r->edge[LATCH_DP_RAW].queue.mi & MI_DP) ||
        (r->edge[LATCH_DP_ACK].queue.mi & MI_SP_DP) || (done->queue.mi & MI_SP_DP) ||
        (end->queue.status & (DPC_BUSY | PIPE_BUSY | FREEZE_BIT)) ||
        end->queue.current != (mode == LATCH_REPLACE ? r->end2 : r->end1))
        r->failed |= BAD_RELEASE;
    if (r->early_source != first || r->late_source != last || end->queue.before != FIRST_MARK ||
        end->queue.after != last || end->marker[0] != latch_colors[0] || end->marker[1] != latch_colors[1] ||
        end->marker[2] != (mode == LATCH_REPLACE ? PREFILL : latch_colors[2]))
        r->failed |= BAD_MARK;
    const volatile struct latch_surface *const surface = latch_pixels();
    for (unsigned i = 0; i < 3; ++i) {
        for (unsigned w = 0; w < MARK_WORDS; ++w) {
            r->guards += surface[i].guard_before[w] != SURFACE_GUARD;
            r->guards += surface[i].guard_after[w] != SURFACE_GUARD;
            if (w)
                r->guards += surface[i].pixel[w] != PREFILL;
        }
    }
    if (r->guards)
        r->failed |= BAD_MARK;
}

static void run_frozen_latches(struct accu_result *result)
{
    struct latch_packet *const report = &latch_storage.packet;
    memset(report, 0, sizeof *report);
    report->magic = LATCH_MAGIC;
    report->version = 1;
    for (unsigned visit = 0; visit < LATCH_REPEATS; ++visit) {
        for (unsigned step = 0; step < LATCH_MODES; ++step) {
            const unsigned mode = visit ? LATCH_MODES - 1 - step : step;
            struct latch_trial *const r = &report->trial[visit][mode];
            run_latch_trial(r, mode);
            report->count++;
            report->failed |= r->failed << (8 * mode);
            if (r->failed & (BAD_PRIME | BAD_RELEASE))
                goto done;
        }
    }
done:
    report->ready = 1;
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(RDP_FROZEN_QUEUE_ID, report, sizeof *report);
    accu_exact(result, report->failed, 0);
}
