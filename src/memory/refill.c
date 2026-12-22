#include "dcache/dcache_index.h"
#include "accu64.h"
#include "refresh.h"
#include "refill_page.h"
#include "cpu/count_phase.h"
#include "rdram_fixtures.h"

#include <rdk.h>

enum { LINES = 128, LINE_BYTES = 16, CACHE_BYTES = 8192, REPEATS = 12 };
enum { TARGET_OFFSET = 0x400, PRIME_OFFSET = 0x1000, PROBE_BYTES = 512 };

#define INDEPENDENT UINT32_C(0x01234567)
#define PRIME_VALUE UINT32_C(0xa4c35e19)

enum refill_arm {
    ISOLATED_COLD, ISOLATED_HOT, ORDERED_COLD, ORDERED_HOT,
    INTERLEAVED_COLD, INTERLEAVED_HOT, DEPENDENT_COLD, DEPENDENT_HOT, ARMS,
};

static const struct {
    unsigned lines, rotation;
    bool dependent;
} schedules[] = {
    {1, 0, false}, {LINES, 0, false}, {LINES, 1, false}, {LINES, 0, true},
};

struct refill_sample {
    uintptr_t target, prime;
    uint32_t before, after, checksum, accumulator, last, prime_word;
    uint32_t stamps[6];
    uintptr_t count_code;
};

_Static_assert(offsetof(struct refill_sample, before) == 8 &&
               offsetof(struct refill_sample, prime_word) == 28 &&
               offsetof(struct refill_sample, stamps) == 32 &&
               offsetof(struct refill_sample, count_code) == 56,
               "Assembly record layout");

typedef void (*refill_probe)(unsigned flags, unsigned rotation, uint32_t independent,
                             struct refill_sample *result);

extern const uint32_t accu_refill_probe_begin[], accu_refill_probe_end[];
extern const uint32_t accu_refill_follower[], accu_refill_dependent_word[];
extern const uint32_t accu_refill_count_begin[];

#define refill_code ACCU_SCRATCH_ARRAY(refill_code, uint32_t)
ACCU_SCRATCH_CHECK(refill_code, (PROBE_BYTES / 4) * sizeof(uint32_t), 32);
_Static_assert(PRIME_OFFSET + LINE_BYTES <= sizeof accu_dcache_scratch, "Refill cache scratch");
static volatile uint32_t *const vi_control = (void *)0xa4400000u;
static volatile const uint32_t *const sp_status = (void *)0xa4040010u;
static volatile const uint32_t *const dpc_status = (void *)0xa410000cu;
static uint32_t saved_vi_control;

static void restore_video(void)
{
    *vi_control = saved_vi_control;
}

static uint32_t tag(unsigned index)
{
    return 0x13579bdfu ^ (0x9e3779b9u * index);
}

static void install_probe(bool dependent, unsigned words, unsigned follower)
{
    volatile uint32_t *code = UncachedAddr(refill_code);
    for (unsigned i = 0; i < words; ++i)
        code[i] = accu_refill_probe_begin[i];
    if (dependent)
        code[follower] = accu_refill_dependent_word[0];
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(refill_code, words * sizeof(*code));
    __asm__ volatile("sync" ::: "memory");
}

static bool check_refill(struct accu_result *result, const struct refill_sample *sample,
                         unsigned lines, unsigned rotation, bool dependent)
{
    uint32_t checksum = 0x811c9dc5, accumulator = 0, last = 0;
    for (unsigned i = 0; i < lines; ++i) {
        unsigned index = ((i >> rotation) | (i << (7 - rotation))) & (LINES - 1);
        last = tag(index);
        checksum = 33 * checksum ^ last;
        accumulator += dependent ? last : INDEPENDENT;
    }
    const uint32_t expected[] = {checksum, accumulator, last, PRIME_VALUE};
    const uint32_t actual[] = {sample->checksum, sample->accumulator, sample->last, sample->prime_word};
    for (unsigned i = 0; i < sizeof expected / sizeof *expected; ++i) {
        if (actual[i] != expected[i]) {
            accu_exact(result, actual[i], expected[i]);
            return false;
        }
    }
    return true;
}

static bool refill_measure(struct accu_result *result, int32_t counts[REPEATS][ARMS])
{
    /* Require a halted SP and no real DPC command, DMA or queued range.
     * An empty range can leave PIPE_BUSY set. The suite leaves AI stopped. */
    if ((*sp_status & 0xdu) != 1 || (*dpc_status & 0x740u)) {
        accu_skip(result, 1);
        return false;
    }
    unsigned words = ((uintptr_t)accu_refill_probe_end - (uintptr_t)accu_refill_probe_begin) / 4;
    unsigned follower = ((uintptr_t)accu_refill_follower - (uintptr_t)accu_refill_probe_begin) / 4;
    if (words > PROBE_BYTES / 4 || follower >= words) {
        accu_exact(result, words, 0);
        return false;
    }

    uint32_t status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(status));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status & ~1u) : "memory");
    saved_vi_control = *vi_control;
    accu_on_cleanup(restore_video);
    *vi_control = 0;
    if (!accu_refresh_quiet_begin(result))
        return false;

    data_cache_hit_writeback_invalidate(accu_dcache_scratch, PRIME_OFFSET + LINE_BYTES);
    data_cache_hit_writeback_invalidate(refill_code, sizeof refill_code);
    volatile uint32_t *ram = UncachedAddr(accu_dcache_scratch);
    for (unsigned i = 0; i < LINES; ++i)
        ram[(TARGET_OFFSET + i * LINE_BYTES) / 4] = tag(i);
    ram[PRIME_OFFSET / 4] = PRIME_VALUE;
    __asm__ volatile("sync" ::: "memory");

    struct refill_sample sample = {
        .target = (uintptr_t)accu_dcache_scratch + TARGET_OFFSET,
        .prime = (uintptr_t)ram + PRIME_OFFSET,
        .count_code = (uintptr_t)refill_code +
            ((uintptr_t)accu_refill_count_begin - (uintptr_t)accu_refill_probe_begin),
    };
    refill_probe measure = (void *)refill_code;
    for (unsigned repeat = 0; repeat < REPEATS; ++repeat) {
        for (unsigned visit = 0; visit < ARMS; ++visit) {
            unsigned arm = repeat & 1 ? ARMS - 1 - visit : visit;
            unsigned lines = schedules[arm / 2].lines;
            unsigned rotation = schedules[arm / 2].rotation;
            bool dependent = schedules[arm / 2].dependent;
            install_probe(dependent, words, follower);
            measure(1, 0, INDEPENDENT, &sample); /* Warm the patched I-cache body. */
            if (!accu_refresh_quiet_pause(result))
                return false;
            measure(lines | ((arm & 1u) << 8), rotation | (3u << 8), INDEPENDENT, &sample);
            if (!accu_refresh_resume(result))
                return false;
            uint32_t elapsed = sample.after - sample.before;
            if (!elapsed || elapsed >= 1000000) {
                accu_exact(result, elapsed, 1);
                return false;
            }
            uint32_t cycles;
            if (!accu_count_phase_cycles(sample.stamps, &cycles) ||
                sample.stamps[2] != sample.before || sample.stamps[3] != sample.after) {
                accu_exact(result, 0x50484153, 0); /* PHAS: timestamp spacing. */
                return false;
            }
            if (!check_refill(result, &sample, lines, rotation, dependent))
                return false;
            counts[repeat][arm] = (int32_t)cycles;
        }
    }
    return true;
}

enum { REFILL_FIRST_ID = 781 };

/* Load the bands after sampling so updating the calibration changes data
 * only. The copied code and timed addresses stay fixed. */
#define REFILL(id, name, expression, lo, hi) [id - REFILL_FIRST_ID] = {lo, hi},
static const volatile struct { int32_t lower, upper; } refill_bands[] = {
#include "refill_cases.inc"
};
#undef REFILL

#define EXCESS(mode) (m[mode##_COLD] - m[mode##_HOT])
#define REFILL(id, name, expression, lo, hi) \
    static void refill_##id(struct accu_result *r) \
    { \
        int32_t counts[REPEATS][ARMS]; \
        if (!refill_measure(r, counts)) \
            return; \
        for (unsigned i = 0; i < REPEATS; ++i) { \
            const int32_t *m = counts[i]; \
            accu_timing_check(r, (expression), refill_bands[id - REFILL_FIRST_ID].lower, \
                              refill_bands[id - REFILL_FIRST_ID].upper); \
        } \
    }
#include "refill_cases.inc"
#undef REFILL
#undef EXCESS

#define REFILL(id, name, ...) {id, name, refill_##id},
void accu_refill_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_refill_tests) = {
    {781, "LW isolated cold x2", refill_781, .flags = ACCU_TEST_QUIET},
    {782, "LW isolated hot x2", refill_782, .flags = ACCU_TEST_QUIET},
    {783, "LW ordered cold x2", refill_783, .flags = ACCU_TEST_QUIET},
    {784, "LW ordered hot x2", refill_784, .flags = ACCU_TEST_QUIET},
    {785, "LW interleaved cold x2", refill_785, .flags = ACCU_TEST_QUIET},
    {786, "LW interleaved hot x2", refill_786, .flags = ACCU_TEST_QUIET},
    {787, "LW dependent cold x2", refill_787, .flags = ACCU_TEST_QUIET},
    {788, "LW dependent hot x2", refill_788, .flags = ACCU_TEST_QUIET},
    {789, "LW isolated cold-hot x2", refill_789, .flags = ACCU_TEST_QUIET},
    {790, "LW ordered cold-hot x2", refill_790, .flags = ACCU_TEST_QUIET},
    {791, "LW interleaved cold-hot x2", refill_791, .flags = ACCU_TEST_QUIET},
    {792, "LW dependent cold-hot x2", refill_792, .flags = ACCU_TEST_QUIET},
    {793, "LW interleave effect x2", refill_793, .flags = ACCU_TEST_QUIET},
    {794, "LW hot follower effect x2", refill_794, .flags = ACCU_TEST_QUIET},
    {795, "LW cold-hot follower effect x2", refill_795, .flags = ACCU_TEST_QUIET},
    {REFILL_PAGE_ID, "Clean refills across RDRAM pages", accu_refill_page,
     .emit = accu_refill_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_798},
    {REFILL_PAGE_QUIET_ID, "Clean page refills, quiet window", accu_refill_page_quiet, .emit = accu_refill_report, .flags = ACCU_TEST_QUIET},
    {0},
};

void accu_refill_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_refill_page_emit(id, chunk, line);
}
