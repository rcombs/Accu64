#include "accu64.h"
#include "count_phase.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <rdk.h>
#include <string.h>

enum {
    SKIP_SP_ACTIVE = 1,
    SKIP_SP_DMA_TIMEOUT = 2,
};

static uint32_t cache_line[8] __attribute__((aligned(32)));
static uint32_t scratch_backup[2], saved_mem_addr, saved_dram_addr;
static const unsigned scratch_offset = 0xFC0;
static volatile uint32_t *const sp_dmem = (void *)0xA4000000;
static volatile uint32_t *const sp = (void *)0xA4040000;
extern const uint32_t accu_icache_dma_code[], accu_icache_dma_end[];
ACCU_SCRATCH_CHECK(semantic_code, 0x400, 32);

static void cpu_sync(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void index_invalidate(uintptr_t index)
{
    __asm__ volatile("cache 0,0(%0)" :: "r"(index) : "memory");
}

static void hit_invalidate(uintptr_t address)
{
    __asm__ volatile("cache 0x10,0(%0)" :: "r"(address) : "memory");
}

static bool await_sp_dma(void)
{
    for (unsigned tries = 0; tries < 32768; ++tries) {
        if (!(sp[5] || sp[6]))
            return true;
    }
    return false;
}

static void restore_sp(void)
{
    if (await_sp_dma()) {
        for (unsigned i = 0; i < 2; ++i)
            sp_dmem[scratch_offset / 4 + i] = scratch_backup[i];
        sp[0] = saved_mem_addr;
        sp[1] = saved_dram_addr;
        cpu_sync();
    }
    hit_invalidate((uintptr_t)cache_line);
}

/* RDRAM changes underneath a warm cached instruction line using a real SP
 * write DMA. Index Invalidate uses the line index irrespective of segment
 * and tag, while Hit Invalidate uses the cached target address.
 * Silicon control: physical pif-icache-chip-n64-01, four arms 42,42,43,43.
 * Only the private target line is fetched through I-cache during the
 * measurement. The uncached worker keeps the line independent of ROM layout. */
static void icache_case(struct accu_result *result, unsigned mode)
{
    if (!(sp[4] & 1) || !await_sp_dma()) {
        accu_skip(result, SKIP_SP_ACTIVE);
        return;
    }
    for (unsigned i = 0; i < 2; ++i)
        scratch_backup[i] = sp_dmem[scratch_offset / 4 + i];
    saved_mem_addr = sp[0];
    saved_dram_addr = sp[1];
    accu_on_cleanup(restore_sp);

    uintptr_t target = (uintptr_t)cache_line;
    volatile uint32_t *backing = (void *)((target & 0x1FFFFFFF) | 0xA0000000);
    cache_line[0] = 0x03E00008; /* jr ra */
    cache_line[1] = 0x2402002A; /* addiu v0, zero, 42; return delay slot */
    data_cache_hit_writeback_invalidate(cache_line, sizeof cache_line);
    index_invalidate(target);
    sp_dmem[scratch_offset / 4] = 0x03E00008;
    sp_dmem[scratch_offset / 4 + 1] = 0x2402002B;
    cpu_sync();

    void *const entry = ACCU_SCRATCH(semantic_code);
    accu_install_code(entry, accu_icache_dma_code,
                      (accu_icache_dma_end - accu_icache_dma_code) * sizeof(uint32_t));
    bool (*const measure)(uintptr_t, unsigned, uint32_t *, unsigned) = UncachedAddr(entry);
    uint32_t samples[2];
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    __asm__ volatile("nop; nop; nop" ::: "memory");
    const bool ready = measure(target, mode, samples, scratch_offset);
    C0_WRITE_STATUS(status);

    if (samples[0] != 42) {
        accu_exact(result, samples[0], 42);
        return;
    }
    if (!ready) {
        accu_skip(result, SKIP_SP_DMA_TIMEOUT);
        return;
    }
    const uint32_t published = backing[1];
    if (published != 0x2402002B) {
        accu_exact(result, published, 0x2402002B);
        return;
    }
    accu_exact(result, samples[1], mode < 2 ? 42 : 43);
}

#define CACHE_CASE(name, mode) static void name(struct accu_result *r) { icache_case(r, mode); }
CACHE_CASE(icache_wrong_index, 0)
CACHE_CASE(icache_wrong_tag, 1)
CACHE_CASE(icache_right_index, 2)
CACHE_CASE(icache_cached_hit, 3)

/* Timed code is entirely in assembly. The original bands come from 32 warmed
 * samples in count-read-cost-n64-01.json (guest 7009b4a5…, silicon packet
 * c641a9e7…). Count phase recovery resolves the CPU clock at each endpoint.
 * The 195-clock control is 192 instructions plus two NOPs before the
 * closing MFC0. Adjacent CP0 uses add one interlock per iteration
 * (VR4300 User's Manual, MFC0 in chapter 16). */
#define COST_SOURCE(name, clocks) \
    extern void accu_count_##name(uint32_t (*stamps)[6], unsigned count); \
    static void cpu_##name##_min(struct accu_result *r) { \
        count_cost(r, accu_count_##name, false, clocks); \
    } \
    static void cpu_##name##_max(struct accu_result *r) { \
        count_cost(r, accu_count_##name, true, clocks); \
    }

/* The min and max rows expose opposite ends of one kind of measurement.
 * Recover whole CPU clocks from each set of six Count reads. A broken stamp
 * sequence fails the fixture, and every resolved interval must equal expected
 * even when that interval is not the extreme printed for this row. */
static void count_cost(struct accu_result *result, void (*sample)(uint32_t (*)[6], unsigned),
                       bool take_max, int32_t expected)
{
    enum { SAMPLES = 32 };
    uint32_t stamps[SAMPLES][6];
    uint32_t sr, masked;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    masked = sr & ~1u;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(masked) : "memory");
    /* The sampler writes only this cached stack buffer between windows. */
    memset(stamps, 0, sizeof stamps);
    sample(stamps, SAMPLES);
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
    int32_t extreme = take_max ? 0 : INT32_MAX;
    for (unsigned i = 0; i < SAMPLES; ++i) {
        uint32_t clocks;
        if (!accu_count_phase_cycles(stamps[i], &clocks)) {
            accu_exact(result, 0x50484153, 0); /* PHAS: timestamp spacing. */
            return;
        }
        const int32_t measured = clocks;
        if (take_max ? measured > extreme : measured < extreme)
            extreme = measured;
        accu_timing_in_range(measured, expected, expected);
    }
    accu_timing(result, extreme, expected, expected);
}

COST_SOURCE(or_adjacent, 195)
COST_SOURCE(or_gap, 195)
COST_SOURCE(prid_adjacent, 259)
COST_SOURCE(prid_gap, 195)
COST_SOURCE(count_adjacent, 259)
COST_SOURCE(count_gap, 195)

static volatile uint32_t cleanup_seen;

static void fault_cleanup(void)
{
    cleanup_seen = 0xAC640001;
}

/* BREAK transfers control to the exception path. Require the marker from
 * fault_cleanup before accepting the expected exception as a pass. */
static void verify_cleanup(struct accu_result *result)
{
    if (result->kind == ACCU_EXPECTED_FAULT && cleanup_seen != 0xAC640001)
        accu_exact(result, cleanup_seen, 0xAC640001);
}

static void throw_break(struct accu_result *result)
{
    cleanup_seen = 0;
    accu_on_cleanup(fault_cleanup);
    accu_after_cleanup(verify_cleanup);
    accu_expect_exception(9); /* CP0 ExcCode for BREAK */
    __asm__ volatile("break 0" ::: "memory");
    accu_exact(result, 0, 1);
}

ACCU_TEST_TABLE(accu_cpu_tests) = {
    /* Require both a real synchronous exception and successful cleanup. */
    {1, "Expected CPU BREAK", throw_break},
    /* A hit operation against another index must preserve the stale instruction. */
    {10, "I-cache wrong index", icache_wrong_index},
    /* A hit operation also requires the tag when the index matches. */
    {11, "I-cache same index, diff tag", icache_wrong_tag},
    /* An index operation evicts the line despite the unrelated tag. */
    {12, "I-cache matching index", icache_right_index},
    /* The matching hit operation must make the new instruction visible. */
    {13, "I-cache matching hit", icache_cached_hit},
    /* Lower bound for two adjacent ordinary ALU operations. */
    {20, "Integer adjacent minimum", cpu_or_adjacent_min},
    /* Upper bound detects spurious interlocks in the ordinary ALU control. */
    {21, "Integer adjacent maximum", cpu_or_adjacent_max},
    /* Lower bound with the same instruction count and NOP before the OR. */
    {22, "Integer spaced minimum", cpu_or_gap_min},
    /* Upper bound controls for phase without changing any CP0 state. */
    {23, "Integer spaced maximum", cpu_or_gap_max},
    /* A fast minimum can expose immediate PRId forwarding that is too early. */
    {24, "PRId adjacent minimum", cpu_prid_adjacent_min},
    /* A slow maximum can expose extra stalls at the PRId consumer. */
    {25, "PRId adjacent maximum", cpu_prid_adjacent_max},
    /* The NOP should hide latency before the PRId destination is consumed. */
    {26, "PRId spaced minimum", cpu_prid_gap_min},
    /* The upper bound detects retained stalls after the intervening instruction. */
    {27, "PRId spaced maximum", cpu_prid_gap_max},
    /* Repeat the adjacent PRId experiment with the changing Count source. */
    {28, "Count adjacent minimum", cpu_count_adjacent_min},
    /* A slow maximum isolated to this arm suggests Count-specific handling. */
    {29, "Count adjacent maximum", cpu_count_adjacent_max},
    /* The Count consumer interlock should also be hidden by a NOP. */
    {30, "Count spaced minimum", cpu_count_gap_min},
    /* Bound the spaced Count sequence in the slower observed phase. */
    {31, "Count spaced maximum", cpu_count_gap_max},
    {0},
};
