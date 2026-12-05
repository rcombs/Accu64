#include "cop1_pack.h"
#include "refresh.h"

#include <libdragon.h>
#include <malloc.h>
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
enum { BAD_OUTPUT = 1, BAD_INPUT = 2, BAD_DONOR = 4, BAD_COP1 = 8, BAD_IDLE = 16 };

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

static void sample_edge(struct edge_sample *sample, struct edge_arm arm)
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

    sample->count = test->test[arm.distance]((uintptr_t)target, arm.state, readback, test->scale);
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

static bool devices_idle(unsigned edge)
{
    idle[edge] = accu_refresh_devices_busy();
    ai[edge] = *(volatile uint32_t *)0xa450000c;
    /* A zero-byte AI descriptor can latch BUSY without using the bus. */
    return !(idle[edge] & ~8u) && !(ai[edge] & 0x80000000u);
}

static int32_t count(unsigned visit, unsigned operation, unsigned state, unsigned distance)
{
    unsigned arm = (operation * ALIAS_STATES + state - HOT) * DISTANCES + distance;
    if (state == INPUT_MISS)
        arm = TRANSITIONS + distance;
    return (int32_t)edge_trace[sample_index(visit, arm)].count;
}

static uint32_t hot_timing_failures(void)
{
    /* Refresh noise widens the alias arms. Score the warm-data pairs
       whose Count variation was repeatable at single-tick resolution. */
    uint32_t bad = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned op = 0; op < CASES; ++op) {
            const int32_t far = count(visit, op, HOT, 2);
            const int32_t adjacent = count(visit, op, HOT, 0) - far;
            const int32_t one = count(visit, op, HOT, 1) - far;
            if (adjacent < 28 || adjacent > 36 || one < -4 || one > 4)
                bad |= 1u << (8 + op);
        }
        for (unsigned d = 0; d < DISTANCES; ++d) {
            const int32_t operand = count(visit, FINITE_MUL, HOT, d) - count(visit, POWER_MUL, HOT, d);
            if (operand < 90 || operand > 102)
                bad |= 1u << 13;
            const int32_t conversion = count(visit, FINITE_TRUNC, HOT, d) - count(visit, ZERO_TRUNC, HOT, d);
            if (conversion < -4 || conversion > 4)
                bad |= 1u << 14;
        }
    }
    return bad;
}

__attribute__((cold)) void accu_cop1_edges(struct accu_result *result)
{
    if (!edge_trace)
        edge_trace = malloc(TRIALS * sizeof *edge_trace);
    if (!edge_trace) {
        accu_skip(result, 2);
        return;
    }
    memset(edge_trace, 0, TRIALS * sizeof *edge_trace);
    accu_cop1_begin_timing();
    if (!devices_idle(0)) {
        accu_skip(result, 1);
        return;
    }
    uint32_t bad = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < ARMS; ++i) {
            const unsigned arm = (visit & 1) ? ARMS - 1 - i : i;
            struct edge_sample *sample = &edge_trace[visit * ARMS + i];
            sample_edge(sample, arm_at(arm));
            bad |= sample->bad;
        }
    if (!devices_idle(1))
        bad |= BAD_IDLE;
    data_cache_hit_writeback(edge_trace, TRIALS * sizeof *edge_trace);
    data_cache_hit_writeback(&edge_trace, sizeof edge_trace);
    if (!bad)
        bad = hot_timing_failures();
    accu_exact(result, bad, 0);
}

__attribute__((cold)) void accu_cop1_edges_emit(unsigned id, struct text_chunk *chunk,
                                               void (*emit)(struct text_chunk *, const char *, ...))
{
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
