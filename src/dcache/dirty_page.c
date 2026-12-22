#include "cpu/count_phase.h"
#include "dirty_page_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"

#include <rdk.h>

enum { ID = 1580, MAGIC = 0x44504831, PHASES = 6, PASSES = 2, LINE = 16 };
enum { BAD_SETUP = 1, BAD_TAG = 2, BAD_DATA = 4, BAD_CLOCK = 8, BAD_DEVICE = 16, BAD_EDGE = 32 };
static const unsigned gaps[] = {0, 12, 24, 32, 36, 40, 48};
enum {
    PAGES = 2, TAPS = 2, FIRST_STATES = 2, DOUBLE_GAPS = 2, GAP_COUNT = sizeof gaps / sizeof *gaps,
    PHASE_CELLS = PAGES * TAPS * PHASES,
    MAIN_CELLS = GAP_COUNT * FIRST_STATES * PHASE_CELLS,
    CELLS = MAIN_CELLS + DOUBLE_GAPS * PHASE_CELLS,
    ROWS = PASSES * CELLS,
    FIRST_ADDRESS = DPH_FIRST, VICTIM_ADDRESS = DPH_VICTIM,
};

struct live {
    uint32_t stamp[6], tail[2], ordered, ri[2], beam[2], edge[2], anchored, value[3], prime;
    uint32_t d_pre[3], d_post[3], i_pre[DPH_I_LINES], i_post[DPH_I_LINES], victim_backing[2], dirty, origin;
    uint64_t saved_regs[4];
};
struct row {
    uint32_t visit, gap, phase, dirty, page, prefix, flags, pair_clocks, tail_clocks;
    uint32_t backing[2], second_pc;
    struct live live;
};
struct packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t code, body, scratch, first, victim, next[2], second_victim, third, prime;
    uint32_t vi_control, vi_h, vi_v, before, after, cells, origin;
    struct row rows[ROWS];
};

enum {
    ACCU_dirty_page_data_OFFSET = 0x1a000, ACCU_dirty_page_data_BYTES = 0x4200,
    ACCU_dirty_page_code_OFFSET = ACCU_cop1_zero_code_OFFSET, ACCU_dirty_page_code_BYTES = DPH_CODE_BYTES,
    ACCU_dirty_page_live_OFFSET = ACCU_cop1_zero_live_OFFSET, ACCU_dirty_page_live_BYTES = 0x200,
};
#define LIVE (*(struct live *)ACCU_SCRATCH(dirty_page_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define DATA_START (ACCU_SCRATCH_BASE + ACCU_dirty_page_data_OFFSET)
#define DATA_END (DATA_START + ACCU_dirty_page_data_BYTES)
#define DPH_D_INDEX 0x1fffu
ACCU_SCRATCH_BEFORE(dirty_page_code, dirty_page_live);
ACCU_SCRATCH_BEFORE(dirty_page_live, dirty_page_data);
_Static_assert(DPH_CODE == ACCU_SCRATCH_BASE + ACCU_dirty_page_code_OFFSET &&
               DPH_LIVE == ACCU_SCRATCH_BASE + ACCU_dirty_page_live_OFFSET &&
               sizeof LIVE <= ACCU_dirty_page_live_BYTES &&
               DPH_SECOND_VICTIM >= DATA_START && DPH_VICTIM + DPH_SECOND_STEP + LINE <= DATA_END &&
               (DPH_FIRST ^ DPH_VICTIM) < 0x100000 &&
               (DPH_FIRST & DPH_D_INDEX) == (DPH_VICTIM & DPH_D_INDEX) &&
               ((DPH_FIRST + DPH_SECOND_STEP) & DPH_D_INDEX) == (DPH_SECOND_VICTIM & DPH_D_INDEX) &&
               ((DPH_FIRST ^ (DPH_FIRST + DPH_PRIME_STEP)) & ~0x7ffu) == 0 &&
               ((DPH_LIVE & DPH_D_INDEX) + sizeof LIVE <= (DPH_FIRST & DPH_D_INDEX) ||
                (DPH_LIVE & DPH_D_INDEX) >= ((DPH_FIRST + DPH_PRIME_STEP) & DPH_D_INDEX) + LINE),
               "Dirty-page cache and scratch layout");
_Static_assert(DPH_BODY_OFF + 4 * (1 + DPH_MAX_GAP + DPH_TRACE_WORDS) <= DPH_SAVE_OFF &&
               offsetof(struct live, edge) == DPH_EDGE && offsetof(struct live, i_pre) == DPH_IPRE &&
               offsetof(struct live, victim_backing) == DPH_BACKING && offsetof(struct live, dirty) == DPH_DIRTY &&
               offsetof(struct live, origin) == DPH_ORIGIN &&
               offsetof(struct live, saved_regs) == DPH_SAVED_REGS &&
               sizeof(struct live) == DPH_LIVE_BYTES && sizeof(struct row) == 296 &&
               offsetof(struct packet, rows) == 96 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "Dirty-page timing and packet layout");

extern const uint32_t dph_image[], dph_trace[];
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static const uintptr_t lines[] = {
    DPH_FIRST, DPH_VICTIM, DPH_FIRST + DPH_SECOND_STEP, DPH_VICTIM + DPH_SECOND_STEP,
    DPH_SECOND_VICTIM, DPH_FIRST + DPH_THIRD_STEP, DPH_FIRST + DPH_PRIME_STEP,
};

static uint32_t seed(uintptr_t address, unsigned word)
{
    return 0x4c39bc28u ^ (uint32_t)address ^ (word * 0x15618f23u);
}

static void prepare_data(void)
{
    for (unsigned i = 0; i < sizeof lines / sizeof *lines; ++i)
        data_cache_hit_writeback_invalidate((void *)lines[i], LINE);
    for (unsigned i = 0; i < sizeof lines / sizeof *lines; ++i) {
        volatile uint32_t *const ram = UncachedAddr((void *)lines[i]);
        for (unsigned word = 0; word < LINE / sizeof *ram; ++word)
            ram[word] = seed(lines[i], word);
    }
    __asm__ volatile("sync" ::: "memory");
}

static void slot_program(unsigned old_gap, unsigned gap, bool prefix)
{
    uint32_t *const slots = (void *)(DPH_CODE + DPH_BODY_OFF + 4);
    volatile uint32_t *const ram = UncachedAddr(slots);
    for (unsigned i = 0; i < DPH_TRACE_WORDS; ++i)
        ram[old_gap + i] = 0;
    for (unsigned i = 0; i < DPH_TRACE_WORDS; ++i)
        ram[gap + i] = dph_trace[i];
    if (prefix) {
        ram[gap] = 0;
        ram[gap + DPH_THIRD_SLOT] = 0;
    }
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(slots, (DPH_MAX_GAP + DPH_TRACE_WORDS) * sizeof *slots);
}

static bool tag_is(uint32_t tag, uintptr_t address, unsigned state)
{
    return (tag & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | state);
}

static unsigned inspect(struct row *r)
{
    const struct live *const w = &r->live;
    const uintptr_t second = PACKET.next[r->page];
    const bool first_dirty = r->dirty & 1, second_dirty = r->dirty & 2;
    unsigned flags = 0;
    for (unsigned i = 0; i < DPH_I_LINES; ++i) {
        const uintptr_t address = DPH_CODE + DPH_FIRST_I_LINE + i * 32;
        if (!tag_is(w->i_pre[i], address, 0x80) || !tag_is(w->i_post[i], address, 0x80))
            flags |= BAD_TAG;
    }
    /* TagLo reads either valid D state as 11 (§5.4.8). The ordered
       backing word witnesses whether the victim really wrote back. */
    if (!tag_is(w->d_pre[0], DPH_VICTIM, 0xc0) ||
        !tag_is(w->d_pre[1], DPH_SECOND_VICTIM, 0xc0) ||
        (w->d_pre[2] & 0xc0) || !tag_is(w->d_post[0], DPH_FIRST, 0xc0))
        flags |= BAD_TAG;
    if (r->prefix ? w->d_post[1] != w->d_pre[1] || (w->d_post[2] & 0xc0) :
        !tag_is(w->d_post[1], second, 0xc0) ||
        !tag_is(w->d_post[2], DPH_FIRST + DPH_THIRD_STEP, 0xc0))
        flags |= BAD_TAG;
    if (w->value[0] != seed(DPH_FIRST, 0) ||
        w->value[1] != (r->prefix ? DPH_UNUSED : seed(second, 0)) ||
        w->value[2] != (r->prefix ? DPH_UNUSED : seed(DPH_FIRST + DPH_THIRD_STEP, 0)) ||
        w->prime != seed(DPH_FIRST + DPH_PRIME_STEP, 0))
        flags |= BAD_DATA;

    for (unsigned i = 0; i < sizeof lines / sizeof *lines; ++i) {
        const uintptr_t address = lines[i];
        const volatile uint32_t *const backing = UncachedAddr((void *)address);
        uint32_t expected = seed(address, 0);
        uint32_t observed;
        if (address == DPH_VICTIM) {
            expected = first_dirty ? DPH_DIRTY_FIRST : expected;
            observed = r->backing[0] = w->victim_backing[0];
        } else if (address == DPH_SECOND_VICTIM) {
            expected = second_dirty && !r->prefix ? DPH_DIRTY_SECOND : expected;
            observed = r->backing[1] = w->victim_backing[1];
        } else
            observed = backing[0];

        if (observed != expected)
            flags |= BAD_DATA;
        for (unsigned word = 1; word < LINE / sizeof *backing; ++word)
            if (backing[word] != seed(address, word))
                flags |= BAD_DATA;
    }
    const uint32_t open_half = w->stamp[1] - w->stamp[0] - 1;
    const uint32_t close_half = w->stamp[4] - w->stamp[3] - 1;
    const uint32_t tail_half = w->tail[1] - w->tail[0] - 1;
    r->tail_clocks = 2 * (w->tail[0] - w->stamp[5]) + tail_half - close_half - 2;

    if (!accu_count_phase_cycles(w->stamp, &r->pair_clocks) || tail_half > 1 ||
        2 * ((w->stamp[2] - PACKET.origin) % 3) + open_half != r->phase ||
        w->ordered - w->tail[1] > 64)
        flags |= BAD_CLOCK;
    if (!(w->ri[0] & 0x20000u) || ((w->ri[0] ^ w->ri[1]) & ~0x10000u))
        flags |= BAD_DEVICE;
    if (!w->anchored || w->stamp[2] - w->edge[1] < DPH_EDGE_AGE)
        flags |= BAD_EDGE;
    return flags;
}

static void configure(struct row *r, unsigned pass, unsigned cell)
{
    const bool double_dirty = cell >= MAIN_CELLS;
    if (double_dirty)
        cell -= MAIN_CELLS;
    r->visit = pass;
    r->phase = cell % PHASES;
    r->prefix = cell / PHASES % TAPS;
    r->page = cell / (PHASES * TAPS) % PAGES;
    r->dirty = double_dirty ? 3 : cell / PHASE_CELLS % FIRST_STATES;
    r->gap = gaps[cell / (PHASE_CELLS * (double_dirty ? 1u : FIRST_STATES))];
    r->second_pc = DPH_CODE + DPH_BODY_OFF + 4 * (1 + r->gap);
    r->pair_clocks = 0;
}

static const struct row *cell_at(unsigned pass, unsigned gap, unsigned phase,
                                 unsigned dirty, unsigned page, bool prefix)
{
    const unsigned group = dirty == 3 ? MAIN_CELLS + gap * PHASE_CELLS :
                           (gap * FIRST_STATES + dirty) * PHASE_CELLS;
    const unsigned cell = group + (page * TAPS + prefix) * PHASES + phase;
    return &PACKET.rows[pass * CELLS + (pass & 1 ? CELLS - 1 - cell : cell)];
}

static bool matched_age(const struct row *first, const struct row *second)
{
    const struct live *const a = &first->live, *const b = &second->live;
    return a->stamp[2] - a->edge[1] <= b->stamp[2] - b->edge[0] &&
           b->stamp[2] - b->edge[1] <= a->stamp[2] - a->edge[0];
}

struct timing {
    int32_t first, second, tail;
};

static struct timing score_access(struct accu_result *result, const struct row *pair,
                                  const struct row *prefix, unsigned gap_index)
{
    /* The VR4300 separates refill from writeback (§4.9). These
       console intervals are indexed by the DPC-relative opening. */
    static const uint8_t second[2][GAP_COUNT][PAGES][3] = {
        {{{37, 38, 37}, {45, 45, 45}}, {{34, 35, 34}, {42, 42, 42}},
         {{34, 35, 34}, {42, 42, 42}}, {{34, 34, 34}, {41, 42, 41}},
         {{34, 35, 34}, {42, 42, 42}}, {{35, 34, 35}, {42, 41, 42}},
         {{34, 35, 34}, {42, 42, 42}}},
        {{{70, 71, 70}, {60, 60, 60}}, {{58, 59, 58}, {48, 48, 48}},
         {{46, 47, 46}, {36, 36, 36}}, {{44, 45, 44}, {34, 34, 34}},
         {{45, 45, 45}, {34, 35, 34}}, {{45, 44, 45}, {35, 34, 35}},
         {{45, 45, 45}, {34, 35, 34}}},
    };
    static const uint8_t other_tail[2][GAP_COUNT][3] = {
        {{41, 42, 41}, {41, 42, 41}, {41, 42, 41}, {42, 41, 42},
         {41, 42, 41}, {42, 42, 42}, {41, 42, 41}},
        {{44, 45, 44}, {44, 45, 44}, {44, 45, 44}, {44, 45, 44},
         {45, 44, 45}, {44, 44, 44}, {45, 44, 45}},
    };

    const int32_t gap = pair->gap;
    const struct timing t = {
        (int32_t)prefix->pair_clocks - gap - 3,
        (int32_t)pair->pair_clocks - (int32_t)prefix->pair_clocks + 1,
        pair->tail_clocks,
    };
    if (!matched_age(pair, prefix))
        accu_exact(result, BAD_EDGE, 0);
    accu_timing_check(result, prefix->tail_clocks, 1, 1);

    const unsigned phase = pair->phase % 3;
    const unsigned expected_first = 34 + (phase == 2);
    const unsigned expected_second = second[!!pair->dirty][gap_index][pair->page][phase];
    unsigned expected_tail = pair->page ? other_tail[!!pair->dirty][gap_index][phase] : 34;
    if (pair->dirty == 3)
        expected_tail = pair->page ? 65 + (phase == 1) : 62 + (phase != 1);
    accu_timing_check(result, t.first, expected_first, expected_first);
    accu_timing_check(result, t.second, expected_second, expected_second);
    accu_timing_check(result, t.tail, expected_tail, expected_tail);
    return t;
}

static void score(struct accu_result *result)
{
    for (unsigned pass = 0; pass < PASSES; ++pass) {
        for (unsigned gap = 0; gap < GAP_COUNT; ++gap) {
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                struct timing by_state[3][PAGES];
                const unsigned states = gap < DOUBLE_GAPS ? 3 : 2;
                for (unsigned s = 0; s < states; ++s) {
                    const unsigned dirty = s == 2 ? 3 : s;
                    const struct row *const a = cell_at(pass, gap, phase, dirty, 0, false);
                    const struct row *const b = cell_at(pass, gap, phase, dirty, 1, false);
                    const struct row *const ap = cell_at(pass, gap, phase, dirty, 0, true);
                    const struct row *const bp = cell_at(pass, gap, phase, dirty, 1, true);
                    if (!matched_age(a, b) || !matched_age(ap, bp))
                        accu_exact(result, BAD_EDGE, 0);
                    by_state[s][0] = score_access(result, a, ap, gap);
                    by_state[s][1] = score_access(result, b, bp, gap);
                    const int32_t page = by_state[s][1].second - by_state[s][0].second;
                    accu_timing_check(result, page, dirty ? -11 : 7, dirty ? -10 : 8);
                }
                for (unsigned page = 0; page < PAGES; ++page) {
                    const struct row *const clean = cell_at(pass, gap, phase, 0, page, true);
                    const struct row *const dirty = cell_at(pass, gap, phase, 1, page, true);
                    if (!matched_age(clean, dirty))
                        accu_exact(result, BAD_EDGE, 0);
                    accu_timing_check(result, by_state[1][page].first - by_state[0][page].first, 0, 0);
                    if (states == 3) {
                        const struct row *const a = cell_at(pass, gap, phase, 1, page, false);
                        const struct row *const b = cell_at(pass, gap, phase, 3, page, false);
                        if (!matched_age(a, b))
                            accu_exact(result, BAD_EDGE, 0);
                        const int32_t tail = by_state[2][page].tail - by_state[1][page].tail;
                        accu_timing_check(result, tail, page ? 21 : 28, page ? 21 : 29);
                    }
                }
            }
        }
    }
}

static void capture(struct accu_result *result)
{
    (void)result;
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, rows) + PACKET.complete * sizeof(struct row));
}

/* Compare the page needed for the incoming line with the one used to write back
 * the victim. A single demand can require both accesses. */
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
    PACKET.code = DPH_CODE;
    PACKET.body = DPH_CODE + DPH_BODY_OFF;
    PACKET.scratch = DPH_LIVE;
    PACKET.first = DPH_FIRST;
    PACKET.victim = DPH_VICTIM;
    PACKET.next[0] = DPH_FIRST + DPH_SECOND_STEP;
    PACKET.next[1] = DPH_VICTIM + DPH_SECOND_STEP;
    PACKET.second_victim = DPH_SECOND_VICTIM;
    PACKET.third = DPH_FIRST + DPH_THIRD_STEP;
    PACKET.prime = DPH_FIRST + DPH_PRIME_STEP;
    PACKET.cells = CELLS;
    accu_after_cleanup(capture);

    if (!accu_guard_rcp_origin(&PACKET.origin)) {
        PACKET.flags = BAD_CLOCK;
        accu_exact(result, PACKET.flags, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    const bool quiet = accu_probe_quiet_ntsc_video();
    PACKET.vi_control = vi[0];
    PACKET.vi_h = vi[9];
    PACKET.vi_v = vi[10];
    PACKET.before = accu_refresh_devices_busy();

    if (!quiet || PACKET.vi_control || PACKET.vi_h || PACKET.vi_v != 0x03ff0000 || PACKET.before) {
        PACKET.flags = BAD_SETUP;
    } else {
        accu_install_code((void *)DPH_CODE, dph_image, DPH_CODE_BYTES);
        unsigned previous_gap = 0, previous_prefix = 2;
        for (unsigned pass = 0; pass < PASSES; ++pass) {
            for (unsigned i = 0; i < CELLS; ++i) {
                struct row *const r = &PACKET.rows[PACKET.complete++];
                configure(r, pass, pass & 1 ? CELLS - 1 - i : i);
                if (previous_gap != r->gap || previous_prefix != r->prefix) {
                    slot_program(previous_gap, r->gap, r->prefix);
                    previous_gap = r->gap;
                    previous_prefix = r->prefix;
                }
                prepare_data();
                LIVE.dirty = r->dirty;
                LIVE.origin = PACKET.origin;
                ((void (*)(const uint32_t *, struct live *, const uint32_t *, unsigned))DPH_CODE)
                    ((void *)DPH_FIRST, &LIVE, (void *)(uintptr_t)PACKET.next[r->page], r->phase);
                r->live = LIVE;
                r->flags = inspect(r);
                PACKET.flags |= r->flags;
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

ACCU_TEST_TABLE(accu_dirty_page_tests) = {
    {ID, "cpu.dirty-demand-page-handoff (CPU clocks)", test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY},
    {0},
};
