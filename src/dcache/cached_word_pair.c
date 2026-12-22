#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>

enum { VISITS = 4, SPACING = 2, WORDS = 16, VI_REGS = 14, VI_CONTROL = 0x13016 };
#define ARENA 0x801a7480u
#define STAMP 0xa9517bcfu
#define ALTERNATE 0xc4382596u
#define SAME_LINE 0x35bc7021u
#define OTHER_LINE 0x274c153eu
#define GUARD(i) (0x70bce625u ^ (i))

struct measurement { uint32_t start, end, first_load, second_load; };
typedef void work_fn(volatile uint32_t *, uint32_t, volatile struct measurement *, uint32_t);

/* Each row specifies the final registers and the two potentially written words. */
#define CASES(case) \
    case(integer        , false, STAMP, STAMP,      ARENA + 32, OTHER_LINE) \
    case(lw_lw_split    , false, ARENA + 32, OTHER_LINE, ARENA + 32, OTHER_LINE) \
    case(lw_lw_line     , false, ARENA + 32, SAME_LINE,  ARENA + 32, OTHER_LINE) \
    case(lw_lw_address  , true , ARENA + 32, OTHER_LINE, ARENA + 32, OTHER_LINE) \
    case(lw_sw_split    , false, STAMP, OTHER_LINE, STAMP,      OTHER_LINE) \
    case(lw_sw_line     , false, STAMP, SAME_LINE,  STAMP,      OTHER_LINE) \
    case(lw_sw_word     , false, STAMP, STAMP,      ALTERNATE,  OTHER_LINE) \
    case(lw_sw_data     , true , STAMP, OTHER_LINE, OTHER_LINE, OTHER_LINE) \
    case(sw_lw_split    , true , STAMP, OTHER_LINE, STAMP,      OTHER_LINE) \
    case(sw_lw_line     , true , STAMP, SAME_LINE,  STAMP,      OTHER_LINE) \
    case(sw_lw_word     , true , STAMP, ALTERNATE,  ALTERNATE,  OTHER_LINE) \
    case(sw_sw_split    , true , STAMP, STAMP,      STAMP,      STAMP) \
    case(nop_lw_word    , false, STAMP, ARENA + 32, ARENA + 32, OTHER_LINE) \
    case(lw_lw_word     , false, ARENA + 32, ARENA + 32, ARENA + 32, OTHER_LINE) \
    case(lw_lw_word_bases, false, ARENA + 32, ARENA + 32, ARENA + 32, OTHER_LINE)

#define DECLARE(name, ...) extern work_fn name##_adjacent, name##_spaced;
CASES(DECLARE)
#undef DECLARE

static const struct test {
    work_fn *work[SPACING];
    bool stalls;
    uint32_t first_load, second_load, first_word, second_word;
} tests[] = {
#define TEST(name, stalls, a, b, c, d) {{name##_adjacent, name##_spaced}, stalls, a, b, c, d},
    CASES(TEST)
#undef TEST
};
enum { KINDS = sizeof tests / sizeof tests[0] };

#define arena (*(volatile uint32_t (*)[WORDS])(uintptr_t)ARENA)
#define framebuffer (*(uint16_t (*)[320 * 240])(accu_scratch + 0x40000))
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile const uint32_t *const sp = (void *)0xa4040010u, *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
struct devices {
    uint32_t sp, dpc, start, end, current, clock, busy, pipe, ai_len, ai_status, pi, si, mi;
};
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

struct row {
    struct measurement timed;
    uint32_t words[3], neighbors[2], cached_errors, backing_errors;
};
struct report {
    uint32_t magic, version, ready, failures, region, addresses[3], completed;
    uint32_t video[3];
    struct devices before, after;
    struct row rows[VISITS][KINDS][SPACING];
};
#define storage (*(struct report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof storage == 5432, "Word-pair packet layout");

static void run_row(const struct test *test, unsigned spacing, volatile struct row *row)
{
    for (unsigned i = 0; i < WORDS; ++i)
        arena[i] = GUARD(i);
    arena[0] = (uintptr_t)&arena[8];
    arena[1] = SAME_LINE;
    arena[8] = OTHER_LINE;
    test->work[spacing](arena, STAMP, &row->timed, ALTERNATE);

    row->words[0] = arena[0];
    row->words[1] = arena[1];
    row->words[2] = arena[8];
    row->neighbors[0] = arena[2];
    row->neighbors[1] = arena[9];
    data_cache_hit_writeback_invalidate((void *)arena, sizeof arena);
    fence();
    const volatile uint32_t *const backing = UncachedAddr(arena);
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t expected = i == 0 ? test->first_word : i == 1 ? SAME_LINE :
                                  i == 8 ? test->second_word : GUARD(i);
        row->backing_errors += backing[i] != expected;
    }
    row->cached_errors = (row->timed.first_load != test->first_load) +
                         (row->timed.second_load != test->second_load) +
                         (row->words[0] != test->first_word) + (row->words[1] != SAME_LINE) +
                         (row->words[2] != test->second_word) + (row->neighbors[0] != GUARD(2)) +
                         (row->neighbors[1] != GUARD(9));
}

/* The second word can use a line brought in by the first. Judge the interval for
 * the selected address pair so a second refill remains visible. */
static bool timing_matches(const volatile struct report *report)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned kind = 0; kind < KINDS; ++kind) {
            const volatile struct row *rows = report->rows[visit][kind];
            const unsigned adjacent = rows[0].timed.end - rows[0].timed.start;
            const unsigned spaced = rows[1].timed.end - rows[1].timed.start;
            const unsigned shift = tests[kind].stalls ? 32 : 0;
            if ((!accu_timing_at_least(adjacent, 128 + shift) || !accu_timing_at_most(adjacent, 129 + shift) ||
                 !accu_timing_at_least(spaced, 128) || !accu_timing_at_most(spaced, 129)))
                return false;
        }
    return true;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&storage, 0, sizeof storage);

    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile struct report *const report = UncachedAddr(&storage);
    report->magic = 0x43575031;
    report->version = 2;
    report->region = get_tv_type();
    report->addresses[0] = (uintptr_t)&arena[0];
    report->addresses[1] = (uintptr_t)&arena[1];
    report->addresses[2] = (uintptr_t)&arena[8];
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    uint32_t saved[VI_REGS], blank[VI_REGS];
    for (unsigned i = 0; i < VI_REGS; ++i)
        saved[i] = vi[i];
    const uint32_t audio_enabled = ai[2], audio_rate = ai[4];
    if (report->region != TV_NTSC || (uintptr_t)arena != ARENA ||
        !drain_empty_ai() || !configure_vi(blank)) {
        report->failures = 1;
    } else {
        vi[0] = 0;
        vi[10] = 0x03ff0000;
        fence();
        report->video[0] = vi[0];
        report->video[1] = vi[9];
        report->video[2] = vi[10];
        sample_devices(&report->before);

        if (!quiet(&report->before))
            report->failures = 2;
        else
            for (unsigned visit = 0; visit < VISITS; ++visit) {
                const unsigned reverse = visit & 1;
                for (unsigned step = 0; step < KINDS; ++step) {
                    const unsigned kind = reverse ? KINDS - 1 - step : step;
                    for (unsigned i = 0; i < SPACING; ++i) {
                        const unsigned spacing = i ^ reverse;
                        volatile struct row *row = &report->rows[visit][kind][spacing];
                        run_row(&tests[kind], spacing, row);
                        if (row->cached_errors || row->backing_errors)
                            report->failures |= 4;
                        ++report->completed;
                    }
                }
            }
        sample_devices(&report->after);

        if (!quiet(&report->after))
            report->failures |= 2;
    }
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = saved[i];
    vi[0] = saved[0];
    ai[4] = audio_rate;
    ai[2] = audio_enabled;

    if (!report->failures && !timing_matches(report))
        report->failures |= 8;
    report->ready = 1;
    fence();
    accu_probe_capture(ACCU_CACHED_WORD_PAIR, &storage, sizeof storage);
    accu_exact_scored(result, report->failures, 8);
}

ACCU_TEST_TABLE(accu_cached_word_pair_tests) = {
    {ACCU_CACHED_WORD_PAIR, "cpu.cached-word-pair", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
