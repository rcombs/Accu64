#include "test_policy.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "rdp_end_ram_layout.h"
#include "rdp_test.h"
#include "contention/device_overlap.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <rdk.h>

static volatile uint32_t *const mi_mask = (void *)0xA430000C;
static volatile uint32_t *const sp_dmem = (void *)0xA4000000;
static volatile uint32_t *const sp_imem = (void *)0xA4001000;
static volatile uint32_t *const sp_pc = (void *)0xA4080000;
static uint32_t line[2] __attribute__((aligned(16)));
static uint32_t saved_status, saved_mask;

enum { SP_CODE = 0x760, SP_DATA = 0x690 };
static uint32_t sp_backup[16], sp_data_backup[5], saved_sp_pc, saved_sp_status;
static bool own_sp;

static uint32_t write_flags(uint32_t flags)
{
    uint32_t command = 0;
    for (unsigned bit = 0; bit < 3; ++bit)
        command |= (flags & (1u << bit) ? 2u : 1u) << (bit * 2);
    return command;
}

enum accu_rdp_entry accu_rdp_prepare_entry(void)
{
    enum { GCLK = 0x08, TMEM_BUSY = 0x10, PIPE_BUSY = 0x20, CLEAR_COUNTERS = 0x3c0 };
    const uint32_t status = dpc[DPC_STATUS];
    if ((status & (DPC_BUSY | TMEM_BUSY)) || (*mi_interrupt & MI_DP))
        return ACCU_RDP_ENTRY_BUSY;

    /* FullSync publishes MI.DP. Keep the interrupt masked while it belongs
     * to the runner. STATUS bits 6–9 clear the counters (SGI RSP Guide §c11). */
    const uint32_t irq_mask = *mi_mask;
    *mi_mask = 0x400;
    dpc[DPC_STATUS] = write_flags(0);
    void *const backing = ACCU_SCRATCH(rdp_entry_list);
    data_cache_hit_writeback_invalidate(backing, ACCU_rdp_entry_list_BYTES);
    volatile uint32_t *const commands = UncachedAddr(backing);
    commands[0] = 0xe9000000u;
    commands[1] = 0;
    dma_barrier();
    const uint32_t begin = PhysicalAddr(backing), end = begin + 8;
    dpc[DPC_START] = begin;
    dpc[DPC_END] = end;
    dma_barrier();

    const uint32_t start = TICKS_READ();
    bool settled;
    do {
        settled = (*mi_interrupt & MI_DP) && dpc[DPC_CURRENT] == end &&
                  !(dpc[DPC_STATUS] & (DPC_BUSY | GCLK | TMEM_BUSY | PIPE_BUSY));
    } while (!settled && TICKS_READ() - start < TICKS_FROM_MS(2));
    if (*mi_interrupt & MI_DP)
        *mi_mode = 0x800;
    dpc[DPC_STATUS] = write_flags(status & 7u) | (settled ? CLEAR_COUNTERS : 0);
    dma_barrier();
    const bool acknowledged = !(*mi_interrupt & MI_DP);
    *mi_mask = irq_mask & MI_DP ? 0x800 : 0x400;
    dma_barrier();
    return settled && acknowledged ? ACCU_RDP_ENTRY_SETTLED : ACCU_RDP_ENTRY_FAILED;
}

__attribute__((section(".accu64_guarded_call.text")))
bool accu_rdp_entry_phase(uint32_t *origin)
{
    uint32_t sr = C0_STATUS();
    C0_WRITE_STATUS(sr & ~1u);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    volatile uint32_t *const prime = UncachedAddr(ACCU_SCRATCH(dcr_source) + ERA_PRIMER_OFFSET);
    *prime = ERA_PRIMER_WORD;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_work), sizeof(struct era_sample));
    struct era_sample *const sample = UncachedAddr(ACCU_SCRATCH(dcr_work));
    accu_install_code(ACCU_SCRATCH(dcr_code), accu_era_image,
                      (accu_era_end - accu_era_image) * sizeof *accu_era_image);

    /* Six ERA1 sweeps share one Count origin. Leave room for every
     * bounded RI dwell and the six MMIO samples before Count rollover. */
    while (TICKS_READ() >= UINT32_MAX - 0x20000u) {}
    const uint32_t status = dpc[DPC_STATUS];
    unsigned slow = 0;
    bool valid = true;
    for (unsigned phase = 0; phase < 6; ++phase) {
        sample->edge[1] = 0;
        ((era_sampler *)(uintptr_t)ERA_CODE)((uintptr_t)&dpc[DPC_STATUS], (uintptr_t)prime, sample, phase);
        uint32_t clocks;
        if (!sample->edge[1] || sample->edge[1] - sample->edge[0] > 96 ||
            (sample->ri[0] ^ sample->ri[1]) != 0x10000u ||
            sample->prime_value != ERA_PRIMER_WORD || sample->value != status ||
            !accu_count_phase_cycles(sample->stamp, &clocks) ||
            2u * (sample->stamp[2] % 3u) + sample->stamp[1] - sample->stamp[0] - 1u != phase ||
            (clocks != 27 && clocks != 28)) {
            valid = false;
            break;
        }
        if (clocks == 28) {
            slow |= 1u << phase;
            if (!(phase & 1u))
                *origin = sample->stamp[2];
        }
    }
    C0_WRITE_STATUS(sr);
    return valid && (slow == 0x09 || slow == 0x12 || slow == 0x24);
}

void accu_rdp_restore(void)
{
    if (own_sp) {
        *sp_status = 2 | 4 | 8;
        for (unsigned i = 0; i < 16; ++i)
            sp_imem[SP_CODE / 4 + i] = sp_backup[i];
        for (unsigned i = 0; i < 5; ++i)
            sp_dmem[SP_DATA / 4 + i] = sp_data_backup[i];
        *sp_pc = saved_sp_pc;
        *sp_status = (saved_sp_status & 0x40 ? 0x100 : 0x80) |
                     (saved_sp_status & 0x20 ? 0x40 : 0x20);
    }
    *mi_mode = 0x800;  /* Acknowledge DP for a test-owned FullSync. */
    dpc[DPC_STATUS] = write_flags(saved_status);
    *mi_mask = saved_mask & MI_DP ? 0x800 : 0x400;
}

bool accu_rdp_claim(struct accu_result *result)
{
    own_sp = false;
    saved_status = dpc[DPC_STATUS] & 7;
    saved_mask = *mi_mask;
    if ((*mi_interrupt & MI_DP) || (dpc[DPC_STATUS] & DPC_BUSY)) {
        accu_skip(result, 1);
        return false;
    }
    accu_on_cleanup(accu_rdp_restore);
    *mi_mask = 0x400;
    dpc[DPC_STATUS] = write_flags(0);
    return true;
}

static bool drain(uint32_t end)
{
    uint32_t start = TICKS_READ();
    do {
        if (dpc[DPC_CURRENT] == end && !(dpc[DPC_STATUS] & (START_VALID | END_VALID)))
            return true;
    } while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(10));
    return false;
}

bool accu_rdp_wait_dp(void)
{
    uint32_t start = TICKS_READ();
    do {
        if (*mi_interrupt & MI_DP)
            return true;
    } while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(10));
    return false;
}

/* The physical dpc-start-gclk-n64-01 fixture observed five combinations of
 * an accepted empty range, one NOP and FullSync. START only changes the
 * pending latch; END acceptance moves CURRENT and wakes the graphics clock
 * even for an empty range. Only FullSync raises MI.DP. Compare settled
 * states here, since CPU instruction scheduling differs from the old guest.
 * These tests own the DPC cursor and completed command range. */
static uint32_t command(unsigned bytes, bool full_sync)
{
    uint32_t from = (uintptr_t)line & 0x1FFFFFFF;
    line[0] = full_sync ? 0xE9000000 : 0;
    line[1] = 0;
    data_cache_hit_writeback(line, sizeof line);
    dpc[DPC_START] = from;
    dma_barrier();
    uint32_t failed = (dpc[DPC_STATUS] & START_VALID) ? 0 : 1;
    dpc[DPC_END] = from + bytes;
    dma_barrier();
    failed |= !drain(from + bytes) << 1;
    if (full_sync)
        failed |= !accu_rdp_wait_dp() << 2;

    uint32_t settle = TICKS_READ();
    while ((uint32_t)(TICKS_READ() - settle) < 4096) {}
    failed |= ((dpc[DPC_STATUS] & 0x7FF) != (full_sync ? 0x80 : 0xA8)) << 3;
    failed |= (!!(*mi_interrupt & MI_DP) != full_sync) << 4;
    *mi_mode = 0x800;
    dma_barrier();
    failed |= !!(*mi_interrupt & MI_DP) << 5;
    return failed;
}

static void range_case(struct accu_result *result, bool prime, unsigned bytes, bool full_sync)
{
    if (!accu_rdp_claim(result))
        return;
    uint32_t prelude = prime ? command(8, true) : 0;
    accu_exact(result, command(bytes, full_sync) | (prelude << 8), 0);
}

#define RANGE_CASE(name, prime, bytes, sync) \
    static void name(struct accu_result *r) { range_case(r, prime, bytes, sync); }
RANGE_CASE(initial_empty, false, 0, false)
RANGE_CASE(full_sync_after_empty, false, 8, true)
RANGE_CASE(empty_after_sync, true, 0, false)
RANGE_CASE(second_full_sync, true, 8, true)
RANGE_CASE(nop_after_sync, true, 8, false)

static bool claim_rdp_sp(void)
{
    saved_sp_status = *sp_status;
    if ((saved_sp_status & 0xF) != 1 || (*mi_interrupt & 1))
        return false;
    saved_sp_pc = *sp_pc;
    for (unsigned i = 0; i < 16; ++i)
        sp_backup[i] = sp_imem[SP_CODE / 4 + i];
    for (unsigned i = 0; i < 5; ++i)
        sp_data_backup[i] = sp_dmem[SP_DATA / 4 + i];
    own_sp = true;
    return true;
}

static bool rsp_command(uint32_t command, uint32_t *before, uint32_t *after)
{
    /* Use spare local memory, preserving both scratch GPRs inside the
     * program. Encodings below use the architectural scalar instruction
     * format; DPC_STATUS is RSP COP0 register 11. */
#define SW(reg, slot) (0xAC000000u | ((reg) << 16) | (SP_DATA + (slot) * 4))
#define LW(reg, slot) (0x8C000000u | ((reg) << 16) | (SP_DATA + (slot) * 4))
    static const uint32_t instructions[16] = {
        SW(10, 0), SW(11, 1), 0x400A5800, 0, SW(10, 2), LW(11, 4), 0, 0x408B5800,
        0, 0, 0x400A5800, 0, SW(10, 3), LW(10, 0), LW(11, 1), 0x0000000D,
    };
#undef SW
#undef LW
    if (!claim_rdp_sp())
        return false;
    for (unsigned i = 0; i < 16; ++i)
        sp_imem[SP_CODE / 4 + i] = instructions[i];
    sp_dmem[SP_DATA / 4 + 4] = command;
    *sp_pc = SP_CODE;
    dma_barrier();
    *sp_status = 1 | 4 | 8 | 0x20 | 0x80;
    uint32_t start = TICKS_READ();
    while ((*sp_status & 3) != 3) {
        if ((uint32_t)(TICKS_READ() - start) >= TICKS_FROM_MS(10))
            return false;
    }
    *before = sp_dmem[SP_DATA / 4 + 2] & 7;
    *after = sp_dmem[SP_DATA / 4 + 3] & 7;
    return *sp_pc == SP_CODE + sizeof instructions;
}

/* With interrupts masked, the RDP fetches one high bus word and a low list below CPU text. */
enum {
    WRAP_START = 0xfffff8, WRAP_LIST = 0x200, WRAP_END = 0x240,
    WRAP_BYTES = WRAP_END + 8, WRAP_HOLD = 4096
};
enum {
    WRAP_FIRST, WRAP_FIRST_ACK, WRAP_FROZEN, WRAP_PENDING, WRAP_DUPLICATE,
    WRAP_TERMINAL, WRAP_SECOND_ACK, WRAP_CLEAN, WRAP_SECOND_DP, WRAP_EDGES
};
_Static_assert(WRAP_BYTES <= 0x400, "Stage commands below the CPU text");
static volatile uint32_t *const wrap_low = (void *)0xa0000000;
static void *const wrap_cached = (void *)0x80000000;
static uint32_t wrap_saved[0x400 / sizeof(uint32_t)]
    __attribute__((section(".gnu.linkonce.b.accu64_wrap_saved")));
#define wrap_pixel ACCU_SCRATCH_ARRAY(rdp_wrap_pixel, uint32_t)
ACCU_SCRATCH_CHECK(rdp_wrap_pixel, (4) * sizeof(uint32_t), 64);
static uint32_t wrap_pending[2] __attribute__((aligned(16)));
static uint32_t wrap_sr;
static unsigned wrap_bytes;
static bool wrap_owned;

struct wrap_edge { uint32_t tick, start, end, current, status, mi, sp, pc; };
struct wrap_run {
    struct wrap_edge edges[WRAP_EDGES];
    uint32_t valid, failed, pixel, expected, low_opcode, queue, full_lo, full_hi;
};
static struct wrap_run wrap_runs[2] __attribute__((section(".gnu.linkonce.b.accu64_wrap_trace")));
static bool wrap_restored;

__attribute__((cold)) static void wrap_restore(void)
{
    if (!wrap_owned)
        return;
    uint32_t status = dpc[DPC_STATUS];
    if (status & DPC_BUSY) {
        dpc[DPC_STATUS] = 0x20; /* Discard commands before restoring this memory. */
        if (status & START_VALID)
            dpc[DPC_END] = dpc[DPC_START]; /* Release the outstanding latch with an empty range. */
    }
    dma_barrier();
    for (unsigned i = 0; i < wrap_bytes / 4; ++i)
        wrap_low[i] = wrap_saved[i];
    dma_barrier();
    inst_cache_hit_invalidate(wrap_cached, wrap_bytes);
    wrap_restored = true;
    for (unsigned i = 0; i < wrap_bytes / 4; ++i)
        wrap_restored &= wrap_low[i] == wrap_saved[i];
    wrap_owned = false;
    accu_rdp_restore();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(wrap_sr) : "memory");
}

__attribute__((cold)) bool accu_rdp_wrap_begin(struct accu_result *result, unsigned bytes)
{
    wrap_restored = false;
    if (!accu_rdp_claim(result))
        return false;
    if (!claim_rdp_sp()) {
        accu_skip(result, 1);
        return false;
    }
    assert(bytes <= sizeof wrap_saved && !(bytes & 7));
    wrap_bytes = bytes;
    __asm__ volatile("mfc0 %0,$12" : "=r"(wrap_sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(wrap_sr & ~1u) : "memory");
    accu_on_cleanup(wrap_restore);
    data_cache_hit_writeback_invalidate(wrap_cached, bytes);
    for (unsigned i = 0; i < bytes / 4; ++i)
        wrap_saved[i] = wrap_low[i];
    wrap_owned = true;
    return true;
}

__attribute__((cold)) bool accu_rdp_wrap_finish(void)
{
    wrap_restore();
    return wrap_restored;
}

__attribute__((cold)) static void wrap_sample(struct wrap_run *r, unsigned edge, uint32_t start)
{
    struct wrap_edge *s = &r->edges[edge];
    s->tick = TICKS_READ() - start;
    s->start = dpc[DPC_START];
    s->end = dpc[DPC_END];
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->sp = *sp_status;
    s->pc = *sp_pc;
    r->valid |= 1u << edge;
}

static bool wrap_sp_active(const struct wrap_edge *s)
{
    return !(s->sp & 0xf) && !(s->mi & 1u);
}

__attribute__((cold)) static void wrap_trial(struct wrap_run *r, bool fullsync)
{
    const uint32_t from = (uintptr_t)line & 0x1fffffffu;
    const uint32_t pending = r->queue = (uintptr_t)wrap_pending & 0x1fffffffu;
    const uint32_t dest = (uintptr_t)wrap_pixel & 0x1fffffffu;
    r->expected = 0x9c679c67;
    r->low_opcode = fullsync ? 0xa9ab5c21 : 0x80ab5c21;
    const uint32_t list[] = {
        0xe7000000, 0,                 /* PipeSync. */
        0xff100003, dest,              /* RGBA16, four pixels wide. */
        0xed000000, 0x00010004,        /* 4 × 1 scissor. */
        0xef300000, 0,                 /* Fill cycle. */
        0xf7000000, r->expected,
        0xf600c000, 0,                 /* Four pixels in row zero. */
        0xe7000000, 0,
        r->low_opcode, 0x56a1bc23,     /* Only the low six opcode bits vary. */
        0xe9000000, 0,                 /* Guard command outside the range. */
    };
    _Static_assert(sizeof list == WRAP_BYTES - WRAP_LIST, "Keep the authored list bounded");
    for (unsigned i = 0; i < WRAP_LIST / 4; ++i)
        wrap_low[i] = 0;
    for (unsigned i = 0; i < sizeof list / sizeof *list; ++i)
        wrap_low[WRAP_LIST / 4 + i] = list[i];
    volatile uint32_t *pixel = UncachedAddr(wrap_pixel);
    pixel[0] = pixel[1] = 0x12341234;
    pixel[2] = 0x93a193a1;
    dma_barrier();

    uint32_t start = TICKS_READ();
    dpc[DPC_START] = from;
    dpc[DPC_END] = from + 8;
    if (!accu_rdp_wait_dp() || !drain(from + 8))
        r->failed |= 1;
    wrap_sample(r, WRAP_FIRST, start);
    *mi_mode = 0x800;
    dma_barrier();
    wrap_sample(r, WRAP_FIRST_ACK, start);

    if (!(r->edges[WRAP_FIRST].mi & MI_DP) ||
        (r->edges[WRAP_FIRST_ACK].mi & MI_DP))
        r->failed |= 1;

    *sp_pc = SP_CODE;
    *sp_status = 1 | 4 | 8 | 0x20 | 0x80;
    dpc[DPC_STATUS] = 8; /* FREEZE keeps the pending START experiment ordered. */
    dpc[DPC_START] = WRAP_START;
    dpc[DPC_END] = WRAP_END;
    dma_barrier();
    wrap_sample(r, WRAP_FROZEN, start);
    dpc[DPC_START] = pending;
    dma_barrier();
    wrap_sample(r, WRAP_PENDING, start);
    dpc[DPC_START] = from; /* Later START must leave the pending slot alone. */
    dma_barrier();
    wrap_sample(r, WRAP_DUPLICATE, start);
    if ((r->edges[WRAP_FROZEN].status & START_VALID) ||
        !(r->edges[WRAP_PENDING].status & START_VALID) ||
        r->edges[WRAP_FROZEN].end != WRAP_END ||
        r->edges[WRAP_DUPLICATE].end != WRAP_END ||
        r->edges[WRAP_PENDING].start != pending ||
        r->edges[WRAP_DUPLICATE].start != pending ||
        ((r->edges[WRAP_FROZEN].mi | r->edges[WRAP_DUPLICATE].mi) & MI_DP))
        r->failed |= 2;

    uint32_t release = TICKS_READ();
    dpc[DPC_STATUS] = 4;
    uint32_t hi = 0, clear = 0;
    do {
        const uint32_t mi = *mi_interrupt;
        hi = TICKS_READ() - release;
        if (mi & MI_DP) {
            if (!r->full_hi) {
                r->full_lo = clear;
                r->full_hi = hi;
                wrap_sample(r, WRAP_SECOND_DP, start);
            }
        } else {
            clear = hi;
        }

        if (hi >= WRAP_HOLD && dpc[DPC_CURRENT] == WRAP_END)
            break;
    } while (hi < TICKS_FROM_MS(10));
    wrap_sample(r, WRAP_TERMINAL, start);
    r->pixel = pixel[0];
    const struct wrap_edge *terminal = &r->edges[WRAP_TERMINAL];
    if (terminal->current != WRAP_END || terminal->end != WRAP_END ||
        terminal->start != pending || !(terminal->status & START_VALID))
        r->failed |= 4;

    if (!!r->full_hi != fullsync || !!(terminal->mi & MI_DP) != fullsync)
        r->failed |= 8;
    if (r->pixel != r->expected || pixel[1] != r->expected || pixel[2] != 0x93a193a1)
        r->failed |= 16;
    if (!wrap_sp_active(&r->edges[WRAP_DUPLICATE]) || !wrap_sp_active(terminal) ||
        (r->full_hi && !wrap_sp_active(&r->edges[WRAP_SECOND_DP])))
        r->failed |= 32;
    *mi_mode = 0x800;
    dma_barrier();
    wrap_sample(r, WRAP_SECOND_ACK, start);

    if (r->edges[WRAP_SECOND_ACK].mi & (MI_DP | 1u))
        r->failed |= 64;

    /* Grant the pending range only after scoring the wrapped execution. */
    *sp_status = 2 | 4 | 8;
    if (terminal->start != pending || !(terminal->status & START_VALID)) {
        r->failed |= 128;
        return;
    }
    dpc[DPC_END] = pending + 8;
    if (!drain(pending + 8) || !accu_rdp_wait_dp())
        r->failed |= 128;
    wrap_sample(r, WRAP_CLEAN, start);
    *mi_mode = 0x800;
    dma_barrier();
}

/* The command cursor can wrap while SP is still active. Finish the SP side
 * independently before relying on the final memory image. */
static bool finish_wrap_rsp(void)
{
    /* A CPU HALT in the delay slot can keep the loop's redirect across
     * an SP_PC write. Run through a BREAK before returning IMEM to the
     * caller. The old redirect and the new entry both land at SP_CODE. */
    *sp_status = SP_WSTATUS_SET_HALT;
    dma_barrier();
    sp_imem[SP_CODE / 4] = 0;
    sp_imem[SP_CODE / 4 + 1] = 0;
    sp_imem[SP_CODE / 4 + 2] = 0x0000000d; /* BREAK */
    *sp_pc = SP_CODE;
    dma_barrier();
    *sp_status = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_INTR_BREAK;
    const uint32_t stopped = SP_STATUS_HALTED | SP_STATUS_BROKE;
    const uint32_t start = TICKS_READ();
    while ((*sp_status & stopped) != stopped) {
        if (TICKS_READ() - start >= TICKS_FROM_MS(10))
            return false;
    }
    return *sp_pc == SP_CODE + 12 && !(*mi_interrupt & 1u);
}

__attribute__((cold)) static void wrapped_fullsync(struct accu_result *result)
{
    for (unsigned i = 0; i < 2; ++i)
        wrap_runs[i] = (struct wrap_run){0};
    if (!accu_rdp_wrap_begin(result, WRAP_BYTES))
        return;

    line[0] = wrap_pending[0] = 0xe9000000;
    line[1] = wrap_pending[1] = 0;
    data_cache_hit_writeback(line, sizeof line);
    data_cache_hit_writeback(wrap_pending, sizeof wrap_pending);
    data_cache_hit_writeback_invalidate(wrap_pixel, sizeof wrap_pixel);
    sp_imem[SP_CODE / 4] = 0x08000000 | (SP_CODE / 4); /* Running loop, no GPR writes. */
    sp_imem[SP_CODE / 4 + 1] = 0;
    dma_barrier();
    wrap_trial(&wrap_runs[0], true);
    if (!(wrap_runs[0].failed & 128))
        wrap_trial(&wrap_runs[1], false);

    const bool stopped = finish_wrap_rsp();
    wrap_restore();
    accu_exact(result, wrap_runs[0].failed | (wrap_runs[1].failed << 8) |
               ((uint32_t)!wrap_restored << 16) | ((uint32_t)!stopped << 17), 0);
}

__attribute__((cold)) void accu_rdp_wrap_emit(unsigned id, struct text_chunk *chunk,
                                             void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id != RDP_WRAP_ID) {
        accu_rdp_wrap_queue_emit(id, chunk, emit);
        accu_rdp_texture_load_emit(id, chunk, emit);
        accu_rsp_graphics_break_emit(id, chunk, emit);
        accu_copy_0d_emit(id, chunk, emit);
        accu_rdp_copy32_emit(id, chunk, emit);
        accu_imem_halt_emit(id, chunk, emit);
        accu_rdp_tlut_emit(id, chunk, emit);
        accu_rdp_loadblock_emit(id, chunk, emit);
        accu_rdp_deferred_sync_emit(id, chunk, emit);
        accu_rdp_partial_freeze_emit(id, chunk, emit);
        accu_rdp_opaque_emit(id, chunk, emit);
        accu_rdp_end_extensions_emit(id, chunk, emit);
        accu_rdp_triangle_visibility_emit(id, chunk, emit);
        accu_rdp_disjoint_triangle_emit(id, chunk, emit);
        accu_rdp_frozen_queue_emit(id, chunk, emit);
        return;
    }

    for (unsigned arm = 0; arm < 2; ++arm) {
        const struct wrap_run *r = &wrap_runs[arm];
        if (!r->valid)
            continue;
        emit(chunk, "ACCU64/1 RDPWRAP %u %u %02x %04x %08x %08x %08x %06x %u %u %u\n",
             id, arm, r->failed, r->valid, r->pixel, r->expected, r->low_opcode,
             r->queue, r->full_lo, r->full_hi, wrap_restored);
        for (unsigned edge = 0; edge < WRAP_EDGES; ++edge) {
            if (!(r->valid & (1u << edge)))
                continue;
            const struct wrap_edge *s = &r->edges[edge];
            emit(chunk, "ACCU64/1 RDPWRAPEDGE %u %u %u %u %06x %06x %06x %03x %02x %03x %03x\n",
                 id, arm, edge, s->tick, s->start, s->end, s->current, s->status, s->mi, s->sp, s->pc);
        }
    }
}

/* Pairs of clear/set commands sent in one DPC_STATUS write retain the old
 * bit when both commands are present. One selected command still works,
 * and bits without a command don't change. Hardware control is
 * dpc-status-pairs-n64-01, 68 CPU and RSP arms, packet f9441e74…
 * Compare all samples and ensure writes didn't retarget the cursor. */
/* Write the same DPC_STATUS clear/set pairs from the CPU and RSP.
 * Neither bit or both bits together preserve the old flag. Check the
 * writer's readback where available, the immediate and delayed CPU views,
 * and that a flag change did not move CURRENT. */
static void status_pair(struct accu_result *result, unsigned initial, unsigned command, bool rsp_writer)
{
    if (!accu_rdp_claim(result))
        return;
    uint32_t clear = dpc[DPC_STATUS] & 7;
    dpc[DPC_STATUS] = write_flags(initial);
    dma_barrier();
    uint32_t before = dpc[DPC_STATUS] & 7;
    uint32_t current = dpc[DPC_CURRENT];

    uint32_t sp_before = 0, sp_after = 0;
    if (rsp_writer) {
        if (!rsp_command(command, &sp_before, &sp_after)) {
            if (own_sp)
                accu_exact(result, 0x80000000, 0);
            else
                accu_skip(result, 1);
            return;
        }
    } else {
        dpc[DPC_STATUS] = command;
    }
    dma_barrier();

    uint32_t after = dpc[DPC_STATUS] & 7;
    uint32_t hold = TICKS_READ();
    while ((uint32_t)(TICKS_READ() - hold) < 128) {}
    uint32_t delayed = dpc[DPC_STATUS] & 7;
    uint32_t retargeted = current != dpc[DPC_CURRENT];
    uint32_t expected = initial;
    for (unsigned bit = 0; bit < 3; ++bit) {
        unsigned pair = (command >> (2 * bit)) & 3;
        if (pair == 1)
            expected &= ~(1u << bit);

        if (pair == 2)
            expected |= 1u << bit;
    }
    uint32_t value = sp_before << 18 | sp_after << 15 | clear << 12 |
                     before << 9 | after << 6 | delayed << 3 | retargeted;
    uint32_t wanted = initial << 9 | expected << 6 | expected << 3;
    if (rsp_writer)
        wanted |= initial << 18 | expected << 15;
    accu_exact(result, value, wanted);
}

#define PAIR_CASE(id, initial, command) \
    static void cpu_##id(struct accu_result *r) { status_pair(r, initial, command, false); } \
    static void rsp_##id(struct accu_result *r) { status_pair(r, initial, command, true); }
#include "rdp_pairs.inc"
#undef PAIR_CASE

void accu_rdp_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

bool accu_frozen_queue_latches;

static const struct accu_parameter_alias aliases_1109[] = {
    {"latches", &accu_frozen_queue_latches, 1, sizeof accu_frozen_queue_latches},
};

static const struct accu_parameter_range ranges_308[] = {
    {0x4, 0x8, 4, "Scope"},
};

static const struct accu_parameters parameters_308 = {
    .ranges = ranges_308,
    .range_count = 1
};

static const struct accu_parameters parameters_1109 = {
    .aliases = aliases_1109,
    .alias_count = 1
};

static const struct accu_parameter_range ranges_1137[] = {
    {0x4, 0x5, 1, "Extension startup"},
};

static const struct accu_parameters parameters_1137 = {
    .ranges = ranges_1137,
    .range_count = 1
};

static const struct accu_parameter_range ranges_1140[] = {
    {0x1, 0x2, 1, "Blend scanout"},
};

static const struct accu_parameters parameters_1140 = {
    .ranges = ranges_1140,
    .range_count = 1
};

const struct accu_test_service service_1125 = {
    .order = 3, .after_rows = accu_rdp_capture_boot_tmem
};

const struct accu_test_meta accu_meta_308 = {
    .parameters = &parameters_308
};

static const struct accu_parameter_range ranges_1106[] = {
    {IMEM_WRITE_APERTURE_SCOPE, IMEM_WRITE_APERTURE_SCOPE, 1, "Write apertures"},
};
static const struct accu_parameters parameters_1106 = {.ranges=ranges_1106, .range_count=1};
const struct accu_test_meta accu_meta_1106 = {.parameters=&parameters_1106};

const struct accu_test_meta accu_meta_1109 = {
    .parameters = &parameters_1109
};

const struct accu_test_meta accu_meta_1125 = {
    .service = &service_1125
};

static const struct accu_link_placement medium_placement[] = {
    {.object="rdp_medium_row.o", .rank=47},
    {.section=".text.accu64.after_scopes.final.3.medium", .rank=47},
    {.section=".rodata.accu64.after_scopes.final.3.medium", .rank=47},
};

const struct accu_test_meta accu_meta_1137 = {
    .placements = medium_placement,
    .placement_count = sizeof medium_placement / sizeof *medium_placement,
    .parameters = &parameters_1137
};

const struct accu_test_meta accu_meta_1140 = {
    .parameters = &parameters_1140
};

ACCU_TEST_TABLE(accu_rdp_tests) = {
    {300, "RDP initial empty range", initial_empty, .emit = accu_rdp_report},
    {301, "RDP first FullSync", full_sync_after_empty, .emit = accu_rdp_report},
    {302, "RDP empty after FullSync", empty_after_sync, .emit = accu_rdp_report},
    {303, "RDP second FullSync", second_full_sync, .emit = accu_rdp_report},
    {304, "RDP NOP after FullSync", nop_after_sync, .emit = accu_rdp_report},
    {RDP_WRAP_ID, "rdp.wrapped-low-fullsync", wrapped_fullsync, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_COPY_STALL_ID, "rdp.copy-triangle-stall", accu_rdp_copy_stall, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY_RECT_FIRST, "rdp.copy32-rectangle-aligned", accu_rdp_copy_rect_aligned, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY_RECT_LAST, "rdp.copy32-rectangle-offset", accu_rdp_copy_rect_offset, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_308},
    {RDP_WRAP_QUEUE_ID, "rdp.wrapped-queued-start-end", accu_rdp_wrap_queue, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_TEXTURE_LOAD_ID, "rdp.texture-load-timing", accu_rdp_texture_load, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_TEXTURE_DXT_ID, "rdp.texture-load-nonzero-dxt", accu_rdp_texture_dxt, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_TEXTURE_WIDTH_ID, "rdp.texture-load-image-width", accu_rdp_texture_width, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_OPAQUE_TRIANGLE_ID, "rdp.opaque-triangle-timing", accu_rdp_opaque_triangle, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_OPAQUE_MODE_ID, "rdp.opaque-triangle-image-read", accu_rdp_opaque_mode, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_OPAQUE_PLACEMENT_ID, "rdp.opaque-triangle-placement", accu_rdp_opaque_placement, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RDP_OPAQUE_DEVICE_PLACEMENT_ID, "rdp.opaque-triangle-device-placement", accu_rdp_opaque_device_placement, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RDP_END_EXTENSIONS_ID, "rdp.paced-end-extensions", accu_rdp_end_extensions, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_TEXTURE_USE_ID, "rdp.texture-use-timing", accu_rdp_texture_use, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_FIRST_EXTENSION_ID, "rdp.leading-pipesync-first-extension", accu_rdp_first_extension, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1137},
    {RDP_TRIANGLE_VISIBILITY_ID, "rdp.triangle-visibility-before-fullsync", accu_rdp_triangle_visibility, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_DISJOINT_TRIANGLE_ID, "rdp.triangle-disjoint-continuation", accu_rdp_disjoint_triangle, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_BLEND_FIFO_ID, "rdp.compare-blend-fetch-and-retirement", accu_rdp_blend_fifo, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1140},
    {RDP_OPAQUE_OPCODE_ID, "rdp.opaque-shade-texture-z", accu_rdp_opaque_opcode, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_DP_IP2_ID, "rdp.fullsync-ip2-publication", accu_rdp_dp_ip2, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_NOP_LOOKAHEAD_ID, "rdp.0d-nop-placement", accu_rdp_nop_lookahead, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RDP_DRAINED_FREEZE_ID, "rdp.freeze-after-current-end", accu_rdp_drained_freeze, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_SHADE_BLEND_ID, "rdp.shade-blend-paced-timing", accu_rdp_shade_blend, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_SHADE_NARROW_ID, "rdp.shade-blend-narrow-timing", accu_rdp_shade_narrow, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RSP_GRAPHICS_BREAK_ID, "rsp.break-while-graphics-pending", accu_rsp_graphics_break, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_COPY_0D_FIRST, "rdp.copy16-0d-controls", accu_copy_0d_controls, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY_0D_FIRST + 1, "rdp.copy16-0d-straight-z", accu_copy_0d_straight_z, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY_0D_LAST, "rdp.copy16-0d-steep-z", accu_copy_0d_steep_z, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_TMEM_TAG_FIRST, "rdp.copy16-0d-tmem-tags-a", accu_copy_tmem_tags_a, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_TMEM_TAG_LAST, "rdp.copy16-0d-tmem-tags-b", accu_copy_tmem_tags_b, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY32_EMPTY_ID, "rdp.copy32-triangle-empty", accu_rdp_copy32_empty, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY32_COVERED_ID, "rdp.copy32-triangle-covered", accu_rdp_copy32_covered, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY_LATCH_FIRST, "rdp.copy16-0d-load-only", accu_copy_load_only, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY_LATCH_FIRST + 1, "rdp.copy16-0d-stw-a", accu_copy_stw_a, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY_LATCH_FIRST + 2, "rdp.copy16-0d-stw-b", accu_copy_stw_b, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_COPY_LATCH_LAST, "rdp.copy16-0d-z-operands", accu_copy_z_words, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_TLUT_FORWARD_ID, "rdp.tlut.forward-multirow-fullsync", accu_rdp_tlut_forward, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_TLUT_REVERSED_ID, "rdp.tlut.reversed-s-noop", accu_rdp_tlut_reversed, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_LOADBLOCK_FIRST, "rdp.loadblock-loadtile.controls", accu_rdp_loadblock_controls, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_LOADBLOCK_FIRST + 1, "rdp.loadblock-loadtile.stall", accu_rdp_loadblock_stall, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_LOADBLOCK_LAST, "rdp.loadblock-loadtile.wrapped", accu_rdp_loadblock_wrapped, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_DEFERRED_SYNC_ID, "rdp.fullsync.deferred-fifo-tail", accu_rdp_deferred_sync, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1124},
    {RDP_PARTIAL_FREEZE_ID, "rdp.fetch.partial-triangle-freeze-end-only", accu_rdp_partial_freeze, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_BOOT_TMEM_ID, "rdp.boot-tmem", accu_rdp_boot_tmem_result, 1, .emit = accu_rdp_report, .meta = &accu_meta_1125},
    {RDP_TMEM_LINE_ID, "rdp.copy16-0d-tmem-render-line-3", accu_copy_tmem_line, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RSP_IMEM_HALT_ID, "rsp.imem-halt-queued-drain", accu_imem_halt_select, .expansion = 1, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW, .meta=&accu_meta_1106},
    {RSP_IMEM_HALT_BLOCKED_ID, "rsp.imem-halt-blocked-dpc", accu_imem_halt_blocked, .expansion = 1, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_FROZEN_QUEUE_ID, "rdp.copy16-frozen-pending-range", accu_rdp_frozen_queue, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD, .meta = &accu_meta_1109},
    {310, "DPC CPU " "0" "/" "0x01", cpu_310, .emit = accu_rdp_report},
    {311, "DPC CPU " "0" "/" "0x02", cpu_311, .emit = accu_rdp_report},
    {312, "DPC CPU " "0" "/" "0x03", cpu_312, .emit = accu_rdp_report},
    {313, "DPC CPU " "7" "/" "0x01", cpu_313, .emit = accu_rdp_report},
    {314, "DPC CPU " "7" "/" "0x02", cpu_314, .emit = accu_rdp_report},
    {315, "DPC CPU " "7" "/" "0x03", cpu_315, .emit = accu_rdp_report},
    {316, "DPC CPU " "0" "/" "0x04", cpu_316, .emit = accu_rdp_report},
    {317, "DPC CPU " "0" "/" "0x08", cpu_317, .emit = accu_rdp_report},
    {318, "DPC CPU " "0" "/" "0x0C", cpu_318, .emit = accu_rdp_report},
    {319, "DPC CPU " "7" "/" "0x04", cpu_319, .emit = accu_rdp_report},
    {320, "DPC CPU " "7" "/" "0x08", cpu_320, .emit = accu_rdp_report},
    {321, "DPC CPU " "7" "/" "0x0C", cpu_321, .emit = accu_rdp_report},
    {322, "DPC CPU " "0" "/" "0x10", cpu_322, .emit = accu_rdp_report},
    {323, "DPC CPU " "0" "/" "0x20", cpu_323, .emit = accu_rdp_report},
    {324, "DPC CPU " "0" "/" "0x30", cpu_324, .emit = accu_rdp_report},
    {325, "DPC CPU " "7" "/" "0x10", cpu_325, .emit = accu_rdp_report},
    {326, "DPC CPU " "7" "/" "0x20", cpu_326, .emit = accu_rdp_report},
    {327, "DPC CPU " "7" "/" "0x30", cpu_327, .emit = accu_rdp_report},
    {328, "DPC CPU " "0" "/" "0x3F", cpu_328, .emit = accu_rdp_report},
    {329, "DPC CPU " "1" "/" "0x3F", cpu_329, .emit = accu_rdp_report},
    {330, "DPC CPU " "2" "/" "0x3F", cpu_330, .emit = accu_rdp_report},
    {331, "DPC CPU " "3" "/" "0x3F", cpu_331, .emit = accu_rdp_report},
    {332, "DPC CPU " "4" "/" "0x3F", cpu_332, .emit = accu_rdp_report},
    {333, "DPC CPU " "5" "/" "0x3F", cpu_333, .emit = accu_rdp_report},
    {334, "DPC CPU " "6" "/" "0x3F", cpu_334, .emit = accu_rdp_report},
    {335, "DPC CPU " "7" "/" "0x3F", cpu_335, .emit = accu_rdp_report},
    {336, "DPC CPU " "0" "/" "0x5B", cpu_336, .emit = accu_rdp_report},
    {337, "DPC CPU " "1" "/" "0x5B", cpu_337, .emit = accu_rdp_report},
    {338, "DPC CPU " "2" "/" "0x5B", cpu_338, .emit = accu_rdp_report},
    {339, "DPC CPU " "3" "/" "0x5B", cpu_339, .emit = accu_rdp_report},
    {340, "DPC CPU " "4" "/" "0x5B", cpu_340, .emit = accu_rdp_report},
    {341, "DPC CPU " "5" "/" "0x5B", cpu_341, .emit = accu_rdp_report},
    {342, "DPC CPU " "6" "/" "0x5B", cpu_342, .emit = accu_rdp_report},
    {343, "DPC CPU " "7" "/" "0x5B", cpu_343, .emit = accu_rdp_report},
    {310 + 34, "DPC RSP " "0" "/" "0x01", rsp_310, .emit = accu_rdp_report},
    {311 + 34, "DPC RSP " "0" "/" "0x02", rsp_311, .emit = accu_rdp_report},
    {312 + 34, "DPC RSP " "0" "/" "0x03", rsp_312, .emit = accu_rdp_report},
    {313 + 34, "DPC RSP " "7" "/" "0x01", rsp_313, .emit = accu_rdp_report},
    {314 + 34, "DPC RSP " "7" "/" "0x02", rsp_314, .emit = accu_rdp_report},
    {315 + 34, "DPC RSP " "7" "/" "0x03", rsp_315, .emit = accu_rdp_report},
    {316 + 34, "DPC RSP " "0" "/" "0x04", rsp_316, .emit = accu_rdp_report},
    {317 + 34, "DPC RSP " "0" "/" "0x08", rsp_317, .emit = accu_rdp_report},
    {318 + 34, "DPC RSP " "0" "/" "0x0C", rsp_318, .emit = accu_rdp_report},
    {319 + 34, "DPC RSP " "7" "/" "0x04", rsp_319, .emit = accu_rdp_report},
    {320 + 34, "DPC RSP " "7" "/" "0x08", rsp_320, .emit = accu_rdp_report},
    {321 + 34, "DPC RSP " "7" "/" "0x0C", rsp_321, .emit = accu_rdp_report},
    {322 + 34, "DPC RSP " "0" "/" "0x10", rsp_322, .emit = accu_rdp_report},
    {323 + 34, "DPC RSP " "0" "/" "0x20", rsp_323, .emit = accu_rdp_report},
    {324 + 34, "DPC RSP " "0" "/" "0x30", rsp_324, .emit = accu_rdp_report},
    {325 + 34, "DPC RSP " "7" "/" "0x10", rsp_325, .emit = accu_rdp_report},
    {326 + 34, "DPC RSP " "7" "/" "0x20", rsp_326, .emit = accu_rdp_report},
    {327 + 34, "DPC RSP " "7" "/" "0x30", rsp_327, .emit = accu_rdp_report},
    {328 + 34, "DPC RSP " "0" "/" "0x3F", rsp_328, .emit = accu_rdp_report},
    {329 + 34, "DPC RSP " "1" "/" "0x3F", rsp_329, .emit = accu_rdp_report},
    {330 + 34, "DPC RSP " "2" "/" "0x3F", rsp_330, .emit = accu_rdp_report},
    {331 + 34, "DPC RSP " "3" "/" "0x3F", rsp_331, .emit = accu_rdp_report},
    {332 + 34, "DPC RSP " "4" "/" "0x3F", rsp_332, .emit = accu_rdp_report},
    {333 + 34, "DPC RSP " "5" "/" "0x3F", rsp_333, .emit = accu_rdp_report},
    {334 + 34, "DPC RSP " "6" "/" "0x3F", rsp_334, .emit = accu_rdp_report},
    {335 + 34, "DPC RSP " "7" "/" "0x3F", rsp_335, .emit = accu_rdp_report},
    {336 + 34, "DPC RSP " "0" "/" "0x5B", rsp_336, .emit = accu_rdp_report},
    {337 + 34, "DPC RSP " "1" "/" "0x5B", rsp_337, .emit = accu_rdp_report},
    {338 + 34, "DPC RSP " "2" "/" "0x5B", rsp_338, .emit = accu_rdp_report},
    {339 + 34, "DPC RSP " "3" "/" "0x5B", rsp_339, .emit = accu_rdp_report},
    {340 + 34, "DPC RSP " "4" "/" "0x5B", rsp_340, .emit = accu_rdp_report},
    {341 + 34, "DPC RSP " "5" "/" "0x5B", rsp_341, .emit = accu_rdp_report},
    {342 + 34, "DPC RSP " "6" "/" "0x5B", rsp_342, .emit = accu_rdp_report},
    {343 + 34, "DPC RSP " "7" "/" "0x5B", rsp_343, .emit = accu_rdp_report},
    {RDP_LOADBLOCK_SPAN_FIRST, "rdp.loadblock-loadtile.span-2049", accu_rdp_loadblock_span_2049, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_LOADBLOCK_SPAN_FIRST + 1, "rdp.loadblock-loadtile.span-2689", accu_rdp_loadblock_span_2689, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {RDP_LOADBLOCK_SPAN_LAST, "rdp.loadblock-loadtile.span-3329", accu_rdp_loadblock_span_3329, .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_COLD},
    {0},
};

void accu_rdp_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_rdp_wrap_emit(id, chunk, line);
    accu_rdp_copy_emit(id, chunk, line);
}
