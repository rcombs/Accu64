#include "adjacent_replacement_layout.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = 1589, MAGIC = 0x41445231, /* ADR1 */
    CLEAN = 0, DIRTY, HIT,
    PHASES = 6, PASSES = 2, SHAPES = 4, STRIDE_ARMS = 4, SHAPE_ARMS = 2 * STRIDE_ARMS,
    MATRIX = SHAPE_ARMS * SHAPES,
    CASES = MATRIX + 3, CELLS = PHASES * CASES, ROWS = PASSES * CELLS,
    LINE = 16, PAGE = 0x800, INDEX_MASK = 0x1fff,
    BAD_SETUP = 1, BAD_TAG = 2, BAD_DATA = 4, BAD_CLOCK = 8, BAD_EDGE = 16, BAD_DEVICE = 32, BAD_PAIR = 64,
};
enum { CHECKPOINTS = 1, CHECK_PLANS = 4, CHECK_ARMS = CHECK_PLANS * 2 * 2,
       CHECK_CELLS = CHECK_ARMS * PHASES };
static const uint8_t check_before[CHECK_PLANS] = {4, 16, 32, 64};

struct live {
    uint32_t length, stamp[6], synced[2], edge[2], anchored, value, end, prime, ri[2], beam[2];
    uint32_t i_pre[ADR_I_LINES], i_post[ADR_I_LINES], saved_tag[2];
    uint64_t saved[4];
    uint32_t launch_age, taps[2], pad[5], d_pre[ADR_LINES], d_post[ADR_LINES];
};
struct row {
    uint32_t pass, phase, length, stride, gap, state, clocks, drain, flags;
    uint32_t stamp[6], synced[2], edge[2], anchored, ri[2], beam[2];
    uint32_t first_pre, last_pre, first_post, last_post, value, first_victim, last_victim;
    uint32_t taps[2], witnessed;
};
struct packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, cells;
    uint32_t code, loop, spacer, live, demand, victim, prime, vi[3], before, after;
    uint32_t phase_origin;
    struct row rows[ROWS];
};

#define LIVE (*(struct live *)(uintptr_t)ADR_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t adr_image[], adr_loop[], adr_spacer[], adr_end[];
extern const uint32_t adr_sync[], adr_late[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static uint32_t saved_mask;

static void restore(void)
{
    uint32_t command = 0;
    for (unsigned source = 0; source < 6; ++source)
        command |= (saved_mask & (1u << source) ? 2u : 1u) << (2 * source);
    vi[4] = 0;
    *mi_mask = command;
    __asm__ volatile("sync" ::: "memory");
    accu_probe_restore_video();
}

_Static_assert(ADR_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               ADR_CODE + ADR_BYTES <= ADR_LIVE && ADR_LIVE + sizeof LIVE <= ADR_DEMAND - LINE &&
               ADR_VICTIM + PAGE + LINE <=
                   ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET &&
               (ADR_DEMAND & (PAGE - 1)) == 0 && (ADR_VICTIM - ADR_DEMAND) == 0x2000 &&
               (ADR_LIVE & INDEX_MASK) >= PAGE + LINE &&
               (ADR_LIVE & INDEX_MASK) + sizeof LIVE < INDEX_MASK - LINE &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES, "ADR1 disjoint sampler, tags and data");
_Static_assert(offsetof(struct live, stamp) == ADR_STAMP && offsetof(struct live, synced) == ADR_SYNC &&
               offsetof(struct live, i_post) == ADR_IPOST && offsetof(struct live, saved) == ADR_SAVE &&
               offsetof(struct live, launch_age) == ADR_LAUNCH_AGE &&
               offsetof(struct live, d_pre) == ADR_DPRE && offsetof(struct live, d_post) == ADR_DPOST &&
               offsetof(struct live, taps) == ADR_TAPS &&
               offsetof(struct packet, rows) == 84 && sizeof(struct row) == 136, "ADR1 packet layout");

static uint32_t seed(uintptr_t address)
{
    return 0xe1b7d39cu ^ (uint32_t)address * 0x19393u;
}

static void reset_line(uintptr_t address)
{
    data_cache_hit_writeback_invalidate((void *)address, LINE);
    volatile uint32_t *const dest = UncachedAddr((void *)address);
    for (unsigned i = 0; i < LINE / sizeof *dest; ++i)
        dest[i] = seed(address + i * sizeof *dest);
}

static void prepare(const struct row *r)
{
    reset_line(ADR_DEMAND - LINE);
    reset_line(ADR_DEMAND + PAGE);
    reset_line(ADR_VICTIM - LINE);
    reset_line(ADR_VICTIM + PAGE);
    if (r->length != ADR_LINES)
        reset_line(ADR_DEMAND + PAGE - LINE);
    for (unsigned i = 0; i < r->length; ++i) {
        reset_line(ADR_DEMAND + i * r->stride);
        reset_line(ADR_VICTIM + i * r->stride);
    }

    uint32_t *const base = (void *)(uintptr_t)(r->state == HIT ? ADR_DEMAND : ADR_VICTIM);
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < r->length; ++i) {
        volatile uint32_t *const line = base + i * r->stride / sizeof *base;
        const uint32_t old = *line;
        if (r->state == DIRTY)
            *line = ~old;
    }
}

static void patch(unsigned stride, unsigned gap)
{
    volatile uint32_t *const loop = UncachedAddr((void *)(uintptr_t)(ADR_CODE + ADR_LOOP));
    const int offset = gap ? (ADR_SPACER - ADR_LOOP) / 4 + ADR_GAP - gap - 3 : -3;
    loop[2] = 0x14600000u | (uint16_t)offset;
    loop[3] = 0x24840000u | stride;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)(uintptr_t)(ADR_CODE + ADR_LOOP), 16);
}

static void patch_checkpoint(unsigned before, bool witnessed)
{
    uint32_t *const spacer = (void *)(uintptr_t)(ADR_CODE + ADR_SPACER);
    const unsigned after = ADR_GAP - before;
    /* Keep the same slots in the NOP control. The last tap replaces
       the NOP in the loop-back branch's delay slot. */
    uint32_t words[ADR_GAP];
    memcpy(words, adr_spacer, sizeof words);
    if (witnessed) {
        words[ADR_GAP - before] = 0x401a4800u; /* mfc0 k0,Count */
        words[ADR_GAP - 1] = 0x401b4800u;      /* mfc0 k1,Count */
    }
    accu_install_code(spacer, words, sizeof words);
    const unsigned sync = adr_sync - adr_image;
    uint32_t pair[] = {adr_sync[0], adr_sync[1]};
    if (after) {
        /* The branch and its slot occupy two of the deferred clocks. */
        const unsigned target = (adr_late - adr_image) + ADR_GAP - (after - 2);
        pair[0] = 0x10000000u | ((target - sync - 1) & 0xffffu);
        pair[1] = 0;
    }
    accu_install_code((void *)(uintptr_t)(ADR_CODE + 4 * sync), pair, sizeof pair);
}

static bool tag_is(uint32_t tag, uintptr_t address, unsigned state)
{
    return (tag & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | state);
}

static bool data_is(uintptr_t address, bool uncached, bool changed)
{
    const volatile uint32_t *const word = uncached ? UncachedAddr((void *)address) : (void *)address;
    for (unsigned i = 0; i < LINE / sizeof *word; ++i) {
        const uint32_t expected = seed(address + i * sizeof *word);
        if (word[i] != (changed && !i ? ~expected : expected))
            return false;
    }
    return true;
}

static unsigned inspect(struct row *r, uint32_t phase_origin, unsigned goal)
{
    unsigned flags = 0;
    const unsigned last = r->length - 1;
    for (unsigned i = 0; i < ADR_I_LINES; ++i) {
        const uintptr_t pc = ADR_CODE + (i < ADR_FIRST_I ? ADR_PAD + i * 32 :
                                        ADR_SPACER + (i - ADR_FIRST_I) * 32);
        if (!tag_is(LIVE.i_pre[i], pc, 0x80) || !tag_is(LIVE.i_post[i], pc, 0x80))
            flags |= BAD_TAG;
    }

    for (unsigned i = 0; i < r->length; ++i) {
        const uintptr_t demand = ADR_DEMAND + i * r->stride, victim = ADR_VICTIM + i * r->stride;
        if (!tag_is(LIVE.d_pre[i], r->state == HIT ? demand : victim, 0xc0) ||
            !tag_is(LIVE.d_post[i], demand, 0xc0))
            flags |= BAD_TAG;
        if (!data_is(demand, false, false) || !data_is(victim, true, r->state == DIRTY))
            flags |= BAD_DATA;
    }
    if (LIVE.value != seed(ADR_DEMAND + last * r->stride) ||
        LIVE.end != ADR_DEMAND + r->length * r->stride ||
        LIVE.prime != seed(ADR_PRIME & ~0x20000000u) ||
        !data_is(ADR_DEMAND - LINE, true, false) || !data_is(ADR_DEMAND + PAGE, true, false) ||
        !data_is(ADR_VICTIM - LINE, true, false) || !data_is(ADR_VICTIM + PAGE, true, false))
        flags |= BAD_DATA;

    const bool long_walk = r->length == ADR_LINES;
    const bool beam_ok = long_walk
        ? (LIVE.beam[0] & 0x3fe) == 0 && (LIVE.beam[1] & 0x3fe) == 4
        : LIVE.beam[0] == LIVE.beam[1];
    if (!(LIVE.ri[0] & 0x20000u) || ((LIVE.ri[0] ^ LIVE.ri[1]) & ~0x10000u) || !beam_ok)
        flags |= BAD_DEVICE;
    const unsigned lower = LIVE.stamp[2] - LIVE.edge[1], upper = LIVE.stamp[2] - LIVE.edge[0];
    const bool opening_ok = long_walk
        ? lower >= ADR_LONG_FIRST && upper <= ADR_LONG_LAST && upper - lower <= 5
        : lower - ADR_EDGE_AGE < 48 && upper - lower <= 96;

    if (!LIVE.anchored || !opening_ok)
        flags |= BAD_EDGE;
    const unsigned open_half = LIVE.stamp[1] - LIVE.stamp[0] - 1;
    const unsigned close_half = LIVE.stamp[4] - LIVE.stamp[3] - 1;
    const unsigned sync_half = LIVE.synced[1] - LIVE.synced[0] - 1;
    const unsigned phase = 2 * ((LIVE.stamp[2] - phase_origin) % 3) + open_half;
    r->drain = 2 * (LIVE.synced[0] - LIVE.stamp[5]) + sync_half - close_half;
    if (!accu_count_phase_cycles(LIVE.stamp, &r->clocks) ||
        phase != goal ||
        sync_half > 1 || r->drain < 2 || r->drain > 160)
        flags |= BAD_CLOCK;
    r->first_pre = LIVE.d_pre[0];
    r->last_pre = LIVE.d_pre[last];
    r->first_post = LIVE.d_post[0];
    r->last_post = LIVE.d_post[last];
    r->value = LIVE.value;
    r->first_victim = *(volatile uint32_t *)UncachedAddr((void *)ADR_VICTIM);
    r->last_victim = *(volatile uint32_t *)UncachedAddr((void *)(uintptr_t)(ADR_VICTIM + last * r->stride));
    return flags;
}

static void measure_prepared(struct row *r, uint32_t phase_origin, unsigned goal)
{
    LIVE.length = r->length;
    LIVE.prime = phase_origin;
    const bool long_walk = r->length == ADR_LINES;
    LIVE.launch_age = long_walk ? ADR_LONG_EDGE_AGE : ADR_EDGE_AGE;
    prepare(r);
    void (*const run)(const void *, struct live *, unsigned, unsigned) = (void *)ADR_CODE;
    if (long_walk) {
        /* Arm the compare while stopped. The sampler starts the counter
           after warming, with both display windows still closed. */
        vi[3] = 2;
        vi[4] = 0;
        __asm__ volatile("sync" ::: "memory");
    }
    run((void *)ADR_DEMAND, &LIVE, r->stride, goal);
    if (long_walk) {
        vi[0] = 0;
        vi[4] = 0;
        __asm__ volatile("sync" ::: "memory");
    }
    r->flags = inspect(r, phase_origin, goal);

    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    memcpy(r->synced, LIVE.synced, sizeof r->synced);
    memcpy(r->edge, LIVE.edge, sizeof r->edge);
    memcpy(r->ri, LIVE.ri, sizeof r->ri);
    memcpy(r->beam, LIVE.beam, sizeof r->beam);
    memcpy(r->taps, LIVE.taps, sizeof r->taps);
    if (r->witnessed &&
        (r->taps[0] - r->stamp[2] >= r->stamp[3] - r->stamp[2] ||
         r->taps[1] - r->taps[0] >= r->stamp[3] - r->taps[0]))
        r->flags |= BAD_CLOCK;
    r->anchored = LIVE.anchored;
}

static void measure(struct row *r, unsigned pass, unsigned cell, uint32_t phase_origin, bool checkpoints)
{
    if (checkpoints) {
        const unsigned arm = cell / PHASES;
        const unsigned before = check_before[arm / 4];
        *r = (struct row){.pass = pass, .phase = cell % PHASES, .length = 2,
                          .stride = LINE, .gap = before, .state = arm & 1, .witnessed = (arm >> 1) & 1};
        patch_checkpoint(before, r->witnessed);
        patch(LINE, before);
        measure_prepared(r, phase_origin, r->phase);
        return;
    }
    static const uint8_t lengths[SHAPES] = {1, 2, 4, 16};
    const unsigned shape = cell / PHASES;
    *r = (struct row){
        .pass = pass, .phase = cell % PHASES,
        .length = shape < MATRIX ? lengths[shape / SHAPE_ARMS] : (shape == MATRIX ? 1 : ADR_LINES),
        .stride = shape < MATRIX && (shape & STRIDE_ARMS) ? 64 : LINE,
        .gap = shape < MATRIX && (shape & 2) ? ADR_GAP : 0,
        .state = shape < MATRIX ? shape & 1 : (shape == MATRIX ? HIT : shape - MATRIX - 1),
    };
    patch(r->stride, r->gap);
    measure_prepared(r, phase_origin, accu_count_phase_relative(r->phase, phase_origin));
}

struct range { uint16_t lo, hi; };

static const struct row *cell_at(unsigned pass, unsigned shape, unsigned phase)
{
    const unsigned cell = shape * PHASES + phase;
    return &PACKET.rows[pass * CELLS + (pass & 1 ? CELLS - 1 - cell : cell)];
}

static bool common_age(const struct row *const *rows, unsigned count, unsigned lo, unsigned hi)
{
    for (unsigned i = 0; i < count; ++i) {
        const struct row *const r = rows[i];
        const unsigned lower = r->stamp[2] - r->edge[1], upper = r->stamp[2] - r->edge[0];
        if (lo < lower)
            lo = lower;
        if (hi > upper)
            hi = upper;
    }
    return lo <= hi;
}

static void score_row(struct accu_result *result, const struct row *r, struct range band)
{
    accu_timing_check(result, r->clocks, band.lo, band.hi);
    accu_timing_check(result, r->drain, 2, 2);
}

/* Compare replacements at a common age. A dirty neighbor can add a writeback even
 * when the requested data comes from the same address. */
static void score_phase(struct accu_result *result, unsigned pass, unsigned phase)
{
    /* Both strides use the same measured envelopes. Indices are
       prefix length, fast/paced and clean/dirty. These are console
       bands, including the loop and timestamp instructions. */
    static const struct range train[SHAPES][2][2] = {
        {{ {39, 40}, {39, 40} }, { {39, 40}, {39, 40} }},
        {{ {76, 77}, {109, 110} }, { {140, 142}, {150, 152} }},
        {{ {151, 152}, {250, 251} }, { {344, 346}, {372, 374} }},
        {{ {601, 602}, {1096, 1097} }, { {1568, 1570}, {1704, 1706} }},
    };
    static const int16_t dirty_minus_clean[SHAPES][2] = {{0, 0}, {33, 10}, {99, 28}, {495, 136}};
    const struct row *const warm = cell_at(pass, MATRIX, phase);
    const struct row *const long_clean = cell_at(pass, MATRIX + 1, phase);

    const struct row *const long_dirty = cell_at(pass, MATRIX + 2, phase);
    const struct row *const short_controls[] = {warm, cell_at(pass, 0, phase)};
    const struct row *const long_controls[] = {long_clean, long_dirty};
    if (!common_age(short_controls, sizeof short_controls / sizeof *short_controls, 0, UINT32_MAX) ||
        !common_age(long_controls, sizeof long_controls / sizeof *long_controls, ADR_LONG_FIRST, ADR_LONG_LAST))
        PACKET.flags |= BAD_PAIR;
    score_row(result, warm, (struct range){6, 6});
    score_row(result, long_clean, (struct range){4801, 4802});
    score_row(result, long_dirty, (struct range){9051, 9057});

    const int32_t long_delta = (int32_t)long_dirty->clocks - (int32_t)long_clean->clocks;
    /* A matched 4801-clock clean control gives a 4256-clock difference
       at the 9057-clock dirty bound. */
    accu_timing_check(result, long_delta, 4249, long_clean->clocks == 4801 ? 4256 : 4255);
    for (unsigned shape = 0; shape < SHAPES; ++shape) {
        const struct row *arms[SHAPE_ARMS];
        for (unsigned i = 0; i < SHAPE_ARMS; ++i) {
            arms[i] = cell_at(pass, SHAPE_ARMS * shape + i, phase);
            score_row(result, arms[i], train[shape][i / 2 % 2][i % 2]);
        }
        if (!common_age(arms, sizeof arms / sizeof *arms, 0, UINT32_MAX))
            PACKET.flags |= BAD_PAIR;

        for (unsigned spacing = 0; spacing < 2; ++spacing) {
            const unsigned i = 2 * spacing, j = i + STRIDE_ARMS;
            const int32_t adjacent = (int32_t)arms[i + DIRTY]->clocks - (int32_t)arms[i + CLEAN]->clocks;
            const int32_t separated = (int32_t)arms[j + DIRTY]->clocks - (int32_t)arms[j + CLEAN]->clocks;
            const int32_t expected = dirty_minus_clean[shape][spacing];
            accu_timing_check(result, adjacent, expected, expected);
            accu_timing_check(result, separated - adjacent, 0, 0);
        }
    }
}

static void score(struct accu_result *result)
{
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned phase = 0; phase < PHASES; ++phase)
            score_phase(result, pass, phase);
    if (PACKET.flags)
        accu_exact(result, PACKET.flags, 0);
}

static void score_checkpoints(struct accu_result *result)
{
    static const uint8_t close[CHECK_PLANS][2][3] = {
        {{81, 80, 82}, {109, 110, 110}},
        {{93, 92, 94}, {109, 110, 110}},
        {{108, 108, 109}, {118, 119, 119}},
        {{141, 140, 142}, {151, 150, 152}},
    };
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned plan = 0; plan < CHECK_PLANS; ++plan)
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                const struct row *arms[4];
                for (unsigned arm = 0; arm < 4; ++arm) {
                    const unsigned cell = (4 * plan + arm) * PHASES + phase;
                    const struct row *const r = &PACKET.rows[pass * CHECK_CELLS +
                        (pass & 1 ? CHECK_CELLS - 1 - cell : cell)];
                    arms[arm] = r;
                    const unsigned total = close[plan][r->state][phase % 3];
                    const unsigned drain = ADR_GAP - r->gap + 2;
                    accu_timing_check(result, r->clocks, total, total);
                    accu_timing_check(result, r->drain, drain, drain);
                    if (r->witnessed) {
                        const unsigned half = r->stamp[1] - r->stamp[0] - 1;
                        const unsigned first = phase % 3 == 2 ? 40 : 39;
                        const unsigned want_first = (first + half) / 2;
                        const unsigned want_second = (first + r->gap - 1 + half) / 2;
                        accu_timing_check(result, r->taps[0] - r->stamp[2], want_first, want_first);
                        accu_timing_check(result, r->taps[1] - r->stamp[2], want_second, want_second);
                    }
                }
                if (!common_age(arms, sizeof arms / sizeof *arms, 0, UINT32_MAX))
                    PACKET.flags |= BAD_PAIR;
            }
    if (PACKET.flags)
        accu_exact(result, PACKET.flags, 0);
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
    const bool checkpoints = accu_test_argument() == CHECKPOINTS;
    const unsigned cells = checkpoints ? CHECK_CELLS : CELLS;
    const unsigned start = TICKS_READ();
    PACKET = (struct packet){
        .magic = MAGIC, .version = 5, .stride = sizeof(struct row), .expected = PASSES * cells,
        .phase_origin = start,
        .elapsed = start, .cells = cells, .code = ADR_CODE, .loop = ADR_CODE + ADR_LOOP,
        .spacer = ADR_CODE + ADR_SPACER, .live = ADR_LIVE, .demand = ADR_DEMAND,
        .victim = ADR_VICTIM, .prime = ADR_PRIME,
    };

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    saved_mask = *mi_mask;
    accu_on_cleanup(restore);
    *mi_mask = 0x555;
    *mi_mask = 0x080;
    __asm__ volatile("sync" ::: "memory");
    accu_after_cleanup(capture);
    const bool quiet = accu_probe_quiet_ntsc_video();
    PACKET.vi[0] = vi[0];
    PACKET.vi[1] = vi[9];
    PACKET.vi[2] = vi[10];
    PACKET.before = accu_refresh_devices_busy();

    if (!quiet || PACKET.vi[0] || PACKET.vi[1] || PACKET.vi[2] != 0x03ff0000 ||
        PACKET.before || 4 * (adr_end - adr_image) != ADR_BYTES ||
        4 * (adr_loop - adr_image) != ADR_LOOP || 4 * (adr_spacer - adr_image) != ADR_SPACER ||
        (checkpoints && !accu_rdp_entry_phase(&PACKET.phase_origin))) {
        PACKET.flags = BAD_SETUP;
    } else {
        accu_install_code((void *)ADR_CODE, adr_image, ADR_BYTES);
        for (unsigned pass = 0; pass < PASSES; ++pass)
            for (unsigned i = 0; i < cells; ++i) {
                /* The packet crosses the demand indices on long walks.
                   Keep the plan on the runner's disjoint stack until the
                   assembly tag and Count observations are complete. */
                struct row row;
                measure(&row, pass, pass & 1 ? cells - 1 - i : i, PACKET.phase_origin, checkpoints);
                PACKET.rows[PACKET.complete++] = row;
                PACKET.flags |= row.flags;
            }
        PACKET.after = accu_refresh_devices_busy();
        if (PACKET.after)
            PACKET.flags |= BAD_DEVICE;
    }

    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags) {
        if (checkpoints)
            score_checkpoints(result);
        else
            score(result);
    }
}

static const struct accu_parameter_range ranges[] = {{CHECKPOINTS, CHECKPOINTS, 1, "Two-load spacing checkpoints"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_1589 = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_adjacent_replacement_tests) = {
    {ID, "cpu.adjacent-dirty-replacement (CPU clocks)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1589},
    {0},
};
