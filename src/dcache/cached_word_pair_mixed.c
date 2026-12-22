#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>

enum {
    VISITS = 8, MODES = 2, RESIDENCIES = 5, SCHEDULES = 4, VI_REGS = 14,
    VI_CONTROL = 0x13016, SUBMIT_LINE = 104, DEMAND_LINE = 116,
    PCM_BYTES = 512, PCM_GUARD_WORDS = 8, WORDS = 16,
    SECOND = 8, ALIAS = 0x2000 / sizeof(uint32_t),
    QUIET_DELAY = 1024, QUEUED_DELAY = 1024,
};
enum { BOTH_HIT, FIRST_CLEAN, FIRST_DIRTY, SECOND_CLEAN, SECOND_DIRTY };
#define ARENA 0x801a7480u
#define CODE 0x801aa000u
#define GUARD(i) (0x70bce625u ^ (i))
#define DATA 0x274c153eu
#define DIRTY 0x37a8bf40u
#define AI_FIFO 0xc0000000u
#define AI_BUSY 0x40000000u

struct devices {
    uint32_t sp, dpc, start, end, current, clock, busy, pipe, ai_len, ai_status, pi, si, mi;
};
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile const uint32_t *const sp = (void *)0xa4040010u, *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
#define framebuffer (*(uint16_t (*)[320 * 240])(accu_scratch + 0x40000))
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

#define arena (*(uint32_t (*)[ALIAS + WORDS])(uintptr_t)ARENA)
#define code (*(uint8_t (*)[128])(uintptr_t)CODE)
#define pcm (*(uint32_t (*)[PCM_BYTES / 4 + 2 * PCM_GUARD_WORDS])0x801b0000u)

struct bracket { uint32_t lo, hi; };
struct beam_edge { struct bracket count; uint32_t previous, current; };
struct audio_sample { struct bracket count; uint32_t beam, status, length, confirmed, mi; };
struct measurement { uint32_t start, end, consumed, first_load, second_load, combined; };
struct row {
    uint32_t failed;
    struct beam_edge beam;
    struct bracket submit;
    struct audio_sample before, after;
    uint32_t deadline;
    struct measurement timed;
    uint32_t tags_before[2], tags_after[2], backing_before[2], backing_after[2], data_errors;
};
struct report {
    uint32_t magic, version, ready, failures, region, completed, pcm_errors;
    uint32_t loads[2], aliases[2], code_bus, pcm_bus;
    uint32_t video[MODES][3];
    struct devices before, after;
    struct row rows[MODES][VISITS][RESIDENCIES][SCHEDULES];
};
#define storage (*(struct report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct row) == 148 && sizeof(storage) == 47540, "Mixed load-pair packet layout");

#define DECLARE(name) extern const uint8_t name[], name##_end[];
DECLARE(mixed_independent_adjacent)
DECLARE(mixed_independent_spaced)
DECLARE(mixed_dependent_adjacent)
DECLARE(mixed_dependent_spaced)
#undef DECLARE
static const struct body { const uint8_t *entry, *end; } bodies[SCHEDULES] = {
    {mixed_independent_adjacent, mixed_independent_adjacent_end},
    {mixed_independent_spaced, mixed_independent_spaced_end},
    {mixed_dependent_adjacent, mixed_dependent_adjacent_end},
    {mixed_dependent_spaced, mixed_dependent_spaced_end},
};

static bool align_beam(volatile struct beam_edge *edge)
{
    const uint32_t start = TICKS_READ();
    uint32_t previous = vi[4], previous_count = start;
    do {
        const uint32_t count = TICKS_READ(), current = vi[4];
        if ((previous & 0x3fe) == DEMAND_LINE - 2 && (current & 0x3fe) == DEMAND_LINE) {
            *edge = (struct beam_edge){{previous_count, TICKS_READ()}, previous, current};
            return true;
        }
        previous = current;
        previous_count = count;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static struct audio_sample sample(void)
{
    struct audio_sample s;
    s.count.lo = TICKS_READ();
    s.beam = vi[4];
    s.status = ai[3];
    s.length = ai[1];
    s.confirmed = ai[3];
    s.mi = *mi;
    s.count.hi = TICKS_READ();
    return s;
}

static uint32_t tag(const uint32_t *address)
{
    uint32_t result;
    __asm__ volatile(
        ".set push\n.set noreorder\n"
        "cache 0x05,0(%1)\n"
        "nop\nnop\nnop\n"
        "mfc0 %0,$28\n"
        "nop\n.set pop\n"
        : "=r"(result) : "r"(address) : "memory");
    return result;
}

static void tags(volatile uint32_t *out)
{
    out[0] = tag(arena);
    out[1] = tag(arena + SECOND);
}

static void prepare(unsigned residency, volatile struct row *row)
{
    data_cache_hit_writeback_invalidate(arena, WORDS * 4);
    data_cache_hit_writeback_invalidate(arena + ALIAS, WORDS * 4);
    volatile uint32_t *const ram = UncachedAddr(arena);
    for (unsigned i = 0; i < WORDS; ++i) {
        ram[i] = GUARD(i);
        ram[ALIAS + i] = GUARD(ALIAS + i);
    }
    ram[0] = ARENA + 32;
    ram[SECOND] = DATA;
    fence();

    const bool miss_first = residency == FIRST_CLEAN || residency == FIRST_DIRTY;
    const bool miss_second = residency == SECOND_CLEAN || residency == SECOND_DIRTY;
    volatile const uint32_t *const data = arena;
    volatile uint32_t *const alias = arena + ALIAS;
    (void)data[miss_first ? SECOND : 0];
    if (residency == BOTH_HIT) {
        (void)data[SECOND];
    } else {
        const unsigned index = miss_second ? SECOND : 0;
        alias[index] = DIRTY;

        if (residency == FIRST_CLEAN || residency == SECOND_CLEAN)
            data_cache_hit_writeback((void *)&alias[index], 16);
    }
    fence();
    row->backing_before[0] = ram[ALIAS];
    row->backing_before[1] = ram[ALIAS + SECOND];
}

static void readback(unsigned residency, volatile struct row *row)
{
    const volatile uint32_t *const ram = UncachedAddr(arena);
    row->backing_after[0] = ram[ALIAS];
    row->backing_after[1] = ram[ALIAS + SECOND];
    unsigned errors = 0;
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t target = i == 0 ? ARENA + 32 : i == SECOND ? DATA : GUARD(i);
        const bool replaced = (i == 0 && (residency == FIRST_CLEAN || residency == FIRST_DIRTY)) ||
                              (i == SECOND && (residency == SECOND_CLEAN || residency == SECOND_DIRTY));
        errors += ram[i] != target;
        errors += ram[ALIAS + i] != (replaced ? DIRTY : GUARD(ALIAS + i));
    }
    row->data_errors = errors;
}

static bool wait_audio_idle(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(ai[3] & AI_FIFO) && !ai[1])
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(15));
    return false;
}

/* Check the playback state separately from the load timing. The same word pair
 * can encounter different bus traffic as the audio queue drains. */
static bool audio_matches(const volatile struct audio_sample *s, bool queued)
{
    const uint32_t fifo = queued ? AI_BUSY : 0;
    return (s->status & AI_FIFO) == fifo && (s->confirmed & AI_FIFO) == fifo &&
           (queued ? s->length && s->length <= PCM_BYTES && (s->mi & 4) :
                     !s->length && !(s->mi & 4));
}

static unsigned run_row(unsigned residency, unsigned schedule, bool queued, volatile struct row *row)
{
    const struct body body = bodies[schedule];
    const size_t size = (uintptr_t)body.end - (uintptr_t)body.entry;
    if (size > sizeof code)
        return 1;
    memcpy(code, body.entry, size);
    data_cache_hit_writeback(code, size);
    inst_cache_hit_invalidate(code, size);
    prepare(residency, row);

    if (queued) {
        if (!wait_line(SUBMIT_LINE))
            return 2;
        row->submit.lo = TICKS_READ();
        ai[0] = PhysicalAddr(pcm + PCM_GUARD_WORDS);
        ai[1] = PCM_BYTES;
        fence();
        row->submit.hi = TICKS_READ();
        if (!align_beam(&row->beam))
            return 2;
        row->deadline = row->beam.count.hi + QUEUED_DELAY;
    } else {
        row->deadline = TICKS_READ() + QUIET_DELAY;
    }

    row->before = sample();
    tags(row->tags_before);
    ((void (*)(uint32_t *, uint32_t, volatile struct measurement *, const void *))(uintptr_t)code)
        (arena, row->deadline, &row->timed, code);
    tags(row->tags_after);
    row->after = sample();
    fence();
    readback(residency, row);

    const bool audio_ok = audio_matches(&row->before, queued) && audio_matches(&row->after, queued);
    if (queued) {
        if (!wait_audio_idle())
            return 4;
        ai[3] = 0;
        fence();
    }
    if (!audio_ok)
        return 4;
    return row->data_errors ? 8 : 0;
}

static void sweep(volatile struct report *r, unsigned mode)
{
    r->video[mode][0] = vi[0];
    r->video[mode][1] = vi[9];
    r->video[mode][2] = vi[10];
    for (unsigned visit = 0; visit < VISITS && !r->failures; ++visit)
        for (unsigned i = 0; i < RESIDENCIES * SCHEDULES && !r->failures; ++i) {
            const unsigned cell = visit & 1 ? RESIDENCIES * SCHEDULES - 1 - i : i;
            const unsigned residency = cell / SCHEDULES, schedule = cell % SCHEDULES;
            volatile struct row *row = &r->rows[mode][visit][residency][schedule];
            row->failed = run_row(residency, schedule, mode != 0, row);
            r->failures |= row->failed;
            r->completed += !row->failed;
        }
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

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile struct report *const r = UncachedAddr(&storage);
    r->magic = 0x4357504d;
    r->version = 1;
    r->region = get_tv_type();
    r->loads[0] = (uintptr_t)arena;
    r->loads[1] = (uintptr_t)(arena + SECOND);
    r->aliases[0] = (uintptr_t)(arena + ALIAS);
    r->aliases[1] = (uintptr_t)(arena + ALIAS + SECOND);
    r->code_bus = (uintptr_t)code;
    r->pcm_bus = PhysicalAddr(pcm + PCM_GUARD_WORDS);

    uint32_t saved[VI_REGS], trace[VI_REGS];
    for (unsigned i = 0; i < VI_REGS; ++i)
        saved[i] = vi[i];
    const uint32_t audio_enabled = ai[2], audio_rate = ai[4], audio_bits = ai[5];
    if (r->region != TV_NTSC || r->loads[0] != ARENA || r->code_bus != CODE ||
        !drain_empty_ai() || !configure_vi(trace)) {
        r->failures = 16;
    } else {
        for (unsigned i = 0; i < sizeof pcm / sizeof *pcm; ++i)
            pcm[i] = i >= PCM_GUARD_WORDS && i < PCM_GUARD_WORDS + PCM_BYTES / 4 ? 0 : GUARD(i);

        data_cache_hit_writeback(pcm, sizeof pcm);
        vi[10] = 0x03ff0000;
        fence();
        if (!wait_line(2) || !wait_line(0))
            r->failures = 16;
        vi[0] = 0;
        fence();
        sample_devices(&r->before);
        if (!quiet(&r->before))
            r->failures |= 32;

        if (!r->failures)
            sweep(r, 0);

        if (!r->failures && !configure_vi(trace))
            r->failures = 16;
        if (!r->failures) {
            ai[5] = 15;
            ai[2] = 1;
            fence();
            sweep(r, 1);
        }
        if (!wait_audio_idle())
            r->failures |= 4;
        ai[2] = 0;
        ai[3] = 0;
        fence();
        sample_devices(&r->after);

        if (!quiet(&r->after))
            r->failures |= 32;
        const volatile uint32_t *const ram = UncachedAddr(pcm);
        for (unsigned i = 0; i < sizeof pcm / sizeof *pcm; ++i) {
            const uint32_t expected = i >= PCM_GUARD_WORDS && i < PCM_GUARD_WORDS + PCM_BYTES / 4 ? 0 : GUARD(i);
            r->pcm_errors += ram[i] != expected;
        }
    }
    vi[0] = 0;

    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = saved[i];
    vi[0] = saved[0];
    ai[5] = audio_bits;
    ai[4] = audio_rate;
    ai[2] = audio_enabled;
    r->ready = 1;
    fence();

    accu_probe_capture(ACCU_CACHED_WORD_PAIR_MIXED, &storage, sizeof storage);
    accu_exact(result, r->failures | r->pcm_errors, 0);
}

ACCU_TEST_TABLE(accu_cached_word_pair_mixed_tests) = {
    ACCU_ON_DEMAND(ACCU_CACHED_WORD_PAIR_MIXED, "cpu.cached-word-pair-mixed", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
