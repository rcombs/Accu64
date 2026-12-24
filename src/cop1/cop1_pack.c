#include "cop1_pack.h"
#include "cop1_pack_scope.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum {
    PACK_ROWS = COP1_WINDOW_LINES / 2,
    WORDS_PER_ROW = COP1_WINDOW_LINE / sizeof(uint32_t),
    PACK_WORDS = PACK_ROWS * WORDS_PER_ROW,
    SWEEP_BYTES = COP1_WINDOW_LINES * COP1_WINDOW_LINE,
    PACK_VISITS = 8, PACK_PHASES = 6,
    PACK_STATES = 3,
    PACK_SCHEDULES = 2,
    PACK_ARMS = PACK_STATES * PACK_SCHEDULES,
    PACK_TRIALS = PACK_VISITS * PACK_ARMS,
};
enum { PACK_TIGHT, PACK_SPACED };
/* State numbers match accu_cop1_prepare_access. */
enum { PACK_HOT = 1, PACK_CLEAN, PACK_DIRTY };
enum { BAD_PACK = 1, BAD_INPUT = 2, BAD_DONOR = 4, BAD_FCSR = 8, BAD_IDLE = 16, BAD_CLOCK = 32 };

static const struct { float value; int32_t fixed; } operands[] = {
#include "cop1_pack_operands.inc"
};

struct pack_trial {
    uint32_t state, schedule, count, hash, fcsr, bad;
    uint32_t phase, clocks, stamp[6];
};
struct pack_clock {
    uint32_t fcsr, stamp[6], origin;
};
struct pack_packet {
    uint32_t magic, version, origin, complete;
    struct pack_trial trials[PACK_TRIALS];
};
_Static_assert(offsetof(struct pack_clock, stamp) == 4 && offsetof(struct pack_clock, origin) == 28,
               "COP1 packing assembly witness");
static struct pack_trial *pack_trace;
static uint32_t pack_busy[2], pack_ai[2];
static _Alignas(16) struct pack_clock pack_clock;

typedef uint32_t (*pack_probe)(uintptr_t, unsigned, volatile struct pack_clock *, unsigned);
extern uint32_t accu_pack_tight(uintptr_t, unsigned, volatile struct pack_clock *, unsigned);
extern uint32_t accu_pack_spaced(uintptr_t, unsigned, volatile struct pack_clock *, unsigned);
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

static uint32_t *pack_target(void)
{
    return accu_cop1_cache_window + COP1_WINDOW_INDEX / sizeof(uint32_t);
}

static void pack_seed(uint32_t *target)
{
    uint32_t *const alias = target + COP1_WINDOW_ALIAS / sizeof(uint32_t);
    volatile uint32_t *const ram = UncachedAddr(target);
    volatile uint32_t *const donor = UncachedAddr(alias);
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
}

static bool pack_dirty_plane(unsigned state, bool output)
{
    return state == PACK_DIRTY || state == (output ? CPD_OUTPUT_DIRTY : CPD_INPUT_DIRTY);
}

static void pack_check(struct pack_trial *sample, uint32_t *target, unsigned rows, bool prestore)
{
    uint32_t *const alias = target + COP1_WINDOW_ALIAS / sizeof(uint32_t);
    volatile const uint32_t *const ram = UncachedAddr(target);
    volatile const uint32_t *const donor = UncachedAddr(alias);
    /* A dirty donor must already have reached backing RAM through eviction.
       At the pre-store cut the output victim must still be resident. */
    for (unsigned i = 0; i < PACK_WORDS * 2; ++i) {
        const bool output = i >= PACK_WORDS;
        uint32_t expected = donor_word(i);
        if (pack_dirty_plane(sample->state, output) && !(output && prestore) &&
            i % WORDS_PER_ROW == 0 &&
            i % PACK_WORDS < rows * WORDS_PER_ROW)
            expected ^= 0xffff;
        if (donor[i] != expected)
            sample->bad |= BAD_DONOR;
    }
    if (prestore) {
        data_cache_hit_writeback_invalidate(alias + PACK_WORDS, COP1_WINDOW_LINE);
        uint32_t expected = donor_word(PACK_WORDS);
        if (pack_dirty_plane(sample->state, true))
            expected ^= 0xffff;
        if (donor[PACK_WORDS] != expected)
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
            const unsigned i = row * WORDS_PER_ROW + lane;
            const uint32_t actual = ram[PACK_WORDS + i];
            const bool packed = row < rows && !prestore;
            if (actual != (packed ? expected[lane] : (0x53a94b00 ^ i)))
                sample->bad |= BAD_PACK;
            if (packed)
                hash = (hash ^ actual) * 16777619u;
        }
    }

    if (ram[-1] != 0x17c2834b || ram[PACK_WORDS * 2] != 0xb7294d6e)
        sample->bad |= BAD_INPUT;
    sample->hash = hash;
}

static void pack_read_clock(struct pack_trial *sample, const volatile uint32_t *stamp,
                            uint32_t origin, uint32_t fcsr)
{
    sample->fcsr = fcsr;
    for (unsigned i = 0; i < 6; ++i)
        sample->stamp[i] = stamp[i];
    const uint32_t half = sample->stamp[1] - sample->stamp[0] - 1;
    if (!accu_count_phase_cycles(sample->stamp, &sample->clocks) ||
        2 * ((sample->stamp[2] - origin) % 3) + half != sample->phase)
        sample->bad |= BAD_CLOCK;
    if (sample->fcsr & ~0x1004u) /* Only conversion inexact is permitted. */
        sample->bad |= BAD_FCSR;
}

static void pack_sample(struct pack_trial *sample, unsigned schedule, unsigned state,
                        unsigned phase, uint32_t origin)
{
    uint32_t *const target = pack_target();
    volatile struct pack_clock *const clock = UncachedAddr(&pack_clock);
    pack_seed(target);
    sample->state = state;
    sample->schedule = schedule;
    sample->phase = phase;
    clock->origin = origin;
    sample->count = probes[schedule]((uintptr_t)target, state, clock, phase);
    pack_read_clock(sample, clock->stamp, origin, clock->fcsr);
    pack_check(sample, target, PACK_ROWS, false);
}

static bool pack_quiet(uint32_t busy, uint32_t ai)
{
    /* A disabled zero-byte AI descriptor occupies no bus cycles. The shared
     * mask's AI_LEN check still rejects nonempty traffic. */
    return !(busy & ~8u) && !(ai & 0x80000000u);
}

static bool pack_idle(unsigned edge)
{
    volatile uint32_t *const ai_status = (void *)0xa450000c;
    pack_busy[edge] = accu_refresh_devices_busy();
    pack_ai[edge] = *ai_status;
    return pack_quiet(pack_busy[edge], pack_ai[edge]);
}

static unsigned visit_arm(unsigned visit, unsigned i)
{
    return visit * PACK_ARMS + ((visit & 1) ? PACK_ARMS - 1 - i : i);
}

struct pack_contrasts {
    int32_t tight_spaced[PACK_STATES];
    int32_t clean_hot[PACK_SCHEDULES], dirty_clean[PACK_SCHEDULES];
};

static struct pack_contrasts pack_contrasts(unsigned visit)
{
    struct pack_contrasts d;
    for (unsigned schedule = 0; schedule < PACK_SCHEDULES; ++schedule) {
        const int32_t hot = (int32_t)pack_trace[visit_arm(visit, schedule)].count;
        const int32_t clean = (int32_t)pack_trace[visit_arm(visit, PACK_SCHEDULES + schedule)].count;
        const int32_t dirty = (int32_t)pack_trace[visit_arm(visit, 2 * PACK_SCHEDULES + schedule)].count;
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

/* The packing loop produces the integer and fractional halves of a 16.16 matrix.
 * Compare the measured paths only after checking the packed words so a skipped
 * conversion cannot count as a faster implementation. */
static void pack_score_timing(struct accu_result *result)
{
    /* Score the resident loops in CPU clocks. Scale the cold Count
       contrasts into the same units while preserving their grades. */
    static const struct pack_range schedule_bands[PACK_STATES - 1] = {{95, 420}, {90, 400}};
    static const struct pack_range refill_bands[PACK_SCHEDULES] = {{2600, 2940}, {2700, 3050}};
    static const struct pack_range writeback_band = {240, 530};
    static const uint32_t hot_clocks[PACK_SCHEDULES] __attribute__((section(".rodata.pack_hot_clocks"))) = {
        4357, 3653,
    };
    for (unsigned visit = 0; visit < PACK_VISITS; ++visit) {
        const struct pack_contrasts d = pack_contrasts(visit);
        for (unsigned schedule = 0; schedule < PACK_SCHEDULES; ++schedule) {
            const uint32_t expected = hot_clocks[schedule];
            accu_timing_check(result, pack_trace[visit_arm(visit, schedule)].clocks, expected, expected);
            accu_timing_check(result, 2 * d.clean_hot[schedule], 2 * refill_bands[schedule].lo,
                              2 * refill_bands[schedule].hi);
            accu_timing_check(result, 2 * d.dirty_clean[schedule], 2 * writeback_band.lo, 2 * writeback_band.hi);
        }

        for (unsigned state = PACK_CLEAN; state <= PACK_DIRTY; ++state) {
            const struct pack_range band = schedule_bands[state - PACK_CLEAN];
            accu_timing_check(result, 2 * d.tight_spaced[state - PACK_HOT], 2 * band.lo, 2 * band.hi);
        }
    }
}

#include "cop1_pack_scope.inc"

__attribute__((cold)) void accu_cop1_pack(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile) {
        pack_trace = NULL;
        if (profile == CPN_FORWARD || profile == CPN_REVERSE)
            cpn_run(result, profile);
        else
            cpd_run(result, profile, false);
        return;
    }
    static struct pack_packet layout ACCU_TRACE_LAYOUT;
    struct pack_packet *const packet = accu_trace_work(&layout, sizeof layout);
    memset(packet, 0, sizeof *packet);
    packet->magic = 0x43504b31; /* CPK1 */
    packet->version = 1;
    packet->origin = TICKS_READ();
    pack_trace = packet->trials;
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
            pack_sample(sample, arm % PACK_SCHEDULES, PACK_HOT + arm / PACK_SCHEDULES,
                        visit % PACK_PHASES, packet->origin);
            ++packet->complete;
            bad |= sample->bad;
        }

    if (!pack_idle(1))
        bad |= BAD_IDLE;
    data_cache_hit_writeback(packet, sizeof *packet);
    data_cache_hit_writeback(&pack_trace, sizeof pack_trace);
    accu_exact(result, bad, 0);
    pack_score_timing(result);
    if (!bad && get_tv_type() == TV_NTSC)
        cpd_run(result, CPD_COMPACT, true);
    accu_probe_capture(COP1_PACK_ID, packet, sizeof *packet);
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
