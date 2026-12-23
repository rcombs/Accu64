#include "test_policy.h"
#include "ai/ai_setup.h"
#include "contention/device_overlap.h"
#include "fault.h"
#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refill_stream_layout.h"
#include "refill_refresh_layout.h"
#include "scratch_code.h"

#include <exception.h>
#include <rdk.h>

enum { LONG, SHORT, ADJACENT, ADJACENT_INTERLEAVED, REMOTE, REMOTE_INTERLEAVED, SHAPES };

enum {
    ID = ACCU_REFILL_STREAM, MAGIC = 0x52465331, BASE = 0x500000, LINE = 16,
    BYTES = STREAM_LINES * LINE, PRIME_DISTANCE = 0x800, GUARD_WORDS = 4,
    VISITS = 2, SHORT_CASES = 8, LONG_CASES = 4,
    CASES = LONG_CASES + (SHAPES - 1) * SHORT_CASES,
    BAD_DEVICE = 1, BAD_DATA = 2, BAD_REFRESH = 4, BAD_CODE = 8, BAD_GUARD = 16,
    BAD_RESIDENT_TIME = 32, BAD_LONG_TIME = 64, BAD_SHORT_TIME = 128,
    BAD_REFRESH_TIME = 256, BAD_PAGE_TIME = 512, BAD_SPACING_TIME = 1024,
    RI_BANK = 0x10000,
    ICACHE_BYTES = 0x4000, ICACHE_LINE_BYTES = 32,
};
#define PRIME UINT32_C(0x731acb92)
#define CODE_GUARD UINT32_C(0xa583f2c1)

static volatile const uint32_t *const vi = (void *)0xa4400000, *const ai = (void *)0xa4500000;
static volatile const uint32_t *const sp = (void *)0xa4040010, *const dp = (void *)0xa4100000;
static volatile const uint32_t *const mi = (void *)0xa4300008, *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;
static volatile uint32_t *const ri = (void *)0xa4700010;
#define accu_refill_stream_armed (*(uint32_t *)ACCU_SCRATCH(refill_armed))
static exception_handler_t previous_handler;

struct plan {
    uint32_t lines, mask, interleave, remote, hot, pause, prime;
};
struct sample {
    uint32_t start, stop, hash, last, address, work, prime, gate_start, gate_end, ri_before, ri_during, ri_after;
};
struct devices {
    uint32_t control, h_start, v_start, h_sync, leap;
    uint32_t sp, dp, dp_start, dp_end, dp_current, ai_len, ai_status, pi, si, mi;
};
struct row {
    uint32_t sequence, shape, pause, hot, spaced, address, footprint, lines, recovered, failed;
    struct sample sample;
};
enum { SAME_PAGE, CROSS_PAGE, SAME_DESTINATION, SPACING_PAGES };
enum { FIRST_HOT = 1, NEXT_HOT = 2, SPACING_STATES = 4 };
static const unsigned spacing_lines[SPACING_PAGES][2] = {
    [SAME_PAGE] = {0x7e0, 0x7f0},
    [CROSS_PAGE] = {0x7f0, 0x800},
    [SAME_DESTINATION] = {0x810, 0x800},
};
/* Index zero uses the direct continuation and has no inner Count reads. */
static const uint16_t spacing_slots[] = {0, 0, 24, 56, 104, 120, 128, 136, 184, SPACING_MAX_SLOTS};
enum {
    SPACING_GAPS = sizeof spacing_slots / sizeof *spacing_slots,
    SPACING_CASES = SPACING_GAPS * SPACING_PAGES * SPACING_STATES,
};
struct spacing_plan {
    const uint32_t *first, *next;
    uint32_t hot;
    const uint32_t *jump;
};
struct spacing_sample {
    uint32_t start, returned, request, stop, first, next, work, prime;
};
struct spacing_row {
    uint32_t sequence, failed, ri_before, ri_after;
    struct spacing_sample sample;
};
struct stream_report {
    uint32_t magic, version, ready, failed, completed, tv, memory, base, code, low_guard, high_guard, prime;
    struct devices before, after;
    struct row rows[VISITS][CASES];
};
struct spacing_report {
    uint32_t completed, code;
    struct spacing_row rows[VISITS][SPACING_CASES];
};
struct refill_report {
    struct stream_report stream;
    struct spacing_report spacing;
};
static struct stream_report stream_layout ACCU_TRACE_LAYOUT;
ACCU_SCRATCH_BEFORE(trace_work, probe_packet);

extern const uint32_t accu_refill_stream_immediate[], accu_refill_stream_immediate_end[];
extern const uint32_t accu_refill_stream_spaced[], accu_refill_stream_spaced_end[];
extern const uint32_t accu_refill_stream_runner[STREAM_RUNNER_BYTES / sizeof(uint32_t)];
typedef void refill_runner(const uint32_t *, const struct plan *, volatile struct sample *, const void *);

extern const uint32_t accu_refill_spacing_code[], accu_refill_spacing_timed[];
extern const uint32_t accu_refill_spacing_next[];
extern unsigned accu_refill_spacing_run(const struct spacing_plan *, volatile struct spacing_sample *,
                                    const void *, const void *);

static const struct {
    unsigned offset, lines, interleave, remote;
} shapes[] = {
    [LONG] = {0, STREAM_LINES, 0, 0},
    [SHORT] = {0x400, STREAM_SHORT_LINES, 0, 0},
    [ADJACENT] = {0x600, STREAM_PAIR_LINES, 0, 0},
    [ADJACENT_INTERLEAVED] = {0x600, STREAM_PAIR_LINES, 1, 0},
    [REMOTE] = {0x600, STREAM_PAIR_LINES, 0, 32},
    [REMOTE_INTERLEAVED] = {0x600, STREAM_PAIR_LINES, 1, 32},
};

_Static_assert(sizeof(struct sample) == SAMPLE_BYTES && offsetof(struct sample, ri_after) == SAMPLE_RI_AFTER &&
               sizeof(struct plan) == PLAN_BYTES && offsetof(struct plan, prime) == PLAN_PRIME, "Assembly layout");
_Static_assert(sizeof(struct row) == 88 && sizeof(struct stream_report) == 7912,
               "Stream capture layout");
_Static_assert(sizeof(struct spacing_sample) == SPACING_SAMPLE_BYTES &&
               offsetof(struct spacing_sample, prime) == SPACING_PRIME &&
               sizeof(struct spacing_plan) == SPACING_PLAN_BYTES &&
               offsetof(struct spacing_plan, jump) == SPACING_JUMP, "Spacing assembly layout");
_Static_assert(sizeof(struct spacing_row) == 48 && sizeof(struct refill_report) == 19440, "Spacing capture layout");
_Static_assert(sizeof(struct refill_report) <= ACCU_probe_packet_BYTES, "Refill packet fits shared export");
ACCU_SCRATCH_CHECK(refill_armed, sizeof(uint32_t), _Alignof(uint32_t));
ACCU_SCRATCH_BEFORE(refill_armed, refill_code);
ACCU_SCRATCH_CHECK(refill_code, STREAM_CODE_BYTES, ICACHE_LINE_BYTES);
ACCU_SCRATCH_CHECK(refill_runner, STREAM_RUNNER_BYTES, ICACHE_LINE_BYTES);
ACCU_SCRATCH_BEFORE(refill_runner, probe_packet);
_Static_assert(ACCU_refill_runner_OFFSET == ACCU_refill_code_OFFSET + STREAM_CODE_BYTES,
               "Refill runner must follow the loop in scratch RAM");
_Static_assert((ACCU_SCRATCH_BASE + ACCU_refill_code_OFFSET) % ICACHE_BYTES +
               STREAM_CODE_BYTES + STREAM_RUNNER_BYTES <= ICACHE_BYTES,
               "Refill loop and runner must occupy disjoint instruction-cache indices");

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void restore_refresh(void)
{
    volatile uint32_t *const armed = UncachedAddr(&accu_refill_stream_armed);
    if (*armed) {
        *ri = *armed;
        fence();
        *armed = 0;
    }
}

static void on_fault(exception_t *exception)
{
    restore_refresh();
    previous_handler(exception);
}

static void restore_devices(void)
{
    restore_refresh();
    register_exception_handler(previous_handler);
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static struct devices snapshot(void)
{
    return (struct devices){vi[0], vi[9], vi[10], vi[7], vi[8], *sp, dp[3], dp[0], dp[1], dp[2],
                            ai[1], ai[3], *pi, *si, *mi};
}

static bool quiet(const volatile struct devices *d)
{
    return !d->control && !d->h_start && d->v_start == 0x03ff0000 &&
           d->h_sync == 3093 && d->leap == 0x0c150c15 &&
           (d->sp & 0xd) == 1 && !(d->dp & 0x742) &&
           !d->ai_len && !(d->ai_status & 0xc0000000u) && !((d->pi | d->si) & 3);
}

static uint32_t tag(unsigned word)
{
    return 0xec53af27u ^ (word * 0x9e3779b9u);
}

static uint32_t guard(unsigned word)
{
    return 0x3c921df0u ^ (word * 0xa949d017u);
}

static unsigned word_offset(const struct plan *plan, unsigned index)
{
    index &= plan->mask;
    index = (index >> plan->interleave) | ((index & plan->interleave) << 5);
    return (index + ((index & plan->remote) << 4)) * (LINE / 4);
}

static bool intact_code(volatile const uint32_t *code, const uint32_t *body, unsigned words)
{
    for (unsigned i = 0; i < ACCU_refill_code_BYTES / 4; ++i)
        if (code[i] != (i < words ? body[i] : CODE_GUARD))
            return false;
    return true;
}

static unsigned measure(volatile struct row *r, const uint32_t *arena, unsigned shape, unsigned controls)
{
    const bool pause = controls & 4, hot = controls & 2, spaced = controls & 1;
    const unsigned start = shapes[shape].offset / 4;
    const unsigned lines = shapes[shape].lines;
    const unsigned footprint = shape == LONG && hot ? STREAM_WARM_LINES : lines;
    const bool live_edge = !pause && shape != LONG && get_tv_type() == TV_NTSC;
    /* Open short live NTSC trials inside a repeatable refresh window. */
    const uint32_t refresh = live_edge ? STREAM_LIVE_EDGE : pause;
    const struct plan plan = {lines, footprint - 1, shapes[shape].interleave, shapes[shape].remote, hot, refresh,
                             (uintptr_t)UncachedAddr(arena) - PRIME_DISTANCE};
    uint32_t hash = 0x811c9dc5, last = 0;
    for (unsigned i = 0; i < lines; ++i) {
        const unsigned index = start + word_offset(&plan, i);
        for (unsigned word = 0; word < LINE / 4; ++word) {
            last = tag(index + word);
            hash = (hash * 33) ^ last;
        }
    }
    r->shape = shape;
    r->pause = pause;
    r->hot = hot;
    r->spaced = spaced;
    r->address = PhysicalAddr(arena + start);
    r->footprint = footprint;
    r->lines = lines;

    if (!(*ri & STREAM_RI_ENABLE))
        return BAD_REFRESH;

    const uint32_t *const body = spaced ? accu_refill_stream_spaced : accu_refill_stream_immediate;
    const uint32_t *const end = spaced ? accu_refill_stream_spaced_end : accu_refill_stream_immediate_end;
    const unsigned words = end - body;
    if (words > ACCU_refill_code_BYTES / 4)
        return BAD_CODE;
    void *const entry = ACCU_SCRATCH(refill_code);
    volatile uint32_t *const code = UncachedAddr(entry);
    data_cache_hit_writeback_invalidate(entry, ACCU_refill_code_BYTES);
    for (unsigned i = 0; i < ACCU_refill_code_BYTES / 4; ++i)
        code[i] = i < words ? body[i] : CODE_GUARD;
    fence();
    inst_cache_hit_invalidate(entry, ACCU_refill_code_BYTES);

    refill_runner *const runner = (void *)ACCU_SCRATCH(refill_runner);
    runner(arena + start, &plan, &r->sample, entry);
    restore_refresh();
    const uint32_t recovery = TICKS_READ();
    if (pause) {
        while (TICKS_READ() - recovery < TICKS_FROM_MS(45)) {}
        r->recovered = TICKS_READ() - recovery;
    }

    const volatile struct sample *const s = &r->sample;
    if (!(s->ri_before & STREAM_RI_ENABLE) || !(s->ri_after & STREAM_RI_ENABLE) ||
            !!(s->ri_during & STREAM_RI_ENABLE) == pause ||
            ((s->ri_before ^ s->ri_after) & ~RI_BANK) ||
            ((s->ri_before ^ s->ri_during) & ~(RI_BANK | STREAM_RI_ENABLE)) ||
            (pause && s->gate_end - s->gate_start >= STREAM_OFF_MAX) ||
            (live_edge && (!((s->ri_before ^ s->ri_during) & RI_BANK) ||
                           s->start - s->gate_start < STREAM_LIVE_SETTLE ||
                           s->start - s->gate_start >= STREAM_LIVE_LATEST)))
        return BAD_REFRESH;

    const unsigned terminal = PhysicalAddr(arena + start + word_offset(&plan, lines - 1));
    if (s->work != lines || s->hash != hash || s->last != last || PhysicalAddr((void *)s->address) != terminal ||
            s->prime != PRIME || !(s->stop - s->start) || s->stop - s->start >= 8000000 ||
            s->start - s->gate_start < STREAM_SETTLE || s->gate_end - s->stop >= 1024)
        return BAD_DATA;
    return intact_code(code, body, words) ? 0 : BAD_CODE;
}

static unsigned measure_spacing(volatile struct spacing_row *r, const uint32_t *base,
                                unsigned gap, unsigned page, unsigned hot)
{
    const unsigned first = spacing_lines[page][0] / 4, next = spacing_lines[page][1] / 4;
    const unsigned slots = spacing_slots[gap];
    const struct spacing_plan plan = {
        base + first, base + next, hot,
        accu_refill_spacing_next - slots,
    };

    const uint32_t *const entry = gap ? accu_refill_spacing_timed : accu_refill_spacing_code;
    const void *const prime = UncachedAddr(base + 0x2000 / 4);
    r->ri_before = *ri;
    if (!(r->ri_before & STREAM_RI_ENABLE))
        return BAD_REFRESH;
    if (!accu_refill_spacing_run(&plan, &r->sample, entry, prime))
        return BAD_REFRESH;
    fence();
    r->ri_after = *ri;

    if (!(r->ri_after & STREAM_RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~RI_BANK))
        return BAD_REFRESH;
    const volatile struct spacing_sample *const sample = &r->sample;
    if (sample->first != tag(first) || sample->next != tag(next) ||
            sample->prime != (tag(0x2000 / 4) ^ tag(0x2800 / 4)) || sample->work != slots)
        return BAD_DATA;

    const uint32_t total = sample->stop - sample->start;
    if (!total || total >= 1024)
        return BAD_DATA;
    if (!gap)
        return sample->returned || sample->request ? BAD_DATA : 0;
    const uint32_t after_first = sample->returned - sample->start;
    const uint32_t after_second = sample->stop - sample->request;
    const uint32_t spacing = sample->request - sample->returned;
    return after_first && after_second && after_first + spacing + after_second == total &&
           spacing >= slots / 2 && spacing <= slots / 2 + 16 ? 0 : BAD_DATA;
}

static __attribute__((noinline)) void run_spacing(volatile struct stream_report *p,
                                                 volatile struct spacing_report *spacing, const uint32_t *base)
{
    spacing->code = PhysicalAddr(accu_refill_spacing_code);
    for (unsigned visit = 0; visit < VISITS && !p->failed; ++visit)
        for (unsigned step = 0; step < SPACING_CASES && !p->failed; ++step) {
            const unsigned arm = visit ? SPACING_CASES - 1 - step : step;
            const unsigned gap = arm / (SPACING_PAGES * SPACING_STATES);
            const unsigned page = arm / SPACING_STATES % SPACING_PAGES, hot = arm % SPACING_STATES;
            volatile struct spacing_row *const r = &spacing->rows[visit][arm];
            r->sequence = visit * SPACING_CASES + step + 1;
            r->failed = measure_spacing(r, base, gap, page, hot);
            p->failed |= r->failed;
            spacing->completed += !r->failed;
        }
}

static void run(volatile struct stream_report *p, volatile struct spacing_report *spacing,
                const uint32_t *base)
{
    accu_install_code(ACCU_SCRATCH(refill_runner), accu_refill_stream_runner, STREAM_RUNNER_BYTES);

    volatile uint32_t *const ram = UncachedAddr(base);
    volatile uint32_t *const prime = ram - PRIME_DISTANCE / 4;
    data_cache_hit_writeback_invalidate((void *)(base - PRIME_DISTANCE / 4),
                                        PRIME_DISTANCE + BYTES + GUARD_WORDS * 4);
    for (unsigned i = 0; i < BYTES / 4; ++i)
        ram[i] = tag(i);
    *prime = PRIME;
    for (unsigned i = 0; i < GUARD_WORDS; ++i) {
        ram[(int)i - GUARD_WORDS] = guard(i);
        ram[BYTES / 4 + i] = guard(i + GUARD_WORDS);
    }
    fence();

    for (unsigned visit = 0; visit < VISITS && !p->failed; ++visit)
        for (unsigned step = 0; step < CASES && !p->failed; ++step) {
            const unsigned arm = visit ? CASES - 1 - step : step;
            const unsigned shape = arm < LONG_CASES ? LONG : 1 + (arm - LONG_CASES) / SHORT_CASES;
            const unsigned controls = arm < LONG_CASES ? arm : (arm - LONG_CASES) % SHORT_CASES;
            volatile struct row *const r = &p->rows[visit][arm];
            r->sequence = visit * CASES + step + 1;
            r->failed = measure(r, base, shape, controls);
            p->failed |= r->failed;
            p->completed += !r->failed;
        }

    if (!p->failed)
        run_spacing(p, spacing, base);
    for (unsigned i = 0; i < BYTES / 4; ++i)
        if (ram[i] != tag(i))
            p->failed |= BAD_GUARD;
    for (unsigned i = 0; i < GUARD_WORDS; ++i) {
        if (ram[(int)i - GUARD_WORDS] != guard(i))
            p->low_guard |= 1u << i;
        if (ram[BYTES / 4 + i] != guard(i + GUARD_WORDS))
            p->high_guard |= 1u << i;
    }
    p->prime = *prime;

    if (p->low_guard || p->high_guard || p->prime != PRIME)
        p->failed |= BAD_GUARD;
}

struct band { int32_t lo, hi; };

static bool in_band(int32_t value, struct band band) { return accu_timing_in_range(value, band.lo, band.hi); }

static int32_t duration(const volatile struct row *r)
{
    return r->sample.stop - r->sample.start;
}

static unsigned score(const volatile struct stream_report *p, bool calibrated)
{
    /* Absolute cold-minus-resident intervals from reciprocal NTSC cold
     * calibration. Keep independent bands for the two consumer placements. */
    static const struct band long_refill[2] = {{1094250, 1094650}, {1127750, 1128150}};
    static const struct band short_refill[SHAPES - 1][2][2] = {
        [SHORT - 1] = {{{4240, 4330}, {4370, 4450}}, {{4220, 4250}, {4345, 4375}}},
        [ADJACENT - 1] = {{{1055, 1125}, {1080, 1145}}, {{1055, 1075}, {1085, 1105}}},
        [ADJACENT_INTERLEAVED - 1] = {{{1280, 1360}, {1280, 1340}}, {{1287, 1308}, {1270, 1290}}},
        [REMOTE - 1] = {{{1050, 1125}, {1070, 1135}}, {{1055, 1075}, {1085, 1105}}},
        [REMOTE_INTERLEAVED - 1] = {{{1280, 1360}, {1265, 1325}}, {{1287, 1308}, {1270, 1290}}},
    };
    /* The enabled arms have individually scored refill costs. Their
     * difference also includes the independently sampled refresh phase. */
    static const struct band page_order_paused[2] = {{224, 241}, {176, 195}};
    unsigned bad = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        int32_t refill[SHAPES][2][2];
        for (unsigned shape = 0; shape < SHAPES; ++shape)
            for (unsigned pause = 0; pause <= (shape != LONG); ++pause)
                for (unsigned spaced = 0; spaced < 2; ++spaced) {
                    const unsigned arm = shape == LONG ? spaced :
                        LONG_CASES + (shape - 1) * SHORT_CASES + 4 * pause + spaced;
                    const volatile struct row *const cold = &p->rows[visit][arm];
                    const volatile struct row *const hot = &p->rows[visit][arm + 2];
                    const int32_t hit = duration(hot);
                    const int32_t nominal = (spaced ? 41 : 45) * (int32_t)hot->lines / 2 + 1;
                    if (!in_band(hit, (struct band){nominal - 1, nominal + 1}))
                        bad |= BAD_RESIDENT_TIME;
                    const int32_t excess = duration(cold) - hit;
                    refill[shape][pause][spaced] = excess;
                    const struct band band = shape == LONG ? long_refill[spaced] :
                        short_refill[shape - 1][pause][spaced];
                    if (calibrated && !in_band(excess, band))
                        bad |= shape == LONG ? BAD_LONG_TIME : BAD_SHORT_TIME;
                }

        if (!calibrated)
            continue;
        if (!in_band(refill[LONG][0][0] - refill[LONG][0][1], (struct band){-33720, -33280}))
            bad |= BAD_LONG_TIME;
        for (unsigned spaced = 0; spaced < 2; ++spaced) {
            if (!in_band(refill[SHORT][1][spaced] - refill[SHORT][0][spaced], (struct band){-90, -16}))
                bad |= BAD_REFRESH_TIME;
            for (unsigned shape = ADJACENT; shape <= REMOTE; shape += 2)
                if (!in_band(refill[shape + 1][1][spaced] - refill[shape][1][spaced],
                             page_order_paused[spaced]))
                    bad |= BAD_PAGE_TIME;
        }
    }
    return bad;
}

static int32_t next_count(const volatile struct spacing_row *row)
{
    return row->sample.stop - row->sample.request;
}

static __attribute__((noinline)) unsigned score_spacing(const volatile struct spacing_report *spacing,
                                                        bool calibrated)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned gap = 0; gap < SPACING_GAPS; ++gap)
            for (unsigned page = 0; page < SPACING_PAGES; ++page) {
                const unsigned arm = (gap * SPACING_PAGES + page) * SPACING_STATES;
                const volatile struct spacing_row *const r = &spacing->rows[visit][arm];
                if (!gap) {
                    const volatile struct spacing_sample *const hot = &r[FIRST_HOT | NEXT_HOT].sample;
                    if (!in_band(hot->stop - hot->start, (struct band){3, 4}))
                        return BAD_SPACING_TIME;
                } else {
                    for (unsigned hot = 0; hot < SPACING_STATES; ++hot) {
                        const volatile struct spacing_sample *const sample = &r[hot].sample;
                        const int32_t age = sample->request - sample->returned - spacing_slots[gap] / 2;
                        if (!in_band(age, (struct band){1, 2}) ||
                            ((hot & FIRST_HOT) && !accu_timing_in_range(sample->returned - sample->start, 2, 2)) ||
                            ((hot & NEXT_HOT) && !accu_timing_in_range(next_count(&r[hot]), 2, 2)))
                            return BAD_SPACING_TIME;
                    }
                }
            }

    if (calibrated)
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned gap = 1; gap < SPACING_GAPS; ++gap) {
                const volatile struct spacing_row *const r = &spacing->rows[visit][gap * SPACING_PAGES * SPACING_STATES];
                const volatile struct spacing_row *const same = r + SAME_DESTINATION * SPACING_STATES;
                const int32_t crossing = next_count(r + CROSS_PAGE * SPACING_STATES) - next_count(same);
                const int32_t primary = next_count(same) - next_count(same + FIRST_HOT);
                if (!in_band(crossing, (struct band){2, 6}) || !in_band(primary, (struct band){-6, -2}))
                    return BAD_SPACING_TIME;
            }
    return 0;
}

enum {
    RR_MAGIC = 0x52524631, RR_H_SYNC = 0x7ff, RR_MAX_PAUSE = 4096,
    RR_PHASES = 3, RR_LAYOUTS = 2, RR_REFRESH_MODES = 2,
    RR_BAD_EDGE = 1, RR_BAD_REFRESH = 2, RR_BAD_LAUNCH = 4,
    RR_BAD_PAYLOAD = 8, RR_BAD_STATE = 16, RR_BAD_TIME = 32, RR_BAD_CONTRAST = 64,
};
static const uint16_t rr_ages[RR_PHASES] = {384, 1712, 1832};
static const uint8_t rr_work[] = {0, 12, 30, 33, 36, 72, 0};
enum {
    RR_COLD_GAPS = sizeof rr_work / sizeof *rr_work - 1,
    RR_CASES = RR_LAYOUTS * RR_REFRESH_MODES * RR_PHASES * (RR_COLD_GAPS + 1),
};
/* Indices into rr_work. Keep the resident control at every launch age. */
static const uint8_t rr_default_gaps[RR_PHASES] = {
    (1u << 0) | (1u << 1) | (1u << 4) | (1u << RR_COLD_GAPS), /* 384: 0, 12, 36 */
    (1u << 3) | (1u << 4) | (1u << 5) | (1u << RR_COLD_GAPS), /* 1712: 33, 36, 72 */
    (1u << 1) | (1u << 2) | (1u << 5) | (1u << RR_COLD_GAPS), /* 1832: 12, 30, 72 */
};
struct rr_bracket { uint32_t lo, hi; };
struct rr_edge { struct rr_bracket count; uint32_t word; };
struct rr_plan {
    uint32_t data, work, pause, age, prime, armed, hot, bank, origin, lock_phase;
};
struct rr_sample {
    struct rr_edge edge;
    uint32_t gate_start;
    struct rr_edge pre;
    struct rr_bracket line[RR_LINES];
    uint32_t stop;
    struct rr_edge post;
    uint32_t gate_stop, hash, prime, done, open_pre;
};
struct rr_row {
    uint32_t sequence, address, work, pause, age, hot, failed, ri_restored;
    struct rr_sample sample;
    struct rr_edge following;
};
struct rr_packet {
    uint32_t magic, version, ready, completed, failure, tv, memory, code;
    struct devices before, after;
    struct rr_row rows[VISITS][RR_CASES];
    uint32_t quiet_video, empty_ai, ri_before, ri_after, phase_origin;
};

extern const uint32_t accu_refill_refresh_runner[RR_CODE_BYTES / 4];
typedef void rr_runner(const struct rr_plan *, volatile struct rr_sample *, const void *);

_Static_assert(sizeof(struct rr_plan) == RR_PLAN_LOCK_PHASE + 4 && sizeof(struct rr_sample) == RR_SAMPLE_BYTES &&
               offsetof(struct rr_sample, line) == RR_LINE_CLOCKS &&
               offsetof(struct rr_sample, open_pre) == RR_OPEN_PRE, "Refresh aperture assembly layout");
_Static_assert(sizeof(struct rr_row) == 140 && sizeof(struct rr_packet) == 23692 &&
               sizeof(struct rr_packet) <= ACCU_probe_packet_BYTES, "Refresh aperture packet");
/* The refresh scope runs separately from the ordinary stream probes. */
ACCU_SCRATCH_CHECK(refill_refresh_code, RR_CODE_BYTES, ICACHE_LINE_BYTES);
ACCU_SCRATCH_BEFORE(refill_armed, refill_refresh_code);
ACCU_SCRATCH_BEFORE(refill_refresh_code, copy_color);
_Static_assert((ACCU_SCRATCH_BASE + ACCU_refill_refresh_code_OFFSET) % ICACHE_BYTES + RR_CODE_BYTES <= ICACHE_BYTES,
               "The refresh runner must remain within one instruction cache");

#define RR_AFTER __attribute__((section(".text.accu64.after_timing.refill_refresh")))

static RR_AFTER struct rr_edge rr_wait_edge(void)
{
    struct rr_edge edge = {0};
    const uint32_t start = TICKS_READ();
    uint32_t lower = start;
    const uint32_t initial = *ri;
    do {
        const uint32_t before = TICKS_READ();
        const uint32_t state = *ri;

        const uint32_t after = TICKS_READ();
        if ((initial ^ state) & RI_BANK)
            return (struct rr_edge){{lower, after}, state};
        lower = before;
    } while (TICKS_READ() - start < RR_EDGE_TIMEOUT);
    return edge;
}

static RR_AFTER bool rr_quiet(const volatile struct devices *d, uint32_t hsync)
{
    return !d->control && !d->h_start && d->v_start == 0x03ff0000 &&
           d->h_sync == hsync && d->leap == (hsync << 16 | hsync) &&
           (d->sp & 0xd) == 1 && !(d->dp & 0x742) &&
           !d->ai_len && !(d->ai_status & 0xc0000000u) && !((d->pi | d->si) & 3);
}

static RR_AFTER unsigned rr_measure(volatile struct rr_row *r, const uint32_t *arena,
                                    unsigned sequence, unsigned index, bool calibrated, uint32_t phase_origin)
{
    const unsigned gap = index % (RR_COLD_GAPS + 1);
    index /= RR_COLD_GAPS + 1;
    const unsigned phase = index % RR_PHASES;
    index /= RR_PHASES;
    const unsigned layout = index % RR_LAYOUTS;
    const bool pause = index / RR_LAYOUTS;

    const unsigned offset = layout ? 0x7e0 : 0x7c0;
    const uint32_t *const data = arena + offset / 4;
    const uint32_t *const prime = arena - PRIME_DISTANCE / 4;
    const bool hot = gap == RR_COLD_GAPS;
    const struct rr_plan plan = {
        (uintptr_t)data, rr_work[gap], pause, rr_ages[phase],
        (uintptr_t)UncachedAddr(prime), (uintptr_t)UncachedAddr(&accu_refill_stream_armed), hot,
        sequence > RR_CASES ? RI_BANK : 0, phase_origin, !phase || hot,
    };
    r->sequence = sequence;
    r->address = PhysicalAddr(data);
    r->work = plan.work;
    r->pause = pause;
    r->age = plan.age;
    r->hot = hot;

    void *const code = ACCU_SCRATCH(refill_refresh_code);
    rr_runner *const measure = code;
    measure(&plan, &r->sample, code);
    const volatile uint32_t *const armed = UncachedAddr(&accu_refill_stream_armed);
    const bool leaked_pause = *armed != 0;
    restore_refresh();
    r->ri_restored = *ri;
    r->following = rr_wait_edge();
    const volatile struct rr_sample *const s = &r->sample;

    unsigned failed = 0;
    if (!s->done || !r->following.count.hi || (s->edge.word & RI_BANK) != plan.bank)
        failed |= RR_BAD_EDGE;
    const uint32_t active = s->edge.word & ~RI_BANK;
    const uint32_t measured = pause ? active & ~RR_ENABLE : active;
    if (leaked_pause || !(r->ri_restored & RR_ENABLE) ||
        (s->done && (!(active & RR_ENABLE) ||
                     (r->ri_restored & ~RI_BANK) != active ||
                     (r->following.word & ~RI_BANK) != active ||
                     (s->pre.word & ~RI_BANK) != measured || (s->post.word & ~RI_BANK) != measured ||
                     (pause && ((s->pre.word ^ s->post.word) & RI_BANK)) ||
                     (pause && s->gate_stop - s->gate_start > RR_MAX_PAUSE))))
        failed |= RR_BAD_REFRESH;

    if (s->done) {
        const uint32_t opened = s->line[0].lo - s->edge.count.hi;
        if (opened < plan.age || opened > plan.age + 16 || s->line[0].lo - s->open_pre > 1 ||
            (int32_t)(s->line[0].lo - s->pre.count.hi) < 0 ||
            (int32_t)(s->post.count.lo - s->stop) < 0)
            failed |= RR_BAD_LAUNCH;
        uint32_t expected = 0x811c9dc5;
        for (unsigned i = 0; i < RR_LINES * 4; ++i)
            expected = (expected * 33) ^ tag(offset / 4 + i);

        if (s->hash != expected || s->prime != PRIME)
            failed |= RR_BAD_PAYLOAD;
        const unsigned maximum = pause || phase == 0 ? 24 : 64;
        uint32_t last = s->line[0].lo;
        for (unsigned i = 0; i < RR_LINES; ++i) {
            const uint32_t latency = s->line[i].hi - s->line[i].lo;
            if ((int32_t)(s->line[i].lo - last) < 0)
                failed |= RR_BAD_LAUNCH;
            if ((int32_t)(s->line[i].lo - last) < 0 ||
                (hot ? !accu_timing_in_range(latency, 2, 2)
                     : calibrated && !accu_timing_in_range(latency, 18, maximum)))
                failed |= RR_BAD_TIME;
            last = s->line[i].hi;
        }

        if ((int32_t)(s->stop - last) <= 0)
            failed |= RR_BAD_LAUNCH;
        if ((int32_t)(s->stop - last) <= 0 || (hot && !accu_timing_in_range(s->stop - s->line[0].lo, 46, 46)))
            failed |= RR_BAD_TIME;
    }
    /* Keep refresh running between all visits, including the live controls. */
    wait_ms(45);
    return failed;
}

/* The stream issues successive refills. Keep the cost of entering the stream
 * distinct from the spacing sustained once requests are in flight. */
static RR_AFTER unsigned rr_score(const volatile struct rr_row *rows, bool calibrated, uint32_t phase_origin)
{
    enum { CASES_PER_MODE = RR_CASES / RR_REFRESH_MODES };
    unsigned overlap[RR_PHASES] = {0}, delayed[RR_PHASES] = {0};
    unsigned failed = 0;
    for (unsigned i = 0; i < CASES_PER_MODE; ++i) {
        const volatile struct rr_row *const live = &rows[i], *const paused = &rows[i + CASES_PER_MODE];
        if (!live->sequence || !paused->sequence || live->failed || paused->failed)
            continue;

        const volatile struct rr_sample *const a = &live->sample, *const b = &paused->sample;
        const uint32_t a_lo = a->line[0].lo - a->edge.count.hi, a_hi = a->line[0].lo - a->edge.count.lo;
        const uint32_t b_lo = b->line[0].lo - b->edge.count.hi, b_hi = b->line[0].lo - b->edge.count.lo;
        if (a_lo > b_hi || b_lo > a_hi || (a->edge.word ^ b->edge.word) & RI_BANK)
            continue;
        const unsigned phase = i / (RR_COLD_GAPS + 1) % RR_PHASES;
        const int32_t delta = (a->stop - a->line[0].lo) - (b->stop - b->line[0].lo);
        ++overlap[phase];
        if (!calibrated && !live->hot)
            continue;

        if (!phase || live->hot) {
            const uint32_t a_phase = 2 * ((a->line[0].lo - phase_origin) % 3) + a->line[0].lo - a->open_pre;
            const uint32_t b_phase = 2 * ((b->line[0].lo - phase_origin) % 3) + b->line[0].lo - b->open_pre;
            if (a_phase != b_phase)
                failed |= RR_BAD_LAUNCH;
            if (!accu_timing_in_range(delta, -2, 2))
                failed |= RR_BAD_CONTRAST;
        } else if (((a->pre.word ^ a->post.word) & RI_BANK) && delta >= 8) {
            for (unsigned line = 0; line < RR_LINES; ++line)
                if ((int32_t)((a->line[line].hi - a->line[line].lo) -
                              (b->line[line].hi - b->line[line].lo)) >= 8) {
                    ++delayed[phase];
                    break;
                }
        }
    }

    for (unsigned phase = 0; phase < RR_PHASES; ++phase)
        if (!overlap[phase] || (calibrated && phase && !delayed[phase]))
            failed |= RR_BAD_CONTRAST | RR_BAD_EDGE;
    return failed;
}

static RR_AFTER void rr_scope(struct accu_result *result, const uint32_t *arena, unsigned id)
{
    struct rr_packet *const packet = (void *)ACCU_SCRATCH(probe_packet);
    memset(packet, 0, sizeof *packet);
    data_cache_hit_writeback_invalidate(packet, sizeof *packet);
    volatile struct rr_packet *const p = UncachedAddr(packet);
    p->magic = RR_MAGIC;
    p->version = 4;
    p->tv = get_tv_type();

    const bool calibrated = p->tv == TV_NTSC;
    /* Keep the physical line period used by the launch-age targets. VI
     * horizontal and leap counters are terminal-counted. */
    const uint32_t hsync = p->tv == TV_PAL ? 2088 : p->tv == TV_MPAL ? 2045 : RR_H_SYNC;
    p->memory = get_memory_size();
    void *const code = ACCU_SCRATCH(refill_refresh_code);
    p->code = PhysicalAddr(code);
    data_cache_hit_writeback_invalidate(code, RR_CODE_BYTES);
    memcpy(UncachedAddr(code), accu_refill_refresh_runner, RR_CODE_BYTES);
    fence();
    inst_cache_hit_invalidate(code, RR_CODE_BYTES);

    volatile const uint32_t *const code_readback = UncachedAddr(code);
    for (unsigned i = 0; i < RR_CODE_BYTES / 4; ++i)
        if (code_readback[i] != accu_refill_refresh_runner[i])
            p->failure |= RR_BAD_PAYLOAD;

    data_cache_hit_writeback_invalidate((void *)arena, 0x840);
    uint32_t *const uncached = UncachedAddr(arena);
    uint32_t *const prime = uncached - PRIME_DISTANCE / 4;
    data_cache_hit_writeback_invalidate((void *)(arena - PRIME_DISTANCE / 4), LINE);
    *prime = PRIME;
    for (unsigned i = 0x7b0 / 4; i < 0x830 / 4; ++i)
        uncached[i] = tag(i);
    fence();

    volatile uint32_t *const video = (void *)vi;
    video[0] = 0;
    video[5] = 0x03e52239;
    video[6] = 525;
    video[7] = hsync;
    video[8] = hsync << 16 | hsync;
    fence();
    p->quiet_video = accu_probe_quiet_video();
    p->empty_ai = p->quiet_video && accu_ai_finish_empty();
    p->before = snapshot();
    p->ri_before = *ri;
    const uint32_t phase_origin = TICKS_READ();
    p->phase_origin = phase_origin;

    if (!p->quiet_video || !p->empty_ai || !rr_quiet(&p->before, hsync) || !(p->ri_before & RR_ENABLE))
        p->failure |= RR_BAD_STATE;
    if (!p->failure) {
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            for (unsigned step = 0; step < RR_CASES; ++step) {
                const unsigned index = visit ? RR_CASES - 1 - step : step;
                const unsigned gap = index % (RR_COLD_GAPS + 1);
                const unsigned phase = index / (RR_COLD_GAPS + 1) % RR_PHASES;
                if (id == ACCU_REFILL_REFRESH && !(rr_default_gaps[phase] & (1u << gap)))
                    continue;
                volatile struct rr_row *const r = &p->rows[visit][index];
                r->failed = rr_measure(r, arena, visit * RR_CASES + step + 1, index, calibrated, phase_origin);
                ++p->completed;
                p->failure |= r->failed;
            }
            p->failure |= rr_score(p->rows[visit], calibrated, phase_origin);
        }
    }
    p->after = snapshot();
    p->ri_after = *ri;

    if (!rr_quiet(&p->after, hsync) || p->before.dp_start != p->after.dp_start ||
        p->before.dp_end != p->after.dp_end || p->before.dp_current != p->after.dp_current ||
        !(p->ri_after & RR_ENABLE))
        p->failure |= RR_BAD_STATE;
    for (unsigned i = 0x7b0 / 4; i < 0x830 / 4; ++i)
        if (uncached[i] != tag(i))
            p->failure |= RR_BAD_PAYLOAD;
    if (*prime != PRIME)
        p->failure |= RR_BAD_PAYLOAD;
    p->ready = 1;
    fence();

    accu_probe_capture(id, packet, sizeof *packet);
    if (calibrated || p->failure)
        accu_exact_scored(result, p->failure, RR_BAD_TIME | RR_BAD_CONTRAST);
    else
        accu_observe(result, p->completed);
}

static __attribute__((always_inline)) inline const uint32_t *claim_refill(struct accu_result *result)
{
    const uint32_t *const reserved = accu_expansion_workspace(BASE - PRIME_DISTANCE,
                                                               PRIME_DISTANCE + BYTES + GUARD_WORDS * 4);
    if (!reserved) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return NULL;
    }
    if (!accu_probe_claim_ai_video(result))
        return NULL;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    data_cache_hit_writeback_invalidate(&accu_refill_stream_armed, sizeof accu_refill_stream_armed);
    *(volatile uint32_t *)UncachedAddr(&accu_refill_stream_armed) = 0;
    fence();
    previous_handler = register_exception_handler(on_fault);
    accu_on_cleanup(restore_devices);
    return reserved;
}

static void test(struct accu_result *result)
{
    const uint32_t *const reserved = claim_refill(result);
    if (!reserved)
        return;
    if (accu_test_argument() == ACCU_REFILL_REFRESH_SCOPE) {
        rr_scope(result, reserved + PRIME_DISTANCE / 4, ID);
        return;
    }

    struct refill_report *const packet = (void *)ACCU_SCRATCH(probe_packet);
    memset(packet, 0, sizeof *packet);
    data_cache_hit_writeback_invalidate(packet, sizeof *packet);
    volatile struct refill_report *const capture = UncachedAddr(packet);
    struct stream_report *const stream = accu_trace_work(&stream_layout, sizeof stream_layout);
    memset(stream, 0, sizeof *stream);
    data_cache_hit_writeback_invalidate(stream, sizeof *stream);
    volatile struct stream_report *const p = UncachedAddr(stream);
    p->magic = MAGIC;
    p->version = 3;
    p->tv = get_tv_type();
    p->memory = get_memory_size();
    p->base = BASE;
    p->code = PhysicalAddr(ACCU_SCRATCH(refill_code));

    const bool parked = accu_probe_quiet_ntsc_video() && accu_ai_finish_empty();
    p->before = snapshot();
    if (parked && quiet(&p->before))
        run(p, &capture->spacing, reserved + PRIME_DISTANCE / 4);
    else
        p->failed = BAD_DEVICE;
    p->after = snapshot();
    if (!quiet(&p->after) || p->before.dp_start != p->after.dp_start || p->before.dp_end != p->after.dp_end ||
            p->before.dp_current != p->after.dp_current)
        p->failed |= BAD_DEVICE;

    const bool calibrated = p->tv == TV_NTSC;
    if (!p->failed)
        p->failed = score(p, calibrated) | score_spacing(&capture->spacing, calibrated);
    memcpy((void *)&capture->stream, (const void *)p, sizeof *stream);
    fence();
    capture->stream.ready = 1;
    fence();
    accu_probe_capture(ID, packet, sizeof *packet);
    if (p->failed || calibrated) {
        accu_exact_scored(result, p->failed,
                          BAD_RESIDENT_TIME | BAD_LONG_TIME | BAD_SHORT_TIME | BAD_REFRESH_TIME | BAD_PAGE_TIME |
                              BAD_SPACING_TIME);
    } else {
        /* Slot zero holds the long, cold, immediate stream in both visits. */
        const uint32_t a = duration(&p->rows[0][0]);
        const uint32_t b = duration(&p->rows[1][0]);
        accu_observe_interval(result, a < b ? a : b, a < b ? b : a);
    }
}

static RR_AFTER void refresh_test(struct accu_result *result)
{
    const uint32_t *const reserved = claim_refill(result);
    if (reserved)
        rr_scope(result, reserved + PRIME_DISTANCE / 4, ACCU_REFILL_REFRESH);
}

static const struct accu_parameter_range ranges_1505[] = {
    {0x1, 0x1, 1, "Refresh edge"},
};

static const struct accu_parameters parameters_1505 = {
    .ranges = ranges_1505,
    .range_count = 1
};

static const struct accu_trace_action edge_action = {.name="edge", .label="Edge", .kind=ACCU_TRACE_PARAMETER, .in_view=true, .parameter=ACCU_REFILL_REFRESH_SCOPE};

const struct accu_test_meta accu_meta_1505 = {
    .parameters = &parameters_1505,
    .trace = &edge_action
};

ACCU_TEST_TABLE(accu_refill_stream_tests) = {
    ACCU_EXPANSION_TEST(ID, "cpu.refill-stream", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1505),
    ACCU_EXPANSION_TEST(ACCU_REFILL_REFRESH, "cpu.refill-refresh-edge", refresh_test, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW),
    {0},
};
