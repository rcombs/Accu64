#include "cop1_pack.h"
#include "refresh.h"

#include <libdragon.h>
#include <malloc.h>
#include <string.h>

enum {
    PACK_ROWS = COP1_WINDOW_LINES / 2,
    WORDS_PER_ROW = COP1_WINDOW_LINE / sizeof(uint32_t),
    PACK_WORDS = PACK_ROWS * WORDS_PER_ROW,
    SWEEP_BYTES = COP1_WINDOW_LINES * COP1_WINDOW_LINE,
    PACK_VISITS = 8,
    PACK_STATES = 3,
    PACK_SCHEDULES = 2,
    PACK_ARMS = PACK_STATES * PACK_SCHEDULES,
    PACK_TRIALS = PACK_VISITS * PACK_ARMS,
};
enum { PACK_TIGHT, PACK_SPACED };
/* State numbers match accu_cop1_prepare_access. */
enum { PACK_HOT = 1, PACK_CLEAN, PACK_DIRTY };
enum { BAD_PACK = 1, BAD_INPUT = 2, BAD_DONOR = 4, BAD_FCSR = 8, BAD_IDLE = 16 };

static const struct { float value; int32_t fixed; } operands[] = {
    {1.25f, 81920}, {-2.125f, -139264}, {0.5f, 32768}, {-0.75f, -49152},
    {127.125f, 8331264}, {-128.25f, -8404992}, {0.0f, 0}, {32.75f, 2146304},
    {-4.5f, -294912}, {18.00390625f, 1179904}, {-0x1.9p-16f, -1}, {0x1.4p-15f, 2},
    {3.5f, 229376}, {-7.0625f, -462848}, {0.03125f, 2048}, {-0.96875f, -63488},
};

struct pack_trial {
    uint32_t state, schedule, count, hash, fcsr, bad;
};
static struct pack_trial *pack_trace;
static uint32_t pack_busy[2], pack_ai[2];
static _Alignas(16) uint32_t pack_fcsr;

typedef uint32_t (*pack_probe)(uintptr_t, unsigned, volatile uint32_t *);
extern uint32_t accu_pack_tight(uintptr_t, unsigned, volatile uint32_t *);
extern uint32_t accu_pack_spaced(uintptr_t, unsigned, volatile uint32_t *);
static const pack_probe probes[] = {accu_pack_tight, accu_pack_spaced};

static unsigned operand_index(unsigned row, unsigned lane)
{
    return (row + lane) % (sizeof operands / sizeof *operands);
}

static uint32_t input_word(unsigned row, unsigned lane)
{
    uint32_t word;
    const float *value = &operands[operand_index(row, lane)].value;
    memcpy(&word, value, sizeof word);
    return word;
}

static uint32_t donor_word(unsigned i)
{
    return 0x81e3d624u ^ (i * 0x010203u);
}

static void pack_sample(struct pack_trial *sample, unsigned schedule, unsigned state)
{
    uint32_t *const target = accu_cop1_cache_window + COP1_WINDOW_INDEX / sizeof(uint32_t);
    uint32_t *const alias = target + COP1_WINDOW_ALIAS / sizeof(uint32_t);
    volatile uint32_t *const ram = UncachedAddr(target);
    volatile uint32_t *const donor = UncachedAddr(alias);
    volatile uint32_t *const fcsr = UncachedAddr(&pack_fcsr);
    data_cache_hit_writeback_invalidate(target, SWEEP_BYTES);
    data_cache_hit_writeback_invalidate(alias, SWEEP_BYTES);

    ram[-1] = 0x17c2834b;
    ram[PACK_WORDS * 2] = 0xb7294d6e;
    for (unsigned i = 0; i < PACK_WORDS; ++i) {
        ram[i] = input_word(i / WORDS_PER_ROW, i % WORDS_PER_ROW);
        ram[PACK_WORDS + i] = 0x53a94b00 ^ i;
    }
    for (unsigned i = 0; i < PACK_WORDS * 2; ++i)
        donor[i] = donor_word(i);

    sample->state = state;
    sample->schedule = schedule;
    sample->count = probes[schedule]((uintptr_t)target, state, fcsr);
    sample->fcsr = *fcsr;
    if (sample->fcsr & ~0x1004u) /* Only conversion inexact is permitted. */
        sample->bad |= BAD_FCSR;

    /* A dirty donor must already have reached backing RAM through eviction. */
    for (unsigned i = 0; i < PACK_WORDS * 2; ++i) {
        uint32_t expected = donor_word(i);
        if (state == PACK_DIRTY && i % WORDS_PER_ROW == 0)
            expected ^= 0xffff;
        if (donor[i] != expected)
            sample->bad |= BAD_DONOR;
    }
    data_cache_hit_writeback_invalidate(target, SWEEP_BYTES);

    uint32_t hash = 2166136261u;
    for (unsigned row = 0; row < PACK_ROWS; ++row) {
        uint32_t v[WORDS_PER_ROW];
        for (unsigned lane = 0; lane < WORDS_PER_ROW; ++lane) {
            unsigned i = row * WORDS_PER_ROW + lane;
            if (ram[i] != input_word(row, lane))
                sample->bad |= BAD_INPUT;
            v[lane] = (uint32_t)operands[operand_index(row, lane)].fixed;
        }
        const uint32_t expected[WORDS_PER_ROW] = {
            (v[0] & 0xffff0000u) | (v[1] >> 16),
            (v[2] & 0xffff0000u) | (v[3] >> 16),
            (v[0] << 16) | (v[1] & 0xffffu),
            (v[2] << 16) | (v[3] & 0xffffu),
        };
        for (unsigned lane = 0; lane < WORDS_PER_ROW; ++lane) {
            const uint32_t actual = ram[PACK_WORDS + row * WORDS_PER_ROW + lane];
            if (actual != expected[lane])
                sample->bad |= BAD_PACK;
            hash = (hash ^ actual) * 16777619u;
        }
    }
    if (ram[-1] != 0x17c2834b || ram[PACK_WORDS * 2] != 0xb7294d6e)
        sample->bad |= BAD_INPUT;
    sample->hash = hash;
}

static bool pack_idle(unsigned edge)
{
    volatile uint32_t *const ai_status = (void *)0xa450000c;
    pack_busy[edge] = accu_refresh_devices_busy();
    pack_ai[edge] = *ai_status;
    /* A disabled zero-byte AI descriptor occupies no bus cycles. The shared
     * mask's AI_LEN check still rejects nonempty traffic. */
    return !(pack_busy[edge] & ~8u) && !(pack_ai[edge] & 0x80000000u);
}

static unsigned visit_arm(unsigned visit, unsigned i)
{
    return visit * PACK_ARMS + ((visit & 1) ? PACK_ARMS - 1 - i : i);
}

struct pack_contrasts {
    int32_t tight_spaced[PACK_STATES];
    int32_t clean_hot[PACK_SCHEDULES], dirty_clean[PACK_SCHEDULES];
    int32_t hot[PACK_SCHEDULES];
};

static struct pack_contrasts pack_contrasts(unsigned visit)
{
    struct pack_contrasts d;
    for (unsigned schedule = 0; schedule < PACK_SCHEDULES; ++schedule) {
        const int32_t hot = (int32_t)pack_trace[visit_arm(visit, schedule)].count;
        const int32_t clean = (int32_t)pack_trace[visit_arm(visit, PACK_SCHEDULES + schedule)].count;
        const int32_t dirty = (int32_t)pack_trace[visit_arm(visit, 2 * PACK_SCHEDULES + schedule)].count;
        d.hot[schedule] = hot;
        d.clean_hot[schedule] = clean - hot;
        d.dirty_clean[schedule] = dirty - clean;
    }
    for (unsigned state = 0; state < PACK_STATES; ++state) {
        const unsigned arm = PACK_SCHEDULES * state;
        d.tight_spaced[state] = (int32_t)pack_trace[visit_arm(visit, arm + PACK_TIGHT)].count -
                               (int32_t)pack_trace[visit_arm(visit, arm + PACK_SPACED)].count;
    }
    return d;
}

struct pack_range { int32_t lo, hi; };

static bool pack_outside(int32_t value, struct pack_range band)
{
    return value < band.lo || value > band.hi;
}

static uint32_t pack_timing_failures(void)
{
    /* Warm data anchors are stable to one Count on the N64. The conflict
       controls leave headroom for refresh and writeback scheduling. */
    static const struct pack_range schedule_bands[PACK_STATES] = {{348, 356}, {95, 420}, {90, 400}};
    static const struct pack_range refill_bands[PACK_SCHEDULES] = {{2600, 2940}, {2700, 3050}};
    static const struct pack_range writeback_band = {240, 530};
    static const struct pack_range hot_bands[PACK_SCHEDULES] = {{2175, 2182}, {1823, 1830}};
    uint32_t bad = 0;
    for (unsigned visit = 0; visit < PACK_VISITS; ++visit) {
        const struct pack_contrasts d = pack_contrasts(visit);
        for (unsigned state = 0; state < PACK_STATES; ++state)
            bad |= (uint32_t)pack_outside(d.tight_spaced[state], schedule_bands[state]) << (8 + state);
        for (unsigned schedule = 0; schedule < PACK_SCHEDULES; ++schedule) {
            bad |= (uint32_t)pack_outside(d.clean_hot[schedule], refill_bands[schedule]) << (11 + schedule);
            bad |= (uint32_t)pack_outside(d.dirty_clean[schedule], writeback_band) << (13 + schedule);
            bad |= (uint32_t)pack_outside(d.hot[schedule], hot_bands[schedule]) << (15 + schedule);
        }
    }
    return bad;
}

__attribute__((cold)) void accu_cop1_pack(struct accu_result *result)
{
    if (!pack_trace)
        pack_trace = malloc(PACK_TRIALS * sizeof *pack_trace);
    if (!pack_trace) {
        accu_skip(result, 2);
        return;
    }
    memset(pack_trace, 0, PACK_TRIALS * sizeof *pack_trace);
    accu_cop1_begin_timing();
    if (!pack_idle(0)) {
        accu_skip(result, 1);
        return;
    }

    uint32_t bad = 0;
    for (unsigned visit = 0; visit < PACK_VISITS; ++visit)
        for (unsigned i = 0; i < PACK_ARMS; ++i) {
            const unsigned arm = (visit & 1) ? PACK_ARMS - 1 - i : i;
            struct pack_trial *sample = &pack_trace[visit * PACK_ARMS + i];
            pack_sample(sample, arm % PACK_SCHEDULES, PACK_HOT + arm / PACK_SCHEDULES);
            bad |= sample->bad;
        }
    if (!pack_idle(1))
        bad |= BAD_IDLE;
    data_cache_hit_writeback(pack_trace, PACK_TRIALS * sizeof *pack_trace);
    data_cache_hit_writeback(&pack_trace, sizeof pack_trace);
    if (!bad)
        bad = pack_timing_failures();
    accu_exact(result, bad, 0);
}

__attribute__((cold)) void accu_cop1_pack_emit(unsigned id, struct text_chunk *chunk,
                                              void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id != COP1_PACK_ID || !pack_trace)
        return;
    emit(chunk, "ACCU64/1 COP1PACKIDLE %u %02x %08x %02x %08x\n",
         id, pack_busy[0], pack_ai[0], pack_busy[1], pack_ai[1]);
    for (unsigned i = 0; i < PACK_TRIALS; ++i) {
        const struct pack_trial *s = &pack_trace[i];
        if (!s->state)
            break;
        emit(chunk, "ACCU64/1 COP1PACK %u %u %u %u %u %08x %08x %02x\n",
             id, i, s->state, s->schedule, s->count, s->hash, s->fcsr, s->bad);
    }
    for (unsigned visit = 0; visit < PACK_VISITS; ++visit) {
        if (!pack_trace[(visit + 1) * PACK_ARMS - 1].state)
            return;
        const struct pack_contrasts d = pack_contrasts(visit);
        for (unsigned state = 0; state < PACK_STATES; ++state)
            emit(chunk, "ACCU64/1 COP1PACKSCHEDULE %u %u %u %d\n",
                 id, visit, state + PACK_HOT, d.tight_spaced[state]);
        for (unsigned s = 0; s < PACK_SCHEDULES; ++s)
            emit(chunk, "ACCU64/1 COP1PACKCACHE %u %u %u %d %d\n", id, visit, s,
                 d.clean_hot[s], d.dirty_clean[s]);
    }
}
