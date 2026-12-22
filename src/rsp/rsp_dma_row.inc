#include "rsp_dma_row.h"

enum {
    ROW_IDLE, ROW_16, ROW_64, ROW_SAME_256, ROW_SAME_160,
    ROW_SPLIT_256, ROW_SPLIT_160, ROW_ARMS,
};
enum {
    ROW_PAGE = 2048, ROW_PAIR_BYTES = 2 * ROW_PAGE, ROW_PAIRS = 2,
    ROW_PASSES = 2, ROW_LENGTHS = 2, ROW_LOCAL = 0x1b8,
    ROW_SIZE = 320, ROW_RESIDUAL = 0xff8,
    ROW_SETUP = 1, ROW_BREAK = 2, ROW_DRAIN = 4, ROW_CURSOR = 8,
    ROW_PAYLOAD = 16, ROW_TIMING = 32, ROW_SPLIT_TIMING = 64, ROW_ALIGNMENT = 128,
};

static const struct row_geometry {
    unsigned offset, bytes;
} row_geometry[ROW_ARMS] = {
    [ROW_IDLE] = {0x100, ROW_SIZE},
    [ROW_16] = {0x160, 16},
    [ROW_64] = {0x160, 64},
    [ROW_SAME_256] = {0x100, ROW_SIZE},
    [ROW_SAME_160] = {0x160, ROW_SIZE},
    [ROW_SPLIT_256] = {ROW_PAGE - 256, ROW_SIZE},
    [ROW_SPLIT_160] = {ROW_PAGE - 160, ROW_SIZE},
};

struct row_trial {
    struct prefix_irq_window irq;
    uint32_t source, beam, vi_h_window, dpc_status, ai_length, before_cause, mask;
    uint32_t status, pc, pending, ack, after_cause;
    uint32_t local, dram, rd_len, wr_len, iterations, waits, hashes[2], failed;
};

static struct row_trial (*row_trace)[ROW_PAIRS][ROW_LENGTHS][ROW_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_rsp_row_trace")));
#define row_arena ACCU_SCRATCH(rsp_row_arena)
ACCU_SCRATCH_CHECK(rsp_row_arena, ROW_PAIR_BYTES * ROW_PAIRS, ROW_PAIR_BYTES * ROW_PAIRS);

extern const uint32_t accu_rsp_row_begin[], accu_rsp_row_end[], accu_rsp_row_offer[];

static uint32_t row_tag(bool dmem, unsigned word, unsigned pair)
{
    return (dmem ? 0x74d14395u : 0x9a6cbe2fu) ^ (word * 0x39cb76f1u) ^ (pair * 0x12800badu);
}

/* The transfer is one logical row even when it crosses a page. Follow the pattern
 * across the split so a repeated or missing piece changes the result. */
static void row_payload(volatile uint32_t *ram, unsigned base, unsigned pair, unsigned arm,
                        unsigned iterations, struct row_trial *t)
{
    const struct row_geometry *const g = &row_geometry[arm];
    const uint32_t input[] = {ROW_LOCAL, base + g->offset, g->bytes - 1, iterations};
    uint32_t ram_hash = 2166136261u, dmem_hash = 2166136261u;
    unsigned bad = 0;
    for (unsigned i = 0; i < ROW_PAIR_BYTES / 4; ++i) {
        const uint32_t expected = row_tag(false, i, pair);

        if (t) {
            const uint32_t actual = ram[i];
            ram_hash = (ram_hash ^ actual) * 16777619u;
            bad |= actual != expected;
        } else {
            ram[i] = expected;
        }
    }
    for (unsigned i = 0; i < 4096 / 4; ++i) {
        const unsigned byte = i * 4, index = (byte - ROW_LOCAL) / 4u;

        uint32_t expected = row_tag(true, i, pair);
        if (byte >= RSP_ROW_INPUT && byte < RSP_ROW_INPUT + sizeof input)
            expected = input[(byte - RSP_ROW_INPUT) / 4];
        if (!t) {
            sp_dmem[i] = expected;
            continue;
        }
        if (byte == RSP_ROW_RESULT || byte == RSP_ROW_RESULT + 4)
            continue;

        if (arm != ROW_IDLE && index < g->bytes / 4)
            expected = row_tag(false, g->offset / 4 + index, pair);
        const uint32_t actual = sp_dmem[i];
        dmem_hash = (dmem_hash ^ actual) * 16777619u;
        bad |= actual != expected;
    }
    if (t) {
        t->hashes[0] = dmem_hash;
        t->hashes[1] = ram_hash;

        if (bad || t->iterations != iterations || (arm == ROW_IDLE && t->waits))
            t->failed |= ROW_PAYLOAD;
    }
}

struct page_snapshot {
    uint32_t first_lo, first_hi, end, dram_first, local, rd_len, wr_len, status, dram_last, status_hi;
};

extern void accu_rsp_page_snapshot(struct prefix_irq_window *, uint32_t timeout,
                                   uint32_t delay, struct page_snapshot *);

static bool measure_row(struct row_trial *t, unsigned base, unsigned pair, unsigned arm,
                        unsigned iterations, unsigned words,
                        unsigned delay, struct page_snapshot *snapshot)
{
    volatile uint32_t *const ram = scratch_uncached(base);
    volatile uint32_t *const ai_length = (void *)0xa4500004;
    t->source = base + row_geometry[arm].offset;
    row_payload(ram, base, pair, arm, iterations, NULL);
    sp_imem[PROGRAM_OFFSET / 4 + (accu_rsp_row_offer - accu_rsp_row_begin)] =
        arm == ROW_IDLE ? 0 : *accu_rsp_row_offer;
    *sp_pc = PROGRAM_OFFSET;
    sync_access();

    if (!wait_beam_line(BRANCH_PHASE - 2) || !wait_beam_line(BRANCH_PHASE)) {
        t->failed |= ROW_SETUP;
        return false;
    }
    t->dpc_status = dpc[DPC_STATUS];
    t->ai_length = *ai_length;
    t->vi_h_window = vi_control[9];
    t->mask = *mi_mask;
    t->before_cause = prefix_cause();
    t->beam = vi_control[4];

    if (t->mask != 1 || (t->before_cause & PREFIX_IP2) ||
        (t->dpc_status & DPC_BUSY) || t->ai_length || t->vi_h_window ||
        (t->beam & 0x3feu) != BRANCH_PHASE) {
        t->failed |= ROW_SETUP;
        return false;
    }
    if (snapshot)
        accu_rsp_page_snapshot(&t->irq, TICKS_FROM_MS(4), delay, snapshot);
    else
        accu_rsp_prefix_cause(&t->irq, TICKS_FROM_MS(4));
    t->pending = *mi_irq;
    t->status = sp_registers[STATUS];
    t->pc = *sp_pc;
    t->local = sp_registers[MEM_ADDR];
    t->dram = sp_registers[DRAM_ADDR];
    t->rd_len = sp_registers[READ_LEN];
    t->wr_len = sp_registers[WRITE_LEN];
    sp_registers[STATUS] = SP_ACK_IRQ;
    sync_access();
    t->ack = *mi_irq;
    t->after_cause = prefix_cause();

    if (!t->irq.hi || !(t->irq.cause & PREFIX_IP2) || !(t->pending & 1u) ||
        (t->ack & 1u) || (t->after_cause & PREFIX_IP2) ||
        (t->status & (SP_HALT | SP_BROKE | SP_STEP | SP_INTR_ON_BREAK)) !=
            (SP_HALT | SP_BROKE | SP_INTR_ON_BREAK) ||
        t->pc != PROGRAM_OFFSET + words * 4)
        t->failed |= ROW_BREAK;
    if (t->status & SP_DMA_FLAGS)
        t->failed |= ROW_DRAIN;
    if (!t->irq.hi || !(t->status & SP_HALT) || (t->status & SP_DMA_FLAGS))
        return false;

    const unsigned bytes = row_geometry[arm].bytes;
    if (arm != ROW_IDLE &&
        (t->local != ROW_LOCAL + bytes || t->dram != t->source + bytes ||
         t->rd_len != ROW_RESIDUAL || t->wr_len != ROW_RESIDUAL))
        t->failed |= ROW_CURSOR;
    t->waits = sp_dmem[RSP_ROW_RESULT / 4];
    t->iterations = sp_dmem[RSP_ROW_RESULT / 4 + 1];
    row_payload(ram, base, pair, arm, iterations, t);
    return true;
}

static uint32_t score_row_timing(struct row_trial (*rows)[ROW_LENGTHS][ROW_ARMS])
{
    /* Midpoints from the new fixture's two page pairs and both traversal
     * orders. Reserve room for beam and poll variation across cold boots. */
    static const uint16_t midpoint[ROW_LENGTHS][ROW_ARMS] = {
        {26, 46, 50, 78, 78, 82, 90},
        {330, 814, 958, 1870, 1870, 2106, 2298},
    };
    uint32_t failed = 0;
    for (unsigned pair = 0; pair < ROW_PAIRS; ++pair)
        for (unsigned length = 0; length < ROW_LENGTHS; ++length) {
            struct row_trial *const row = rows[pair][length];
            const int margin = length ? 64 : 12;
            for (unsigned arm = 0; arm < ROW_ARMS; ++arm) {
                const int center = midpoint[length][arm];
                if ((!accu_timing_at_least((int32_t)row[arm].irq.lo, center - margin) ||
                     !accu_timing_at_most((int32_t)row[arm].irq.hi, center + margin)))
                    row[arm].failed |= ROW_TIMING;
            }
            /* At one read the 256-byte split can overlap the same-page
             * poll bracket. Score the independent contrasts at 32 reads. */
            if (length) {
                const struct prefix_irq_window *a = &row[ROW_SAME_160].irq;
                const struct prefix_irq_window *b = &row[ROW_SAME_256].irq;
                if ((!accu_timing_at_least((int32_t)a->lo - (int32_t)b->hi, -24) ||
                     !accu_timing_at_most((int32_t)a->hi - (int32_t)b->lo, 24)))
                    row[ROW_SAME_160].failed |= ROW_ALIGNMENT;
                for (unsigned split = ROW_SPLIT_256; split <= ROW_SPLIT_160; ++split) {
                    const unsigned same = split == ROW_SPLIT_256 ? ROW_SAME_256 : ROW_SAME_160;
                    const int center = midpoint[length][split] - midpoint[length][same];
                    const struct prefix_irq_window *a = &row[split].irq, *b = &row[same].irq;
                    if ((!accu_timing_at_least((int32_t)a->lo - (int32_t)b->hi, center - margin) ||
                         !accu_timing_at_most((int32_t)a->hi - (int32_t)b->lo, center + margin)))
                        row[split].failed |= ROW_SPLIT_TIMING;
                }
            }
            for (unsigned arm = 0; arm < ROW_ARMS; ++arm)
                failed |= row[arm].failed;
        }
    return failed;
}

static bool prepare_dma_row(struct accu_result *result, unsigned words)
{
    const unsigned registers[] = {1, 2, 3, 4, 5, 6, 7};
    prefix_saved_mask = *mi_mask;
    if (!claim_rsp(result, &restore.state))
        return false;
    save_dma_addresses();
    for (unsigned i = 0; i < 4096 / 4; ++i)
        saved_dma_bank[i] = sp_dmem[i];
    restore.dma_bank = sp_dmem;

    if (words > PROGRAM_WORDS || !save_registers(registers, sizeof registers / sizeof *registers, words)) {
        accu_exact(result, ROW_SETUP, 0);
        return false;
    }
    for (unsigned i = 0; i < sizeof registers / sizeof *registers; ++i)
        restore.dma_register[i] = sp_dmem[SAVED_REGISTER_OFFSET / 4 + i];
    configure_branch_beam(restore_prefix);
    *mi_mask = PREFIX_MI_ONLY_SP;
    write_program(accu_rsp_row_begin, words);
    return true;
}

__attribute__((cold)) static void rsp_dma_row_boundary(struct accu_result *result)
{
    const unsigned words = accu_rsp_row_end - accu_rsp_row_begin;
    static __typeof__(*row_trace) layout[ROW_PASSES] ACCU_TRACE_LAYOUT;
    row_trace = accu_trace_work(&layout, sizeof layout);
    memset(row_trace, 0, ROW_PASSES * sizeof *row_trace);
    if (!prepare_dma_row(result, words))
        return;
    const uint32_t arena = (uintptr_t)row_arena & 0x007fffffu;

    uint32_t failed = 0;
    for (unsigned pass = 0; pass < ROW_PASSES; ++pass) {
        for (unsigned p = 0; p < ROW_PAIRS; ++p)
            for (unsigned l = 0; l < ROW_LENGTHS; ++l)
                for (unsigned a = 0; a < ROW_ARMS; ++a) {
                    const unsigned pair = pass ? ROW_PAIRS - 1 - p : p;
                    const unsigned length = pass ? ROW_LENGTHS - 1 - l : l;
                    const unsigned arm = pass ? ROW_ARMS - 1 - a : a;
                    struct row_trial *const t = &row_trace[pass][pair][length][arm];
                    const bool complete = measure_row(t, arena + pair * ROW_PAIR_BYTES, pair, arm,
                                                      length ? 32 : 1, words, 0, NULL);
                    failed |= t->failed;
                    if (!complete)
                        goto out;
                }
        failed |= score_row_timing(row_trace[pass]);
    }
out:
    data_cache_hit_writeback(row_trace, ROW_PASSES * sizeof *row_trace);

    data_cache_hit_writeback(&row_trace, sizeof row_trace);
    accu_exact_scored(result, failed, ROW_TIMING | ROW_ALIGNMENT | ROW_SPLIT_TIMING);
}

__attribute__((cold)) static void emit_dma_row(struct text_chunk *chunk, rsp_timing_text_line emit)
{
    if (!row_trace)
        return;
    for (unsigned pass = 0; pass < ROW_PASSES; ++pass)
        for (unsigned pair = 0; pair < ROW_PAIRS; ++pair)
            for (unsigned length = 0; length < ROW_LENGTHS; ++length) {
                const struct row_trial *const row = row_trace[pass][pair][length];
                for (unsigned arm = 0; arm < ROW_ARMS; ++arm) {
                    const struct row_trial *const t = &row[arm];
                    if (!t->source)
                        continue;
                    emit(chunk, "ACCU64/1 SPROW %u %u %u %u %u %u %06x %u %u %u %u %02x\n",
                         RSP_DMA_ROW_ID, pass, pair, length ? 32 : 1, arm, row_geometry[arm].bytes,
                         t->source, t->beam, t->irq.release, t->irq.lo, t->irq.hi, t->failed);
                    emit(chunk, "ACCU64/1 SPROWIRQ %u %u %u %u %u %02x %08x %08x %02x %02x %08x %03x %03x\n",
                         RSP_DMA_ROW_ID, pass, pair, length ? 32 : 1, arm, t->mask,
                         t->before_cause, t->irq.cause, t->pending, t->ack, t->after_cause, t->status, t->pc);
                    emit(chunk, "ACCU64/1 SPROWDATA %u %u %u %u %u %04x %06x %08x %08x %u %u %08x %08x %03x %u %08x\n",
                         RSP_DMA_ROW_ID, pass, pair, length ? 32 : 1, arm, t->local, t->dram,
                         t->rd_len, t->wr_len, t->iterations, t->waits, t->hashes[0], t->hashes[1],
                         t->dpc_status, t->ai_length, t->vi_h_window);
                    if (arm && t->irq.hi && row[ROW_IDLE].irq.hi)
                        emit(chunk, "ACCU64/1 SPROWDELTA %u %u %u %u %u %+d %+d\n",
                             RSP_DMA_ROW_ID, pass, pair, length ? 32 : 1, arm,
                             (int32_t)t->irq.lo - (int32_t)row[ROW_IDLE].irq.hi,
                             (int32_t)t->irq.hi - (int32_t)row[ROW_IDLE].irq.lo);
                    const unsigned same = arm == ROW_SPLIT_256 ? ROW_SAME_256 : ROW_SAME_160;
                    if (arm >= ROW_SPLIT_256 && t->irq.hi && row[same].irq.hi)
                        emit(chunk, "ACCU64/1 SPROWSPLIT %u %u %u %u %u %+d %+d\n",
                             RSP_DMA_ROW_ID, pass, pair, length ? 32 : 1, arm,
                             (int32_t)t->irq.lo - (int32_t)row[same].irq.hi,
                             (int32_t)t->irq.hi - (int32_t)row[same].irq.lo);
                }
            }
}
