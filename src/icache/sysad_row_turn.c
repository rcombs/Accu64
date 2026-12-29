#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sysad_width_read_layout.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 4063, MAGIC = 0x53525431, /* SRT1 */
    CLEAN_FORWARD = 1, CLEAN_REVERSE, DIRTY_FORWARD, DIRTY_REVERSE,
    PHASES = 6, ALU_CLOCKS = 8 + SRT_SLOTS,
    SINK = 0xa01b0a00, BASE_PRIME = SINK + 16, SAME_PRIME = SINK + 24,
    FOLLOWER = SINK + 32, CONFLICT_PRIME = SAME_PRIME + 0x800, OTHER_PRIME = 0xa0201a18,
    MI_ADDR = 0xa4300004, SP_ADDR = 0xa4040010,
    RI_BANK = 0x10000, RI_ENABLE = 0x20000, LAST_QUIET_AGE = 672,
    BAD_SETUP = 1, BAD_OPEN = 2, BAD_CACHE = 4, BAD_WORD = 8, BAD_RESTORE = 16, BAD_MATCH = 32,
};
enum { SAME, CONFLICT, OTHER, DIRTY, PRIMES };
enum { NOP, STORE, STORES };
enum { ALU, MI, SP, RAM, READS };
enum { LEFT_GUARD, TARGET, RIGHT_GUARD, CONFLICT_WORD, WORDS };
enum { CLEAN_MASK = (1 << DIRTY) - 1, DIRTY_MASK = 1 << DIRTY, ALL_PRIMES = CLEAN_MASK | DIRTY_MASK };

static const uint8_t clean_gaps[] = {0, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 32};
static const uint8_t dirty_gaps[] = {
    0, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 32
};
static const struct {
    unsigned gap, primes;
} compact[] = {
    {0, ALL_PRIMES},
    {12, (1 << SAME) | (1 << CONFLICT)},
    {18, 1 << CONFLICT},
    {21, (1 << CONFLICT) | DIRTY_MASK},
    {24, DIRTY_MASK},
    {32, ALL_PRIMES},
};
enum {
    CLEAN_ROWS = sizeof clean_gaps * DIRTY * STORES * READS * PHASES,
    DIRTY_ROWS = sizeof dirty_gaps * STORES * READS * PHASES,
    BASE_WORD = 0xe7c05d28, FOLLOWER_WORD = 0xac61e40f,
};

static const uint32_t prime_addresses[] = {SAME_PRIME, CONFLICT_PRIME, OTHER_PRIME, CONFLICT_PRIME};
static const uint32_t prime_values[] = {0x5eda6141, 0x3918c76e, 0xbf03a524, SRT_DIRTY};
static const uint32_t successors[] = {FOLLOWER, MI_ADDR, SP_ADDR, FOLLOWER};
static const uint32_t seed[] = {0xed125379, 0x6a913b2c, 0xc813a7f5};

struct live {
    uint32_t origin, phase, sink, successor, prime[2];
    uint32_t bank[4], stamps[6], value, primers[2], tags[SRT_TAG_LINES];
};
struct row {
    uint8_t gap, prime, store, read, phase, flags;
    uint32_t bank[4], stamps[6], value, primers[2], tags[SRT_TAG_LINES], settled[WORDS];
};
struct packet {
    uint32_t magic, version, stride, profile, expected, count, flags, elapsed;
    uint32_t origin, code, store, slots, status_before, status_after, pending_before, pending_after;
    uint32_t saved_vi[14];
    struct row rows[CLEAN_ROWS];
};

#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(SWR_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               sizeof LIVE <= ACCU_cop1_zero_live_BYTES &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES &&
               CLEAN_ROWS >= DIRTY_ROWS && CLEAN_ROWS >= sizeof compact / sizeof *compact * PRIMES * STORES * READS * PHASES &&
               offsetof(struct live, prime) == SWR_PRIME && offsetof(struct live, bank) == SWR_BANK &&
               offsetof(struct live, stamps) == SWR_STAMP && offsetof(struct live, value) == SWR_VALUE &&
               offsetof(struct live, primers) == SWR_SEEDS && offsetof(struct live, tags) == SWR_TAGS &&
               sizeof(struct row) == 104 && offsetof(struct packet, rows) == 120,
               "SRT1 scratch and packet layout");
_Static_assert((SINK & 0x7ff) + 32 < 0x800 && CONFLICT_PRIME - SAME_PRIME == 0x800 &&
               ((OTHER_PRIME ^ SAME_PRIME) & 0x100000) && (OTHER_PRIME & 0x7ff) == (SAME_PRIME & 0x7ff) &&
               (SINK & 0x9fffffffu) > ACCU_SCRATCH_BASE + 16 &&
               (OTHER_PRIME & 0x9fffffffu) + 16 < ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES,
               "SRT1 row and bank layout");

extern const uint32_t accu_srt_image[], accu_srt_end[], accu_srt_store[], accu_srt_slots[];
extern const uint32_t accu_srt_prime[], accu_srt_dirty[], accu_swr_ops[];

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const pending = (void *)0xa4300008u;
static volatile uint32_t *const ri = (void *)0xa4700010u;

static volatile uint32_t *word(unsigned address)
{
    return (void *)(uintptr_t)address;
}

static unsigned half(const uint32_t stamps[])
{
    return stamps[1] - stamps[0] - 1;
}

static int clocks(const struct row *r)
{
    const uint32_t *s = r->stamps;
    return (int)(2 * (s[3] - s[0]) + half(s + 3) - half(s));
}

static unsigned inspect(const struct packet *p, const struct row *r)
{
    const uint32_t *s = r->stamps, *b = r->bank;
    unsigned flags = 0;
    if (half(s) > 1 || half(s + 3) > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - p->origin) % 3) + half(s)) % PHASES != r->phase ||
        b[1] - b[0] > 96 || (b[2] & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
        b[2] != b[3] || s[0] - b[1] < SRT_AGE || s[5] - b[0] > LAST_QUIET_AGE)
        flags |= BAD_OPEN;
    const uint32_t code_tag = ((SWR_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < SRT_TAG_LINES; ++i)
        if ((r->tags[i] & 0x0fffff80u) != code_tag)
            flags |= BAD_CACHE;

    const uint32_t values[] = {0, 0x02020102, p->status_before, FOLLOWER_WORD};
    if (r->value != values[r->read] || r->primers[0] != BASE_WORD ||
        r->primers[1] != prime_values[r->prime] ||
        r->settled[LEFT_GUARD] != seed[0] || r->settled[RIGHT_GUARD] != seed[2] ||
        r->settled[TARGET] != (r->store ? SWR_LOW : seed[1]) ||
        r->settled[CONFLICT_WORD] != prime_values[r->prime == DIRTY ? DIRTY : CONFLICT])
        flags |= BAD_WORD;
    return flags;
}

static void install(unsigned gap, unsigned prime, unsigned store, unsigned read, unsigned bytes)
{
    enum { ALU_OP = 3, LOAD_OP, CONSUME_OP };
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, accu_srt_image, bytes);
    image[accu_srt_store - accu_srt_image] = accu_swr_ops[store];
    uint32_t *slots = image + (accu_srt_slots - accu_srt_image);
    slots[gap] = accu_swr_ops[read == ALU ? ALU_OP : LOAD_OP];
    slots[gap + 1] = accu_swr_ops[CONSUME_OP];
    if (prime == DIRTY)
        image[accu_srt_prime - accu_srt_image] = *accu_srt_dirty;
    accu_install_code((void *)SWR_CODE, image, bytes);
}

static void visit(struct packet *p, unsigned gap, unsigned prime, unsigned store, unsigned read, unsigned phase)
{
    volatile uint32_t *const guard = word(SINK) - 1;
    guard[TARGET] = seed[1];
    LIVE = (struct live){.origin = p->origin, .phase = phase, .sink = SINK,
        .successor = successors[read], .prime = {BASE_PRIME, prime_addresses[prime]}};
    ((void (*)(struct live *))SWR_CODE)(&LIVE);

    struct row *r = &p->rows[p->count++];
    *r = (struct row){.gap = gap, .prime = prime, .store = store, .read = read, .phase = phase};
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->stamps, LIVE.stamps, sizeof r->stamps);
    r->value = LIVE.value;
    memcpy(r->primers, LIVE.primers, sizeof r->primers);
    memcpy(r->tags, LIVE.tags, sizeof r->tags);
    for (unsigned i = 0; i < CONFLICT_WORD; ++i)
        r->settled[i] = guard[i];
    r->settled[CONFLICT_WORD] = *word(CONFLICT_PRIME);
    r->flags = inspect(p, r);
    p->flags |= r->flags;
    if (prime == DIRTY)
        *word(CONFLICT_PRIME) = prime_values[CONFLICT];
}

static unsigned ordered(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static unsigned prime_mask(unsigned profile, unsigned gap)
{
    if (profile)
        return profile >= DIRTY_FORWARD ? DIRTY_MASK : CLEAN_MASK;
    for (unsigned i = 0; i < sizeof compact / sizeof *compact; ++i)
        if (compact[i].gap == gap)
            return compact[i].primes;
    return 0;
}

static unsigned compact_rows(void)
{
    unsigned primes = 0;
    for (unsigned i = 0; i < sizeof compact / sizeof *compact; ++i)
        primes += __builtin_popcount(compact[i].primes);
    return primes * STORES * READS * PHASES;
}

static void sweep(struct packet *p, unsigned bytes)
{
    const bool dirty = p->profile >= DIRTY_FORWARD;
    const bool reverse = p->profile == CLEAN_REVERSE || p->profile == DIRTY_REVERSE;
    const uint8_t *gaps = dirty ? dirty_gaps : clean_gaps;
    const unsigned count = p->profile ? (dirty ? sizeof dirty_gaps : sizeof clean_gaps) : sizeof compact / sizeof *compact;
    for (unsigned g = 0; g < count; ++g) {
        const unsigned gap = p->profile ? gaps[ordered(g, count, reverse)] : compact[g].gap;
        const unsigned mask = prime_mask(p->profile, gap);
        for (unsigned t = 0; t < PRIMES; ++t) {
            const unsigned prime = ordered(t, PRIMES, reverse);
            if (!(mask & (1 << prime)))
                continue;
            for (unsigned w = 0; w < STORES; ++w)
                for (unsigned a = 0; a < READS; ++a) {
                    const unsigned store = ordered(w, STORES, reverse);
                    const unsigned read = ordered(a, READS, reverse);
                    install(gap, prime, store, read, bytes);
                    for (unsigned phase = 0; phase < PHASES; ++phase)
                        visit(p, gap, prime, store, read, ordered(phase, PHASES, reverse));
                }
        }
    }
}

static bool matched(const struct row *const rows[], unsigned count)
{
    if (!rows[0])
        return false;
    uint32_t low = 0, high = UINT32_MAX, bank = rows[0]->bank[2];
    for (unsigned i = 0; i < count; ++i) {
        if (!rows[i] || rows[i]->bank[2] != bank)
            return false;
        const uint32_t age_low = rows[i]->stamps[0] - rows[i]->bank[1];
        const uint32_t age_high = rows[i]->stamps[0] - rows[i]->bank[0];
        if (age_low > low)
            low = age_low;
        if (age_high < high)
            high = age_high;
    }
    return low <= high;
}

/* Slot phase controls the drained read. Store phase controls the occupied
   portion, with every register-only gap slot overlapping one clock.
   VR4300 UM §§4.9 and 12.7.2 describe the posted transfer and the uncached
   read response. The observed overlap is specific to this RCP fixture. */
static int expected_clocks(const struct row *r)
{
    static const uint8_t isolated[READS][3] = {
        [MI] = {11, 12, 12}, [SP] = {22, 22, 23}, [RAM] = {32, 33, 33},
    };
    static const uint8_t row_miss[] = {40, 40, 41};
    static const uint8_t row_hit_store[READS][3] = {
        [MI] = {26, 27, 26}, [SP] = {34, 34, 33}, [RAM] = {44, 45, 44},
    };
    static const uint8_t row_turn_store[READS][3] = {
        [MI] = {34, 34, 33}, [SP] = {41, 42, 41}, [RAM] = {52, 52, 51},
    };
    const unsigned phase = r->phase % 3, slot = (phase + r->gap) % 3;
    const bool turn = r->prime == CONFLICT || r->prime == DIRTY;
    const int dirty = r->prime == DIRTY ? 3 : 0;
    if (r->read == ALU)
        return ALU_CLOCKS;
    if (!r->store && r->read == RAM && turn)
        return ALU_CLOCKS + row_miss[slot] + dirty;
    const int drained = isolated[r->read][slot];
    if (!r->store)
        return ALU_CLOCKS + drained;
    const int occupied = (turn ? row_turn_store[r->read][phase] + dirty : row_hit_store[r->read][phase]) - r->gap;
    return ALU_CLOCKS + (occupied > drained ? occupied : drained);
}

static void score(struct accu_result *result, struct packet *p)
{
    unsigned i = 0;
    while (i < p->count) {
        const struct row *first = &p->rows[i];
        const struct row *cells[PRIMES][PHASES][STORES][READS] = {0};
        do {
            const struct row *r = &p->rows[i++];
            const int expected = expected_clocks(r);
            accu_timing_check(result, clocks(r), expected, expected);
            cells[r->prime][r->phase][r->store][r->read] = r;
        } while (i < p->count && p->rows[i].gap == first->gap);

        const unsigned mask = prime_mask(p->profile, first->gap);
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            const struct row *paired[PRIMES * STORES * READS];
            unsigned count = 0;
            for (unsigned prime = 0; prime < PRIMES; ++prime)
                if (mask & (1 << prime))
                    for (unsigned store = 0; store < STORES; ++store)
                        for (unsigned read = 0; read < READS; ++read)
                            paired[count++] = cells[prime][phase][store][read];
            if (!count || !matched(paired, count)) {
                p->flags |= BAD_MATCH;
                continue;
            }
            for (unsigned prime = 0; prime < PRIMES; ++prime) {
                if (!(mask & (1 << prime)))
                    continue;
                const struct row *(*at)[READS] = cells[prime][phase];
                for (unsigned read = MI; read < READS; ++read) {
                    const struct row *isolated = at[NOP][read], *combined = at[STORE][read];
                    const int excess = clocks(combined) - clocks(isolated) - clocks(at[STORE][ALU]) + clocks(at[NOP][ALU]);
                    const int expected = expected_clocks(combined) - expected_clocks(isolated);
                    accu_timing_check(result, excess, expected, expected);
                }
            }
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void restore(void)
{
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4 && vi[i] != PACKET.saved_vi[i])
            vi[i] = PACKET.saved_vi[i];
    vi[0] = PACKET.saved_vi[0];
}

static void finish(struct accu_result *result)
{
    struct packet *p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            p->flags |= BAD_RESTORE;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof(struct row));
}

static void sysad_row_turn(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct packet *p = &PACKET;
    const unsigned profile = accu_test_argument(), bytes = 4 * (accu_srt_end - accu_srt_image);
    *p = (struct packet){.magic = MAGIC, .version = 1, .stride = sizeof(struct row), .profile = profile,
        .expected = !profile ? compact_rows() : profile >= DIRTY_FORWARD ? DIRTY_ROWS : CLEAN_ROWS,
        .elapsed = TICKS_READ(), .code = SWR_CODE, .store = SWR_CODE + 4 * (accu_srt_store - accu_srt_image),
        .slots = SWR_CODE + 4 * (accu_srt_slots - accu_srt_image)};
    if (bytes > ACCU_cop1_zero_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        !(*ri & RI_ENABLE) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(ID, p, offsetof(struct packet, rows));
        return;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->status_before = *word(SP_ADDR);
    p->pending_before = *pending;
    data_cache_hit_writeback_invalidate((void *)((SINK & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((CONFLICT_PRIME & 0x9fffffffu) & -16u), 16);
    data_cache_hit_writeback_invalidate((void *)((OTHER_PRIME & 0x9fffffffu) & -16u), 16);
    for (unsigned i = 0; i < CONFLICT_WORD; ++i)
        (word(SINK) - 1)[i] = seed[i];
    *word(BASE_PRIME) = BASE_WORD;
    *word(FOLLOWER) = FOLLOWER_WORD;
    for (unsigned i = SAME; i < DIRTY; ++i)
        *word(prime_addresses[i]) = prime_values[i];
    sweep(p, bytes);
    p->status_after = *word(SP_ADDR);
    p->pending_after = *pending;
    if (accu_refresh_devices_busy() || p->status_before != p->status_after ||
        p->pending_before != p->pending_after || vi[0])
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {
    {CLEAN_FORWARD, CLEAN_REVERSE, 1, "Clean row prime, reciprocal orders"},
    {DIRTY_FORWARD, DIRTY_REVERSE, 1, "Conflicting-row SW prime, reciprocal orders"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_4063 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sysad_row_turn_tests) = {
    {ID, "cpu.rdram-row-turn-to-read (CPU clocks)", sysad_row_turn,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4063},
    {0},
};
