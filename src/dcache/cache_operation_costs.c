#include "cache_operation_costs_layout.h"
#include "cpu/count_phase.h"
#include "cpu/semantic.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "refresh.h"
#include "scratch_code.h"
#include <string.h>

/* CACHE semantics: VR4300 UM pp. 402–405; TagLo 5.4.8; Count 6.3.3;
 * hazards Table 19-1/note b. Appendix D has no applicable restriction.
 * Cycle predictions use nemu64-test 4e5d72c cache_instruction_timing and
 * Accu64's independent D Index Load Tag control (#2423). The manual does
 * not promise those CACHE costs. Every timing sample is graded separately.
 * The assembler owns entry, warming, setup, phase gate, complete bracket,
 * observations and return. No C or stack accesses enter the measured path. */
enum { FIRST = 1668, ROWS = 2, KINDS = 5, PHASES = 6, VISITS = 2,
       SAMPLES = 180, BAD_COUNT = 1, BAD_PHASE = 2, BAD_TAG = 4,
       BAD_VALUE = 8, BAD_SETUP = 16, BAD_RESTORE = 32,
       ACCU_cot_code_OFFSET = COT_CODE_OFFSET, ACCU_cot_code_BYTES = COT_CODE_BYTES,
       ACCU_cot_target_OFFSET = COT_TARGET_OFFSET, ACCU_cot_target_BYTES = COT_TARGET_BYTES };
ACCU_SCRATCH_CHECK(cot_code, COT_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(cot_target, COT_TARGET_BYTES, 32);
ACCU_SCRATCH_BEFORE(cot_code, cot_target);
ACCU_SCRATCH_BEFORE(cot_target, probe_packet);
_Static_assert((COT_CODE_OFFSET & 0x3fff) > (COT_TARGET_OFFSET & 0x3fff) + COT_TARGET_BYTES &&
               (COT_CODE_OFFSET & 0x3fff) + COT_CODE_BYTES <= 0x4000,
               "Entire warmed image and operand indices are disjoint");
struct trace { uint32_t stamp[6], pre[2], post[2], consumed, final_tag, origin, backing[2], done; };
struct sample { uint32_t visit, kind, operations, gap, phase, enabled, clocks, flags; struct trace trace; };
struct bus { uint32_t control, h, v, ri, busy; };
struct packet {
    uint32_t magic, version, id, count, stride, complete, flags, elapsed;
    uint32_t code, target, saved_lo, saved_hi;
    struct bus before, after;
    struct sample samples[SAMPLES];
};
#define PACKET ((struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
_Static_assert(sizeof(struct trace) == COT_TRACE_BYTES && offsetof(struct trace, origin) == COT_ORIGIN &&
               offsetof(struct trace, done) == COT_RETURNED && sizeof(struct sample) == 96 &&
               offsetof(struct packet, samples) == 88 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "COT1 assembly and packet ABI");
extern const uint32_t cot_image[];
static bool claimed;
static const unsigned opcodes[KINDS] = {5,4,13,24,13}, costs[KINDS] = {6,7,5,6,7};

static struct bus bus(void)
{
    volatile const uint32_t *vi = (void *)0xa4400000;
    return (struct bus){vi[0],vi[9],vi[10],*(volatile uint32_t *)0xa4700010,accu_refresh_devices_busy()};
}
static bool quiet(struct bus b) { return !b.control && !b.h && b.v == 0x03ff0000 && (b.ri & 0x20000) && !b.busy; }
static void cleanup(void)
{
    if (!claimed) return;
    __asm__ volatile("cache 0x01,0(%0); cache 0x01,32(%0); cache 0x00,0(%0); cache 0x00,32(%0);"
                     "mtc0 %1,$28; mtc0 %2,$29; nop; nop; nop; nop; nop; nop; nop; nop"
                     :: "r"(ACCU_SCRATCH(cot_target)), "r"(PACKET->saved_lo), "r"(PACKET->saved_hi) : "memory");
    uint32_t lo, hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(lo), "=r"(hi));
    if (lo != PACKET->saved_lo || hi != PACKET->saved_hi) PACKET->flags |= BAD_RESTORE;
    accu_probe_restore_video();
    claimed = false;
}
static void patch(const struct sample *s, bool latency)
{
    uint32_t slots[64] = {0};
    for (unsigned i = 0; i < s->operations; ++i)
        slots[i] = SEM_I(0x2f, latency || !(i & 1) ? 4 : 5, opcodes[s->kind], 0);
    if (latency) {
        slots[s->gap + 1] = 0x4002e000; /* MFC0 v0,TagLo after a legal producer gap. */
        slots[s->gap + 3] = SEM_R(2, 0, 3, 0, 0x25); /* Drain into dependent v1 after one NOP. */
    }
    accu_install_code(ACCU_SCRATCH(cot_code) + COT_BODY, slots, sizeof slots);
}
static void measure(struct sample *s, bool latency)
{
    patch(s, latency);
    void (*const worker)(struct trace *, unsigned, unsigned) =
        (void *)((uintptr_t)ACCU_SCRATCH(cot_code) | 0x20000000u);
    worker(&s->trace, s->kind, s->phase);
    if (!accu_count_phase_cycles(s->trace.stamp, &s->clocks) ||
        2 * ((uint32_t)(s->trace.stamp[2] - s->trace.origin) % 3) +
            s->trace.stamp[1] - s->trace.stamp[0] - 1 != s->phase)
        s->flags |= BAD_PHASE;
    const uint32_t tag = (PhysicalAddr(ACCU_SCRATCH(cot_target)) >> 4 & 0x0fffff00) |
                         (s->kind == 3 || s->kind == 4 ? 0 : s->kind & 1 ? 0x80 : 0xc0);
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t after = tag | (s->kind == 4 && s->operations > i ? 0xc0 : 0);
        if ((s->trace.pre[i] & 0x0fffffc0) != tag || (s->trace.post[i] & 0x0fffffc0) != after)
            s->flags |= BAD_TAG;
    }
    for (unsigned i = 0; i < 2; ++i)
        if (s->trace.backing[i] != (s->kind == 2 ? 0 : 0x789abcde))
            s->flags |= BAD_VALUE;
    uint32_t expected = latency ? (s->enabled ? tag : COT_SENTINEL) : 0;
    if (s->trace.consumed != expected || s->trace.done != COT_DONE ||
        s->trace.final_tag != (s->operations && s->kind < 2 ? tag : COT_SENTINEL))
        s->flags |= BAD_VALUE;
    PACKET->flags |= s->flags;
}
static void test(struct accu_result *r, unsigned row)
{
    if (get_tv_type() != TV_NTSC) { accu_skip(r, ACCU_SKIP_TV_REGION); return; }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *PACKET);
    memset(PACKET, 0, sizeof *PACKET);
    const unsigned expected_samples = row ? 144 : SAMPLES;
    PACKET->magic = 0x434f5431; PACKET->version = 2; PACKET->id = FIRST + row;
    PACKET->stride = sizeof(struct sample); PACKET->elapsed = TICKS_READ();
    PACKET->code = (uintptr_t)ACCU_SCRATCH(cot_code); PACKET->target = (uintptr_t)ACCU_SCRATCH(cot_target);
    accu_probe_capture(FIRST + row, PACKET, sizeof *PACKET);
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(PACKET->saved_lo), "=r"(PACKET->saved_hi));
    accu_probe_save_video(); claimed = true; accu_on_cleanup(cleanup);
    if (accu_refresh_devices_busy() || !accu_probe_quiet_ntsc_video()) { PACKET->flags |= BAD_SETUP; goto finish; }
    /* Cross the empty field before stopping VI; keep automatic refresh on. */
    *(volatile uint32_t *)0xa4400000 = 0;
    PACKET->before = bus();
    if (!quiet(PACKET->before)) { PACKET->flags |= BAD_SETUP; goto finish; }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(cot_target), COT_TARGET_BYTES);
    volatile uint32_t *ram = UncachedAddr(ACCU_SCRATCH(cot_target));
    for (unsigned i = 0; i < COT_TARGET_BYTES / 4; ++i) ram[i] = 0x789abcde;
    __asm__ volatile("sync" ::: "memory");
    accu_install_code(ACCU_SCRATCH(cot_code), cot_image, COT_CODE_BYTES);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < expected_samples / VISITS; ++i) {
            unsigned n = visit ? expected_samples / VISITS - 1 - i : i;
            struct sample *s = &PACKET->samples[PACKET->count];
            s->visit = visit; s->phase = n % PHASES;
            unsigned cell = n / PHASES;
            s->kind = row ? cell / 6 : cell / 3;
            s->enabled = row ? cell & 1 : cell % 3 != 0;
            s->operations = row ? s->enabled : (s->kind == 4 ? 1 : 32) * (cell % 3);
            s->gap = row ? (1u << (cell / 2 % 3)) : 0;
            measure(s, row);
            ++PACKET->count;
        }
    PACKET->after = bus();
    if (!quiet(PACKET->after) || ((PACKET->before.ri ^ PACKET->after.ri) & ~0x10000u))
        PACKET->flags |= BAD_SETUP;
finish:
    cleanup();
    PACKET->elapsed = TICKS_READ() - PACKET->elapsed;
    if (PACKET->count != expected_samples) PACKET->flags |= BAD_COUNT;
    PACKET->complete = 1;
    accu_exact(r, PACKET->flags, 0);
    if (!PACKET->flags)
        for (unsigned i = 0; i < PACKET->count; ++i) {
            const struct sample *s = &PACKET->samples[i];
            const unsigned expected = 65 + (costs[s->kind] - 1) * s->operations;
            accu_timing_check(r, s->clocks, expected, expected);
        }
}
static void throughput(struct accu_result *r) { test(r, 0); }
static void tag_consumer(struct accu_result *r) { test(r, 1); }
ACCU_TEST_TABLE(accu_cache_operation_cost_tests) = {
    {1668,"cache.operation-issue-cost (CPU clocks)",throughput,.flags=ACCU_TEST_QUIET},
    {1669,"cache.index-tag-use-cost (CPU clocks)",tag_consumer,.flags=ACCU_TEST_QUIET},
    {0},
};
