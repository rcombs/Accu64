enum { SEAM_ARMS = 3, SEAM_CHECKPOINTS = 5, SEAM_OBSERVERS = 1 + SEAM_CHECKPOINTS };
static const unsigned seam_arms[SEAM_ARMS] = {ROW_IDLE, ROW_SAME_256, ROW_SPLIT_256};
static const unsigned seam_checkpoint[SEAM_CHECKPOINTS] = {4, 12, 20, 29, 44};

struct seam_trial {
    struct row_trial row;
    struct page_snapshot snapshot;
};

static struct seam_trial (*seam_trace)[ROW_PAIRS][SEAM_OBSERVERS][SEAM_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_rsp_seam_trace")));

/* Move the page seam through the transfer. The cost of a split depends on how
 * much of the row remains after the boundary. */
static uint32_t score_dma_seam(struct seam_trial (*observers)[SEAM_ARMS])
{
    struct seam_trial *const quiet = observers[0];
    const struct prefix_irq_window *const idle = &quiet[0].row.irq;
    const struct prefix_irq_window *const same = &quiet[1].row.irq;
    const struct prefix_irq_window *const split = &quiet[2].row.irq;
    if ((!accu_timing_at_least(idle->lo, 303) || !accu_timing_at_most(idle->hi, 358) ||
         !accu_timing_at_least(same->lo, 1810) || !accu_timing_at_most(same->hi, 1930) ||
         !accu_timing_at_least(split->lo, 2046) || !accu_timing_at_most(split->hi, 2166)))
        quiet[0].row.failed |= ROW_TIMING;

    if ((!accu_timing_at_least((int32_t)split->lo - (int32_t)same->hi, 172) ||
         !accu_timing_at_most((int32_t)split->hi - (int32_t)same->lo, 300)))
        quiet[2].row.failed |= ROW_SPLIT_TIMING;
    uint32_t failed = quiet[0].row.failed | quiet[2].row.failed;

    for (unsigned a = 1; a < SEAM_ARMS; ++a) {
        bool intermediate = false;
        for (unsigned o = 1; o < SEAM_OBSERVERS; ++o) {
            struct seam_trial *const t = &observers[o][a];
            const struct page_snapshot *const s = &t->snapshot;
            const uint32_t first = s->dram_first - t->row.source;
            const uint32_t last = s->dram_last - t->row.source;
            const uint32_t local = s->local - ROW_LOCAL;
            intermediate |= first == 128 || first == 256;
            /* DRAM brackets the other MMIO reads. A forward parcel may
             * retire every time the CPU crosses the bus. */
            if (first > last || last > ROW_SIZE || local < first || local > last ||
                ((first | local | last) & 7u))
                t->row.failed |= ROW_CURSOR;
            failed |= t->row.failed;
        }
        if (!intermediate) {
            observers[0][a].row.failed |= ROW_CURSOR;
            failed |= ROW_CURSOR;
        }
    }
    return failed;
}

__attribute__((cold)) static void rsp_dma_seam(struct accu_result *result)
{
    static __typeof__(*seam_trace) layout[ROW_PASSES] ACCU_TRACE_LAYOUT;
    seam_trace = accu_trace_work(&layout, sizeof layout);
    memset(seam_trace, 0, ROW_PASSES * sizeof *seam_trace);
    const unsigned words = accu_rsp_row_end - accu_rsp_row_begin;
    if (!prepare_dma_row(result, words))
        return;
    const uint32_t arena = (uintptr_t)row_arena & 0x007fffffu;

    uint32_t failed = 0;
    for (unsigned pass = 0; pass < ROW_PASSES; ++pass)
        for (unsigned p = 0; p < ROW_PAIRS; ++p) {
            const unsigned pair = pass ? ROW_PAIRS - 1 - p : p;
            for (unsigned o = 0; o < SEAM_OBSERVERS; ++o) {
                const unsigned observer = pass ? SEAM_OBSERVERS - 1 - o : o;
                const unsigned delay = observer ? seam_checkpoint[observer - 1] : 0;
                for (unsigned a = 0; a < SEAM_ARMS; ++a) {
                    const unsigned arm = pass ? SEAM_ARMS - 1 - a : a;
                    struct seam_trial *const t = &seam_trace[pass][pair][observer][arm];
                    const bool complete = measure_row(&t->row, arena + pair * ROW_PAIR_BYTES,
                                                      pair, seam_arms[arm], observer ? 1 : 32, words,
                                                      delay, observer ? &t->snapshot : NULL);
                    failed |= t->row.failed;
                    if (!complete)
                        goto done;
                }
            }
            failed |= score_dma_seam(seam_trace[pass][pair]);
        }
done:
    data_cache_hit_writeback(seam_trace, ROW_PASSES * sizeof *seam_trace);

    data_cache_hit_writeback(&seam_trace, sizeof seam_trace);
    accu_exact_scored(result, failed, ROW_TIMING | ROW_ALIGNMENT | ROW_SPLIT_TIMING);
}

__attribute__((cold)) static void emit_dma_seam(struct text_chunk *chunk, rsp_timing_text_line emit)
{
    if (!seam_trace)
        return;
    for (unsigned pass = 0; pass < ROW_PASSES; ++pass)
        for (unsigned pair = 0; pair < ROW_PAIRS; ++pair)
            for (unsigned o = 0; o < SEAM_OBSERVERS; ++o)
                for (unsigned a = 0; a < SEAM_ARMS; ++a) {
                    const struct seam_trial *const t = &seam_trace[pass][pair][o][a];
                    const struct row_trial *const r = &t->row;
                    const struct page_snapshot *const s = &t->snapshot;
                    if (!r->source)
                        continue;
                    emit(chunk, "ACCU64/1 SPSEAM %u %u %u %u %u %u %u %06x %u %u %u %02x\n",
                         RSP_DMA_SEAM_ID, pass, pair, o, a, o ? 1 : 32,
                         o ? seam_checkpoint[o - 1] : 0, r->source, r->beam, r->irq.lo, r->irq.hi, r->failed);
                    if (o)
                        emit(chunk, "ACCU64/1 SPSEAMCURSOR %u %u %u %u %u %u %u %u %u %06x %04x %08x %08x %03x %06x\n",
                             RSP_DMA_SEAM_ID, pass, pair, o, a, s->first_lo, s->first_hi, s->status_hi, s->end,
                             s->dram_first, s->local, s->rd_len, s->wr_len, s->status, s->dram_last);
                    emit(chunk, "ACCU64/1 SPSEAMEND %u %u %u %u %u %02x %02x %03x %03x %04x %06x %08x %08x %u %u %08x %08x\n",
                         RSP_DMA_SEAM_ID, pass, pair, o, a, r->pending, r->ack, r->status, r->pc,
                         r->local, r->dram, r->rd_len, r->wr_len, r->iterations, r->waits,
                         r->hashes[0], r->hashes[1]);
                    if (a && !o) {
                        const struct prefix_irq_window *const b = &seam_trace[pass][pair][o][a - 1].row.irq;
                        if (r->irq.hi && b->hi)
                            emit(chunk, "ACCU64/1 SPSEAMDELTA %u %u %u %u %+d %+d\n",
                                 RSP_DMA_SEAM_ID, pass, pair, a,
                                 (int32_t)r->irq.lo - (int32_t)b->hi, (int32_t)r->irq.hi - (int32_t)b->lo);
                    }
                }
}
