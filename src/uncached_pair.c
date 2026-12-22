#include "count_phase.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "uncached_pair_layout.h"

#include <libdragon.h>
#include <stddef.h>

enum {
    ID = 2520, MAGIC = 0x55435031, /* UCP1 */
    VISITS = 2, PHASES = 2, CACHE_STATES = 3, PRIMES = 3, BASELINE = 2,
    FULL_GAPS = 7, MAX_ROWS = VISITS * PHASES * (BASELINE + FULL_GAPS * CACHE_STATES * PRIMES),
    FIRST_ONLY = 0, SAME_PAGE = 1, OTHER_PAGE = 2,
    BAD_SETUP = 1, BAD_TIME = 2, BAD_TAG = 4, BAD_DATA = 8,
};

struct trace {
    uint32_t second, pre_tag, open[3], stamps[6], values[2];
    uint32_t post_tag, checksum, sum, word, done;
};
struct row {
    uint32_t visit, wanted, gap, state, prime, original;
    uint32_t flags, core, setup, opening, launch, donor;
    struct trace trace;
};
struct packet {
    uint32_t magic, version, argument, count, expected, stride, flags;
    uint32_t first, second, prefix, count_pc, loop, load, stop;
    uint32_t target, same, other, victim, origin, ticks, start_ri, end_ri;
    struct row rows[MAX_ROWS];
};

extern const uint32_t ucp_image[], ucp_end[], ucp_first[], ucp_second[];
extern const uint32_t ucp_gap[], ucp_prefix[], ucp_count[], ucp_loop[], ucp_load[], ucp_stop[];
extern const uint32_t ucp_first_observed[], ucp_indirect[], ucp_pad_end[];

#define LIVE (*(struct trace *)(uintptr_t)UCP_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct trace) == UCP_TRACE_SIZE && offsetof(struct trace, open) == UCP_OPEN &&
               offsetof(struct trace, stamps) == UCP_STAMPS && offsetof(struct trace, done) == UCP_DONE &&
               sizeof(struct row) == 120 && offsetof(struct packet, rows) == 88 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "UCP1 packet ABI");
_Static_assert(UCP_CODE == ACCU_SCRATCH_BASE + ACCU_refill_code_OFFSET &&
               UCP_TARGET == ACCU_SCRATCH_BASE + ACCU_dcache_scratch_OFFSET + 0x400 &&
               (UCP_TARGET & 0x1fff) == (UCP_VICTIM & 0x1fff) &&
               (UCP_TARGET & 0x1fff) != (UCP_LIVE & 0x1fff), "UCP1 fixed cache indices");

static const unsigned full_gaps[] = {3, 4, 5, 6, 7, 8, 9};
static const unsigned compact_gaps[] = {3, 4, 5};
static volatile uint32_t *const video = (void *)0xa4400000u;
static volatile const uint32_t *const refresh = (void *)0xa4700010u;
static uint32_t saved_video;

static uintptr_t relocated(const uint32_t *address)
{
    return UCP_CODE + (uintptr_t)address - (uintptr_t)ucp_image;
}

static volatile uint32_t *uncached(uintptr_t address)
{
    return (void *)(address | 0x20000000u);
}

static uint32_t backing(uintptr_t address)
{
    return 0x13579bdfu ^ (17u * ((address & 0x1fffffffu) - (UCP_TARGET & 0x1fffffffu)));
}

static uint32_t cache_tag(uintptr_t address, unsigned state)
{
    return ((address & 0x1ffff000u) >> 4) | state;
}

static void restore_video(void)
{
    *video = saved_video;
}

static void capture(struct accu_result *result)
{
    (void)result;
    struct packet *const p = &PACKET;
    p->ticks = TICKS_READ() - p->ticks;
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof p->rows[0]);
}

/* Record CPU-observed endpoints. Count spacing determines each half;
   the second return is inferred only through the first-only control. */
static unsigned phase(uint32_t stamp, unsigned half, uint32_t origin)
{
    return accu_count_phase_unwrap(2 * (stamp % 3) + half, stamp, origin) % 6;
}

static bool measurements(struct row *r, uint32_t origin)
{
    const struct trace *const t = &r->trace;
    if (!t->done || !accu_count_phase_cycles(t->stamps, &r->core) || r->core > 192)
        return false;
    const uint32_t a = t->stamps[1] - t->stamps[0];
    /* The first and third stamps are eight CPU clocks apart. They
       share a Count half, including when the second stamp is odd. */
    const uint32_t half_prefix = a - 1;
    r->launch = phase(t->stamps[2], half_prefix, origin);
    if (r->original)
        return true;

    const uint32_t before = t->open[1] - t->open[0];
    if (before < 1 || before > 2 || t->open[2] - t->open[0] != 4)
        return false;
    const uint32_t from_open = t->stamps[0] - t->open[2];
    if (from_open > 256)
        return false;
    r->opening = phase(t->open[2], before - 1, origin);
    const uint32_t cost = 2 * from_open + half_prefix + 1 - before;
    const unsigned scaffold = 3 + r->gap + (r->prime == FIRST_ONLY);
    if (cost <= scaffold)
        return false;
    r->setup = cost - scaffold;
    /* The gate deals in the raw Count residue. Keep the corrected one
       separately for the capture if a free-running Count lap occurs. */
    return (2 * (t->open[2] % 3) + before - 1) % 6 == r->wanted;
}

static unsigned check(struct row *r, uint32_t origin)
{
    const struct trace *const t = &r->trace;
    const uint32_t mask = 0xffffffc0u;
    const uint32_t pre = t->pre_tag & mask;
    /* TagLo reports either valid D state as 11 (VR4300 UM §5.4.8).
       The backing word below witnesses the dirty writeback. */
    const uint32_t expected = cache_tag(r->state == UCP_DIRTY ? UCP_VICTIM : UCP_TARGET, 0xc0);
    unsigned flags = measurements(r, origin) ? 0 : BAD_TIME;
    if ((r->state == UCP_COLD ? (pre & 0xc0) != 0 : pre != expected) ||
        (t->post_tag & mask) != cache_tag(UCP_TARGET, 0xc0))
        flags |= BAD_TAG;
    const uint32_t word = backing(UCP_TARGET);
    if (t->word != word || t->sum != 0x01234567 ||
        t->checksum != ((33u * 0x811c9dc5u) ^ word) ||
        t->values[0] != (r->original ? 0 : word) ||
        t->values[1] != (r->prime == FIRST_ONLY ? t->second : backing(t->second)) ||
        r->donor != (r->state == UCP_DIRTY ? UCP_DIRTY_WORD : backing(UCP_VICTIM)) ||
        *uncached(UCP_TARGET) != word || *uncached(UCP_SAME) != backing(UCP_SAME) ||
        *uncached(UCP_OTHER) != backing(UCP_OTHER) ||
        *uncached(UCP_VICTIM + 4) != backing(UCP_VICTIM + 4))
        flags |= BAD_DATA;
    return flags;
}

static bool measure(struct accu_result *result, struct row *r,
                    unsigned visit, unsigned wanted, unsigned cell, const unsigned *gaps)
{
    const bool original = cell < BASELINE;
    const unsigned variant = original ? 0 : cell - BASELINE;
    *r = (struct row){.visit = visit, .wanted = wanted, .original = original,
                      .gap = original ? 3 : gaps[variant / (CACHE_STATES * PRIMES)],
                      .state = original ? cell : variant / PRIMES % CACHE_STATES,
                      .prime = original ? OTHER_PAGE : variant % PRIMES};
    const uint32_t idle = 0;
    accu_install_code((void *)relocated(ucp_first), original ? ucp_first : ucp_first_observed, 4);
    accu_install_code((void *)relocated(ucp_second), r->prime == FIRST_ONLY ? &idle : ucp_second, 4);
    accu_install_code((void *)relocated(ucp_gap), r->gap == 3 ? &idle : ucp_indirect, 4);

    data_cache_hit_writeback_invalidate((void *)UCP_VICTIM, 16);
    *uncached(UCP_TARGET) = backing(UCP_TARGET);
    *uncached(UCP_SAME) = backing(UCP_SAME);
    *uncached(UCP_OTHER) = backing(UCP_OTHER);
    *uncached(UCP_VICTIM) = backing(UCP_VICTIM);
    *uncached(UCP_VICTIM + 4) = backing(UCP_VICTIM + 4);
    __asm__ volatile("sync" ::: "memory");

    LIVE = (struct trace){.second = r->prime == SAME_PAGE ? UCP_SAME : UCP_OTHER};
    if (!accu_refresh_quiet_pause(result))
        return false;
    typedef void (*runner)(struct trace *, unsigned, uintptr_t, unsigned);
    const uintptr_t padding = r->gap > 3 ? relocated(ucp_pad_end) - 4 * (r->gap - 4) : 0;
    ((runner)UCP_CODE)(&LIVE, r->state | (original ? 0 : UCP_OBSERVED), padding, wanted);
    const bool resumed = accu_refresh_resume(result);
    r->trace = LIVE;
    r->donor = *uncached(UCP_VICTIM);
    r->flags = check(r, PACKET.origin);
    return resumed;
}

static const struct row *at(const struct packet *p, unsigned base, unsigned cells,
                           unsigned cell)
{
    return &p->rows[base + (p->rows[base].visit ? cells - 1 - cell : cell)];
}

static void score(struct accu_result *result, const struct packet *p, unsigned cells)
{
    /* The unchanged isolated controls take 19 hit clocks, or 19 plus
       the 41-clock original #781 clean refill at its original opening. */
    static const uint8_t prime_clocks[2][PRIMES][2] = {
        {{39, 41}, {72, 74}, {80, 82}},
        {{32, 34}, {65, 67}, {72, 74}},
    };
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        const bool hot = r->state == UCP_HIT;
        const int last = hot ? 19 : r->prime == OTHER_PAGE ? 60 : 53;
        accu_timing_check(result, r->core, last - (!hot && !r->original), last);
        if (!r->original) {
            const uint8_t *bounds = prime_clocks[hot][r->prime];
            accu_timing_check(result, r->setup, bounds[0], bounds[1]);
        }
    }
    for (unsigned base = 0; base < p->count; base += cells) {
        for (unsigned cell = BASELINE; cell < cells; cell += PRIMES) {
            const struct row *const first = at(p, base, cells, cell + FIRST_ONLY);
            const struct row *const same = at(p, base, cells, cell + SAME_PAGE);
            const struct row *const other = at(p, base, cells, cell + OTHER_PAGE);
            const bool hot = first->state == UCP_HIT;
            accu_timing_check(result, (int)same->setup - (int)first->setup, 32, 34);
            accu_timing_check(result, (int)other->setup - (int)same->setup, hot ? 6 : 7, hot ? 8 : 9);
            accu_timing_check(result, (int)same->core - (int)first->core, hot ? 0 : -1, hot ? 0 : 1);
            accu_timing_check(result, (int)other->core - (int)same->core, hot ? 0 : 6, hot ? 0 : 8);
        }
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved_video = *video;
    accu_on_cleanup(restore_video);
    accu_after_cleanup(capture);
    *video = 0;
    const unsigned argument = accu_test_argument();
    const unsigned *const gaps = argument ? full_gaps : compact_gaps;
    const unsigned cells = BASELINE + (argument ? FULL_GAPS : sizeof compact_gaps / sizeof *compact_gaps)
                                     * CACHE_STATES * PRIMES;
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 2, .argument = argument, .stride = sizeof(struct row),
        .expected = VISITS * PHASES * cells, .first = relocated(ucp_first), .second = relocated(ucp_second),
        .prefix = relocated(ucp_prefix), .count_pc = relocated(ucp_count), .loop = relocated(ucp_loop),
        .load = relocated(ucp_load), .stop = relocated(ucp_stop), .target = UCP_TARGET,
        .same = UCP_SAME, .other = UCP_OTHER, .victim = UCP_VICTIM, .origin = TICKS_READ(),
        .ticks = TICKS_READ(), .start_ri = *refresh,
    };
    const size_t bytes = (uintptr_t)ucp_end - (uintptr_t)ucp_image;
    if (accu_refresh_devices_busy() || bytes > 0x800 || !accu_refresh_quiet_begin(result)) {
        p->flags = BAD_SETUP;
        if (result->kind == ACCU_PENDING)
            accu_exact(result, p->flags, 0);
        return;
    }
    accu_install_code((void *)UCP_CODE, ucp_image, bytes);
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ (argument == 2);
        for (unsigned i = 0; i < PHASES * cells; ++i) {
            const unsigned slot = visit ? PHASES * cells - 1 - i : i;
            struct row *const r = &p->rows[p->count++];
            if (!measure(result, r, visit, (slot / cells) * 3, slot % cells, gaps)) {
                p->flags |= BAD_SETUP;
                return;
            }
            p->flags |= r->flags;
        }
    }
    p->end_ri = *refresh;
    if (((p->start_ri ^ p->end_ri) & ~0x10000u) || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        score(result, p, cells);
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "All gap lengths"},
    {2, 2, 1, "All gap lengths, reverse first"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2520 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_uncached_pair_tests) = {
    {ID, "cpu.uncached-pair-cache-phase (CPU clocks)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2520},
    {0},
};
