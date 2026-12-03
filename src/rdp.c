#include "accu64.h"

#include <libdragon.h>

enum {
    DPC_START,
    DPC_END,
    DPC_CURRENT,
    DPC_STATUS,
};
enum {
    START_VALID = 0x400,
    END_VALID = 0x200,
    DMA_BUSY = 0x100,
    COMMAND_BUSY = 0x040,
    MI_DP = 0x20,
    DPC_BUSY = START_VALID | END_VALID | DMA_BUSY | COMMAND_BUSY,
};

static volatile uint32_t *const dpc = (void *)0xA4100000;
static volatile uint32_t *const mi_mode = (void *)0xA4300000;
static volatile uint32_t *const mi_interrupt = (void *)0xA4300008;
static volatile uint32_t *const mi_mask = (void *)0xA430000C;
static volatile uint32_t *const sp_dmem = (void *)0xA4000000;
static volatile uint32_t *const sp_imem = (void *)0xA4001000;
static volatile uint32_t *const sp_status = (void *)0xA4040010;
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

static void restore_dpc(void)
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

static bool claim_dpc(struct accu_result *result)
{
    own_sp = false;
    saved_status = dpc[DPC_STATUS] & 7;
    saved_mask = *mi_mask;
    if ((*mi_interrupt & MI_DP) || (dpc[DPC_STATUS] & DPC_BUSY)) {
        accu_skip(result, 1);
        return false;
    }
    accu_on_cleanup(restore_dpc);
    *mi_mask = 0x400;
    dpc[DPC_STATUS] = write_flags(0);
    return true;
}

static void dma_barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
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

static bool wait_dp(void)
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
        failed |= !wait_dp() << 2;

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
    if (!claim_dpc(result))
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
    saved_sp_status = *sp_status;
    if ((saved_sp_status & 0xF) != 1 || (*mi_interrupt & 1))
        return false;
    saved_sp_pc = *sp_pc;
    for (unsigned i = 0; i < 16; ++i)
        sp_backup[i] = sp_imem[SP_CODE / 4 + i];
    for (unsigned i = 0; i < 5; ++i)
        sp_data_backup[i] = sp_dmem[SP_DATA / 4 + i];
    own_sp = true;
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

/* Pairs of clear/set commands sent in one DPC_STATUS write retain the old
 * bit when both commands are present. One selected command still works,
 * and bits without a command don't change. Hardware control is
 * dpc-status-pairs-n64-01, 68 CPU and RSP arms, packet f9441e74…
 * Compare all samples and ensure writes didn't retarget the cursor. */
static void status_pair(struct accu_result *result, unsigned initial, unsigned command, bool rsp_writer)
{
    if (!claim_dpc(result))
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

const struct accu_test accu_rdp_tests[] = {
    /* An idle empty submission still clocks the pipe without commanding a DP interrupt. */
    {300, "RDP initial empty range", initial_empty},
    /* A real FullSync instead drains the pipe and raises MI.DP. */
    {301, "RDP first FullSync", full_sync_after_empty},
    /* Prime with FullSync so an empty range has to reawaken the graphics clock. */
    {302, "RDP empty after FullSync", empty_after_sync},
    /* A repeated FullSync must still raise a new interrupt after acknowledgement. */
    {303, "RDP second FullSync", second_full_sync},
    /* A consumed NOP advances CURRENT, but it has no FullSync side effect. */
    {304, "RDP NOP after FullSync", nop_after_sync},
#define PAIR_CASE(id, initial, command) {id, "DPC CPU " #initial "/" #command, cpu_##id},
#include "rdp_pairs.inc"
#undef PAIR_CASE
#define PAIR_CASE(id, initial, command) {id + 34, "DPC RSP " #initial "/" #command, rsp_##id},
#include "rdp_pairs.inc"
#undef PAIR_CASE
    {0},
};
