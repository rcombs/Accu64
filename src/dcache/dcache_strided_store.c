#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stddef.h>

#include "../../tests/dcache_strided_store/layout.h"

enum {
    MAGIC = 0x53535631, VISITS = 2, MODES = 2, AGES = 2, STATES = 3,
    ORIGINS = 2, SHAPES = 2, TAILS = 2,
    ARMS = MODES * AGES * STATES * ORIGINS * SHAPES * TAILS,
    VI_REGS = 14, VI_CONTROL = 0x13016, GUARD_WORDS = 4,
    WORDS_PER_LINE = LINE_BYTES / sizeof(uint32_t),
    MAX_LINES = RECORDS * RECORD_BYTES / LINE_BYTES + 1,
    WORDS = MAX_LINES * WORDS_PER_LINE,
    TARGET_OFFSET_IN_ARENA = 0x2000, ALIAS_OFFSET_IN_ARENA = 0x4000,
    WARM = 0, DIRTY = 2, SPARSE = 0, ORDERED = 1,
    BAD_DEVICE = 2, BAD_VIDEO = 4, BAD_EDGE = 8, BAD_DATA = 16,
};
#define ORDER_TAG 0x6d2190abu

static const uint32_t gates[MODES] = {0, 0x006c02ec};
static const uint32_t ages[AGES] = {192, 1632};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
#define framebuffer ((uint16_t *)ACCU_SCRATCH(cache_probe_scan))

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

struct clocks {
    uint32_t delay, lines, state, kernel, tail, offset;
    uint32_t edge_lo, edge_hi, previous, current, start, end, tail_start, tail_end, ordered;
    uint32_t beam_lo, beam, beam_hi, alias_first_before, alias_last_before, alias_first_after, alias_last_after;
};

struct trial {
    uint32_t sequence, failed, h_start, h_end, target_errors, alias_errors, guards;
    struct clocks clock;
    struct devices before, after;
};

struct report {
    uint32_t magic, version, ready, failed, tv, complete, target, alias, screen, order_word, halfline;
    uint32_t vi[VI_REGS];
    struct trial rows[VISITS][MODES][AGES][STATES][ORIGINS][SHAPES][TAILS];
};

#define packet (*(struct report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct clocks) == CLOCK_BYTES && offsetof(struct clocks, start) == ISSUE_START &&
               offsetof(struct clocks, alias_last_after) == ALIAS_LAST_AFTER, "Assembly report layout");
_Static_assert(sizeof(struct trial) == 220 && sizeof packet == 42340 &&
               sizeof packet <= ACCU_probe_packet_BYTES, "Packet layout");
_Static_assert(ALIAS_OFFSET_IN_ARENA - TARGET_OFFSET_IN_ARENA == 0x2000 &&
               ALIAS_OFFSET_IN_ARENA + (WORDS + GUARD_WORDS) * 4 <= ACCU_cache_probe_arena_BYTES,
               "Same-index victim and guard placement");

extern unsigned accu_dcache_strided_store(uint32_t *target, uint32_t *victim, volatile struct clocks *,
                                          volatile const uint32_t *ordered);

static uint32_t target_tag(unsigned word)
{
    return 0x42db8e17u + word * 0x10003u;
}

static uint32_t alias_tag(unsigned word)
{
    return 0xa7914bc3u ^ (word * 0x10405u);
}

/* The stride determines which words should change. Unvisited words are guards
 * against stores that reached a neighboring address. */
static bool written(unsigned word, unsigned shifted, unsigned shape)
{
    const unsigned start = 2 * shifted, end = RECORDS * RECORD_BYTES / 4 + start;
    if (word < start || word >= end)
        return false;
    if (shape == SPARSE)
        return !(word & 1);
    if (shifted && (word < WORDS_PER_LINE || word >= end - 2))
        return word == start || word == end - 2;
    return word % WORDS_PER_LINE < 2;
}

static unsigned measure(volatile struct trial *r, uint32_t *destination, uint32_t *victim,
                        volatile uint32_t *ordered, unsigned mode, unsigned age,
                        unsigned state, unsigned origin, unsigned shape, unsigned tail)
{
    const unsigned lines = MAX_LINES - !origin;
    volatile uint32_t *const target = UncachedAddr(destination), *const alias = UncachedAddr(victim);
    const size_t guarded_bytes = (WORDS + GUARD_WORDS * 2) * sizeof(uint32_t);
    data_cache_hit_writeback_invalidate(destination - GUARD_WORDS, guarded_bytes);
    data_cache_hit_writeback_invalidate(victim - GUARD_WORDS, guarded_bytes);

    for (unsigned i = 0; i < WORDS; ++i) {
        target[i] = target_tag(i);
        alias[i] = alias_tag(i);
    }
    for (unsigned i = 0; i < GUARD_WORDS; ++i) {
        target[(int)i - GUARD_WORDS] = target_tag(WORDS + i);
        target[WORDS + i] = target_tag(WORDS + GUARD_WORDS + i);
        alias[(int)i - GUARD_WORDS] = alias_tag(WORDS + i);
        alias[WORDS + i] = alias_tag(WORDS + GUARD_WORDS + i);
    }
    *ordered = ORDER_TAG;
    fence();

    if (!wait_line(522))
        return BAD_VIDEO;
    vi[9] = gates[mode];
    fence();
    if (!wait_line(0))
        return BAD_VIDEO;
    r->h_start = vi[9];
    if (r->h_start != gates[mode] || vi[10] != 0x002501ff || vi[1] != PhysicalAddr(framebuffer))
        return BAD_VIDEO;

    sample_devices(&r->before);
    if (!quiet(&r->before))
        return BAD_DEVICE;
    r->clock.delay = ages[age];
    r->clock.lines = lines;
    r->clock.state = state;
    r->clock.kernel = shape ? 1 + origin : SPARSE;
    r->clock.tail = tail;
    r->clock.offset = 8 * origin;

    if (accu_dcache_strided_store(destination, victim, &r->clock, ordered))
        return BAD_EDGE;
    sample_devices(&r->after);
    r->h_end = vi[9];
    unsigned failed = 0;
    if (!quiet(&r->after) || r->before.start != r->after.start || r->before.end != r->after.end ||
            r->before.current != r->after.current)
        failed |= BAD_DEVICE;
    if (r->h_end != gates[mode] || vi[10] != 0x002501ff || vi[1] != PhysicalAddr(framebuffer))
        failed |= BAD_VIDEO;

    /* Check the victim before forcing publication of the new target lines.
     * The tail clocks describe the ordered operation, not a cache flush. */
    unsigned target_errors = 0, alias_errors = 0, guards = 0;
    for (unsigned i = 0; i < WORDS; ++i) {
        const bool published = state == DIRTY && i / WORDS_PER_LINE < lines && i % WORDS_PER_LINE == 3;
        alias_errors += alias[i] != (published ? VICTIM_TAG : alias_tag(i));
    }
    const unsigned last = lines * WORDS_PER_LINE - 1;
    alias_errors += r->clock.alias_first_before != alias_tag(3) ||
                    r->clock.alias_last_before != alias_tag(last) ||
                    r->clock.alias_first_after != (state == DIRTY ? VICTIM_TAG : alias_tag(3)) ||
                    r->clock.alias_last_after != (state == DIRTY ? VICTIM_TAG : alias_tag(last));

    data_cache_hit_writeback_invalidate(destination, lines * LINE_BYTES);
    for (unsigned i = 0; i < WORDS; ++i)
        target_errors += target[i] != (written(i, origin, shape) ? 0 : target_tag(i));
    for (unsigned i = 0; i < GUARD_WORDS; ++i) {
        guards += target[(int)i - GUARD_WORDS] != target_tag(WORDS + i);
        guards += target[WORDS + i] != target_tag(WORDS + GUARD_WORDS + i);
        guards += alias[(int)i - GUARD_WORDS] != alias_tag(WORDS + i);
        guards += alias[WORDS + i] != alias_tag(WORDS + GUARD_WORDS + i);
    }
    guards += *ordered != ORDER_TAG || r->clock.ordered != (tail == ORDERED ? ORDER_TAG ^ ORDER_XOR : 0);
    r->target_errors = target_errors;
    r->alias_errors = alias_errors;
    r->guards = guards;

    if (target_errors || alias_errors || guards)
        failed |= BAD_DATA;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    uint32_t *const destination = (void *)(ACCU_SCRATCH(cache_probe_arena) + TARGET_OFFSET_IN_ARENA);
    uint32_t *const victim = (void *)(ACCU_SCRATCH(cache_probe_arena) + ALIAS_OFFSET_IN_ARENA);
    uint32_t *const ordered = (void *)ACCU_SCRATCH(cache_probe_arena);
    accu_probe_clear_buffers(&packet, sizeof packet);
    volatile struct report *const p = UncachedAddr(&packet);
    p->magic = MAGIC;
    p->version = 1;
    p->tv = get_tv_type();
    p->target = PhysicalAddr(destination);
    p->alias = PhysicalAddr(victim);
    p->order_word = PhysicalAddr(ordered);
    p->screen = PhysicalAddr(framebuffer);
    p->halfline = HALF_LINE;
    accu_probe_clear_buffers(framebuffer, 320 * 240 * sizeof(uint16_t));

    volatile uint16_t *const pixels = UncachedAddr(framebuffer);
    for (unsigned i = 0; i < 320 * 240; ++i)
        pixels[i] = i / 320 & 16 ? 0x2151 : 0x39ad;
    fence();

    if (!drain_empty_ai())
        p->failed = BAD_DEVICE;
    else if (!configure_vi(p->vi))
        p->failed = BAD_VIDEO;
    else {
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned step = 0; step < ARMS; ++step) {
                const unsigned cell = visit ? ARMS - 1 - step : step;
                const unsigned tail = cell % TAILS, shape = cell / TAILS % SHAPES;
                const unsigned origin = cell / (TAILS * SHAPES) % ORIGINS;
                const unsigned state = cell / (TAILS * SHAPES * ORIGINS) % STATES;
                const unsigned age = cell / (TAILS * SHAPES * ORIGINS * STATES) % AGES;
                const unsigned mode = cell / (TAILS * SHAPES * ORIGINS * STATES * AGES);
                volatile struct trial *const r = &p->rows[visit][mode][age][state][origin][shape][tail];
                r->sequence = visit * ARMS + step + 1;
                r->failed = measure(r, destination, victim, UncachedAddr(ordered), mode, age,
                                    state, origin, shape, tail);
                p->complete += !r->failed;
                p->failed |= r->failed;
            }
    }
    p->ready = 1;
    fence();

    accu_probe_capture(ACCU_DCACHE_STRIDED_STORE, &packet, sizeof packet);
    accu_exact(result, p->failed, 0);
}

ACCU_TEST_TABLE(accu_dcache_strided_store_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_STRIDED_STORE, "cpu.dcache-strided-store", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
