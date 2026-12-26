#include "test_policy.h"
#include "accu64.h"
#include "refresh.h"
#include "cpu/count_phase.h"
#include "cop1_pack.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>

#define REPEATS 4

static volatile uint32_t *const vi_control = (void *)0xA4400000;
static uint32_t saved_vi_control, saved_fcsr;

void accu_cop1_restore_timing(void)
{
    uint32_t status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(status));
    status = (status | 0x24000000u) & ~1u;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
    __asm__ volatile("ctc1 %0,$31; nop; nop; nop" :: "r"(saved_fcsr) : "memory");
    *vi_control = saved_vi_control;
}

void accu_cop1_begin_timing(void)
{
    uint32_t status, enabled;
    __asm__ volatile("mfc0 %0,$12" : "=r"(status));
    enabled = (status | 0x24000000u) & ~1u; /* CU1, FR=1, interrupts masked. */
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(enabled) : "memory");
    __asm__ volatile("cfc1 %0,$31; nop; nop" : "=r"(saved_fcsr));
    saved_vi_control = *vi_control;
    accu_on_cleanup(accu_cop1_restore_timing);
    /* Accu64 leaves AI stopped outside the AI tests. Remove scanout traffic
     * during the window and restore the display on both exit paths.
     * The fault guard owns restoration of CP0 Status. */
    *vi_control = 0;
    __asm__ volatile("sync" ::: "memory");
}

int32_t accu_twice_median(uint32_t *samples, unsigned count)
{
    for (unsigned i = 1; i < count; ++i) {
        uint32_t sample = samples[i];
        unsigned j = i;
        while (j && samples[j - 1] > sample) {
            samples[j] = samples[j - 1];
            --j;
        }
        samples[j] = sample;
    }
    return (int32_t)(samples[count / 2 - 1] + samples[count / 2]);
}

enum cache_state { INVALID, HOT, CLEAN, DIRTY };
enum cache_op { LW, LWC1, LD, LDC1, SW, SWC1, SD, SDC1 };
enum { LINES = COP1_WINDOW_LINES, LINE_BYTES = COP1_WINDOW_LINE,
       ALIAS_BYTES = COP1_WINDOW_ALIAS, INDEX_OFFSET = COP1_WINDOW_INDEX };

#define TARGET_SEED UINT32_C(0x13579bdf)
#define DONOR_SEED UINT32_C(0x37812605)
#define STORE_WORD UINT64_C(0xc1234567d9234567)

struct cache_result {
    uint64_t operand;
    uint32_t donor_actual, donor_expected;
    uint32_t stamps[6];
};

_Static_assert(offsetof(struct cache_result, donor_actual) == 8 &&
               offsetof(struct cache_result, donor_expected) == 12 &&
               offsetof(struct cache_result, stamps) == 16,
               "Assembly cache result layout");

typedef uint32_t (*cache_probe)(uintptr_t, unsigned, volatile struct cache_result *, uint64_t);
#define CACHE_PROBE(op) \
    extern uint32_t accu_cop1_##op(uintptr_t, unsigned, volatile struct cache_result *, uint64_t)
CACHE_PROBE(lw);
CACHE_PROBE(lwc1);
CACHE_PROBE(ld);
CACHE_PROBE(ldc1);
CACHE_PROBE(sw);
CACHE_PROBE(swc1);
CACHE_PROBE(sd);
CACHE_PROBE(sdc1);
#undef CACHE_PROBE

static const cache_probe cache_probes[] = {
    accu_cop1_lw, accu_cop1_lwc1, accu_cop1_ld, accu_cop1_ldc1,
    accu_cop1_sw, accu_cop1_swc1, accu_cop1_sd, accu_cop1_sdc1,
};

/* Both tags occupy private RAM and use the standalone target's D-cache index. */
ACCU_SCRATCH_CHECK(cop1_cache_window, INDEX_OFFSET + ALIAS_BYTES + LINES * LINE_BYTES, ALIAS_BYTES);
static struct cache_result cache_readback;

static void flush_cache_window(uintptr_t target)
{
    for (unsigned i = 0; i < LINES; ++i)
        __asm__ volatile("cache 0x01,0(%0)" :: "r"(target + i * LINE_BYTES) : "memory");
    __asm__ volatile("sync" ::: "memory");
}

static bool check_word(struct accu_result *r, uint32_t actual, uint32_t expected)
{
    if (actual == expected)
        return true;
    accu_exact(r, actual, expected);
    return false;
}

static bool sample_cache(struct accu_result *r, enum cache_op op,
                         enum cache_state state, uint32_t *count)
{
    const uintptr_t target = (uintptr_t)accu_cop1_cache_window + INDEX_OFFSET;
    volatile uint32_t *const backing = UncachedAddr((void *)target);
    volatile uint32_t *const donor = backing + ALIAS_BYTES / sizeof(*backing);
    volatile struct cache_result *const readback = UncachedAddr(&cache_readback);

    flush_cache_window(target);
    for (unsigned i = 0; i < LINES; ++i) {
        for (unsigned w = 0; w < 4; ++w) {
            backing[4 * i + w] = (TARGET_SEED * (w + 1)) ^ i;
            donor[4 * i + w] = (DONOR_SEED * (w + 1)) ^ i;
        }
    }
    __asm__ volatile("sync" ::: "memory");
    if (!accu_refresh_quiet_pause(r))
        return false;

    uint32_t elapsed = cache_probes[op](target, state | (3u << 8), readback, STORE_WORD);
    if (!accu_refresh_resume(r))
        return false;

    uint32_t cycles;
    if (!accu_count_phase_cycles(readback->stamps, &cycles) ||
        readback->stamps[3] - readback->stamps[2] != elapsed) {
        accu_exact(r, 0x50484153, 0); /* PHAS: invalid timestamp spacing. */
        return false;
    }
    flush_cache_window(target);
    if (!check_word(r, readback->donor_actual, readback->donor_expected))
        return false;

    bool store = op >= SW;
    bool wide = (op & 2) != 0;
    uint32_t last = LINES - 1;
    uint64_t expected = TARGET_SEED ^ last;
    if (wide)
        expected = (expected << 32) | ((TARGET_SEED * 2) ^ last);
    if (store)
        expected = op == SWC1 ? (uint64_t)(int64_t)(int32_t)STORE_WORD : STORE_WORD;
    uint64_t actual = readback->operand;

    if (!check_word(r, (uint32_t)actual, (uint32_t)expected) ||
        !check_word(r, actual >> 32, expected >> 32))
        return false;

    for (unsigned i = 0; i < LINES; ++i) {
        for (unsigned w = 0; w < 4; ++w) {
            uint32_t word = (TARGET_SEED * (w + 1)) ^ i;
            if (store && w == 0)
                word = wide ? STORE_WORD >> 32 : (uint32_t)STORE_WORD;
            if (store && wide && w == 1)
                word = (uint32_t)STORE_WORD;
            if (!check_word(r, backing[4 * i + w], word))
                return false;
        }
    }
    *count = cycles;
    return true;
}

struct cache_arm {
    enum cache_op op;
    enum cache_state state;
};

/* Measure both members each time a contrast is run, including USB RUN.
 * Alternate the order to avoid assigning all first visits to one arm. */
/* cop1_cases.inc selects the transfer instruction and starting cache state.
 * CACHE_ABS scores the complete transfer sequence. CACHE_DELTA subtracts a
 * matched sequence so a change of opcode or victim state is visible even
 * when both sequences spend most of their time waiting for memory. The
 * limits in both forms are inclusive CPU clocks per sequence. */
static void cache_timing(struct accu_result *r, struct cache_arm test,
                         const struct cache_arm *control, int32_t lo, int32_t hi)
{
    enum { DIRTY_REPEATS = 8 };
    uint32_t measured[DIRTY_REPEATS], baseline[DIRTY_REPEATS];
    /* Dirty eviction includes RDRAM writeback and has wider phase tails.
     * Use an equal number of samples in both arms of every contrast. */
    unsigned repeats = (test.state == DIRTY || (control && control->state == DIRTY)) ?
                       DIRTY_REPEATS : REPEATS;
    accu_cop1_begin_timing();
    if (!accu_refresh_quiet_begin(r))
        return;
    for (unsigned i = 0; i < repeats; ++i) {
        if (control && (i & 1) &&
            !sample_cache(r, control->op, control->state, &baseline[i]))
            return;

        if (!sample_cache(r, test.op, test.state, &measured[i]))
            return;
        if (control && !(i & 1) &&
            !sample_cache(r, control->op, control->state, &baseline[i]))
            return;
    }
    /* Each arm constructs its tags before the long-line edge, stops VI
     * and primes the same two addresses. The six stamps already resolve
     * whole CPU clocks. Compare only arms from the same repeat. */
    for (unsigned i = 0; i < repeats; ++i) {
        const int32_t reference = control ? (int32_t)baseline[i] : 0;
        accu_timing_check(r, (int32_t)measured[i] - reference, lo, hi);
    }
}

struct issue_readback {
    uint32_t fcsr, value[8], stamps[6];
};
struct issue_sample {
    uint32_t cycles, stamps[6];
};
_Static_assert(offsetof(struct issue_readback, stamps) == 36, "COP1 issue readback layout");

typedef void (*issue_probe)(const uint32_t *, struct issue_readback *, unsigned);
#define ISSUE_PROBE(op) \
    extern void accu_cop1_##op(const uint32_t *, struct issue_readback *, unsigned)
ISSUE_PROBE(nop);
ISSUE_PROBE(add_chain);
ISSUE_PROBE(add_rotate);
ISSUE_PROBE(mul_chain);
ISSUE_PROBE(mul_rotate);
ISSUE_PROBE(div_chain);
ISSUE_PROBE(div_rotate);
ISSUE_PROBE(sqrt_chain);
ISSUE_PROBE(sqrt_rotate);
#undef ISSUE_PROBE

enum issue_arm {
    NOP, ADD_CHAIN, ADD_ROTATE, MUL_CHAIN, MUL_ROTATE,
    DIV_CHAIN, DIV_ROTATE, SQRT_CHAIN, SQRT_ROTATE,
};
enum { ISSUE_ITERATIONS = 128, ISSUE_PREFIX_MAGIC = 0x49535032 }; /* ISP2 */

struct issue_case {
    issue_probe measure;
    uint32_t operands[3];
    uint32_t first, odd, even; /* Expected f8, f9/f11/f13/f15, f10/f12/f14. */
};

#define ADD_INPUTS {0x3fa00000, 0x3e800000, 0x3f000000}
/* 1.25, 1.03125 and its rounded reciprocal. The dependent pairs return to 1.25. */
#define MUL_DIV_INPUTS {0x3fa00000, 0x3f840000, 0x3f783e10}
#define SQRT_INPUTS {0x40100000, 0, 0}

static const struct issue_case issue_cases[] = {
    [NOP]         = {accu_cop1_nop,         ADD_INPUTS,     0x3fa00000, 0x3fa00000, 0x3fa00000},
    [ADD_CHAIN]   = {accu_cop1_add_chain,   ADD_INPUTS,     0x44405000, 0x3fa00000, 0x3fa00000},
    [ADD_ROTATE]  = {accu_cop1_add_rotate,  ADD_INPUTS,     0x3fc00000, 0x3fe00000, 0x3fc00000},
    [MUL_CHAIN]   = {accu_cop1_mul_chain,   MUL_DIV_INPUTS, 0x3fa00000, 0x3fa00000, 0x3fa00000},
    [MUL_ROTATE]  = {accu_cop1_mul_rotate,  MUL_DIV_INPUTS, 0x3fa50000, 0x3f9b26ca, 0x3fa50000},
    [DIV_CHAIN]   = {accu_cop1_div_chain,   MUL_DIV_INPUTS, 0x3fa00000, 0x3fa00000, 0x3fa00000},
    [DIV_ROTATE]  = {accu_cop1_div_rotate,  MUL_DIV_INPUTS, 0x3f9b26ca, 0x3fa50000, 0x3f9b26ca},
    [SQRT_CHAIN]  = {accu_cop1_sqrt_chain,  SQRT_INPUTS,    0x3f800000, 0x40100000, 0x40100000},
    [SQRT_ROTATE] = {accu_cop1_sqrt_rotate, SQRT_INPUTS,    0x3fc00000, 0x3fc00000, 0x3fc00000},
};

/* Check the result left by the instruction train as well as its duration. A
 * missing operation can otherwise look like better throughput. */
static bool sample_issue(struct accu_result *r, enum issue_arm arm, unsigned iterations,
                         struct issue_sample *sample)
{
    const struct issue_case *test = &issue_cases[arm];
    struct issue_readback readback;
    test->measure(test->operands, &readback, iterations);
    memcpy(sample->stamps, readback.stamps, sizeof sample->stamps);
    if (!accu_count_phase_cycles(sample->stamps, &sample->cycles)) {
        accu_exact(r, 0x50484153, 0); /* PHAS: invalid timestamp spacing. */
        return false;
    }
    if (!check_word(r, readback.fcsr & ~0x1004u, 0) || /* Allow inexact flag and cause. */
        !check_word(r, readback.value[0], test->first))
        return false;
    for (unsigned i = 1; i < 8; ++i) {
        if (!check_word(r, readback.value[i], (i & 1) ? test->odd : test->even))
            return false;
    }
    return true;
}

static void issue_prefix_timing(struct accu_result *r, unsigned id, enum issue_arm arm,
                                const struct issue_sample full[REPEATS])
{
    /* Each visit uses the same warmed loop and result drain. The odd
       cuts also exercise half-Count totals in the independent trains. */
    static const unsigned lengths[] = {2, 31, 32, 64, 95, 96, ISSUE_ITERATIONS};
    struct prefix_row { uint32_t iterations; struct issue_sample visits[REPEATS]; };
    struct prefix_report {
        uint32_t magic, count;
        struct prefix_row rows[sizeof lengths / sizeof *lengths];
    };
    _Static_assert(sizeof(struct prefix_report) <= ACCU_probe_packet_BYTES, "ISP1 packet fits scratch");
    struct prefix_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    *report = (struct prefix_report){.magic = ISSUE_PREFIX_MAGIC};
    accu_probe_capture(id, report, sizeof *report);
    for (unsigned i = 0; i < sizeof lengths / sizeof *lengths; ++i) {
        struct prefix_row *const row = &report->rows[i];
        row->iterations = lengths[i];
        for (unsigned visit = 0; visit < REPEATS; ++visit) {
            if (row->iterations == ISSUE_ITERATIONS)
                row->visits[visit] = full[visit];
            else if (!sample_issue(r, arm, row->iterations, &row->visits[visit]))
                return;
        }
        ++report->count;
    }

    /* The MFC0 opening and eight result reads cost 12 clocks. Each
       iteration takes 19 base clocks and 16 x 28 divide/sqrt clocks.
       The chain adds one more clock at each of the 15 adjacent uses. */
    const unsigned per_iteration = 19 + 16 * 28 + (arm == DIV_CHAIN || arm == SQRT_CHAIN ? 15 : 0);
    for (unsigned i = 0; i < report->count; ++i) {
        const struct prefix_row *const row = &report->rows[i];
        const unsigned expected = 12 + row->iterations * per_iteration;
        for (unsigned visit = 0; visit < REPEATS; ++visit)
            accu_timing_check(r, row->visits[visit].cycles, expected, expected);
    }
}

static void issue_timing(struct accu_result *r, unsigned id, enum issue_arm test,
                         int control, int32_t lo, int32_t hi)
{
    struct issue_sample measured[REPEATS], baseline[REPEATS];
    accu_cop1_begin_timing();
    for (unsigned i = 0; i < REPEATS; ++i) {
        if (control >= 0 && (i & 1) && !sample_issue(r, control, ISSUE_ITERATIONS, &baseline[i]))
            return;
        if (!sample_issue(r, test, ISSUE_ITERATIONS, &measured[i]))
            return;

        if (control >= 0 && !(i & 1) && !sample_issue(r, control, ISSUE_ITERATIONS, &baseline[i]))
            return;
    }
    /* Keep each reciprocal pair together so opposite misses cannot
     * cancel across visits. Both endpoints resolve the actual Count half. */
    for (unsigned i = 0; i < REPEATS; ++i) {
        const int32_t reference = control >= 0 ? baseline[i].cycles : 0;
        accu_timing_check(r, (int32_t)measured[i].cycles - reference, lo, hi);
    }
    if (control < 0 && test >= DIV_CHAIN)
        issue_prefix_timing(r, id, test, measured);
}

#define CACHE_ABS(id, name, op, state, lo, hi) \
    static void cop1_##id(struct accu_result *r) \
    { cache_timing(r, (struct cache_arm){op, state}, NULL, lo, hi); }
#define CACHE_DELTA(id, name, op, state, base_op, base_state, lo, hi) \
    static void cop1_##id(struct accu_result *r) \
    { \
        const struct cache_arm control = {base_op, base_state}; \
        cache_timing(r, (struct cache_arm){op, state}, &control, lo, hi); \
    }

#define ISSUE(id, name, arm, control, lo, hi) \
    static void cop1_##id(struct accu_result *r) \
    { \
        issue_timing(r, id, arm, control, lo, hi); \
        if ((id) == COP1_CROSS_BANK_ID && get_tv_type() == TV_NTSC && accu_has_timing(r)) { \
            accu_cop1_restore_timing(); \
            accu_cop1_cross_bank(r); \
        } \
    }

#define ISSUE_WITH_MULT_DIV(id, name, arm, control, lo, hi) \
    static void cop1_##id(struct accu_result *r) \
    { \
        issue_timing(r, id, arm, control, lo, hi); \
        if (get_tv_type() == TV_NTSC && accu_has_timing(r)) { \
            accu_cop1_restore_timing(); \
            accu_vr4300_mult_div(r); \
        } \
    }

#define ISSUE_WITH_ZERO_STORE(id, name, arm, control, lo, hi) \
    static void cop1_##id(struct accu_result *r) \
    { \
        issue_timing(r, id, arm, control, lo, hi); \
        if (get_tv_type() == TV_NTSC && accu_has_timing(r)) { \
            accu_cop1_restore_timing(); \
            accu_cop1_zero_store(r); \
        } \
    }

#include "cop1_cases.inc"

#undef CACHE_ABS
#undef CACHE_DELTA
#undef ISSUE
#undef ISSUE_WITH_ZERO_STORE
#undef ISSUE_WITH_MULT_DIV

#define CACHE_ABS(id, name, ...) {id, name, cop1_##id},
#define CACHE_DELTA(id, name, ...) {id, name, cop1_##id},
#define ISSUE(id, name, ...) {id, name, cop1_##id},
#define ISSUE_WITH_ZERO_STORE ISSUE
#define ISSUE_WITH_MULT_DIV ISSUE

void accu_cop1_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

static const struct accu_parameter_range ranges_797[] = {
    {0x1, 0x2, 1, "COP1 mode"},
    {COP1_CACHE_TRIPLES, COP1_CACHE_TRIPLES, 1, "Descending cache triples"},
    {COP1_LOAD_SPACING, COP1_LOAD_SPACING, 1, "Cached load spacing"},
    {COP1_TRIPLE_ISSUE, COP1_TRIPLE_ISSUE, 1, "Triple issue and writeback"},
    {COP1_LOAD_ARITHMETIC, COP1_LOAD_ARITHMETIC, 1, "Load to arithmetic spacing"},
    {COP1_REFILL_OVERLAP, COP1_REFILL_OVERLAP, 1, "Refill spacing overlap"},
    {COP1_GROUPED_INTERLOCKS, COP1_GROUPED_INTERLOCKS, 1, "Grouped conversion interlocks"},
    {COP1_REFILL_RECURRENCE, COP1_REFILL_RECURRENCE, 1, "Refill recurrence phase"},
    {COP1_INTEGER_RECURRENCE, COP1_INTEGER_RECURRENCE, 1, "Integer refill recurrence"},
    {COP1_CONVERSION_THROUGHPUT, COP1_CONVERSION_THROUGHPUT, 1, "Independent conversions"},
    {COP1_CONVERSION_BOUNDARY, COP1_CONVERSION_BOUNDARY, 1, "Conversion boundary subtractions"},
    {COP1_INTEGER_PAIR_PHASE, COP1_INTEGER_PAIR_PHASE, 1, "Integer refill pair phase"},
    {COP1_CONVERSION_OPERANDS, COP1_CONVERSION_OPERANDS, 1, "Conversion operands and FPRs"},
    {COP1_INTEGER_BACKEDGE, COP1_INTEGER_BACKEDGE, 1, "Integer refill and backedge"},
    {COP1_TRIPLE_REPLACEMENT, COP1_TRIPLE_REPLACEMENT, 1, "Triple replacement timing"},
    {COP1_REFILL_PREFIX, COP1_REFILL_PREFIX, 1, "Visible refill prefixes"},
    {COP1_REFILL_PREFIX_REVERSE, COP1_REFILL_PREFIX_REVERSE, 1, "Reverse visible refill prefixes"},
    {COP1_REFILL_BANK, COP1_REFILL_BANK, 1, "Visible refill bank placements"},
    {COP1_REFILL_BANK_REVERSE, COP1_REFILL_BANK_REVERSE, 1, "Reverse visible refill bank placements"},
    {COP1_REFILL_MIRROR, COP1_REFILL_MIRROR, 1, "Mirrored refill tap split"},
    {COP1_REFILL_MIRROR_REVERSE, COP1_REFILL_MIRROR_REVERSE, 1, "Reverse mirrored refill tap split"},
    {COP1_REFILL_BEAM, COP1_REFILL_BEAM, 1, "Compare-edge refill launch sweep"},
    {COP1_REFILL_BEAM_REVERSE, COP1_REFILL_BEAM_REVERSE, 1, "Reverse compare-edge refill launch sweep"},
    {COP1_REFILL_ONE_ROW, COP1_REFILL_ONE_ROW, 1, "One-row refill prefixes"},
    {COP1_REFILL_ONE_ROW_REVERSE, COP1_REFILL_ONE_ROW_REVERSE, 1, "Reverse one-row refill prefixes"},
    {COP1_REFILL_H_END, COP1_REFILL_H_END, 1, "One-row refill H-end sweep"},
    {COP1_REFILL_H_END_REVERSE, COP1_REFILL_H_END_REVERSE, 1, "Reverse one-row refill H-end sweep"},
    {COP1_REFILL_H_THRESHOLD, COP1_REFILL_H_THRESHOLD, 1, "VI H-end refill thresholds"},
    {COP1_REFILL_H_THRESHOLD_REVERSE, COP1_REFILL_H_THRESHOLD_REVERSE, 1, "Reverse VI H-end refill thresholds"},
    {COP1_REFILL_H_WITNESS, COP1_REFILL_H_WITNESS, 1, "Compact VI H-end refill witness"},
    {COP1_REFILL_H_TRANSLATE, COP1_REFILL_H_TRANSLATE, 1, "VI horizontal translation"},
    {COP1_REFILL_H_TRANSLATE_REVERSE, COP1_REFILL_H_TRANSLATE_REVERSE, 1, "VI horizontal translation reverse"},
    {COP1_REFILL_H_FIRST_GROUP, COP1_REFILL_H_FIRST_GROUP, 1, "VI first-group refill prefixes"},
    {COP1_REFILL_H_FIRST_GROUP_REVERSE, COP1_REFILL_H_FIRST_GROUP_REVERSE, 1, "Reverse VI first-group refill prefixes"},
    {COP1_REFILL_H_FIRST_LAUNCH, COP1_REFILL_H_FIRST_LAUNCH, 1, "VI first-group launch sweep"},
    {COP1_REFILL_H_FIRST_LAUNCH_REVERSE, COP1_REFILL_H_FIRST_LAUNCH_REVERSE, 1, "Reverse VI first-group launch sweep"},
};

static const struct accu_parameters parameters_797 = {
    .ranges = ranges_797,
    .range_count = sizeof ranges_797 / sizeof *ranges_797
};

const struct accu_test_meta accu_meta_797 = {
    .parameters = &parameters_797
};

ACCU_TEST_TABLE(accu_cop1_tests) = {
    {700, "LW invalid x2", cop1_700, .flags = ACCU_TEST_QUIET},
    {701, "LW hot x2", cop1_701, .flags = ACCU_TEST_QUIET},
    {702, "LW clean x2", cop1_702, .flags = ACCU_TEST_QUIET},
    {703, "LW dirty x2", cop1_703, .flags = ACCU_TEST_QUIET},
    {704, "LWC1 invalid x2", cop1_704, .flags = ACCU_TEST_QUIET},
    {705, "LWC1 hot x2", cop1_705, .flags = ACCU_TEST_QUIET},
    {706, "LWC1 clean x2", cop1_706, .flags = ACCU_TEST_QUIET},
    {707, "LWC1 dirty x2", cop1_707, .flags = ACCU_TEST_QUIET},
    {708, "LD invalid x2", cop1_708, .flags = ACCU_TEST_QUIET},
    {709, "LD hot x2", cop1_709, .flags = ACCU_TEST_QUIET},
    {710, "LD clean x2", cop1_710, .flags = ACCU_TEST_QUIET},
    {711, "LD dirty x2", cop1_711, .flags = ACCU_TEST_QUIET},
    {712, "LDC1 invalid x2", cop1_712, .flags = ACCU_TEST_QUIET},
    {713, "LDC1 hot x2", cop1_713, .flags = ACCU_TEST_QUIET},
    {714, "LDC1 clean x2", cop1_714, .flags = ACCU_TEST_QUIET},
    {715, "LDC1 dirty x2", cop1_715, .flags = ACCU_TEST_QUIET},
    {716, "SW invalid x2", cop1_716, .flags = ACCU_TEST_QUIET},
    {717, "SW hot x2", cop1_717, .flags = ACCU_TEST_QUIET},
    {718, "SW clean x2", cop1_718, .flags = ACCU_TEST_QUIET},
    {719, "SW dirty x2", cop1_719, .flags = ACCU_TEST_QUIET},
    {720, "SWC1 invalid x2", cop1_720, .flags = ACCU_TEST_QUIET},
    {721, "SWC1 hot x2", cop1_721, .flags = ACCU_TEST_QUIET},
    {722, "SWC1 clean x2", cop1_722, .flags = ACCU_TEST_QUIET},
    {723, "SWC1 dirty x2", cop1_723, .flags = ACCU_TEST_QUIET},
    {724, "SD invalid x2", cop1_724, .flags = ACCU_TEST_QUIET},
    {725, "SD hot x2", cop1_725, .flags = ACCU_TEST_QUIET},
    {726, "SD clean x2", cop1_726, .flags = ACCU_TEST_QUIET},
    {727, "SD dirty x2", cop1_727, .flags = ACCU_TEST_QUIET},
    {728, "SDC1 invalid x2", cop1_728, .flags = ACCU_TEST_QUIET},
    {729, "SDC1 hot x2", cop1_729, .flags = ACCU_TEST_QUIET},
    {730, "SDC1 clean x2", cop1_730, .flags = ACCU_TEST_QUIET},
    {731, "SDC1 dirty x2", cop1_731, .flags = ACCU_TEST_QUIET},
    {732, "LWC1-LW invalid x2", cop1_732, .flags = ACCU_TEST_QUIET},
    {733, "LWC1-LW hot x2", cop1_733, .flags = ACCU_TEST_QUIET},
    {734, "LWC1-LW clean x2", cop1_734, .flags = ACCU_TEST_QUIET},
    {735, "LWC1-LW dirty x2", cop1_735, .flags = ACCU_TEST_QUIET},
    {736, "LDC1-LD invalid x2", cop1_736, .flags = ACCU_TEST_QUIET},
    {737, "LDC1-LD hot x2", cop1_737, .flags = ACCU_TEST_QUIET},
    {738, "LDC1-LD clean x2", cop1_738, .flags = ACCU_TEST_QUIET},
    {739, "LDC1-LD dirty x2", cop1_739, .flags = ACCU_TEST_QUIET},
    {740, "SWC1-SW invalid x2", cop1_740, .flags = ACCU_TEST_QUIET},
    {741, "SWC1-SW hot x2", cop1_741, .flags = ACCU_TEST_QUIET},
    {742, "SWC1-SW clean x2", cop1_742, .flags = ACCU_TEST_QUIET},
    {743, "SWC1-SW dirty x2", cop1_743, .flags = ACCU_TEST_QUIET},
    {744, "SDC1-SD invalid x2", cop1_744, .flags = ACCU_TEST_QUIET},
    {745, "SDC1-SD hot x2", cop1_745, .flags = ACCU_TEST_QUIET},
    {746, "SDC1-SD clean x2", cop1_746, .flags = ACCU_TEST_QUIET},
    {747, "SDC1-SD dirty x2", cop1_747, .flags = ACCU_TEST_QUIET},
    {748, "LW invalid-hot x2", cop1_748, .flags = ACCU_TEST_QUIET},
    {749, "LW dirty-clean x2", cop1_749, .flags = ACCU_TEST_QUIET},
    {750, "LWC1 invalid-hot x2", cop1_750, .flags = ACCU_TEST_QUIET},
    {751, "LWC1 dirty-clean x2", cop1_751, .flags = ACCU_TEST_QUIET},
    {752, "LD invalid-hot x2", cop1_752, .flags = ACCU_TEST_QUIET},
    {753, "LD dirty-clean x2", cop1_753, .flags = ACCU_TEST_QUIET},
    {754, "LDC1 invalid-hot x2", cop1_754, .flags = ACCU_TEST_QUIET},
    {755, "LDC1 dirty-clean x2", cop1_755, .flags = ACCU_TEST_QUIET},
    {756, "SW invalid-hot x2", cop1_756, .flags = ACCU_TEST_QUIET},
    {757, "SW dirty-clean x2", cop1_757, .flags = ACCU_TEST_QUIET},
    {758, "SWC1 invalid-hot x2", cop1_758, .flags = ACCU_TEST_QUIET},
    {759, "SWC1 dirty-clean x2", cop1_759, .flags = ACCU_TEST_QUIET},
    {760, "SD invalid-hot x2", cop1_760, .flags = ACCU_TEST_QUIET},
    {761, "SD dirty-clean x2", cop1_761, .flags = ACCU_TEST_QUIET},
    {762, "SDC1 invalid-hot x2", cop1_762, .flags = ACCU_TEST_QUIET},
    {763, "SDC1 dirty-clean x2", cop1_763, .flags = ACCU_TEST_QUIET},
    {764, "NOP x2", cop1_764, .flags = ACCU_TEST_QUIET},
    {765, "ADD.S chain x2", cop1_765, .flags = ACCU_TEST_QUIET},
    {766, "ADD.S independent x2", cop1_766, .flags = ACCU_TEST_QUIET},
    {767, "MUL.S chain x2", cop1_767, .flags = ACCU_TEST_QUIET},
    {768, "MUL.S independent x2", cop1_768, .flags = ACCU_TEST_QUIET},
    {769, "DIV.S chain x2", cop1_769, .flags = ACCU_TEST_QUIET},
    {770, "DIV.S independent x2", cop1_770, .flags = ACCU_TEST_QUIET},
    {771, "SQRT.S chain x2", cop1_771, .flags = ACCU_TEST_QUIET},
    {772, "SQRT.S independent x2", cop1_772, .flags = ACCU_TEST_QUIET},
    {773, "ADD.S independent-NOP x2", cop1_773, .flags = ACCU_TEST_QUIET},
    {774, "ADD.S chain-independent x2", cop1_774, .flags = ACCU_TEST_QUIET},
    {775, "MUL.S independent-NOP x2", cop1_775, .flags = ACCU_TEST_QUIET},
    {776, "MUL.S chain-independent x2", cop1_776, .flags = ACCU_TEST_QUIET},
    {777, "DIV.S independent-NOP x2", cop1_777, .flags = ACCU_TEST_QUIET},
    {778, "DIV.S chain-independent x2", cop1_778, .flags = ACCU_TEST_QUIET},
    {779, "SQRT.S independent-NOP x2", cop1_779, .flags = ACCU_TEST_QUIET},
    {780, "SQRT.S chain-independent x2", cop1_780, .flags = ACCU_TEST_QUIET},
    {COP1_PACK_ID, "COP1 16.16 matrix packing", accu_cop1_pack,
     .emit = accu_cop1_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_796},
    {COP1_EDGE_ID, "COP1 packing single-edge timing", accu_cop1_edge_select, .emit = accu_cop1_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_797},
    {0},
};

void accu_cop1_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_cop1_pack_emit(id, chunk, line);
    accu_cop1_edges_emit(id, chunk, line);
}
