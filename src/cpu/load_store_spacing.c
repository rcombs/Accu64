#include "count_phase.h"
#include "load_store_spacing_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"

#include <rdk.h>

enum { ID = 1581, MAGIC = 0x4c525331, REPEATS = 2, HALVES = 2, STATES = 2, GAPS = 5 };
enum { ONE_LW, ONE_LWC1, TRAIN_TIGHT, TRAIN_SPACED, WINDOWS };
enum { ALU, READ, STORE, STORE_RELOAD, FORMS = STORE_RELOAD * GAPS + 2 };
enum { BAD_SETUP = 1, BAD_TAG = 2, BAD_DATA = 4, BAD_CLOCK = 8, BAD_DEVICE = 16, BAD_EDGE = 32 };
enum { CELLS = WINDOWS * FORMS * STATES * HALVES, ROWS = REPEATS * CELLS };

struct live {
    uint32_t stamp[6], ordered, edge[2], ri[2], beam[2], anchored;
    uint32_t demand_sum, op_sum, prime, cold;
    uint32_t pre[LRS_RECORDS][2], post[LRS_RECORDS][2], i_pre[LRS_I_LINES], i_post[LRS_I_LINES];
    uint32_t saved_tag[2];
    uint64_t saved_regs[8];
};
struct row {
    uint32_t visit, window, op, gap, cold, phase, flags, clocks;
    uint32_t stamp[6], ordered, edge[2], ri[2], beam[2], anchored;
    uint32_t demand_sum, op_sum, prime, backing_hash;
    uint32_t first_pre[2], first_post[2], last_pre[2], last_post[2], i_pre[LRS_I_LINES], i_post[LRS_I_LINES];
};
struct packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t code, body, backedge, demand, alias, resident, prime, scratch;
    uint32_t vi_control, vi_h, vi_v, before, after, cells;
    struct row rows[ROWS];
};

enum {
    ACCU_load_store_code_OFFSET = ACCU_cop1_zero_code_OFFSET, ACCU_load_store_code_BYTES = LRS_CODE_BYTES,
    ACCU_load_store_live_OFFSET = ACCU_cop1_zero_live_OFFSET, ACCU_load_store_live_BYTES = 0x300,
};
#define LIVE (*(struct live *)ACCU_SCRATCH(load_store_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define DATA_BASE (ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET)
#define DATA_END (DATA_BASE + ACCU_cop1_cache_window_BYTES)
#define D_INDEX 0x1fffu
ACCU_SCRATCH_BEFORE(load_store_code, load_store_live);
ACCU_SCRATCH_BEFORE(load_store_live, cop1_cache_window);
_Static_assert(LRS_CODE == ACCU_SCRATCH_BASE + ACCU_load_store_code_OFFSET &&
               LRS_LIVE == ACCU_SCRATCH_BASE + ACCU_load_store_live_OFFSET &&
               sizeof LIVE <= ACCU_load_store_live_BYTES && LRS_DEMAND >= DATA_BASE &&
               LRS_DEMAND + LRS_ALIAS + LRS_RECORDS * LRS_RECORD_BYTES <= DATA_END &&
               LRS_DEMAND + LRS_RECORDS * LRS_RECORD_BYTES <= LRS_DEMAND + LRS_PRIME &&
               ((LRS_DEMAND ^ (LRS_DEMAND + LRS_PRIME)) & ~0x7ffu) == 0 &&
               (LRS_LIVE & D_INDEX) >= ((LRS_DEMAND + LRS_PRIME) & D_INDEX) + 16 &&
               (LRS_DEMAND & (LRS_RECORD_BYTES - 1)) == 0 &&
               (LRS_ALIAS & D_INDEX) == 0 &&
               offsetof(struct live, pre) == LRS_PRE && offsetof(struct live, post) == LRS_POST &&
               offsetof(struct live, saved_regs) == LRS_SAVED_REGS && sizeof LIVE == LRS_LIVE_BYTES &&
               sizeof(struct row) == 176 && offsetof(struct packet, rows) == 84 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "Store-spacing code, data and packet layout");

extern const uint32_t lrs_image[];
static volatile const uint32_t *const vi = (void *)0xa4400000u;

static unsigned records(unsigned window)
{
    return window >= TRAIN_TIGHT ? LRS_RECORDS : 1;
}

static uint32_t seed(unsigned record, unsigned word)
{
    if (word == 4)
        return LRS_RESIDENT;
    return 0x36004211u + record * 0x38119u + word * 0x7c51u;
}

static void prepare(unsigned count)
{
    const unsigned bytes = count * LRS_RECORD_BYTES;
    data_cache_hit_writeback_invalidate((void *)LRS_DEMAND, bytes);
    data_cache_hit_writeback_invalidate((void *)(LRS_DEMAND + LRS_ALIAS), bytes);
}

static void seed_backing(void)
{
    prepare(LRS_RECORDS);
    volatile uint32_t *const demand = UncachedAddr((void *)LRS_DEMAND);
    volatile uint32_t *const alias = UncachedAddr((void *)(LRS_DEMAND + LRS_ALIAS));
    for (unsigned record = 0; record < LRS_RECORDS; ++record) {
        const unsigned start = record * LRS_RECORD_BYTES / sizeof *demand;
        for (unsigned word = 0; word < LRS_RECORD_BYTES / sizeof *demand; ++word)
            demand[start + word] = seed(record, word);

        for (unsigned word = 0; word < 4; ++word)
            alias[start + word] = ~seed(record, word);
    }
    demand[LRS_PRIME / sizeof *demand] = LRS_PRIME_WORD;
    __asm__ volatile("sync" ::: "memory");
}

static void install_slots(const struct row *r)
{
    static const uint32_t operations[] = {
        0x00604825u, /* OR t1,v1,zero */
        0x8c890010u, /* LW t1,16(a0) */
        0xac820010u, /* SW v0,16(a0) */
        0xac820010u,
    };
    volatile uint32_t *const ram = UncachedAddr((void *)(LRS_CODE + LRS_BODY_OFF));
    ram[0] = r->window == ONE_LWC1 ? 0xc4840000u : 0x8c880000u; /* LWC1 f4 or LW t0,0(a0). */
    for (unsigned i = 0; i < LRS_SLOTS; ++i)
        ram[1 + i] = 0;
    ram[1 + r->gap] = operations[r->op];
    if (r->op == STORE_RELOAD)
        ram[2 + r->gap] = operations[READ];
    ram[(LRS_TRANSFER_OFF - LRS_BODY_OFF) / 4] = r->window == ONE_LWC1 ? 0x44082000u : 0;
    const int32_t target = LRS_BODY_OFF - (r->window == TRAIN_SPACED ? 4 : 0);
    const uint32_t branch = 0x14c00000u | (uint16_t)((target - LRS_BACKEDGE_OFF - 4) / 4);
    ram[(LRS_BACKEDGE_OFF - LRS_BODY_OFF) / 4] = branch;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)(LRS_CODE + LRS_BODY_OFF), LRS_BACKEDGE_OFF - LRS_BODY_OFF + 4);
}

static bool tag_is(uint32_t raw, uintptr_t address, uint32_t state)
{
    return (raw & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | state);
}

static unsigned inspect(struct row *r, unsigned count, uint32_t phase_origin)
{
    unsigned flags = 0;
    uint32_t sum = 0, hash = 2166136261u;
    /* These writes exercise the cache after the ordered stamp and the
       tag capture. Every resident store must leave its own backing guard. */
    data_cache_hit_writeback_invalidate((void *)LRS_DEMAND, count * LRS_RECORD_BYTES);
    volatile uint32_t *const backing = UncachedAddr((void *)LRS_DEMAND);
    const volatile uint32_t *const alias = UncachedAddr((void *)(LRS_DEMAND + LRS_ALIAS));
    for (unsigned record = 0; record < count; ++record) {
        const uintptr_t demand = LRS_DEMAND + record * LRS_RECORD_BYTES;
        if (!tag_is(LIVE.pre[record][0], demand + (r->cold ? LRS_ALIAS : 0), 0xc0) ||
            !tag_is(LIVE.post[record][0], demand, 0xc0) ||
            !tag_is(LIVE.pre[record][1], demand + 16, 0xc0) ||
            !tag_is(LIVE.post[record][1], demand + 16, 0xc0))
            flags |= BAD_TAG;

        const unsigned start = record * LRS_RECORD_BYTES / sizeof *backing;
        for (unsigned word = 0; word < LRS_RECORD_BYTES / sizeof *backing; ++word) {
            const uint32_t expected = word == 4 && r->op >= STORE ? LRS_STORE_WORD : seed(record, word);
            const uint32_t value = backing[start + word];
            if (value != expected || (word < 4 && alias[start + word] != ~seed(record, word)))
                flags |= BAD_DATA;
            hash = (hash ^ value) * 16777619u;
        }
        /* Only the store's word changes. Restore it for the next visit
           after verifying that the flushed result reached backing. */
        if (r->op >= STORE)
            backing[start + 4] = LRS_RESIDENT;
        sum += seed(record, 0);
    }
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < LRS_I_LINES; ++i) {
        const uintptr_t address = LRS_CODE + LRS_FIRST_I_LINE + i * 32;
        if (!tag_is(LIVE.i_pre[i], address, 0x80) || !tag_is(LIVE.i_post[i], address, 0x80))
            flags |= BAD_TAG;
    }

    if (LIVE.demand_sum != sum ||
        LIVE.op_sum != count * (r->op == STORE_RELOAD ? LRS_STORE_WORD : LRS_RESIDENT) ||
        LIVE.prime != LRS_PRIME_WORD)
        flags |= BAD_DATA;
    r->backing_hash = hash;
    const uint32_t half = LIVE.stamp[1] - LIVE.stamp[0] - 1;
    const unsigned phase = accu_count_phase_unwrap(2 * (LIVE.stamp[2] % 3) + half, LIVE.stamp[2], phase_origin);
    if (!accu_count_phase_cycles(LIVE.stamp, &r->clocks) ||
        phase % 6 != r->phase ||
        LIVE.ordered - LIVE.stamp[5] > 64)
        flags |= BAD_CLOCK;

    if (!(LIVE.ri[0] & 0x20000u) || ((LIVE.ri[0] ^ LIVE.ri[1]) & ~0x10000u))
        flags |= BAD_DEVICE;
    if (!LIVE.anchored || LIVE.stamp[2] - LIVE.edge[1] < LRS_EDGE_AGE)
        flags |= BAD_EDGE;
    return flags;
}

static void configure(struct row *r, unsigned pass, unsigned cell)
{
    const unsigned form = cell / (HALVES * STATES) % FORMS;
    r->visit = pass;
    r->phase = cell % HALVES;
    r->cold = cell / HALVES % STATES;
    r->window = cell / (HALVES * STATES * FORMS);
    r->op = form < STORE_RELOAD * GAPS ? form / GAPS : STORE_RELOAD;
    r->gap = r->op == STORE_RELOAD ? 2 * (form - STORE_RELOAD * GAPS) : form % GAPS;
    r->clocks = 0;
}

struct band { int16_t min, max; };

static unsigned warm_clocks(const struct row *r)
{
    /* Table 3-1's cached SW occupies one extra cycle when followed
       by another DC user. The backedge adds a NOP only on repeats. */
    const unsigned count = records(r->window);
    const unsigned period = LRS_BODY_CLOCKS + (r->op == STORE_RELOAD);
    return 2 + period * count + (r->window == TRAIN_SPACED ? count - 1 : 0);
}

static struct band cold_clocks(const struct row *r)
{
    /* The six-phase sweep includes the one-clock shifts found after
       Default changes the Count-to-device phase. Score the absolute
       bounds independently of the phase-matched recovery contrast. */
    static const struct band read_or_store[][GAPS] = {
        {{1632, 1634}, {1585, 1586}, {1538, 1539}, {1536, 1538}, {1536, 1538}},
        {{1633, 1634}, {1631, 1633}, {1584, 1585}, {1537, 1538}, {1537, 1538}},
    };
    static const struct band with_reload[][2] = {
        {{1634, 1635}, {1585, 1586}}, {{1680, 1681}, {1631, 1633}},
    };
    if (r->window < TRAIN_TIGHT) {
        const int16_t extra = r->op != ALU && r->gap < 3 ? 3 - r->gap : 0;

        const int16_t clocks = 49 + extra + (r->op == STORE_RELOAD);
        return (struct band){clocks, clocks + 1};
    }
    const unsigned recurrence = r->window - TRAIN_TIGHT;
    if (r->op == STORE_RELOAD)
        return with_reload[recurrence][r->gap / 2];
    return read_or_store[recurrence][r->op == ALU ? 3 : r->gap];
}

static struct band excess_clocks(const struct row *r)
{
    static const struct band read_or_store[][GAPS] = {
        {{96, 96}, {48, 50}, {1, 2}, {0, 0}, {0, 0}},
        {{96, 96}, {94, 95}, {47, 48}, {0, 0}, {0, 0}},
    };
    static const struct band with_reload[][2] = {
        {{65, 66}, {16, 18}}, {{111, 112}, {62, 63}},
    };

    if (r->window < TRAIN_TIGHT) {
        const int16_t clocks = r->gap < 3 ? 3 - r->gap : 0;
        return (struct band){clocks, clocks};
    }
    const unsigned recurrence = r->window - TRAIN_TIGHT;
    if (r->op == STORE_RELOAD)
        return with_reload[recurrence][r->gap / 2];
    return read_or_store[recurrence][r->gap];
}

static const struct row *cell_at(const struct row *r, unsigned op, bool cold)
{
    const unsigned form = op == STORE_RELOAD ? STORE_RELOAD * GAPS + r->gap / 2 : op * GAPS + r->gap;
    const unsigned cell = ((r->window * FORMS + form) * STATES + cold) * HALVES + r->phase;
    return &PACKET.rows[r->visit * CELLS + (r->visit & 1 ? CELLS - 1 - cell : cell)];
}

static bool cohort_matches(const struct row *a, const struct row *b,
                            const struct row *c, const struct row *d)
{
    const struct row *const rows[] = {a, b, c, d};
    uint32_t latest = 0, earliest = UINT32_MAX;
    for (unsigned i = 0; i < sizeof rows / sizeof *rows; ++i) {
        const struct row *const r = rows[i];
        const uint32_t lo = r->stamp[2] - r->edge[1], hi = r->stamp[2] - r->edge[0];
        if (lo > latest)
            latest = lo;

        if (hi < earliest)
            earliest = hi;
    }
    return latest <= earliest;
}

/* Vary the distance from the returning load to the store. Compare excess clocks
 * within a matched group so the cost of the intervening instructions is accounted
 * for. */
static void score_effect(struct accu_result *result, const struct row *cold, unsigned op,
                          struct band range)
{
    const struct row *const hot = cell_at(cold, cold->op, false);
    const struct row *const ref_cold = cell_at(cold, op, true);
    const struct row *const ref_hot = cell_at(cold, op, false);
    if (!cohort_matches(cold, hot, ref_cold, ref_hot)) {
        accu_exact(result, BAD_EDGE, 0);
        return;
    }

    const int32_t delta = (int32_t)cold->clocks - (int32_t)hot->clocks -
                          (int32_t)ref_cold->clocks + (int32_t)ref_hot->clocks;
    accu_timing_check(result, delta, range.min, range.max);
}

static void score(struct accu_result *result)
{
    static const struct band reload_minus_store[][2] = {
        {{-31, -30}, {15, 16}}, {{15, 16}, {14, 16}},
    };
    for (unsigned i = 0; i < PACKET.complete; ++i) {
        const struct row *const r = &PACKET.rows[i];
        if (!r->cold) {
            const int32_t clocks = warm_clocks(r);
            accu_timing_check(result, r->clocks, clocks, clocks);
            continue;
        }
        /* §4.6 distinguishes a cache stall from a load-use dependency.
           The independent resident LW and SW both probe that cache,
           against the ALU body that leaves the DC path alone. */
        const struct band range = cold_clocks(r);
        accu_timing_check(result, r->clocks, range.min, range.max);
        if (r->op != ALU)
            score_effect(result, r, ALU, excess_clocks(r));
        if (r->op == STORE)
            score_effect(result, r, READ, (struct band){0, 0});
        if (r->op == STORE_RELOAD) {
            const struct band reload = r->window < TRAIN_TIGHT ? (struct band){0, 0} :
                reload_minus_store[r->window - TRAIN_TIGHT][r->gap / 2];
            score_effect(result, r, STORE, reload);
        }
    }
}

static void capture(struct accu_result *result)
{
    (void)result;
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, rows) + PACKET.complete * sizeof(struct row));
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&PACKET, 0, offsetof(struct packet, rows));
    PACKET.magic = MAGIC;
    PACKET.version = 2;
    PACKET.stride = sizeof(struct row);
    PACKET.expected = ROWS;
    PACKET.elapsed = start;
    PACKET.code = LRS_CODE;
    PACKET.body = LRS_CODE + LRS_BODY_OFF;
    PACKET.backedge = LRS_CODE + LRS_BACKEDGE_OFF;
    PACKET.demand = LRS_DEMAND;
    PACKET.alias = LRS_DEMAND + LRS_ALIAS;
    PACKET.resident = LRS_DEMAND + 16;
    PACKET.prime = LRS_DEMAND + LRS_PRIME;
    PACKET.scratch = LRS_LIVE;
    PACKET.cells = CELLS;

    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(capture);
    const bool quiet = accu_probe_quiet_ntsc_video();
    PACKET.vi_control = vi[0];
    PACKET.vi_h = vi[9];
    PACKET.vi_v = vi[10];
    PACKET.before = accu_refresh_devices_busy();

    if (!quiet || PACKET.vi_control || PACKET.vi_h || PACKET.vi_v != 0x03ff0000 || PACKET.before) {
        PACKET.flags = BAD_SETUP;
    } else {
        accu_install_code((void *)LRS_CODE, lrs_image, LRS_CODE_BYTES);
        seed_backing();
        unsigned previous = CELLS;
        uint32_t phase_origin = 0;
        for (unsigned pass = 0; pass < REPEATS; ++pass) {
            for (unsigned i = 0; i < CELLS; ++i) {
                const unsigned cell = pass & 1 ? CELLS - 1 - i : i;
                struct row *const r = &PACKET.rows[PACKET.complete++];
                configure(r, pass, cell);
                const unsigned variant = cell / (HALVES * STATES);
                if (previous != variant) {
                    install_slots(r);
                    previous = variant;
                }
                const unsigned count = records(r->window);
                prepare(count);
                LIVE.cold = r->cold;
                /* Allow the warmed setup and bounded RI edge poll to finish
                   before Count wraps. On the far side, 2 * 2^32 contributes
                   two modulo six, so ask the gate for four more CPU clocks. */
                uint32_t now;
                do {
                    now = TICKS_READ();
                } while (now >= UINT32_MAX - TICKS_FROM_MS(3));
                if (PACKET.complete == 1)
                    phase_origin = now;
                const unsigned issue_phase = r->phase + (now < phase_origin ? 4 : 0);
                ((void (*)(const uint32_t *, struct live *, unsigned, unsigned))LRS_CODE)
                    ((void *)LRS_DEMAND, &LIVE, count, issue_phase);
                r->flags = inspect(r, count, phase_origin);
                PACKET.flags |= r->flags;
                memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
                r->ordered = LIVE.ordered;
                memcpy(r->edge, LIVE.edge, sizeof r->edge);
                memcpy(r->ri, LIVE.ri, sizeof r->ri);
                memcpy(r->beam, LIVE.beam, sizeof r->beam);
                r->anchored = LIVE.anchored;
                r->demand_sum = LIVE.demand_sum;
                r->op_sum = LIVE.op_sum;
                r->prime = LIVE.prime;
                memcpy(r->first_pre, LIVE.pre[0], sizeof r->first_pre);
                memcpy(r->first_post, LIVE.post[0], sizeof r->first_post);
                memcpy(r->last_pre, LIVE.pre[count - 1], sizeof r->last_pre);
                memcpy(r->last_post, LIVE.post[count - 1], sizeof r->last_post);
                memcpy(r->i_pre, LIVE.i_pre, sizeof r->i_pre);
                memcpy(r->i_post, LIVE.i_post, sizeof r->i_post);
            }
        }
        PACKET.after = accu_refresh_devices_busy();

        if (PACKET.after)
            PACKET.flags |= BAD_DEVICE;
    }
    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags)
        score(result);
}

#include "memory/resident_word_overlap.inc"
#include "dcache/horizontal_return_to_hit.inc"
#include "dcache/clean_return_spacing.inc"
#include "dcache/dirty_return_to_hit.inc"
#include "memory/refill_first_word_use.inc"

ACCU_TEST_TABLE(accu_load_store_spacing_tests) = {
    {ID, "cpu.load-return-store-spacing (CPU clocks)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {RWO_ID, "cpu.resident-word-address-overlap (CPU clocks)", rwo_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {RHT_ID, "cpu.horizontal-return-to-hit (CPU clocks)", rht_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    ACCU_ON_DEMAND(RHT_FULL_ID, "cpu.horizontal-return-to-hit-reciprocal (CPU clocks)", rht_full,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1594),
    ACCU_EXPANSION_TEST(CRS_ID, "cpu.clean-return-spacing (CPU clocks)", crs_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {DHR_ID, "cpu.dirty-return-to-resident-hit (CPU clocks)", dhr_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {RFW_ID, "cpu.refill-first-word-use (CPU clocks)", rfw_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
