#include "ifetch_demand.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "refresh.h"

#include <rdk.h>
#include <string.h>

enum { SLOTS = 8, REPEATS = 8, LINE_BYTES = 32, ICACHE_BYTES = 16384 };
enum { WARM, COLD, ARMS };
enum { BAD_VIDEO = 1u << 8, BAD_DEVICE = 1u << 9, BAD_LAYOUT = 1u << 10, BAD_SAMPLE = 1u << 11 };
enum { AI_FULL = 0x80000000u, AI_BUSY = 0x40000000u, AI_DMA_ENABLED = 0x02000000u };
enum { STATE_SP_STATUS, STATE_DP_STATUS, STATE_DP_START, STATE_DP_END, STATE_DP_CURRENT, STATE_AI_CONTROL, STATE_AI_STATUS, STATE_AI_LEN,
       STATE_PI_STATUS, STATE_SI_STATUS, STATE_VI_CONTROL, DEVICES };

struct ifetch_arm { uint32_t begin, end, signature; };
_Static_assert(offsetof(struct ifetch_arm, signature) == 8, "Assembly result layout");
extern void accu_ifetch_measure(uint32_t *line, uint32_t *entry, unsigned cold, struct ifetch_arm *);
extern const char accu_ifetch_count_start[], accu_ifetch_measure_end[];

/* Choose one nonconflicting triplet for the entire run. The targets in
 * the two candidate triplets are eight I-cache indices apart. */
static _Alignas(LINE_BYTES) uint32_t code[11 * SLOTS]
    __attribute__((section(".gnu.linkonce.b.accu64_ifetch_code")));
static struct ifetch_trace {
    uint32_t line, before[DEVICES], after[DEVICES], completed;
    struct ifetch_arm pair[REPEATS][SLOTS][ARMS];
} trace __attribute__((section(".gnu.linkonce.b.accu64_ifetch_trace")));

static bool nonconflicting(uint32_t *line)
{
    for (uintptr_t pc = (uintptr_t)accu_ifetch_measure; pc < (uintptr_t)accu_ifetch_measure_end; pc += LINE_BYTES)
        for (unsigned neighbor = 0; neighbor < 3; ++neighbor)
            if (((pc ^ ((uintptr_t)line - LINE_BYTES + neighbor * LINE_BYTES)) & (ICACHE_BYTES - LINE_BYTES)) == 0)
                return false;
    return true;
}

static void snapshot(uint32_t *state)
{
    static volatile const uint32_t *const regs[DEVICES] = {
        (void *)0xa4040010, (void *)0xa410000c, (void *)0xa4100000,
        (void *)0xa4100004, (void *)0xa4100008, (void *)0xa4500008,
        (void *)0xa450000c, (void *)0xa4500004, (void *)0xa4600010,
        (void *)0xa4800018, (void *)0xa4400000,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        state[i] = *regs[i];
}

static bool quiet(const uint32_t *s)
{
    /* DPC PIPE_BUSY can stay latched with all command and DMA activity clear.
       AI can similarly retain a zero-length BUSY latch. */
    return (s[STATE_SP_STATUS] & 15) == 1 && !(s[STATE_DP_STATUS] & 0x740) &&
           !s[STATE_AI_LEN] && !(s[STATE_AI_STATUS] & (AI_FULL | AI_DMA_ENABLED)) &&
           !(s[STATE_PI_STATUS] & 3) && !(s[STATE_SI_STATUS] & 3) && !s[STATE_VI_CONTROL];
}

static void prepare(uint32_t *line, unsigned slot)
{
    volatile uint32_t *const physical = UncachedAddr(line - SLOTS);
    for (unsigned i = 0; i < 3 * SLOTS; ++i)
        physical[i] = 0;
    physical[SLOTS + slot] = 0x01400008; /* JR $t2. */
    physical[SLOTS + slot + 1] = 0x34026a30 | slot; /* ORI $v0,$zero,tag. */
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t elapsed(const struct ifetch_arm *arm)
{
    return arm->end - arm->begin;
}

/* Compare with the warm path to remove the cost of executing the branch itself.
 * The remainder is the extra time spent getting the instruction line. */
static int32_t penalty(const struct ifetch_arm *pair)
{
    return (int32_t)(elapsed(&pair[COLD]) - elapsed(&pair[WARM]));
}

static __attribute__((noinline)) void ifetch_demand(struct accu_result *result)
{
    trace = (struct ifetch_trace){0};
    uint32_t *const line = nonconflicting(code + SLOTS) ? code + SLOTS : code + 9 * SLOTS;
    trace.line = (uintptr_t)line;
    if (!nonconflicting(line)) {
        accu_exact(result, BAD_LAYOUT, 0);
        return;
    }

    /* The runner owns VI restoration. Park scanout for a full field before
       stopping the counter, with interrupt delivery masked for the probe. */
    uint32_t status = C0_STATUS() & ~1u;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    const bool parked = accu_probe_quiet_ntsc_video();
    snapshot(trace.before);
    uint32_t bad = parked ? 0 : BAD_VIDEO;
    if (!quiet(trace.before))
        bad |= BAD_DEVICE;

    if (bad) {
        accu_exact(result, bad, 0);
        return;
    }

    if (!accu_refresh_quiet_begin(result))
        return;
    data_cache_hit_writeback_invalidate(line - SLOTS, 3 * LINE_BYTES);
    for (unsigned repeat = 0; repeat < REPEATS; ++repeat) {
        for (unsigned i = 0; i < SLOTS; ++i) {
            const unsigned slot = repeat & 1 ? SLOTS - 1 - i : i;
            struct ifetch_arm *const pair = trace.pair[repeat][slot];
            prepare(line, slot);
            if (!accu_refresh_quiet_pause(result))
                goto release_code;
            accu_vi_stop_scanout();
            for (unsigned iarm = 0; iarm < ARMS; ++iarm) {
                unsigned arm = iarm ^ (repeat & 1);
                accu_ifetch_measure(line, line + slot, arm == COLD, &pair[arm]);
                if (pair[arm].signature != (0x6a30 | slot) || !elapsed(&pair[arm]) || elapsed(&pair[arm]) >= 512)
                    bad |= BAD_SAMPLE;
            }
            if (!accu_refresh_resume(result))
                goto release_code;
            const int32_t delta = penalty(pair);
            /* Count rounds each interval independently. The standalone and
               integrated N64 receipts span 21–23 ticks across placements. */
            if (delta < 21 || delta > 23)
                bad |= 1u << slot;
        }
        ++trace.completed;
    }
    snapshot(trace.after);
    if (!quiet(trace.after))
        bad |= BAD_DEVICE;
    for (unsigned i = 0; i < DEVICES; ++i) {
        /* Retain raw AI_STATUS in the trace. Its lower bits can change
           while DMA is disabled and the FIFO is empty. */
        uint32_t mask = i == STATE_AI_STATUS ? AI_FULL | AI_BUSY | AI_DMA_ENABLED : UINT32_MAX;
        if ((trace.before[i] ^ trace.after[i]) & mask)
            bad |= BAD_DEVICE;
    }
    accu_exact(result, bad, 0);
release_code:
    inst_cache_hit_invalidate(line - SLOTS, 3 * LINE_BYTES);
}

/* Keep grading outside the qualified measurement function. Even a grading
 * loop after the samples can change its register allocation and live frame. */
static void score_ifetch(struct accu_result *result)
{
    if (result->kind != ACCU_EQUAL && result->kind != ACCU_DIFFERENT)
        return;
    const uint32_t failed = result->value;
    for (unsigned repeat = 0; repeat < trace.completed; ++repeat)
        for (unsigned slot = 0; slot < SLOTS; ++slot)
            (void)accu_timing_in_range(penalty(trace.pair[repeat][slot]), 21, 23);
    accu_exact_scored(result, failed, 0xffu);
}

static void run_ifetch(struct accu_result *result)
{
    accu_after_cleanup(score_ifetch);
    ifetch_demand(result);
}

void accu_ifetch_demand_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_ifetch_demand_tests) = {
    {IFETCH_DEMAND_ID, "cpu.icache.branch-demand", run_ifetch, .emit = accu_ifetch_demand_report, .flags = ACCU_TEST_QUIET},
    {0},
};

__attribute__((cold)) void accu_ifetch_demand_emit(struct text_chunk *chunk, void (*emit)(struct text_chunk *, const char *, ...))
{
    if (!trace.line)
        return;
    const uint32_t *states[] = {trace.before, trace.after};
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t *s = states[i];
        emit(chunk, "ACCU64/1 IFETCHSTATE %u %u %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x\n",
             IFETCH_DEMAND_ID, i, trace.line, (uint32_t)(uintptr_t)accu_ifetch_count_start,
             s[STATE_SP_STATUS], s[STATE_DP_STATUS], s[STATE_DP_START], s[STATE_DP_END], s[STATE_DP_CURRENT],
             s[STATE_AI_CONTROL], s[STATE_AI_STATUS], s[STATE_AI_LEN], s[STATE_PI_STATUS], s[STATE_SI_STATUS], s[STATE_VI_CONTROL]);
    }

    for (unsigned repeat = 0; repeat < trace.completed; ++repeat) {
        for (unsigned slot = 0; slot < SLOTS; ++slot) {
            const struct ifetch_arm *p = trace.pair[repeat][slot];
            emit(chunk, "ACCU64/1 IFETCH %u %u %u %08x %u %u %04x %u %u %04x %+d\n",
                 IFETCH_DEMAND_ID, repeat, slot, trace.line + slot * 4,
                 p[WARM].begin, p[WARM].end, p[WARM].signature,
                 p[COLD].begin, p[COLD].end, p[COLD].signature, penalty(p));
        }
    }
}

void accu_ifetch_demand_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    (void)id;
    accu_ifetch_demand_emit(chunk, line);
}
