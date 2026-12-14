#include "cop1_pack.h"
#include "rdram_fixtures.h"
#include "refresh.h"

#include <libdragon.h>
#include <string.h>

enum {
    ROWS = COP1_WINDOW_LINES / 2,
    WORDS_PER_ROW = COP1_WINDOW_LINE / sizeof(uint32_t),
    WORDS = ROWS * WORDS_PER_ROW,
    SWEEP_BYTES = COP1_WINDOW_LINES * COP1_WINDOW_LINE,
    VISITS = 4,
    DISTANCES = 3,
    ALIAS_STATES = 3,
};
enum { LOAD_EDGE, POWER_MUL, FINITE_MUL, ZERO_TRUNC, FINITE_TRUNC, CASES };
enum { HOT = 1, CLEAN, DIRTY, INPUT_MISS };
enum { TRANSITIONS = CASES * ALIAS_STATES * DISTANCES, ARMS = TRANSITIONS + DISTANCES,
       TRIALS = VISITS * ARMS };
enum { BAD_OUTPUT = 1, BAD_INPUT = 2, BAD_DONOR = 4, BAD_COP1 = 8, BAD_IDLE = 16, BAD_RESTORE = 32 };

/* The assembly writes through KSEG1. Reserve a whole cache line so a
 * dirty cached neighbor cannot write back over the readback words. */
struct edge_cop1 { uint32_t fcsr, product, padding[2]; };
struct edge_arm { unsigned operation, state, distance; };
struct edge_sample { uint32_t count, hash, fcsr, product, bad; };
static struct edge_sample *edge_trace;
static uint32_t idle[2], ai[2];
static _Alignas(16) struct edge_cop1 edge_readback;

typedef uint32_t (*probe)(uintptr_t, unsigned, volatile struct edge_cop1 *, uint32_t);
#define PROBES(kind) \
    extern uint32_t accu_edge_##kind##_0(uintptr_t, unsigned, volatile struct edge_cop1 *, uint32_t); \
    extern uint32_t accu_edge_##kind##_1(uintptr_t, unsigned, volatile struct edge_cop1 *, uint32_t); \
    extern uint32_t accu_edge_##kind##_6(uintptr_t, unsigned, volatile struct edge_cop1 *, uint32_t)
PROBES(load);
PROBES(mul);
PROBES(trunc);
#undef PROBES

static const unsigned gaps[DISTANCES] = {0, 1, 6};
#define PROBE_SET(kind) {accu_edge_##kind##_0, accu_edge_##kind##_1, accu_edge_##kind##_6}
static const struct edge_case {
    probe test[DISTANCES];
    float input;
    uint32_t scale, product, converted;
} cases[CASES] = {
    [LOAD_EDGE]    = {PROBE_SET(load),  0x1.4p-18f, 0x47800000, 0x3ea00000, 0},
    [POWER_MUL]    = {PROBE_SET(mul),   0x1.4p-18f, 0x47800000, 0x3ea00000, 0},
    [FINITE_MUL]   = {PROBE_SET(mul),   0x1.4p-18f, 0x47c00000, 0x3ef00000, 0},
    [ZERO_TRUNC]   = {PROBE_SET(trunc), 0.0f,       0x47800000, 0x47a00000, 0},
    [FINITE_TRUNC] = {PROBE_SET(trunc), 37.625f,    0x47800000, 0x47a00000, 37},
};
#undef PROBE_SET

static const struct { float value; int32_t fixed; } guard_values[] = {
    {1.25f, 81920}, {-2.125f, -139264}, {0.5f, 32768}, {-0.75f, -49152},
};

static struct edge_arm arm_at(unsigned index)
{
    if (index >= TRANSITIONS)
        return (struct edge_arm){LOAD_EDGE, INPUT_MISS, index - TRANSITIONS};
    return (struct edge_arm){index / (ALIAS_STATES * DISTANCES),
                             HOT + index / DISTANCES % ALIAS_STATES, index % DISTANCES};
}

static unsigned sample_index(unsigned visit, unsigned arm)
{
    return visit * ARMS + ((visit & 1) ? ARMS - 1 - arm : arm);
}

static unsigned guard_index(unsigned row, unsigned lane)
{
    return (row + lane) % (sizeof guard_values / sizeof *guard_values);
}

static uint32_t input_word(const struct edge_case *test, unsigned row, unsigned lane)
{
    const float *input = lane ? &guard_values[guard_index(row, lane)].value : &test->input;
    uint32_t word;
    memcpy(&word, input, sizeof word);
    return word;
}

static uint32_t donor_word(unsigned i)
{
    return 0x81e3d624u ^ (i * 0x010203u);
}

enum { STATUS_FR = 1u << 26 };

static uint32_t read_status(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$12" : "=r"(value));
    return value;
}

static void write_status(uint32_t value)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(value) : "memory");
}

static void sample_edge(struct edge_sample *sample, struct edge_arm arm, uint32_t status, uint32_t *actual)
{
    const struct edge_case *test = &cases[arm.operation];
    uint32_t *const target = accu_cop1_cache_window + COP1_WINDOW_INDEX / sizeof(uint32_t);
    uint32_t *const alias = target + COP1_WINDOW_ALIAS / sizeof(uint32_t);
    volatile uint32_t *const ram = UncachedAddr(target), *const donor = UncachedAddr(alias);
    volatile struct edge_cop1 *const readback = UncachedAddr(&edge_readback);
    data_cache_hit_writeback_invalidate(target, SWEEP_BYTES);
    data_cache_hit_writeback_invalidate(alias, SWEEP_BYTES);
    ram[-1] = 0x17c2834b;
    ram[WORDS * 2] = 0xb7294d6e;
    for (unsigned i = 0; i < WORDS; ++i) {
        ram[i] = input_word(test, i / WORDS_PER_ROW, i % WORDS_PER_ROW);
        ram[WORDS + i] = 0x53a94b00 ^ i;
    }
    for (unsigned i = 0; i < WORDS * 2; ++i)
        donor[i] = donor_word(i);

    if (actual) {
        write_status(status);
        *actual = read_status();
        if ((*actual ^ status) & STATUS_FR)
            sample->bad |= BAD_COP1;
    }
    sample->count = test->test[arm.distance]((uintptr_t)target, arm.state, readback, test->scale);
    if (actual)
        write_status(status | STATUS_FR);
    sample->fcsr = readback->fcsr;
    sample->product = readback->product;
    if ((sample->fcsr & ~0x1004u) || sample->product != test->product)
        sample->bad |= BAD_COP1;

    for (unsigned i = 0; i < WORDS * 2; ++i) {
        uint32_t expected = donor_word(i);
        if (arm.state == DIRTY && i % WORDS_PER_ROW == 0)
            expected ^= 0xffff;
        if (donor[i] != expected)
            sample->bad |= BAD_DONOR;
    }
    data_cache_hit_writeback_invalidate(target, SWEEP_BYTES);

    uint32_t hash = 2166136261u;
    for (unsigned row = 0; row < ROWS; ++row) {
        uint32_t v[WORDS_PER_ROW] = {test->converted};
        for (unsigned lane = 0; lane < WORDS_PER_ROW; ++lane) {
            if (ram[row * WORDS_PER_ROW + lane] != input_word(test, row, lane))
                sample->bad |= BAD_INPUT;
            if (lane)
                v[lane] = (uint32_t)guard_values[guard_index(row, lane)].fixed;
        }
        const uint32_t expected[WORDS_PER_ROW] = {
            (v[0] & 0xffff0000u) | (v[1] >> 16),
            (v[2] & 0xffff0000u) | (v[3] >> 16),
            (v[0] << 16) | (v[1] & 0xffffu),
            (v[2] << 16) | (v[3] & 0xffffu),
        };
        for (unsigned lane = 0; lane < WORDS_PER_ROW; ++lane) {
            const uint32_t actual = ram[WORDS + row * WORDS_PER_ROW + lane];
            if (actual != expected[lane])
                sample->bad |= BAD_OUTPUT;
            hash = (hash ^ actual) * 16777619u;
        }
    }
    if (ram[-1] != 0x17c2834b || ram[WORDS * 2] != 0xb7294d6e)
        sample->bad |= BAD_INPUT;
    sample->hash = hash;
}

static bool devices_idle(uint32_t *busy, uint32_t *ai_status)
{
    *busy = accu_refresh_devices_busy();
    *ai_status = *(volatile uint32_t *)0xa450000c;
    /* A zero-byte AI descriptor can latch BUSY without using the bus. */
    return !(*busy & ~8u) && !(*ai_status & 0x80000000u);
}

static int32_t count(unsigned visit, unsigned operation, unsigned state, unsigned distance)
{
    unsigned arm = (operation * ALIAS_STATES + state - HOT) * DISTANCES + distance;
    if (state == INPUT_MISS)
        arm = TRANSITIONS + distance;
    return (int32_t)edge_trace[sample_index(visit, arm)].count;
}

static void hot_score_timing(struct accu_result *result)
{
    /* Refresh noise widens the alias arms. Score the warm-data pairs
       whose Count variation was repeatable at single-tick resolution. */
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned op = 0; op < CASES; ++op) {
            const int32_t far = count(visit, op, HOT, 2);
            const int32_t adjacent = count(visit, op, HOT, 0) - far;
            const int32_t one = count(visit, op, HOT, 1) - far;
            accu_timing_check(result, adjacent, 28, 36);
            accu_timing_check(result, one, -4, 4);
        }
        for (unsigned d = 0; d < DISTANCES; ++d) {
            const int32_t operand = count(visit, FINITE_MUL, HOT, d) - count(visit, POWER_MUL, HOT, d);
            accu_timing_check(result, operand, 90, 102);
            const int32_t conversion = count(visit, FINITE_TRUNC, HOT, d) - count(visit, ZERO_TRUNC, HOT, d);
            accu_timing_check(result, conversion, -4, 4);
        }
    }
}

/* The mixed scope replaces the row's previous timing observation. */
__attribute__((noipa, section(".text.accu64.after_scopes.final.33.cop1_edges")))
void accu_cop1_edges_discard(void)
{
    edge_trace = NULL;
}

__attribute__((cold)) void accu_cop1_edges(struct accu_result *result)
{
    if (!edge_trace) {
        static __typeof__(*edge_trace) storage[TRIALS] ACCU_TRACE_STORAGE;
        edge_trace = storage;
    }
    memset(edge_trace, 0, TRIALS * sizeof *edge_trace);
    accu_cop1_begin_timing();
    if (!devices_idle(&idle[0], &ai[0])) {
        accu_skip(result, 1);
        return;
    }
    uint32_t bad = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < ARMS; ++i) {
            const unsigned arm = (visit & 1) ? ARMS - 1 - i : i;
            struct edge_sample *sample = &edge_trace[visit * ARMS + i];
            sample_edge(sample, arm_at(arm), 0, NULL);
            bad |= sample->bad;
        }
    if (!devices_idle(&idle[1], &ai[1]))
        bad |= BAD_IDLE;
    data_cache_hit_writeback(edge_trace, TRIALS * sizeof *edge_trace);
    data_cache_hit_writeback(&edge_trace, sizeof edge_trace);
    accu_exact(result, bad, 0);
    hot_score_timing(result);
}

enum { FR_MODES = 2, FR_GAPS = 2, FR_ARMS = CASES * FR_GAPS, SAVED_FPRS = 10 };
struct fr_trace {
    uint32_t entry, measured[FR_MODES], restored;
    uint32_t idle[FR_MODES], ai[FR_MODES], fcsr[2];
    uint64_t fpr[2][SAVED_FPRS];
    struct edge_sample samples[VISITS][FR_MODES][CASES][FR_GAPS];
};
static struct fr_trace *fr_trace;
static struct accu_result *fr_result;
extern void accu_edge_fpr_save(uint64_t *);
extern void accu_edge_fpr_restore(const uint64_t *);

static uint32_t read_fcsr(void)
{
    uint32_t value;
    __asm__ volatile("cfc1 %0,$31; nop; nop" : "=r"(value));
    return value;
}

static void restore_fr(void)
{
    accu_cop1_restore_timing(); /* CU1 and FR=1 are enabled for the full-width reload. */
    accu_edge_fpr_restore(fr_trace->fpr[0]);
    accu_edge_fpr_save(fr_trace->fpr[1]);
    fr_trace->fcsr[1] = read_fcsr();
    write_status(fr_trace->entry);
    fr_trace->restored = read_status();
    if ((accu_has_timing(fr_result) || fr_result->kind == ACCU_EQUAL || fr_result->kind == ACCU_DIFFERENT) &&
        (fr_trace->restored != fr_trace->entry || fr_trace->fcsr[0] != fr_trace->fcsr[1] ||
         memcmp(fr_trace->fpr[0], fr_trace->fpr[1], sizeof fr_trace->fpr[0]) != 0))
        accu_exact(fr_result, (fr_result->kind == ACCU_DIFFERENT ? fr_result->value : 0) | BAD_RESTORE, 0);
    data_cache_hit_writeback(fr_trace, sizeof *fr_trace);
    data_cache_hit_writeback(&fr_trace, sizeof fr_trace);
}

static void fr_score_timing(struct accu_result *result)
{
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned mode = 0; mode < FR_MODES; ++mode) {
            const struct edge_sample (*s)[FR_GAPS] = fr_trace->samples[visit][mode];
            for (unsigned op = 0; op < CASES; ++op) {
                const int32_t dependency = (int32_t)(s[op][0].count - s[op][1].count);
                accu_timing_check(result, dependency, 28, 36);
            }
            for (unsigned gap = 0; gap < FR_GAPS; ++gap) {
                const int32_t multiply = (int32_t)(s[FINITE_MUL][gap].count - s[POWER_MUL][gap].count);
                const int32_t convert = (int32_t)(s[FINITE_TRUNC][gap].count - s[ZERO_TRUNC][gap].count);
                accu_timing_check(result, multiply, 90, 102);
                accu_timing_check(result, convert, -4, 4);
            }
        }
        for (unsigned op = 0; op < CASES; ++op)
            for (unsigned gap = 0; gap < FR_GAPS; ++gap) {
                const int32_t delta = (int32_t)(fr_trace->samples[visit][1][op][gap].count -
                                                fr_trace->samples[visit][0][op][gap].count);
                accu_timing_check(result, delta, -4, 4);
            }
    }
}

__attribute__((cold)) static void cop1_fr(struct accu_result *result)
{
    if (!fr_trace) {
        static __typeof__(*fr_trace) storage ACCU_TRACE_STORAGE;
        fr_trace = &storage;
    }
    memset(fr_trace, 0, sizeof *fr_trace);
    fr_trace->entry = read_status();
    accu_cop1_begin_timing();
    if (!devices_idle(&fr_trace->idle[0], &fr_trace->ai[0])) {
        accu_skip(result, 1);
        return;
    }

    const uint32_t enabled = read_status();
    accu_edge_fpr_save(fr_trace->fpr[0]);
    fr_trace->fcsr[0] = read_fcsr();
    fr_result = result;
    accu_on_cleanup(restore_fr);
    uint32_t bad = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = visit & 1;
        for (unsigned i = 0; i < FR_ARMS; ++i) {
            const unsigned arm = reverse ? FR_ARMS - 1 - i : i;
            const unsigned op = arm / FR_GAPS, gap = arm % FR_GAPS;
            for (unsigned j = 0; j < FR_MODES; ++j) {
                const unsigned mode = j ^ reverse;
                struct edge_sample *sample = &fr_trace->samples[visit][mode][op][gap];
                const uint32_t status = mode ? enabled : enabled & ~STATUS_FR;
                sample_edge(sample, (struct edge_arm){op, HOT, gap}, status, &fr_trace->measured[mode]);
                bad |= sample->bad;
            }
        }
    }
    if (!devices_idle(&fr_trace->idle[1], &fr_trace->ai[1]))
        bad |= BAD_IDLE;
    accu_exact(result, bad, 0);
    fr_score_timing(result);
}

void accu_cop1_edges_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_cop1_fr_tests) = {
    {COP1_FR_ID, "COP1 packing FR mode pairs", cop1_fr, .emit = accu_cop1_edges_report, .flags = ACCU_TEST_QUIET},
    {0},
};

__attribute__((cold)) static void emit_fr(struct text_chunk *chunk,
                                         void (*emit)(struct text_chunk *, const char *, ...))
{
    if (!fr_trace)
        return;
    emit(chunk, "ACCU64/1 COP1FRSTATUS %u %08x %08x %08x %08x %02x %08x %02x %08x\n",
         COP1_FR_ID, fr_trace->entry, fr_trace->measured[0], fr_trace->measured[1], fr_trace->restored,
         fr_trace->idle[0], fr_trace->ai[0], fr_trace->idle[1], fr_trace->ai[1]);
    emit(chunk, "ACCU64/1 COP1FRSAVE %u %08x %08x %u\n", COP1_FR_ID,
         fr_trace->fcsr[0], fr_trace->fcsr[1], memcmp(fr_trace->fpr[0], fr_trace->fpr[1], sizeof fr_trace->fpr[0]) == 0);
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned mode = 0; mode < FR_MODES; ++mode) {
            const struct edge_sample (*s)[FR_GAPS] = fr_trace->samples[visit][mode];
            if (!s[FINITE_TRUNC][1].count)
                continue;
            for (unsigned op = 0; op < CASES; ++op) {
                for (unsigned gap = 0; gap < FR_GAPS; ++gap) {
                    const struct edge_sample *point = &s[op][gap];
                    const uint32_t fr0 = fr_trace->samples[visit][0][op][gap].count;
                    emit(chunk, "ACCU64/1 COP1FR %u %u %u %u %u %u %08x %08x %08x %02x %+d\n",
                         COP1_FR_ID, visit, mode, op, gap, point->count, point->hash,
                         point->fcsr, point->product, point->bad, (int32_t)(point->count - fr0));
                }
                emit(chunk, "ACCU64/1 COP1FRDEP %u %u %u %u %+d\n",
                     COP1_FR_ID, visit, mode, op, (int32_t)(s[op][0].count - s[op][1].count));
            }
            for (unsigned gap = 0; gap < FR_GAPS; ++gap)
                emit(chunk, "ACCU64/1 COP1FROPER %u %u %u %u %+d %+d\n", COP1_FR_ID, visit, mode, gap,
                     (int32_t)(s[FINITE_MUL][gap].count - s[POWER_MUL][gap].count),
                     (int32_t)(s[FINITE_TRUNC][gap].count - s[ZERO_TRUNC][gap].count));
        }
    }
}

__attribute__((cold)) void accu_cop1_edges_emit(unsigned id, struct text_chunk *chunk,
                                               void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id == COP1_FR_ID) {
        emit_fr(chunk, emit);
        return;
    }
    if (id != COP1_EDGE_ID || !edge_trace)
        return;
    emit(chunk, "ACCU64/1 COP1EDGEIDLE %u %02x %08x %02x %08x\n",
         id, idle[0], ai[0], idle[1], ai[1]);
    for (unsigned i = 0; i < TRIALS; ++i) {
        const struct edge_sample *s = &edge_trace[i];
        if (!s->count)
            return;
        const unsigned visit = i / ARMS, offset = i % ARMS;
        const struct edge_arm arm = arm_at((visit & 1) ? ARMS - 1 - offset : offset);
        emit(chunk, "ACCU64/1 COP1EDGE %u %u %u %u %u %u %08x %08x %08x %02x\n",
             id, i, arm.operation, arm.state, gaps[arm.distance], s->count,
             s->hash, s->fcsr, s->product, s->bad);
    }
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned op = 0; op < CASES; ++op) {
            for (unsigned state = HOT; state <= DIRTY + (op == LOAD_EDGE); ++state) {
                const int32_t far = count(visit, op, state, 2);
                emit(chunk, "ACCU64/1 COP1EDGEDELTA %u %u %u %u %d %d\n", id, visit, op, state,
                     count(visit, op, state, 0) - far, count(visit, op, state, 1) - far);
            }
            for (unsigned d = 0; d < DISTANCES; ++d) {
                const int32_t hot = count(visit, op, HOT, d), clean = count(visit, op, CLEAN, d);
                emit(chunk, "ACCU64/1 COP1EDGECACHE %u %u %u %u %d %d\n", id, visit, op, gaps[d],
                     clean - hot, count(visit, op, DIRTY, d) - clean);
            }
        }
        for (unsigned d = 0; d < DISTANCES; ++d) {
            emit(chunk, "ACCU64/1 COP1EDGEINPUT %u %u %u %d\n", id, visit, gaps[d],
                 count(visit, LOAD_EDGE, INPUT_MISS, d) - count(visit, LOAD_EDGE, HOT, d));
            for (unsigned state = HOT; state <= DIRTY; ++state)
                emit(chunk, "ACCU64/1 COP1EDGEOPERAND %u %u %u %u %d %d\n", id, visit, state, gaps[d],
                     count(visit, FINITE_MUL, state, d) - count(visit, POWER_MUL, state, d),
                     count(visit, FINITE_TRUNC, state, d) - count(visit, ZERO_TRUNC, state, d));
        }
    }
}

void accu_cop1_edges_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_cop1_edges_emit(id, chunk, line);
}
