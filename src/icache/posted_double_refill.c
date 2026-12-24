#include "cpu/count_phase.h"
#include "posted_double_refill_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2519, MAGIC = 0x50444631, /* PDF1 */
    VISITS = 2, LEADS = 2, FULL_PHASES = 6, COMPACT_PHASES = 2, COMPACT_LEGACY_PHASES = 3,
    PAIRS = 3, CELLS = 2 * 2 * PAIRS * 2,
    HIT = 0, DIRTY = 1, CLEAN = 2, STATES = 3,
    TURN_PAIR = PAIRS + 1, TURN_PRIMES = 3, TURN_BANKS = 2, TURN_ARMS = 2 * STATES,
    TURN_PLANS = TURN_BANKS * TURN_PRIMES, TURN_CELLS = TURN_PLANS * TURN_ARMS,
    TURN_DELAY = 6,
    DISTANCE = 8, DISTANCE_REVERSE = 9, DISTANCE_VERSION = 5, LEGACY_ENTRY_VERSION = 6,
    DEVICE = 10, DEVICE_VERSION = 6, DEVICE_PLACEMENTS = 2,
    DEVICE_ARMS = 2 * 2 * STATES, DEVICE_COHORT = DEVICE_PLACEMENTS * DEVICE_ARMS,
    DISTANCE_CELLS = 2 * PAIRS,
    EMPTY = 0x03ff0000, SHORT_H = 2047, ENABLE = 1u << 17, BANK = 1u << 16,
    TAGS = 4, BAD_SETUP = 1, BAD_ANCHOR = 2, BAD_TAG = 4, BAD_DATA = 8, BAD_COUNT = 16,
    BAD_COHORT = 32,
};
static const uint8_t gaps[] = {0, 4, 8, 12, 16, 24, 32};
static const uint8_t distances[] = {2, 3, 5, 9, 13, 17, 21, 25, 33, PDF_DISTANCE_MAX};
static const uint8_t dirty_distances[] = {2, 5, PDF_DISTANCE_MAX};
enum {
    GAP_COUNT = sizeof gaps / sizeof *gaps,
    GAP_PLANS = 1 + 2 * GAP_COUNT,
    GAP_CELLS = STATES * GAP_PLANS,
    DISTANCE_COUNT = sizeof distances / sizeof *distances,
    DISTANCE_COHORT = FULL_PHASES * DISTANCE_CELLS,
    DISTANCE_HIT_ROWS = LEADS * DISTANCE_COUNT * DISTANCE_COHORT,
    DISTANCE_ROWS = DISTANCE_HIT_ROWS + (sizeof dirty_distances / sizeof *dirty_distances) * DISTANCE_COHORT,
    MAX_ROWS = VISITS * DISTANCE_ROWS,
};

struct trace {
    uint32_t origin, counts[6], slot, edge[2], gate, ri_close;
    uint32_t pre[TAGS], post[TAGS], primes[3], marker, old[2], done;
};
struct row {
    uint32_t visit, lead, phase, pair, final_cold, state, posted, flags, cycles, ri_before;
    struct trace trace;
    union { uint32_t gap, turn; };
};
struct packet {
    uint32_t magic, version, argument, count, expected, stride, flags;
    uint32_t runner, slots, first, follower, destination, stamp, demand, victim, sink;
    uint32_t primes[3], initial_ri, final_ri, control, hstart, vstart, hsync, vsync, leap;
    uint32_t origin, elapsed;
    uint32_t gap_open, gap_slots;
    uint32_t turn_open, turn_slots, turn_far, turn_far_prime, turn_row_prime;
    struct row rows[MAX_ROWS];
    uint32_t entry_count[MAX_ROWS];
};

#define LIVE (*(struct trace *)(uintptr_t)PDF_LIVE)
#define LIVE_ENTRY (*(uint32_t *)(uintptr_t)(PDF_LIVE + PDF_ENTRY_COUNT))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define PHYS(address) ((address) & 0x1fffffffu)

_Static_assert(sizeof(struct trace) == PDF_LIVE_BYTES && offsetof(struct trace, counts) == PDF_COUNTS &&
               offsetof(struct trace, post) == PDF_POST_TAGS && offsetof(struct trace, done) == PDF_DONE &&
               sizeof(struct row) == 152 && offsetof(struct packet, rows) == 144 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "PDF1 trace and packet ABI");
_Static_assert(MAX_ROWS >= VISITS * LEADS * FULL_PHASES * GAP_CELLS &&
               MAX_ROWS >= VISITS * LEADS * FULL_PHASES * TURN_CELLS &&
               MAX_ROWS >= VISITS * FULL_PHASES * 2 * TURN_CELLS,
               "PDF1 original profiles fit the packet");
_Static_assert(VISITS * FULL_PHASES * DEVICE_COHORT <= MAX_ROWS &&
               PDF_LIVE + PDF_DEVICE_PRIME + 4 <= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET &&
               PDF_SIBLING_FINAL >= ACCU_ORIGINAL_OPAQUE_BASE &&
               (PDF_SIBLING_FINAL & 0x3fff) == (PDF_FINAL & 0x3fff) &&
               (PDF_SIBLING_VICTIM & 0x1fff) == (PDF_DEMAND & 0x1fff) &&
               PDF_SIBLING_FINAL + 32 <= (PDF_SIBLING_PRIME & ~0x20000000u) - 4 &&
               (PDF_SIBLING_PRIME & ~0x20000000u) + 8 <= PDF_SIBLING_VICTIM - 16 &&
               PDF_SIBLING_VICTIM + 32 <= ACCU_ORIGINAL_OPAQUE_BASE + ACCU_ORIGINAL_OPAQUE_BYTES &&
               ((PDF_SIBLING_FINAL ^ PDF_DEMAND) >> 21) == 0 &&
               ((PDF_SIBLING_FINAL ^ PDF_DEMAND) >> 20) != 0 &&
               ((PDF_SIBLING_FINAL ^ PDF_SIBLING_VICTIM) >> 20) == 0 &&
               ((PDF_SIBLING_FINAL ^ PDF_SIBLING_VICTIM) >> 11) != 0 &&
               ((PHYS(PDF_SIBLING_PRIME) ^ PHYS(PDF_SIBLING_VICTIM)) >> 11) != 0 &&
               ((PHYS(PDF_SIBLING_PRIME) ^ PHYS(PDF_SIBLING_FINAL)) >> 11) != 0 &&
               (PDF_DEVICE_OFFSET & 0xfffff) == 0 &&
               ((PDF_SIBLING_FINAL + PDF_DEVICE_OFFSET) >> 21) != (PDF_DEMAND >> 21) &&
               ((PDF_SIBLING_FINAL + PDF_DEVICE_OFFSET) >> 21) != (PDF_SINK >> 21) &&
               (PDF_SIBLING_FINAL >> 21) != (PDF_SINK >> 21) &&
               ((PHYS(PDF_PRIME_POST) ^ PHYS(PDF_SINK)) >> 21) == 0,
               "PDF1 device placements preserve cache indices and use disjoint owned storage");
_Static_assert(PDF_CODE >= ACCU_SCRATCH_BASE && PDF_CODE + PDF_LIMIT <= PDF_LIVE &&
               PDF_LIVE + PDF_ENTRY_COUNT + sizeof(uint32_t) <= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET &&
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
_Static_assert((PDF_TURN_FAR & 0x3fff) == (PDF_FINAL & 0x3fff) &&
               PHYS(PDF_TURN_FAR) >= ACCU_EXPANSION_FIXTURE_BASE &&
               PHYS(PDF_TURN_FAR_PRIME) + 32 < ACCU_BASE_RAM_BYTES &&
               ((PDF_TURN_FAR ^ PDF_TURN_FAR_PRIME) & 0x1ff00000) == 0 &&
               ((PDF_TURN_FAR ^ PDF_TURN_FAR_PRIME) & 0x1ffff800) != 0 &&
               ((PDF_VICTIM ^ PDF_TURN_ROW_PRIME) & 0x1ffff800) == 0 &&
               PHYS(PDF_TURN_ROW_PRIME) + 16 <= PHYS(PDF_VICTIM) - 16,
               "PDF1 turn keeps the final cache index and isolates the prime from the victim");

extern const uint32_t pdf_runner[], pdf_runner_end[], pdf_store_slots[], pdf_posted_pair[];
extern const uint32_t pdf_first[], pdf_final[], pdf_destination_count[];
extern const uint32_t pdf_gap_runner[], pdf_gap_runner_end[], pdf_gap_open[], pdf_gap_store_slots[], pdf_gap_final[];
extern const uint32_t pdf_turn_runner[], pdf_turn_runner_end[], pdf_turn_open[], pdf_turn_store_slots[], pdf_turn_final[];
extern const uint32_t pdf_distance_runner[], pdf_distance_runner_end[], pdf_distance_open[];
extern const uint32_t pdf_distance_store_slots[], pdf_distance_first[], pdf_distance_final[];
extern const uint32_t pdf_device_runner[], pdf_device_runner_end[], pdf_device_open[];
extern const uint32_t pdf_device_store_slots[], pdf_device_final[], pdf_device_destination_count[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const refresh = (void *)0xa4700010u;
static const unsigned anchors[LEADS] = {384, 1024};
static const uint32_t primes[3] = {PDF_PRIME_POST, PDF_PRIME_FIRST, PDF_PRIME_FINAL};
static const uint32_t nop_pair[2] = {0, 0};

static bool gap_row(const struct row *r)
{
    return r->pair == PAIRS;
}

static unsigned turn_prime(const struct row *r)
{
    return r->turn % TURN_PRIMES;
}

static bool turn_far(const struct row *r)
{
    return (r->turn / TURN_PRIMES) % TURN_BANKS;
}

static unsigned device_offset(const struct row *r)
{
    return r->turn * PDF_DEVICE_OFFSET;
}

static uint32_t victim_address(const struct row *r)
{
    return PACKET.argument == DEVICE ? PDF_SIBLING_VICTIM + device_offset(r) : PDF_VICTIM;
}

static uint32_t seed(uintptr_t addr)
{
    return 0x3e40285bu ^ (PHYS(addr) * 17u);
}

static volatile uint32_t *uncached_word(uintptr_t addr)
{
    return (void *)(addr | 0x20000000u);
}

static void seed_slots(uint32_t victim)
{
    const uint32_t slots[] = {PDF_DEMAND, victim, PDF_SINK};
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
    const uint32_t address = victim_address(r);
    const uint32_t slots[] = {PDF_DEMAND, address, PDF_SINK};
    const uint32_t victim = r->state == DIRTY ? PDF_DIRTY : seed(address);
    const unsigned marker = PACKET.version == DISTANCE_VERSION ? 5 : 7;
    bool valid = s->done == 1 && s->marker == marker &&
                 s->old[0] == seed(PDF_DEMAND) && s->old[1] == victim;
    const bool first_post = r->posted && (!gap_row(r) || r->posted == 2);
    if (PACKET.argument == DEVICE) {
        const uint32_t prime = PDF_SIBLING_PRIME + device_offset(r);
        valid &= s->primes[0] == seed(PDF_PRIME_POST) && s->primes[1] == seed(PDF_PRIME_FIRST) &&
                 s->primes[2] == seed(prime);
        for (int offset = -4; offset <= 4; offset += 4)
            valid &= *uncached_word(prime + offset) == seed(prime + offset);
    } else if (r->pair == TURN_PAIR) {
        const unsigned prime = turn_prime(r);
        const uint32_t displaced = prime == 2 ? PDF_TURN_WORD : seed(PDF_PRIME_FINAL);
        valid &= s->primes[0] == seed(PDF_PRIME_FIRST) &&
                 s->primes[1] == seed(PDF_TURN_FAR_PRIME) &&
                 s->primes[2] == (prime ? displaced : seed(PDF_TURN_ROW_PRIME));
        valid &= *uncached_word(PDF_PRIME_FINAL) == displaced &&
                 *uncached_word(PDF_PRIME_FINAL - 4) == seed(PDF_PRIME_FINAL - 4) &&
                 *uncached_word(PDF_PRIME_FINAL + 4) == seed(PDF_PRIME_FINAL + 4) &&
                 *uncached_word(PDF_TURN_ROW_PRIME) == seed(PDF_TURN_ROW_PRIME);
    } else {
        for (unsigned i = 0; i < 3; ++i)
            valid &= s->primes[i] == seed(primes[i]);
    }

    for (unsigned i = 0; i < 3; ++i) {
        const uintptr_t addr = slots[i];
        for (unsigned j = 0; j < 12; ++j) {
            const uintptr_t at = addr - 16 + j * 4;
            uint32_t expected = seed(at);
            if ((i == 0 && j == 4) || (i == 2 && ((first_post && j == 4) || (r->posted && j == 6))))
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
    const bool turn = r->pair == TURN_PAIR;
    const uint32_t final = PACKET.argument == DEVICE ? PDF_SIBLING_FINAL + device_offset(r) :
                           turn && turn_far(r) ? PDF_TURN_FAR : PDF_FINAL;
    const uint32_t targets[3] = {PDF_FIRST, PDF_FIRST + 32, final};
    const bool cold[3] = {!gap_row(r) && r->pair != 0, r->pair == 1 || turn, r->final_cold};
    bool valid = true;
    for (unsigned i = 0; i < 3; ++i) {
        valid &= cold[i] ? !(s->pre[i] & 0xc0) :
                 (s->pre[i] & 0xffffffc0u) == tag(targets[i], 0x80);
        valid &= (s->post[i] & 0xffffffc0u) == tag(targets[i], 0x80);
    }
    return valid &&
           (s->pre[3] & 0xffffffc0u) == tag(r->state == HIT ? PDF_DEMAND : victim_address(r), 0xc0) &&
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
    size_t size = offsetof(struct packet, rows) + p->count * sizeof p->rows[0];
    /* Version 6 carries entry stamps for the legacy selections only. */
    const bool legacy_entry = p->version == LEGACY_ENTRY_VERSION && p->argument < 3;
    if (p->version == DISTANCE_VERSION || legacy_entry) {
        const unsigned legacy = VISITS * CELLS * (p->argument ? LEADS * FULL_PHASES : COMPACT_LEGACY_PHASES);
        const unsigned count = legacy_entry && p->count > legacy ? legacy : p->count;
        const size_t stamps = count * sizeof p->entry_count[0];
        memmove((uint8_t *)p + size, p->entry_count, stamps);
        size += stamps;
    }
    accu_probe_capture(ID, p, size);
}

static void measure(struct row *r)
{
    seed_slots(victim_address(r));
    LIVE = (struct trace){.origin = PACKET.origin};
    r->ri_before = *refresh;
    typedef void (*runner)(struct trace *, unsigned, unsigned, unsigned);
    unsigned pair = gap_row(r) ? 0 : r->pair;
    if (r->pair == TURN_PAIR)
        pair = 1 | (turn_far(r) ? PDF_TURN_REMOTE : 0) |
               (turn_prime(r) == 0 ? PDF_TURN_VICTIM_ROW : turn_prime(r) == 2 ? PDF_TURN_WRITE : 0);
    const unsigned mode = pair | r->final_cold * PDF_FINAL_COLD |
                          (r->state == DIRTY ? PDF_VICTIM_DIRTY : r->state == CLEAN ? PDF_VICTIM_CLEAN : 0);
    ((runner)PDF_CODE)(&LIVE, mode, r->lead, r->phase);
    r->trace = LIVE;
    r->flags = check(r);
}

static void measure_device(struct row *r, unsigned visit, unsigned phase, unsigned cell)
{
    *r = (struct row){.visit = visit, .lead = anchors[0], .phase = phase, .pair = 1,
                      .state = cell % STATES, .final_cold = cell / STATES % 2,
                      .posted = cell / (2 * STATES) % 2, .turn = cell / DEVICE_ARMS};
    const uint32_t final = PDF_SIBLING_FINAL + device_offset(r);
    const uint32_t follower[8] = {
        0x08000000u | ((final >> 2) & 0x03ffffffu),
        pdf_first[9], /* mfc0 t3,Count in the redirect delay slot */
    };
    accu_install_code((void *)(PDF_FIRST + 32), follower, sizeof follower);
    accu_install_code((void *)(uintptr_t)PACKET.slots, r->posted ? pdf_posted_pair : nop_pair, sizeof nop_pair);
    *(uint32_t *)(uintptr_t)(PDF_LIVE + PDF_DEVICE_FINAL) = final;
    *(uint32_t *)(uintptr_t)(PDF_LIVE + PDF_DEVICE_VICTIM) = victim_address(r);
    *(uint32_t *)(uintptr_t)(PDF_LIVE + PDF_DEVICE_PRIME) = PDF_SIBLING_PRIME + device_offset(r);
    measure(r);
}

static void device_sweep(struct packet *p)
{
    const unsigned cells = FULL_PHASES * DEVICE_COHORT;
    p->slots = PDF_CODE + ((uintptr_t)pdf_device_store_slots - (uintptr_t)pdf_device_runner);
    p->turn_open = PDF_CODE + ((uintptr_t)pdf_device_open - (uintptr_t)pdf_device_runner);
    p->destination = PDF_SIBLING_FINAL;
    p->stamp = PDF_SIBLING_FINAL + ((uintptr_t)pdf_device_destination_count - (uintptr_t)pdf_device_final);
    p->victim = PDF_SIBLING_VICTIM;
    p->primes[2] = PDF_SIBLING_PRIME;
    p->turn_far = PDF_SIBLING_FINAL + PDF_DEVICE_OFFSET;
    p->turn_far_prime = PDF_SIBLING_PRIME + PDF_DEVICE_OFFSET;
    p->turn_slots = p->slots;
    p->turn_row_prime = 0;
    accu_install_code((void *)PDF_CODE, pdf_device_runner, (uintptr_t)pdf_device_runner_end - (uintptr_t)pdf_device_runner);
    for (unsigned device = 0; device < DEVICE_PLACEMENTS; ++device) {
        const unsigned offset = device * PDF_DEVICE_OFFSET;
        const uint32_t prime = PDF_SIBLING_PRIME + offset;
        accu_install_code((void *)(uintptr_t)(PDF_SIBLING_FINAL + offset), pdf_device_final, 32);
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(prime - 0x20000000u - 4), 12);
        for (int guard = -4; guard <= 4; guard += 4)
            *uncached_word(prime + guard) = seed(prime + guard);
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            struct row *const r = &p->rows[p->count++];
            measure_device(r, visit, cell / DEVICE_COHORT, cell % DEVICE_COHORT);
            p->flags |= r->flags;
            if (r->flags & BAD_ANCHOR)
                return;
        }
}

static void install_turn(void)
{
    const size_t bytes = (uintptr_t)pdf_turn_runner_end - (uintptr_t)pdf_turn_runner;
    accu_install_code((void *)PDF_CODE, pdf_turn_runner, bytes);
    accu_install_code((void *)PDF_FINAL, pdf_turn_final, 32);
    accu_install_code((void *)PDF_TURN_FAR, pdf_turn_final, 32);
    const uint32_t addresses[] = {PDF_TURN_ROW_PRIME, PDF_TURN_FAR_PRIME, PDF_PRIME_FINAL - 4, PDF_PRIME_FINAL + 4};
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        data_cache_hit_writeback_invalidate(CachedAddr((void *)(uintptr_t)addresses[i]), 4);
        *uncached_word(addresses[i]) = seed(addresses[i]);
    }
}

static void measure_turn(struct row *r, unsigned visit, unsigned lead, unsigned phase, unsigned cell)
{
    *r = (struct row){.visit = visit, .lead = lead, .phase = phase, .pair = TURN_PAIR,
                      .state = cell % STATES, .final_cold = cell / STATES % 2, .turn = cell / TURN_ARMS};
    const uint32_t target = turn_far(r) ? PDF_TURN_FAR : PDF_FINAL;
    const unsigned delay = r->turn >= TURN_PLANS ? TURN_DELAY : 0;
    uint32_t follower[8] = {0};
    /* The optional ALU slots, redirect and MFC0 fit in the one cold
       follower line. No new instruction line enters the timed path. */
    for (unsigned i = 0; i < delay; ++i)
        follower[i] = 0x00000021u; /* addu zero,zero,zero */
    follower[delay] = 0x08000000u | ((target >> 2) & 0x03ffffffu);
    follower[delay + 1] = pdf_first[9]; /* mfc0 t3,Count */
    accu_install_code((void *)(PDF_FIRST + 32), follower, sizeof follower);
    *uncached_word(PDF_PRIME_FINAL) = seed(PDF_PRIME_FINAL);
    measure(r);
}

static void measure_legacy(struct row *r, unsigned visit, unsigned lead, unsigned phase, unsigned cell)
{
    *r = (struct row){.visit = visit, .lead = lead, .phase = phase, .pair = cell % PAIRS,
                      .final_cold = cell / PAIRS % 2, .state = cell / (PAIRS * 2) % 2,
                      .posted = cell / (PAIRS * 4)};
    accu_install_code((void *)(uintptr_t)PACKET.slots, r->posted ? pdf_posted_pair : nop_pair, sizeof nop_pair);
    LIVE_ENTRY = 0;
    measure(r);
    PACKET.entry_count[r - PACKET.rows] = LIVE_ENTRY;
    if (!(r->flags & BAD_ANCHOR) &&
        LIVE_ENTRY - r->trace.counts[2] >= r->trace.slot - r->trace.counts[2])
        r->flags |= BAD_COUNT;
}

static void measure_gap(struct row *r, unsigned visit, unsigned lead, unsigned phase, unsigned cell)
{
    const unsigned plan = cell / STATES;
    *r = (struct row){.visit = visit, .lead = lead, .phase = phase, .pair = PAIRS, .state = cell % STATES,
                      .posted = plan ? 1 + (plan - 1) % 2 : 0,
                      .gap = plan ? gaps[(plan - 1) / 2] : 0};
    uint32_t window[PDF_GAP_MAX + 2] = {0};
    const unsigned first = PDF_GAP_MAX - r->gap;
    if (r->posted)
        window[first + 1] = pdf_posted_pair[1];

    if (r->posted == 2)
        window[first] = pdf_posted_pair[0];
    accu_install_code((void *)(uintptr_t)(PACKET.gap_slots - 4 * PDF_GAP_MAX), window, sizeof window);
    measure(r);
}

static void measure_distance(struct row *r, unsigned visit, unsigned cell)
{
    const bool dirty = cell >= DISTANCE_HIT_ROWS;
    if (dirty)
        cell -= DISTANCE_HIT_ROWS;
    const unsigned index = cell / DISTANCE_COHORT;
    const unsigned distance = dirty ? dirty_distances[index] : distances[index % DISTANCE_COUNT];
    *r = (struct row){.visit = visit, .lead = anchors[dirty ? 0 : index / DISTANCE_COUNT],
                      .phase = cell / DISTANCE_CELLS % FULL_PHASES, .pair = cell % PAIRS,
                      .state = dirty ? DIRTY : HIT, .final_cold = dirty, .gap = distance,
                      .posted = cell / PAIRS % 2};
    uint32_t window[PDF_DISTANCE_MAX] = {0};
    /* The original spacing has five hot instructions. At distance two,
       only the redirect and its delay slot follow the second SW. The
       fixed image executes identical slot PCs with or without stores. */
    if (r->posted)
        memcpy(window + PDF_DISTANCE_MAX - distance, pdf_posted_pair, sizeof nop_pair);
    accu_install_code((void *)(uintptr_t)(PACKET.slots - 4 * (PDF_DISTANCE_MAX - 2)), window, sizeof window);
    LIVE_ENTRY = 0;
    measure(r);
    const uint32_t entry = LIVE_ENTRY;
    PACKET.entry_count[r - PACKET.rows] = entry;
    if (!(r->flags & BAD_ANCHOR) &&
        entry - r->trace.counts[2] >= r->trace.slot - r->trace.counts[2])
        r->flags |= BAD_COUNT;
}

static unsigned distance_hit_cycles(const struct row *r)
{
    if (!r->pair)
        return 75;

    /* The cold-entry states differ by 43 clocks. The posted path falls
       by one clock per added hot slot until it reaches the NOP floor.
       The DPC origin identifies the phase of the three-clock variation. */
    const unsigned residue = r->phase % 3;
    unsigned cycles = 125 + (residue != 2);
    if (r->posted) {
        const unsigned posted = 153 - r->gap + (residue != (r->gap + 1) % 3);
        if (cycles < posted)
            cycles = posted;
    }
    return cycles + (r->pair == 1 ? 43 : 0);
}

static unsigned distance_dirty_cycles(const struct row *r)
{
    const unsigned residue = r->phase % 3;
    const bool near_post = r->posted && r->gap != PDF_DISTANCE_MAX;
    /* At the selected dirty spacings the first checkpoint uses the
       hit case. The dirty allocation and final miss contribute here. */
    if (!r->pair)
        return 119 + (residue == 2) + (near_post ? 26 - r->gap : 0);
    if (r->pair == 1)
        return 119 + (residue != (near_post ? 1 : 0));
    return 119;
}

static void score_distance(struct accu_result *result, struct packet *p)
{
    for (unsigned base = 0; base < p->count; base += DISTANCE_CELLS) {
        uint32_t youngest = 0, oldest = UINT32_MAX;
        for (unsigned i = 0; i < DISTANCE_CELLS; ++i) {
            const struct row *const r = &p->rows[base + i];
            const struct trace *const t = &r->trace;
            const uint32_t lo = t->counts[2] - t->edge[1], hi = t->counts[2] - t->edge[0];
            youngest = lo > youngest ? lo : youngest;
            oldest = hi < oldest ? hi : oldest;

            const unsigned hit = distance_hit_cycles(r);
            const unsigned cycles = hit + (r->state == DIRTY ? distance_dirty_cycles(r) : 0);
            /* Five CPU instructions separate the entry and destination
               Count reads on the hit path. Project the entry onto the
               observed Count half before scoring its lower endpoint. */
            const unsigned entry = hit - 5;
            const unsigned expected = entry - ((r->phase + entry) & 1);
            const unsigned half = t->counts[1] - t->counts[0] - 1;
            const unsigned measured = 2 * (p->entry_count[base + i] - t->counts[2]) - half;
            accu_timing_check(result, measured, expected, expected);
            accu_timing_check(result, r->cycles, cycles, cycles);
            accu_timing_check(result, t->counts[3] - t->slot, 1, 1);
        }
        if (youngest > oldest)
            p->flags |= BAD_COHORT;
    }
}

static unsigned legacy_entry_cycles(const struct row *r)
{
    if (!r->pair)
        return 8;
    const unsigned phase = r->phase % 3;
    const unsigned first = r->posted ? 82 - (phase == 2) : 59 - (phase == 1);
    return first + (r->pair == 1 ? 43 : 0);
}

static unsigned legacy_cycles(const struct row *r)
{
    /* Both BANK ages and both Count halves resolve these totals by
       CPU/RCP residue. A cold final fetch can change the redirect stamp
       itself. Keep that dependency when scoring the redirect. */
    static const uint8_t whole[2][2][2][PAIRS][3] = {
        {
            {{{13, 13, 13}, {107, 106, 107}, {64, 63, 64}},
             {{63, 64, 64}, {158, 157, 157}, {114, 113, 115}}},
            {{{58, 58, 57}, {152, 151, 152}, {109, 108, 108}},
             {{132, 133, 132}, {227, 226, 226}, {183, 182, 183}}},
        },
        {
            {{{13, 13, 13}, {130, 130, 129}, {87, 87, 86}},
             {{83, 83, 82}, {180, 181, 180}, {138, 137, 136}}},
            {{{79, 79, 78}, {175, 175, 174}, {131, 132, 131}},
             {{153, 154, 153}, {249, 250, 249}, {206, 206, 205}}},
        },
    };
    return whole[r->posted][r->state][r->final_cold][r->pair][r->phase % 3];
}

static void score_projected(struct accu_result *result, const struct row *r,
                            uint32_t stamp, unsigned clocks)
{
    /* A Count read occupies its original instruction slot. Its lower
       endpoint is fixed by the independently verified opening half.
       The reciprocal half covers the adjacent CPU clock. */
    const unsigned half = r->trace.counts[1] - r->trace.counts[0] - 1;
    const unsigned expected = clocks - ((clocks + half) & 1);
    const unsigned observed = 2 * (stamp - r->trace.counts[2]) - half;
    accu_timing_check(result, observed, expected, expected);
}

/* Recover the same four cases from either issue order. Each BANK transition lies
 * between two reads, so intersect the four possible launch ages before comparing
 * costs. */
static void score_interaction(struct accu_result *result, struct packet *p,
                              unsigned first, bool reverse, const unsigned cells[4])
{
    uint32_t youngest = 0, oldest = UINT32_MAX;
    int cycles[4], expected[4];
    for (unsigned i = 0; i < 4; ++i) {
        const struct row *const r = &p->rows[first + (reverse ? CELLS - 1 - cells[i] : cells[i])];
        const struct trace *const s = &r->trace;
        const uint32_t lo = s->counts[2] - s->edge[1], hi = s->counts[2] - s->edge[0];
        youngest = lo > youngest ? lo : youngest;
        oldest = hi < oldest ? hi : oldest;
        cycles[i] = r->cycles;
        expected[i] = legacy_cycles(r);
    }

    if (youngest > oldest)
        p->flags |= BAD_COHORT;
    else {
        const int interaction = (expected[3] - expected[2]) - (expected[1] - expected[0]);
        accu_timing_check(result, (cycles[3] - cycles[2]) - (cycles[1] - cycles[0]), interaction, interaction);
    }
}

static void score(struct accu_result *result, struct packet *p, unsigned count)
{
    static const unsigned posted_by_entry[] = {0, 12, 1, 13};
    static const unsigned dirty_by_final[] = {1, 7, 4, 10};
    static const unsigned posted_dirty_by_final[] = {13, 19, 16, 22};
    for (unsigned i = 0; i < count; ++i) {
        const struct row *const r = &p->rows[i];

        const unsigned clocks = legacy_cycles(r);
        score_projected(result, r, p->entry_count[i], legacy_entry_cycles(r));
        score_projected(result, r, r->trace.slot, clocks - 2);
        accu_timing_check(result, r->cycles, clocks, clocks);
    }
    for (unsigned i = 0; i < count; i += CELLS) {
        const bool reverse = p->rows[i].visit;
        score_interaction(result, p, i, reverse, posted_by_entry);
        score_interaction(result, p, i, reverse, dirty_by_final);
        score_interaction(result, p, i, reverse, posted_dirty_by_final);
    }
}

static const struct row *gap_arm(const struct row *cohort, unsigned plan, unsigned state)
{
    const unsigned index = plan * STATES + state;
    return &cohort[cohort->visit ? GAP_CELLS - 1 - index : index];
}

static void score_gaps(struct accu_result *result, struct packet *p, unsigned first, unsigned end)
{
    /* Physical all-phase, reciprocal scout. Clean and dirty misses
       show the same excess at both BANK ages. */
    static const uint8_t excess[GAP_COUNT][2][2] = {
        {{5, 6}, {21, 21}}, {{1, 2}, {16, 18}}, {{0, 0}, {12, 14}},
        {{0, 0}, {9, 9}}, {{0, 0}, {4, 6}}, {{0, 0}, {0, 0}}, {{0, 0}, {0, 0}},
    };
    for (unsigned i = first; i < end; i += GAP_CELLS) {
        const struct row *const cohort = &p->rows[i];

        /* Each cache state has its own baseline at plan zero. Moving the gap can
         * hide part or all of the posted store cost. */
        const struct row *const bases[STATES] = {
            gap_arm(cohort, 0, HIT), gap_arm(cohort, 0, DIRTY), gap_arm(cohort, 0, CLEAN),
        };
        accu_timing_check(result, bases[HIT]->cycles, PDF_GAP_MAX + 13, PDF_GAP_MAX + 13);
        accu_timing_check(result, bases[CLEAN]->cycles, PDF_GAP_MAX + 57, PDF_GAP_MAX + 58);
        for (unsigned plan = 0; plan < GAP_PLANS; ++plan) {
            int lo = 0, hi = 0;
            if (plan) {
                lo = excess[(plan - 1) / 2][(plan - 1) % 2][0];
                hi = excess[(plan - 1) / 2][(plan - 1) % 2][1];
            }
            uint32_t youngest = 0, oldest = UINT32_MAX;
            for (unsigned state = 0; state < STATES; ++state) {
                const struct row *const base = bases[state], *const r = gap_arm(cohort, plan, state);
                const struct trace *const t = &r->trace, *const b = &base->trace;
                const uint32_t base_lo = b->counts[2] - b->edge[1], base_hi = b->counts[2] - b->edge[0];
                const uint32_t row_lo = t->counts[2] - t->edge[1], row_hi = t->counts[2] - t->edge[0];
                if (base_lo > youngest)
                    youngest = base_lo;
                if (row_lo > youngest)
                    youngest = row_lo;
                if (base_hi < oldest)
                    oldest = base_hi;
                if (row_hi < oldest)
                    oldest = row_hi;
                const int slot = (int)(t->slot - t->counts[2]) - (int)(b->slot - b->counts[2]);
                accu_timing_check(result, (int)r->cycles - (int)base->cycles,
                                  state == HIT ? 0 : lo, state == HIT ? 0 : hi);
                accu_timing_check(result, slot, state == HIT ? 0 : lo / 2, state == HIT ? 0 : (hi + 1) / 2);
                accu_timing_check(result, t->counts[3] - t->slot, 1, 1);
            }
            if (youngest > oldest)
                p->flags |= BAD_COHORT;
            const struct row *const dirty = gap_arm(cohort, plan, DIRTY), *const clean = gap_arm(cohort, plan, CLEAN);
            accu_timing_check(result, (int)dirty->cycles - (int)clean->cycles, 0, 0);
        }
    }
}

static const struct row *turn_arm(const struct row *cohort, unsigned cells, unsigned plan,
                                  unsigned state, bool cold)
{
    const unsigned index = plan * TURN_ARMS + cold * STATES + state;
    return &cohort[cohort->visit ? cells - 1 - index : index];
}

static void score_turn(struct accu_result *result, struct packet *p, unsigned first, unsigned cohort_cells)
{
    /* Cold dirty-minus-clean at both BANK ages, by destination
       region then by previous access in the victim region. */
    static const uint8_t dirty[TURN_BANKS][TURN_PRIMES][2] = {
        {{16, 17}, {24, 24}, {24, 24}},
        {{13, 14}, {21, 21}, {24, 24}},
    };
    for (unsigned i = first; i < p->count; i += cohort_cells) {
        const struct row *const cohort = &p->rows[i];
        uint32_t youngest = 0, oldest = UINT32_MAX;
        for (unsigned j = 0; j < cohort_cells; ++j) {
            const struct trace *const t = &cohort[j].trace;
            const uint32_t lo = t->counts[2] - t->edge[1], hi = t->counts[2] - t->edge[0];
            if (lo > youngest)
                youngest = lo;
            if (hi < oldest)
                oldest = hi;
            accu_timing_check(result, t->counts[3] - t->slot, 1, 1);
        }
        if (youngest > oldest)
            p->flags |= BAD_COHORT;
        for (unsigned plan = 0; plan < TURN_PLANS; ++plan) {
            const unsigned prime = plan % TURN_PRIMES, region = plan / TURN_PRIMES;
            const int prime_cost = prime == 2 && !region ? 3 : 0;
            const int hit_hot = turn_arm(cohort, cohort_cells, plan, HIT, false)->cycles;
            const int hit_cold = turn_arm(cohort, cohort_cells, plan, HIT, true)->cycles;
            const int clean_hot = turn_arm(cohort, cohort_cells, plan, CLEAN, false)->cycles;
            const int clean_cold = turn_arm(cohort, cohort_cells, plan, CLEAN, true)->cycles;
            const int dirty_hot = turn_arm(cohort, cohort_cells, plan, DIRTY, false)->cycles;
            const int dirty_cold = turn_arm(cohort, cohort_cells, plan, DIRTY, true)->cycles;
            accu_timing_check(result, hit_hot, 106, 107);
            accu_timing_check(result, clean_hot - hit_hot, 45, 45);
            accu_timing_check(result, hit_cold - hit_hot, 50 + prime_cost, 51 + prime_cost);
            accu_timing_check(result, clean_cold - hit_cold, 45, 45);
            accu_timing_check(result, dirty_hot - clean_hot, 0, 0);
            accu_timing_check(result, dirty_cold - clean_cold, dirty[region][prime][0], dirty[region][prime][1]);
            if (!region)
                for (unsigned state = 0; state < STATES; ++state) {
                    const int same = turn_arm(cohort, cohort_cells, plan, state, true)->cycles;
                    const int far = turn_arm(cohort, cohort_cells, plan + TURN_PRIMES, state, true)->cycles;
                    const int expected = state == DIRTY || prime == 2 ? 3 : 0;
                    accu_timing_check(result, same - far, expected, expected);
                }
            if (cohort_cells > TURN_CELLS)
                for (unsigned state = 0; state < STATES; ++state)
                    for (unsigned cold = 0; cold < 2; ++cold) {
                        const int base = turn_arm(cohort, cohort_cells, plan, state, cold)->cycles;
                        const int delayed = turn_arm(cohort, cohort_cells, plan + TURN_PLANS, state, cold)->cycles;
                        const int expected = cold && state == DIRTY ? 0 : TURN_DELAY;
                        accu_timing_check(result, delayed - base, expected, expected);
                    }
        }
    }
}

static void score_device(struct accu_result *result, struct packet *p)
{
    /* Whole clocks for a stack hit by post count, final residency
       and DPC-relative RCP phase. Both placements share this grade. */
    static const uint8_t hit[2][2][3] = {
        {{107, 106, 107}, {158, 157, 157}},
        {{130, 130, 129}, {180, 181, 180}},
    };
    for (unsigned base = 0; base < p->count; base += DEVICE_COHORT) {
        uint32_t youngest = 0, oldest = UINT32_MAX;
        for (unsigned i = 0; i < DEVICE_COHORT; ++i) {
            const struct row *const r = &p->rows[base + i];
            const struct trace *const t = &r->trace;
            const uint32_t lo = t->counts[2] - t->edge[1], hi = t->counts[2] - t->edge[0];
            if (lo > youngest)
                youngest = lo;
            if (hi < oldest)
                oldest = hi;

            /* The exact endpoints grade zero sibling-minus-separate,
               plus 45 clocks for replacement and 24 more for a dirty
               replacement with a cold final line. The one-Count gap
               also fixes the redirect slot at each opening phase. */
            const unsigned cycles = hit[r->posted][r->final_cold][r->phase % 3] +
                                    45 * (r->state != HIT) + 24 * (r->state == DIRTY && r->final_cold);
            accu_timing_check(result, r->cycles, cycles, cycles);
            accu_timing_check(result, t->counts[3] - t->slot, 1, 1);
        }
        if (youngest > oldest)
            p->flags |= BAD_COHORT;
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
    const bool compact = argument == 0;
    const bool turn = argument >= 5 && argument <= 7;
    const bool distance = argument == DISTANCE || argument == DISTANCE_REVERSE;
    const bool device = argument == DEVICE;
    const bool delayed = argument == 7;
    const unsigned legacy_phases = compact ? COMPACT_LEGACY_PHASES : FULL_PHASES;
    const unsigned legacy_cells = argument >= 3 ? 0 :
                                  CELLS * legacy_phases * (compact ? 1 : LEADS);
    const unsigned gap_cells = (compact || argument == 3 || argument == 4) ?
                               FULL_PHASES * GAP_CELLS * (compact ? 1 : LEADS) : 0;
    const unsigned turn_cohort = TURN_CELLS * (delayed ? 2 : 1);
    const unsigned turn_cells = compact ? COMPACT_PHASES * turn_cohort :
                                turn ? (delayed ? 1 : LEADS) * FULL_PHASES * turn_cohort : 0;
    const unsigned legacy_count = VISITS * legacy_cells;
    const unsigned gap_end = legacy_count + VISITS * gap_cells;
    const unsigned phases = argument ? FULL_PHASES : COMPACT_PHASES;
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = device ? DEVICE_VERSION : distance ? DISTANCE_VERSION : legacy_cells ? LEGACY_ENTRY_VERSION : 4;
    p->argument = argument;
    p->stride = sizeof(struct row);
    p->expected = device ? VISITS * FULL_PHASES * DEVICE_COHORT :
                  distance ? MAX_ROWS : gap_end + VISITS * turn_cells;
    p->runner = PDF_CODE;
    p->slots = PDF_CODE + ((uintptr_t)pdf_store_slots - (uintptr_t)pdf_runner);
    p->first = PDF_FIRST + 24;
    p->follower = PDF_FIRST + 32;
    p->destination = PDF_FINAL;
    p->stamp = PDF_FINAL + ((uintptr_t)pdf_destination_count - (uintptr_t)pdf_final);
    p->demand = PDF_DEMAND;
    p->victim = PDF_VICTIM;
    p->sink = PDF_SINK;

    for (unsigned i = 0; i < 3; ++i)
        p->primes[i] = primes[i];
    p->initial_ri = *refresh;
    p->origin = TICKS_READ();
    p->elapsed = p->origin;
    p->gap_open = PDF_CODE + ((uintptr_t)pdf_gap_open - (uintptr_t)pdf_gap_runner);
    p->gap_slots = PDF_CODE + ((uintptr_t)pdf_gap_store_slots - (uintptr_t)pdf_gap_runner);
    p->turn_open = PDF_CODE + ((uintptr_t)pdf_turn_open - (uintptr_t)pdf_turn_runner);
    p->turn_slots = PDF_CODE + ((uintptr_t)pdf_turn_store_slots - (uintptr_t)pdf_turn_runner);
    p->turn_far = PDF_TURN_FAR;
    p->turn_far_prime = PDF_TURN_FAR_PRIME;
    p->turn_row_prime = PDF_TURN_ROW_PRIME;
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
    const size_t gap_bytes = (uintptr_t)pdf_gap_runner_end - (uintptr_t)pdf_gap_runner;
    const size_t turn_bytes = (uintptr_t)pdf_turn_runner_end - (uintptr_t)pdf_turn_runner;
    const size_t distance_bytes = (uintptr_t)pdf_distance_runner_end - (uintptr_t)pdf_distance_runner;
    if (bytes > PDF_LIMIT || gap_bytes > PDF_LIMIT || turn_bytes > PDF_LIMIT || distance_bytes > PDF_LIMIT || p->control ||
        p->hstart || p->vstart != EMPTY || p->hsync != SHORT_H) {
        p->flags = BAD_SETUP;
        goto done;
    }
    /* Use the DPC response to select a CPU/RCP origin before the copied
       image, stack line and primer rows are touched. The worker acquires
       its own rising BANK bracket after warming and checking tags. */
    if ((distance || device || legacy_cells) && !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)PDF_FIRST, (distance || legacy_cells) ? pdf_distance_first : pdf_first, 64);
    for (unsigned i = 0; i < 3; ++i) {
        data_cache_hit_writeback_invalidate(CachedAddr((void *)(uintptr_t)primes[i]), 4);
        *uncached_word(primes[i]) = seed(primes[i]);
    }
    if (device) {
        const unsigned start = PHYS(PDF_SIBLING_FINAL + PDF_DEVICE_OFFSET);
        const unsigned end = PHYS(PDF_SIBLING_VICTIM + PDF_DEVICE_OFFSET) + 32;
        if ((uintptr_t)pdf_device_runner_end - (uintptr_t)pdf_device_runner > PDF_LIMIT ||
            !accu_expansion_workspace(start, end - start))
            p->flags = BAD_SETUP;
        else
            device_sweep(p);
    }

    if (legacy_cells) {
        accu_install_code((void *)PDF_CODE, pdf_runner, bytes);
        accu_install_code((void *)PDF_FINAL, pdf_final, 32);
        for (unsigned pass = 0; pass < VISITS; ++pass) {
            const unsigned visit = pass ^ (argument == 2);
            for (unsigned i = 0; i < legacy_cells; ++i) {
                const unsigned cell = visit ? legacy_cells - 1 - i : i;
                const unsigned phase = cell / CELLS % legacy_phases + (compact ? visit * legacy_phases : 0);
                struct row *const r = &p->rows[p->count++];
                measure_legacy(r, visit, anchors[cell / (legacy_phases * CELLS)], phase, cell % CELLS);
                p->flags |= r->flags;
                if (r->flags & BAD_ANCHOR)
                    goto done;
            }
        }
    }

    if (gap_cells) {
        if (legacy_cells)
            accu_install_code((void *)PDF_FIRST, pdf_first, 64);
        accu_install_code((void *)PDF_CODE, pdf_gap_runner, gap_bytes);
        accu_install_code((void *)PDF_FINAL, pdf_gap_final, 32);
        for (unsigned pass = 0; pass < VISITS; ++pass) {
            const unsigned visit = pass ^ (argument == 4);
            for (unsigned i = 0; i < gap_cells; ++i) {
                const unsigned cell = visit ? gap_cells - 1 - i : i;
                const unsigned lead = cell / (GAP_CELLS * FULL_PHASES);
                struct row *const r = &p->rows[p->count++];
                measure_gap(r, visit, anchors[lead], cell / GAP_CELLS % FULL_PHASES, cell % GAP_CELLS);
                p->flags |= r->flags;
                if (r->flags & BAD_ANCHOR)
                    goto done;
            }
        }
    }
    if (turn_cells) {
        install_turn();
        for (unsigned pass = 0; pass < VISITS; ++pass) {
            const unsigned visit = pass ^ (argument == 6);
            for (unsigned i = 0; i < turn_cells; ++i) {
                const unsigned cell = visit ? turn_cells - 1 - i : i;
                const unsigned lead = cell / (turn_cohort * phases);
                const unsigned phase = cell / turn_cohort % phases;
                struct row *const r = &p->rows[p->count++];
                measure_turn(r, visit, anchors[lead], phase * (compact ? 3 : 1), cell % turn_cohort);
                p->flags |= r->flags;
                if (r->flags & BAD_ANCHOR)
                    goto done;
            }
        }
    }
    if (distance) {
        accu_install_code((void *)PDF_CODE, pdf_distance_runner, distance_bytes);
        accu_install_code((void *)PDF_FINAL, pdf_distance_final, 32);
        p->slots = PDF_CODE + ((uintptr_t)pdf_distance_store_slots - (uintptr_t)pdf_distance_runner);
        p->gap_open = PDF_CODE + ((uintptr_t)pdf_distance_open - (uintptr_t)pdf_distance_runner);
        p->gap_slots = p->slots;
        for (unsigned pass = 0; pass < VISITS; ++pass) {
            const unsigned visit = pass ^ (argument == DISTANCE_REVERSE);
            for (unsigned i = 0; i < DISTANCE_ROWS; ++i) {
                const unsigned cell = visit ? DISTANCE_ROWS - 1 - i : i;
                struct row *const r = &p->rows[p->count++];
                measure_distance(r, visit, cell);
                p->flags |= r->flags;
                if (r->flags & BAD_ANCHOR)
                    goto done;
            }
        }
    }
done:
    p->final_ri = *refresh;

    if (((p->initial_ri ^ p->final_ri) & ~BANK) || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    if ((distance || device) && p->count != p->expected)
        p->flags |= BAD_COUNT;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        score(result, p, legacy_count);
        score_gaps(result, p, legacy_count, gap_end);
        if (turn_cells)
            score_turn(result, p, gap_end, turn_cohort);
        if (distance)
            score_distance(result, p);
        if (device)
            score_device(result, p);
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Both BANK ages"},
    {2, 2, 1, "Both BANK ages, reverse first"},
    {3, 3, 1, "Hot instruction, posted-store gap sweep"},
    {4, 4, 1, "Hot instruction, posted-store gap sweep, reverse first"},
    {5, 5, 1, "Victim row prime and final fetch region"},
    {6, 6, 1, "Victim row prime and final fetch region, reverse first"},
    {7, 7, 1, "Victim row prime with zero or six follower ALU slots"},
    {DISTANCE, DISTANCE, 1, "Posted pair to first fetch distance"},
    {DISTANCE_REVERSE, DISTANCE_REVERSE, 1, "Posted pair to first fetch distance, reverse first"},
    {DEVICE, DEVICE, 1, "Dirty refill and final fetch on sibling and separate devices"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2519 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_posted_double_refill_tests) = {
    {ID, "cpu.posted-before-two-refills (CPU clocks)", test, .expansion = true,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2519},
    {0},
};
