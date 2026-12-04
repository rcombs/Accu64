#include "rdp_test.h"

#include <libdragon.h>

enum {
    QUEUE_WRAP_START = 0xfffff8, QUEUE_LOW_LIST = 0x40, QUEUE_LOW_END = 0x340,
    QUEUE_HIGH_START = 0x380, QUEUE_HIGH_END = 0x3c0, QUEUE_BYTES = 0x400,
    QUEUE_SP_CODE = 0x760, QUEUE_SP_DATA = 0x690, QUEUE_MI_SP = 1, QUEUE_HOLD = 4096,
};
enum { QUEUE_FULLSYNC, QUEUE_NOP, QUEUE_START_ONLY, QUEUE_ARMS };
enum {
    QUEUE_OLD_DP, QUEUE_OLD_ACK, QUEUE_SP, QUEUE_SP_ACK, QUEUE_LOW, QUEUE_START, QUEUE_END,
    QUEUE_RELEASE, QUEUE_RAW_DP, QUEUE_DP_ACK, QUEUE_TERMINAL, QUEUE_DRAIN, QUEUE_EDGES,
};
enum { LOW_COLOR = 0x91c791c7, HIGH_COLOR = 0x6c256c25, PIXEL_GUARD = 0x42134213 };

static volatile uint32_t *const low = (void *)0xa0000000;
static volatile uint32_t *const sp_imem = (void *)0xa4001000;
static volatile uint32_t *const sp_dmem = (void *)0xa4000000;
static volatile uint32_t *const sp_pc = (void *)0xa4080000;

#define LATE(name) __attribute__((aligned(64), section(".gnu.linkonce.b.accu64_" #name)))
static uint32_t prime[2] LATE(wrap_queue_prime);
static uint32_t pixels[8] LATE(wrap_queue_pixels);

struct queue_edge { uint32_t tick, start, end, current, status, mi, sp, pc; };
struct queue_run {
    uint32_t valid, failed, low_pixel, high_pixel, guard, final_high, opcode;
    uint32_t start_lo, start_hi, end_lo, end_hi, irq_lo, irq_hi;
    struct queue_edge edge[QUEUE_EDGES];
};
static struct queue_run wrap_queue_runs[QUEUE_ARMS] LATE(wrap_queue_runs);
static bool restored;

static uint32_t phys(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static void sample(struct queue_run *r, unsigned index, uint32_t start)
{
    struct queue_edge *e = &r->edge[index];
    e->tick = TICKS_READ() - start;
    e->start = dpc[DPC_START];
    e->end = dpc[DPC_END];
    e->current = dpc[DPC_CURRENT];
    e->status = dpc[DPC_STATUS];
    e->mi = *mi_interrupt;
    e->sp = *sp_status;
    e->pc = *sp_pc;
    r->valid |= 1u << index;
}

static void stage_fill(unsigned address, uint32_t target, uint32_t pixel, uint32_t opcode)
{
    const uint32_t words[] = {
        0xe7000000, 0, 0xff100003, target, 0xed000000, 0x00010004,
        0xef300000, 0, 0xf7000000, pixel, 0xf600c000, 0,
        0xe7000000, 0, opcode, 0x56a1bc23,
    };
    for (unsigned i = 0; i < sizeof words / sizeof *words; ++i)
        low[address / 4 + i] = words[i];
}

static bool wait_current(uint32_t end)
{
    uint32_t t = TICKS_READ();
    do {
        if (dpc[DPC_CURRENT] == end && !(dpc[DPC_STATUS] & DPC_BUSY))
            return true;
    } while (TICKS_READ() - t < TICKS_FROM_MS(10));
    return false;
}

static bool signal_sp(struct queue_run *r, uint32_t start)
{
    const uint32_t program[] = {
        0xac080690, 0xac000698,      /* Preserve r8 and mark the saved value valid. */
        0x34080010, 0x40882000,      /* SET_INTR through MTC0 SP_STATUS. */
        0x8c080690, 0xac000694,      /* Restore r8 and seal the witness. */
        0x08000000 | ((QUEUE_SP_CODE + 24) / 4), 0,
    };
    /* Retire the CPU's IRQ clear while halted, before the RSP asserts MI.SP. */
    *sp_status = 2 | 4 | 8 | 0x20 | 0x80;
    dma_barrier();
    uint32_t t = TICKS_READ();
    while (!(*sp_status & 1u)) {
        if (TICKS_READ() - t >= TICKS_FROM_MS(5))
            return false;
    }
    for (unsigned i = 0; i < sizeof program / sizeof *program; ++i)
        sp_imem[QUEUE_SP_CODE / 4 + i] = program[i];
    sp_dmem[(QUEUE_SP_DATA + 4) / 4] = sp_dmem[(QUEUE_SP_DATA + 8) / 4] = UINT32_MAX;
    *sp_pc = QUEUE_SP_CODE;
    dma_barrier();
    *sp_status = 1;
    t = TICKS_READ();
    while (!(*mi_interrupt & QUEUE_MI_SP) || sp_dmem[(QUEUE_SP_DATA + 4) / 4]) {
        if (TICKS_READ() - t >= TICKS_FROM_MS(5)) {
            sample(r, QUEUE_SP, start);
            *sp_status = 8;
            dma_barrier();
            sample(r, QUEUE_SP_ACK, start);
            return false;
        }
    }
    sample(r, QUEUE_SP, start);
    *sp_status = 8;
    dma_barrier();
    sample(r, QUEUE_SP_ACK, start);
    const struct queue_edge *signal = &r->edge[QUEUE_SP];
    return (signal->mi & (MI_DP | QUEUE_MI_SP)) == QUEUE_MI_SP &&
           !(signal->sp & 0xfu) && !(r->edge[QUEUE_SP_ACK].mi & (MI_DP | QUEUE_MI_SP));
}

static void stop_sp(void)
{
    *sp_status = 2 | 4 | 8;
    dma_barrier();
    if (!sp_dmem[(QUEUE_SP_DATA + 8) / 4] && sp_dmem[(QUEUE_SP_DATA + 4) / 4]) {
        /* Restore r8 if a failed observation interrupted the task before its restore. */
        sp_imem[QUEUE_SP_CODE / 4] = 0x8c080690;
        sp_imem[QUEUE_SP_CODE / 4 + 1] = 0;
        sp_imem[QUEUE_SP_CODE / 4 + 2] = 0x0000000d;
        *sp_pc = QUEUE_SP_CODE;
        dma_barrier();
        *sp_status = 1 | 4 | 8 | 0x80;
        uint32_t t = TICKS_READ();
        while (!(*sp_status & 2u) && TICKS_READ() - t < TICKS_FROM_MS(5)) {}
        *sp_status = 2 | 4 | 8;
    }
}

static bool wrapped_owns_current(const struct queue_edge *edge)
{
    return edge->current > 0 && edge->current < QUEUE_LOW_END;
}

static void trial(struct queue_run *r, unsigned arm)
{
    const bool both = arm != QUEUE_START_ONLY;
    const bool full = arm != QUEUE_NOP;
    volatile uint32_t *const color = UncachedAddr(pixels);
    for (unsigned n = 0; n < QUEUE_BYTES / 4; ++n)
        low[n] = 0;
    r->opcode = full ? 0xa9ab5c21 : 0x80ab5c21;
    stage_fill(QUEUE_LOW_LIST, phys(pixels), LOW_COLOR, r->opcode);
    stage_fill(QUEUE_HIGH_START, phys(pixels + 4), HIGH_COLOR, 0);
    low[QUEUE_HIGH_END / 4] = 0xe9000000;
    color[0] = color[1] = color[4] = color[5] = 0x12341234;
    color[2] = color[6] = PIXEL_GUARD;
    dma_barrier();

    uint32_t start = TICKS_READ();
    dpc[DPC_START] = phys(prime);
    dpc[DPC_END] = phys(prime) + 8;
    if (!accu_rdp_wait_dp() || !wait_current(phys(prime) + 8)) {
        r->failed |= 1;
        return;
    }
    sample(r, QUEUE_OLD_DP, start);
    *mi_mode = 0x800;
    dma_barrier();
    sample(r, QUEUE_OLD_ACK, start);
    if (r->edge[QUEUE_OLD_ACK].mi & (MI_DP | QUEUE_MI_SP))
        r->failed |= 1;
    if (!signal_sp(r, start))
        r->failed |= 2;

    dpc[DPC_STATUS] = 8; /* Freeze dispatch while the low range fills the command FIFO. */
    dpc[DPC_START] = QUEUE_WRAP_START;
    dpc[DPC_END] = QUEUE_LOW_END;
    uint32_t t = TICKS_READ();
    while (TICKS_READ() - t < 256) {}
    sample(r, QUEUE_LOW, start);
    r->start_lo = TICKS_READ() - start;
    dpc[DPC_START] = QUEUE_HIGH_START;
    dma_barrier();
    r->start_hi = TICKS_READ() - start;
    sample(r, QUEUE_START, start);
    if (both) {
        r->end_lo = TICKS_READ() - start;
        dpc[DPC_END] = QUEUE_HIGH_END;
        dma_barrier();
        r->end_hi = TICKS_READ() - start;
        sample(r, QUEUE_END, start);
    }
    const struct queue_edge *lo = &r->edge[QUEUE_LOW], *st = &r->edge[QUEUE_START], *en = &r->edge[QUEUE_END];
    const unsigned valid = START_VALID | END_VALID;
    if (!wrapped_owns_current(lo) || (lo->status & valid) || lo->end != QUEUE_LOW_END ||
        !wrapped_owns_current(st) || (st->status & valid) != START_VALID ||
        st->start != QUEUE_HIGH_START || st->end != QUEUE_LOW_END ||
        (both && (!wrapped_owns_current(en) || (en->status & valid) != valid ||
                  en->start != QUEUE_HIGH_START || en->end != QUEUE_HIGH_END)))
        r->failed |= 4;

    t = TICKS_READ();
    dpc[DPC_STATUS] = 4;
    sample(r, QUEUE_RELEASE, start);
    uint32_t last_clear = 0;
    do {
        uint32_t tick = TICKS_READ() - t;
        if ((*mi_interrupt & MI_DP) && !r->irq_hi) {
            r->irq_lo = last_clear;
            r->irq_hi = TICKS_READ() - t;
            sample(r, QUEUE_RAW_DP, start);
            *mi_mode = 0x800;
            dma_barrier();
            sample(r, QUEUE_DP_ACK, start);
        } else if (!r->irq_hi) {
            last_clear = tick;
        }
    } while (TICKS_READ() - t < QUEUE_HOLD);
    sample(r, QUEUE_TERMINAL, start);
    r->low_pixel = color[0];
    r->high_pixel = color[4];
    r->guard = color[2];
    if (!!r->irq_hi != full || (r->edge[QUEUE_DP_ACK].mi & (MI_DP | QUEUE_MI_SP)) ||
        (r->edge[QUEUE_TERMINAL].mi & (MI_DP | QUEUE_MI_SP)))
        r->failed |= 8;
    if (r->low_pixel != LOW_COLOR || color[1] != LOW_COLOR || color[2] != PIXEL_GUARD ||
        color[6] != PIXEL_GUARD)
        r->failed |= 16;

    const struct queue_edge *terminal = &r->edge[QUEUE_TERMINAL];
    if (terminal->start != QUEUE_HIGH_START || terminal->end != (both ? QUEUE_HIGH_END : QUEUE_LOW_END))
        r->failed |= 128;
    if (full) {
        const struct queue_edge *dp = &r->edge[QUEUE_RAW_DP];
        const struct queue_edge *ack = &r->edge[QUEUE_DP_ACK];
        unsigned pending = both ? valid : START_VALID;
        if (!(dp->mi & MI_DP) || (dp->mi & QUEUE_MI_SP) || !wrapped_owns_current(dp) ||
            (dp->status & valid) != pending || (ack->status & valid) != pending ||
            (terminal->status & valid) != pending || dp->current != ack->current ||
            ack->current != terminal->current || r->high_pixel != 0x12341234)
            r->failed |= 128;
    } else if ((terminal->status & valid) || terminal->current != QUEUE_HIGH_END || r->high_pixel != HIGH_COLOR) {
        r->failed |= 128;
    }

    dpc[DPC_END] = QUEUE_HIGH_END + 8;
    if (!wait_current(QUEUE_HIGH_END + 8) || !accu_rdp_wait_dp())
        r->failed |= 32;
    sample(r, QUEUE_DRAIN, start);
    r->final_high = color[4];
    if (r->final_high != HIGH_COLOR || color[5] != HIGH_COLOR || color[6] != PIXEL_GUARD ||
        (r->edge[QUEUE_DRAIN].mi & (MI_DP | QUEUE_MI_SP)) != MI_DP)
        r->failed |= 64;
    *mi_mode = 0x800;
    stop_sp();
}

void accu_rdp_wrap_queue(struct accu_result *result)
{
    memset(wrap_queue_runs, 0, sizeof wrap_queue_runs);
    restored = false;
    if (!accu_rdp_wrap_begin(result, QUEUE_BYTES))
        return;
    prime[0] = 0xe9000000;
    prime[1] = 0;
    data_cache_hit_writeback(prime, sizeof prime);
    data_cache_hit_writeback_invalidate(pixels, sizeof pixels);
    uint32_t failed = 0;
    for (unsigned arm = 0; arm < QUEUE_ARMS; ++arm) {
        trial(&wrap_queue_runs[arm], arm);
        failed |= wrap_queue_runs[arm].failed << (8 * arm);
        if (wrap_queue_runs[arm].failed & (1 | 32))
            break;
    }
    restored = accu_rdp_wrap_finish();
    accu_exact(result, failed | ((uint32_t)!restored << 24), 0);
}

void accu_rdp_wrap_queue_emit(unsigned id, struct text_chunk *chunk,
                             void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id != RDP_WRAP_QUEUE_ID)
        return;
    for (unsigned arm = 0; arm < QUEUE_ARMS; ++arm) {
        const struct queue_run *r = &wrap_queue_runs[arm];
        if (!r->valid && !r->failed)
            continue;
        emit(chunk, "ACCU64/1 RDPQUEUE %u %u %02x %04x %08x %08x %08x %08x %08x %u %u %u %u %u %u %u\n",
             id, arm, r->failed, r->valid, r->opcode, r->low_pixel, r->high_pixel, r->guard, r->final_high,
             r->start_lo, r->start_hi, r->end_lo, r->end_hi, r->irq_lo, r->irq_hi, restored);
        for (unsigned i = 0; i < QUEUE_EDGES; ++i) {
            const struct queue_edge *e = &r->edge[i];
            if (r->valid & (1u << i))
                emit(chunk, "ACCU64/1 RDPQUEUEEDGE %u %u %u %u %06x %06x %06x %03x %02x %03x %03x\n",
                     id, arm, i, e->tick, e->start, e->end, e->current, e->status, e->mi, e->sp, e->pc);
        }
    }
}
