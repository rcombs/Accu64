#include "count_phase.h"
#include "posted_double_refill_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <libdragon.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2519, MAGIC = 0x50444631, /* PDF1 */
    VISITS = 2, LEADS = 2, FULL_PHASES = 6, COMPACT_PHASES = 2,
    PAIRS = 3, CELLS = 2 * 2 * PAIRS * 2, MAX_ROWS = VISITS * LEADS * FULL_PHASES * CELLS,
    EMPTY = 0x03ff0000, SHORT_H = 2047, ENABLE = 1u << 17, BANK = 1u << 16,
    TAGS = 4, BAD_SETUP = 1, BAD_ANCHOR = 2, BAD_TAG = 4, BAD_DATA = 8, BAD_COUNT = 16,
    BAD_COHORT = 32,
};

struct trace {
    uint32_t origin, counts[6], slot, edge[2], gate, ri_close;
    uint32_t pre[TAGS], post[TAGS], primes[3], marker, old[2], done;
};
struct row {
    uint32_t visit, lead, phase, pair, final_cold, dirty, posted, flags, cycles, ri_before;
    struct trace trace;
};
struct packet {
    uint32_t magic, version, argument, count, expected, stride, flags;
    uint32_t runner, slots, first, follower, destination, stamp, demand, victim, sink;
    uint32_t primes[3], initial_ri, final_ri, control, hstart, vstart, hsync, vsync, leap;
    uint32_t origin, elapsed;
    struct row rows[MAX_ROWS];
};

#define LIVE (*(struct trace *)(uintptr_t)PDF_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define PHYS(address) ((address) & 0x1fffffffu)

_Static_assert(sizeof(struct trace) == PDF_LIVE_BYTES && offsetof(struct trace, counts) == PDF_COUNTS &&
               offsetof(struct trace, post) == PDF_POST_TAGS && offsetof(struct trace, done) == PDF_DONE &&
               sizeof(struct row) == 148 && offsetof(struct packet, rows) == 116 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "PDF1 trace and packet ABI");
_Static_assert(PDF_CODE >= ACCU_SCRATCH_BASE && PDF_CODE + PDF_LIMIT <= PDF_LIVE &&
               PDF_FIRST >= ACCU_SCRATCH_BASE && PDF_FIRST + 64 <= PDF_DEMAND - 16 &&
               PDF_FINAL + 32 < ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES &&
               PDF_VICTIM + 32 < ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES &&
               (PDF_FIRST & 0x3fff) + 64 <= (PDF_FINAL & 0x3fff) &&
               (PDF_FINAL & 0x3fff) + 32 <= (PDF_CODE & 0x3fff) &&
               (PDF_CODE & 0x3fff) + PDF_LIMIT <= 0x4000 &&
               ((PDF_DEMAND ^ PDF_VICTIM) & 0x1fff) == 0 &&
               ((PDF_DEMAND ^ PDF_FIRST) >> 11) != 0 && ((PDF_DEMAND ^ PDF_FIRST) >> 20) == 0 &&
               ((PDF_VICTIM ^ PDF_FINAL) >> 11) != 0 && ((PDF_VICTIM ^ PDF_FINAL) >> 20) == 0 &&
               (PDF_DEMAND & 0x1fff) + 32 <= (PDF_LIVE & 0x1fff) &&
               PHYS(PDF_SINK) - 16 >= ACCU_EXPANSION_FIXTURE_BASE &&
               PHYS(PDF_SINK) + 32 < ACCU_BASE_RAM_BYTES &&
               ((PDF_PRIME_FIRST ^ PDF_FIRST) & 0x1ffff800) != 0 &&
               ((PDF_PRIME_FINAL ^ PDF_FINAL) & 0x1ffff800) != 0 &&
               ((PDF_PRIME_FIRST ^ PDF_FIRST) & 0x1ff00000) == 0 &&
               ((PDF_PRIME_FINAL ^ PDF_FINAL) & 0x1ff00000) == 0,
               "PDF1 disjoint instruction indices and fixed data replacement");

extern const uint32_t pdf_runner[], pdf_runner_end[], pdf_store_slots[], pdf_posted_pair[];
extern const uint32_t pdf_first[], pdf_final[], pdf_destination_count[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const refresh = (void *)0xa4700010u;
static const unsigned anchors[LEADS] = {384, 1024};
static const uint32_t slots[3] = {PDF_DEMAND, PDF_VICTIM, PDF_SINK};
static const uint32_t primes[3] = {PDF_PRIME_POST, PDF_PRIME_FIRST, PDF_PRIME_FINAL};
static const uint32_t nop_pair[2] = {0, 0};

static uint32_t seed(uintptr_t addr)
{
    return 0x3e40285bu ^ (PHYS(addr) * 17u);
}

static volatile uint32_t *uncached_word(uintptr_t addr)
{
    return (void *)(addr | 0x20000000u);
}

static void seed_slots(void)
{
    for (unsigned i = 0; i < 3; ++i) {
        const uintptr_t start = slots[i] - 16;
        data_cache_hit_writeback_invalidate((void *)start, 48);
        for (unsigned j = 0; j < 12; ++j)
            *uncached_word(start + j * 4) = seed(start + j * 4);
    }
    __asm__ volatile("sync" ::: "memory");
}

static bool slots_valid(const struct row *r)
{
    const struct trace *s = &r->trace;
    const uint32_t victim = r->dirty ? PDF_DIRTY : seed(PDF_VICTIM);
    bool valid = s->done == 1 && s->marker == 7 &&
                 s->old[0] == seed(PDF_DEMAND) && s->old[1] == victim;
    for (unsigned i = 0; i < 3; ++i)
        valid &= s->primes[i] == seed(primes[i]);
    for (unsigned i = 0; i < 3; ++i) {
        const uintptr_t addr = slots[i];
        for (unsigned j = 0; j < 12; ++j) {
            const uintptr_t at = addr - 16 + j * 4;
            uint32_t expected = seed(at);
            if ((i == 0 && j == 4) || (i == 2 && r->posted && (j == 4 || j == 6)))
                expected = PDF_STORED;
            if (i == 1 && j == 4)
                expected = victim;
            valid &= *uncached_word(at) == expected;
        }
    }
    return valid;
}

static uint32_t tag(uintptr_t addr, unsigned state)
{
    return ((PHYS(addr) & ~0xfffu) >> 4) | state;
}

static bool tags_valid(const struct row *r)
{
    const struct trace *s = &r->trace;
    const uint32_t targets[3] = {PDF_FIRST, PDF_FIRST + 32, PDF_FINAL};
    const bool cold[3] = {r->pair != 0, r->pair == 1, r->final_cold};
    bool valid = true;
    for (unsigned i = 0; i < 3; ++i) {
        valid &= cold[i] ? !(s->pre[i] & 0xc0) :
                 (s->pre[i] & 0xffffffc0u) == tag(targets[i], 0x80);
        valid &= (s->post[i] & 0xffffffc0u) == tag(targets[i], 0x80);
    }
    return valid &&
           (s->pre[3] & 0xffffffc0u) == tag(r->dirty ? PDF_VICTIM : PDF_DEMAND, 0xc0) &&
           (s->post[3] & 0xffffffc0u) == tag(PDF_DEMAND, 0xc0);
}

static unsigned check(struct row *r)
{
    const struct trace *s = &r->trace;
    const uint32_t age = s->counts[2] - s->edge[1];
    const uint32_t slot = s->slot - s->counts[2];
    const uint32_t half = s->counts[1] - s->counts[0] - 1;
    const uint32_t residue = (2 * ((s->counts[2] - s->origin) % 3) + half) % 6;
    unsigned flags = 0;
    if (!s->done)
        return BAD_ANCHOR;
    if (!(s->edge[1] - s->edge[0]) || s->edge[1] - s->edge[0] > 96 ||
        s->gate != s->edge[1] + r->lead || age < r->lead || age > r->lead + 64 ||
        (s->ri_close & (ENABLE | BANK)) != (ENABLE | BANK) || ((r->ri_before ^ s->ri_close) & ~BANK) ||
        s->counts[5] - s->edge[0] >= 1600)
        flags |= BAD_ANCHOR;
    if (!accu_count_phase_cycles(s->counts, &r->cycles) || half > 1 || residue != r->phase ||
        slot > s->counts[3] - s->counts[2] || r->cycles > 512)
        flags |= BAD_COUNT;
    if (!tags_valid(r))
        flags |= BAD_TAG;
    if (!slots_valid(r))
        flags |= BAD_DATA;
    return flags;
}

static void capture(struct accu_result *result)
{
    (void)result;
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof p->rows[0]);
}

static void measure(struct row *r, unsigned visit, unsigned lead, unsigned phase, unsigned cell)
{
    *r = (struct row){.visit = visit, .lead = lead, .phase = phase, .pair = cell % PAIRS,
                      .final_cold = cell / PAIRS % 2, .dirty = cell / (PAIRS * 2) % 2,
                      .posted = cell / (PAIRS * 4)};
    void *const issue = (void *)(PDF_CODE + ((uintptr_t)pdf_store_slots - (uintptr_t)pdf_runner));
    accu_install_code(issue, r->posted ? pdf_posted_pair : nop_pair, sizeof nop_pair);
    seed_slots();
    LIVE = (struct trace){.origin = PACKET.origin};
    r->ri_before = *refresh;
    typedef void (*runner)(struct trace *, unsigned, unsigned, unsigned);
    const unsigned mode = r->pair | r->final_cold * PDF_FINAL_COLD | r->dirty * PDF_VICTIM_DIRTY;
    ((runner)PDF_CODE)(&LIVE, mode, lead, phase);
    r->trace = LIVE;
    r->flags = check(r);
}

static void score_interaction(struct accu_result *result, struct packet *p,
                              unsigned first, bool reverse, const unsigned cells[4])
{
    uint32_t youngest = 0, oldest = UINT32_MAX;
    int cycles[4];
    for (unsigned i = 0; i < 4; ++i) {
        const struct row *const r = &p->rows[first + (reverse ? CELLS - 1 - cells[i] : cells[i])];
        const struct trace *const s = &r->trace;
        const uint32_t lo = s->counts[2] - s->edge[1], hi = s->counts[2] - s->edge[0];
        youngest = lo > youngest ? lo : youngest;
        oldest = hi < oldest ? hi : oldest;
        cycles[i] = r->cycles;
    }
    if (youngest > oldest)
        p->flags |= BAD_COHORT;
    else
        accu_timing_check(result, (cycles[3] - cycles[2]) - (cycles[1] - cycles[0]), 21, 27);
}

static void score(struct accu_result *result, struct packet *p)
{
    /* Posted x dirty x final-cold x first-pair. The hot path is thirteen
       instructions. The reciprocal boots resolve up to two CPU clocks
       of phase variation on the RDRAM paths. */
    static const uint8_t whole[2][2][2][PAIRS] = {
        {{{13, 106, 63}, {64, 157, 113}}, {{58, 151, 108}, {133, 226, 182}}},
        {{{13, 130, 87}, {83, 181, 137}}, {{79, 175, 132}, {154, 250, 206}}},
    };
    static const unsigned posted_by_entry[] = {0, 12, 1, 13};
    static const unsigned dirty_by_final[] = {1, 7, 4, 10};
    static const unsigned posted_dirty_by_final[] = {13, 19, 16, 22};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        const int clocks = whole[r->posted][r->dirty][r->final_cold][r->pair];
        const int slop = clocks == 13 ? 0 : 2;
        accu_timing_check(result, r->cycles, clocks - slop, clocks + slop);
        accu_timing_check(result, r->trace.counts[3] - r->trace.slot, 1, 1);
    }
    for (unsigned i = 0; i < p->count; i += CELLS) {
        const bool reverse = p->rows[i].visit;
        score_interaction(result, p, i, reverse, posted_by_entry);
        score_interaction(result, p, i, reverse, dirty_by_final);
        score_interaction(result, p, i, reverse, posted_dirty_by_final);
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || !accu_expansion_workspace(PHYS(PDF_SINK) - 16, 48)) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(capture);
    const unsigned argument = accu_test_argument();
    const unsigned leads = argument ? LEADS : 1;
    const unsigned phases = argument ? FULL_PHASES : COMPACT_PHASES;
    const unsigned cells = leads * phases * CELLS;
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 2, .argument = argument, .stride = sizeof(struct row),
        .expected = VISITS * cells, .runner = PDF_CODE,
        .slots = PDF_CODE + ((uintptr_t)pdf_store_slots - (uintptr_t)pdf_runner),
        .first = PDF_FIRST + 24, .follower = PDF_FIRST + 32, .destination = PDF_FINAL,
        .stamp = PDF_FINAL + ((uintptr_t)pdf_destination_count - (uintptr_t)pdf_final),
        .demand = PDF_DEMAND, .victim = PDF_VICTIM, .sink = PDF_SINK,
        .primes = {PDF_PRIME_POST, PDF_PRIME_FIRST, PDF_PRIME_FINAL},
        .initial_ri = *refresh, .origin = TICKS_READ(), .elapsed = TICKS_READ(),
    };
    if (accu_refresh_devices_busy() || !(p->initial_ri & ENABLE)) {
        p->flags = BAD_SETUP;
        goto done;
    }
    vi[0] = 0;
    vi[5] = 0x03e52239;
    vi[6] = 525;
    vi[7] = SHORT_H;
    vi[8] = 0x0c150c15;
    if (!accu_probe_quiet_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    p->control = vi[0];
    p->hstart = vi[9];
    p->vstart = vi[10];
    p->hsync = vi[7];
    p->vsync = vi[6];
    p->leap = vi[8];
    const size_t bytes = (uintptr_t)pdf_runner_end - (uintptr_t)pdf_runner;
    if (bytes > PDF_LIMIT || p->control || p->hstart || p->vstart != EMPTY || p->hsync != SHORT_H) {
        p->flags = BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)PDF_CODE, pdf_runner, bytes);
    accu_install_code((void *)PDF_FIRST, pdf_first, 64);
    accu_install_code((void *)PDF_FINAL, pdf_final, 32);
    for (unsigned i = 0; i < 3; ++i) {
        data_cache_hit_writeback_invalidate(CachedAddr((void *)(uintptr_t)primes[i]), 4);
        *uncached_word(primes[i]) = seed(primes[i]);
    }
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ (argument == 2);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            const unsigned phase = cell / CELLS % phases;
            struct row *const r = &p->rows[p->count++];
            measure(r, visit, anchors[cell / (phases * CELLS)], phase * (argument ? 1 : 3), cell % CELLS);
            p->flags |= r->flags;
            if (r->flags & BAD_ANCHOR)
                goto done;
        }
    }
done:
    p->final_ri = *refresh;
    if (((p->initial_ri ^ p->final_ri) & ~BANK) || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        score(result, p);
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Both BANK ages"},
    {2, 2, 1, "Both BANK ages, reverse first"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2519 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_posted_double_refill_tests) = {
    {ID, "cpu.posted-before-two-refills (CPU clocks)", test, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2519},
    {0},
};
