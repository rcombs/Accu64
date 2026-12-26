#include "ri_dirty_restart_layout.h"
#include "ri_dirty_grid.h"
#include "fault.h"
#include "rdp/rdp_test.h"
#include "ri_collision_layout.h"
#include "scope_mailbox.h"

enum {
    DSR_MAGIC = 0x44535231, /* DSR1 */
    DSR_SHORT = 8, DSR_LONG = 256, DSR_PHASES = 6,
    DSR_EARLY = 128, DSR_PERIOD = DSR_BANK_PERIOD,
    DSR_BAD_TAGS = 32, DSR_BAD_WORDS = 64, DSR_MISSING_PLATEAU = 128,
    DSR_BAD_GRID = 256,
};

static const uint16_t dsr_tails[] __attribute__((section(".rodata.dsr_tails"))) = {0, DSR_SHORT, DSR_LONG};
static const uint16_t dsr_near_leads[] = {1344, 1376, 1408, 1440, 1472};
struct dsr_cut { uint8_t lines, words; };
static const struct dsr_cut dsr_ladder[] = {
    {1, 1}, {1, 2}, {1, 4}, {2, 4}, {3, 4}, {4, 4}, {15, 4}, {16, 4},
};
enum { DSR_BEFORE, DSR_ALLOC, DSR_NEXT_LINE, DSR_ALLOC_DWELL, DSR_NEXT_DWELL, DSR_GEOMETRIES };
struct dsr_admit_geometry { uint8_t tail, words, dwell; };
static const struct dsr_admit_geometry dsr_admit[] = {
    [DSR_BEFORE] = {0, 4, 0}, [DSR_ALLOC] = {1, 1, 0}, [DSR_NEXT_LINE] = {2, 4, 0},
    [DSR_ALLOC_DWELL] = {1, 1, 1}, [DSR_NEXT_DWELL] = {2, 4, 1},
};
static const uint16_t dsr_pair_leads[] = {
    DSR_EARLY, 1516, 1540, 1556, 1557, 1558, 1559, 1560, 1561, 1562, 1563, 1564, 1565, 1588,
};
static const uint16_t dsr_late_leads[] = {
    DSR_EARLY, 1556, 1558, 1560, 1561, 1562, 1563, 1564, 1565, 1566, 1567, 1568, 1569,
    1570, 1571, 1572, 1573, 1574, 1575, 1576, 1580, 1584, 1588,
};
static const uint16_t dsr_space_leads[] = {
    DSR_EARLY, 1516, 1548, 1556, 1560, 1564, 1568, 1572, 1576, 1580, 1584, 1588, 1604,
};
static const uint8_t dsr_space_gaps[] __attribute__((section(".rodata.dsr_space_gaps"))) = {
    0, 12, 24, DSR_SPACE_TOTAL,
};
static const uint16_t dsr_pen_leads[] __attribute__((section(".rodata.dsr_pen_leads"))) = {
    DSR_EARLY, 1516, 1548, 1556, 1560, 1564, 1568, 1572, 1576, 1580, 1584, 1604,
};
static const uint16_t dsr_mix_leads[] __attribute__((section(".rodata.dsr_mix_leads"))) = {
    DSR_EARLY, 1548, 1568, 1578, 1586, 1594, 1602, 1624,
};
static const uint16_t dsr_stream_leads[] = {DSR_STREAM_QUIET, 1696, 1728, 1752, 1776, 1784, 1792, 1800, 1816, 1832};
static const uint8_t dsr_stream_prefixes[] = {7, 8, 9, 10, 12, 16, DSR_STREAM_LINES};
static const uint8_t dsr_stream_dirty_starts[] = {DSR_STREAM_LINES, DSR_STREAM_CLEAN_PREFIX, 0};
static const uint8_t dsr_clock_prefixes[] = {9, 10, 11, 12, 13, 16, DSR_STREAM_LINES};
enum {
    DSR_CLOCK_FIRST = 1660, DSR_CLOCK_STEP = 3, DSR_CLOCK_LEADS = 25, DSR_CLOCK_PHASE = 4,
    DSR_CLOCK_ARMS = 2 * ARRAY_COUNT(dsr_clock_prefixes),
    DSR_CLOCK_STREAMS = (1 + DSR_CLOCK_LEADS) * DSR_CLOCK_ARMS,
    DSR_CLOCK_MARK_FIRST = -48, DSR_CLOCK_MARK_OFFSETS = 61,
    DSR_CLOCK_MARKERS = 3 * DSR_CLOCK_MARK_OFFSETS,
    DSR_CLOCK_GROUP = DSR_CLOCK_STREAMS + DSR_CLOCK_MARKERS,
    DSR_CLOCK_ROWS = 2 * DSR_CLOCK_GROUP,
    DSR_CLOCK_LOAD_CYCLES = 9,
};
_Static_assert(DSR_CLOCK_MARKERS == DSR_CLOCK_STREAMS / 2 + 1,
               "DSR1 independent marker per pair plus one bookend");
enum { DSR_PEN_LOCAL, DSR_PEN_OTHER, DSR_PEN_RESIDENT, DSR_PEN_PLACEMENTS };
enum { DSR_MIX_BEFORE, DSR_MIX_PEN, DSR_MIX_FINAL, DSR_MIX_CUTS };
static const uint8_t dsr_pair_geometries[] = {DSR_BEFORE, DSR_ALLOC, DSR_ALLOC_DWELL};
enum {
    DSR_EARLY_PLANS = DSR_PHASES * (sizeof dsr_tails / sizeof *dsr_tails),
    DSR_PLANS = DSR_EARLY_PLANS + sizeof dsr_near_leads / sizeof *dsr_near_leads,
    DSR_ROWS = VISITS * DSR_PLANS * 4,
    DSR_LADDER_PLANS = DSR_PHASES * (sizeof dsr_ladder / sizeof *dsr_ladder),
    DSR_LADDER_ROWS = VISITS * DSR_LADDER_PLANS * 4,
    DSR_ADMIT_LEADS = 14,
    DSR_ADMIT_PLANS = DSR_ADMIT_LEADS * DSR_PHASES,
    DSR_ADMIT_ROWS = VISITS * DSR_ADMIT_PLANS * 2 * DSR_GEOMETRIES,
    DSR_PAIR_GEOMETRIES = sizeof dsr_pair_geometries / sizeof *dsr_pair_geometries,
    DSR_PAIR_ROWS = VISITS * DSR_PHASES * (sizeof dsr_pair_leads / sizeof *dsr_pair_leads) *
                    2 * DSR_PAIR_GEOMETRIES,
    DSR_LATE_BANK_PLANS = DSR_PHASES * ARRAY_COUNT(dsr_late_leads),
    DSR_LATE_ROWS = VISITS * DSR_LATE_BANK_PLANS * 2 * DSR_PAIR_GEOMETRIES,
    DSR_SPACE_GAPS = ARRAY_COUNT(dsr_space_gaps),
    DSR_SPACE_ARMS = 2 * DSR_SPACE_GAPS,
    DSR_SPACE_ROWS = VISITS * DSR_PHASES * ARRAY_COUNT(dsr_space_leads) * DSR_SPACE_ARMS,
    DSR_PEN_ARMS = 2 * DSR_PEN_PLACEMENTS,
    DSR_PEN_BANK_PLANS = DSR_PHASES * ARRAY_COUNT(dsr_pen_leads),
    DSR_PEN_ROWS = VISITS * 2 * DSR_PEN_BANK_PLANS * DSR_PEN_ARMS,
    DSR_MIX_HISTORIES = 3,
    DSR_MIX_ARMS = DSR_MIX_HISTORIES * DSR_MIX_CUTS,
    DSR_MIX_BANK_PLANS = DSR_PHASES * ARRAY_COUNT(dsr_mix_leads),
    DSR_MIX_ROWS = VISITS * 2 * DSR_MIX_BANK_PLANS * DSR_MIX_ARMS,
    DSR_STREAM_PHASES = 3,
    DSR_STREAM_ARMS = ARRAY_COUNT(dsr_stream_prefixes) * ARRAY_COUNT(dsr_stream_dirty_starts),
    DSR_STREAM_BANK_PLANS = DSR_STREAM_PHASES * ARRAY_COUNT(dsr_stream_leads),
    DSR_STREAM_ROWS = 2 * DSR_STREAM_BANK_PLANS * DSR_STREAM_ARMS,
    DSR_MAX_WORDS = 4 * (DSR_PREFIX + DSR_LONG),
    DSR_VICTIM_WORDS = DSR_CACHE / 4,
    DSR_DISPLACED = DSR_TARGET + 16 * DSR_ADMIT_PREFIX + DSR_SPACE_ROW,
};

struct dsr_trace {
    uint32_t lead, tail, dirty;
    struct edge pre;
    uint32_t open[3], cut[3], close[3];
    struct edge post, next;
    uint32_t i_tags[2], d_errors[2], words[3], done;
};
struct dsr_live {
    struct dsr_trace trace;
    uint64_t saved[10];
    uint32_t limit, dwell;
    uint32_t offer, shift;
    uint32_t pen_prime, pen_tag;
};
struct dsr_row {
    uint32_t visit, plan;
    union { uint32_t cold, geometry; };
    uint32_t phase, flags;
    struct dsr_trace trace;
};
struct dsr_space_row {
    struct dsr_row row;
    uint32_t offer;
};
struct dsr_pen_row {
    struct dsr_space_row shot;
    uint32_t prime_tag;
};
/* The independent ROS1 image consumes this input and returns its full
   register trace. It runs in separate visits from the SW image. */
struct dsr_clock_read { uint32_t lo, ri, hi; };
struct dsr_clock_marker {
    struct dsr_clock_read pre[RCS_PRE_COUNT], post[RCS_POST_COUNT], confirm[2];
    uint32_t stamp[6];
    struct dsr_clock_read prime;
    uint32_t value, tag_before, tag_after, forecast, stage, origin, phase, port, bank;
    int32_t offset;
    uint32_t kind, prime_port, sampler, load, reserved[2], period;
};
struct dsr_clock_row {
    uint32_t is_marker, flags;
    union {
        struct {
            struct dsr_space_row stream;
            uint32_t scheduling_origin;
        };
        struct dsr_clock_marker marker;
    };
};
struct dsr_packet {
    uint32_t magic, version, parameter, flags, complete, expected, stride, elapsed;
    uint32_t code, store, restart, target, victim, origin, boot_stamp, boot_vertical, boot_horizontal;
    uint32_t initial_ri, final_ri, busy_before, busy_after;
    uint32_t saved[RFH_VI_WORDS], before[RFH_VI_WORDS], after[RFH_VI_WORDS], restored[RFH_VI_WORDS];
    union {
        struct dsr_row rows[DSR_ADMIT_ROWS];
        struct dsr_space_row space[DSR_SPACE_ROWS];
        struct dsr_pen_row pen[DSR_PEN_ROWS];
        struct dsr_row mix[DSR_MIX_ROWS];
        struct dsr_space_row stream[DSR_STREAM_ROWS];
        struct dsr_clock_row clock[DSR_CLOCK_ROWS];
    };
};

enum {
    ACCU_dsr_code_OFFSET = ACCU_refresh_field_code_OFFSET, ACCU_dsr_code_BYTES = DSR_CODE_BYTES,
    ACCU_dsr_live_OFFSET = ACCU_dsr_code_OFFSET + ACCU_dsr_code_BYTES,
    ACCU_dsr_live_BYTES = DSR_WORK_BYTES,
};
#define DSR_PACKET (*(struct dsr_packet *)ACCU_SCRATCH(probe_packet))
#define DSR_WORK ((volatile struct dsr_live *)UncachedAddr(ACCU_SCRATCH(dsr_live)))
extern const uint32_t dsr_image[], dsr_store[], dsr_restart[], dsr_word_cut[];
extern const uint32_t dsr_admit_image[], dsr_admit_store[], dsr_admit_restart[];
extern const uint32_t dsr_pair_image[], dsr_pair_store[], dsr_pair_restart[];
extern const uint32_t dsr_falling_image[];
extern const uint32_t dsr_space_image[], dsr_space_store[], dsr_space_restart[];
extern const uint32_t dsr_pen_image[], dsr_pen_store[], dsr_pen_restart[], dsr_pen_fall_image[];
extern const uint32_t dsr_mix_image[], dsr_mix_store[], dsr_mix_restart[], dsr_mix_fall_image[];
extern const uint32_t dsr_stream_image[], dsr_stream_store[], dsr_stream_restart[], dsr_stream_fall_image[];
extern const uint32_t dsr_grid_load_slot[], dsr_grid_branch_slot[], dsr_grid_save_slot[], dsr_grid_gate[];
extern const uint32_t dsr_grid_load[], dsr_grid_save[];
extern const uint32_t ros_sampler[], ros_load[];

ACCU_SCRATCH_CHECK(dsr_code, DSR_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(dsr_live, DSR_WORK_BYTES, 8);
ACCU_SCRATCH_BEFORE(dsr_live, grant_release_code);
_Static_assert(RCD_BYTES <= ACCU_grant_release_code_BYTES && !(ACCU_grant_release_code_OFFSET & 31) &&
               sizeof(struct dsr_clock_marker) <= DSR_WORK_BYTES &&
               offsetof(struct dsr_clock_marker, stamp) == RCD_STAMP &&
               offsetof(struct dsr_clock_marker, forecast) == RCD_EDGE &&
               offsetof(struct dsr_clock_marker, period) == RCD_SLOT_VALUE &&
               sizeof(struct dsr_clock_row) == 220, "DSR1 independent marker and packet layout");
ACCU_SCRATCH_BEFORE(dsr_code, dsr_live);
_Static_assert(sizeof(struct dsr_trace) == DSR_TRACE_BYTES && sizeof(struct dsr_live) == DSR_WORK_BYTES &&
               offsetof(struct dsr_trace, pre) == DSR_PRE && offsetof(struct dsr_trace, open) == DSR_OPEN &&
               offsetof(struct dsr_trace, post) == DSR_POST && offsetof(struct dsr_trace, done) == DSR_DONE &&
               offsetof(struct dsr_live, saved) == DSR_SAVED &&
               offsetof(struct dsr_live, limit) == DSR_LIMIT &&
               offsetof(struct dsr_live, dwell) == DSR_DWELL &&
               offsetof(struct dsr_live, offer) == DSR_SPACE_OFFER &&
               offsetof(struct dsr_live, shift) == DSR_SPACE_SHIFT &&
               offsetof(struct dsr_live, pen_prime) == DSR_PEN_PRIME &&
               offsetof(struct dsr_live, pen_tag) == DSR_PEN_TAG &&
               sizeof(struct dsr_row) == 136 && sizeof(struct dsr_space_row) == 140 &&
               sizeof(struct dsr_pen_row) == 144 &&
               offsetof(struct dsr_packet, rows) == 212 && sizeof DSR_PACKET <= ACCU_probe_packet_BYTES &&
               DSR_LATE_ROWS <= DSR_ADMIT_ROWS,
               "DSR1 sampler and packet layout");
_Static_assert(DSR_CODE == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET &&
               DSR_VICTIM + DSR_CACHE + DSR_BIAS == DSR_TARGET &&
               DSR_BIAS + 4 * DSR_MAX_WORDS < DSR_CACHE &&
               (DSR_VICTIM >> 20) == ((DSR_TARGET + 4 * DSR_MAX_WORDS) >> 20) &&
               ACCU_dsr_live_OFFSET + DSR_WORK_BYTES < DSR_VICTIM - ACCU_SCRATCH_BASE - 16 &&
               DSR_SPACE_ROW % DSR_CACHE == 0 &&
               DSR_TARGET + 4 * DSR_MAX_WORDS + 16 < DSR_DISPLACED - 16 &&
               (DSR_DISPLACED >> 20) == (DSR_TARGET >> 20) &&
               DSR_DISPLACED + 32 < ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET,
               "DSR1 same-bank disjoint work and two congruent data spans");
_Static_assert((DSR_PEN_REMOTE - DSR_PEN_TARGET) % DSR_CACHE == 0 &&
               (DSR_PEN_REMOTE >> 20) != (DSR_PEN_TARGET >> 20) &&
               DSR_PEN_REMOTE - 16 > DSR_DISPLACED + 32 &&
               DSR_PEN_REMOTE + 32 < ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET,
               "DSR1 remote line and guards within the fixture arena");
_Static_assert(((DSR_STREAM_VICTIM - 16) >> 11) == ((DSR_STREAM_VICTIM + DSR_STREAM_BYTES + 15) >> 11) &&
               ((DSR_TARGET - 16) >> 11) == ((DSR_TARGET + DSR_STREAM_BYTES + 15) >> 11),
               "Each stream and its guards fit in one RDRAM row");

static uint32_t dsr_seed(uintptr_t address)
{
    return DSR_SEED ^ (address & 0x1fffffffu);
}

static void dsr_seed_words(uintptr_t address, unsigned words)
{
    uint8_t *const cached = (void *)address;
    data_cache_hit_writeback_invalidate(cached - 16, 4 * words + 32);
    volatile uint32_t *const ram = UncachedAddr(cached);
    for (int i = -4; i < (int)words + 4; ++i)
        ram[i] = dsr_seed(address + 4 * (intptr_t)i);
}

static uint32_t dsr_count_half(const uint32_t s[3])
{
    return s[1] - s[0] - 1;
}

static bool dsr_taps(const uint32_t s[3], unsigned ticks)
{
    return dsr_count_half(s) <= 1 && s[2] - s[0] == ticks;
}

static int dsr_clocks(const uint32_t start[3], const uint32_t end[3])
{
    return 2 * (int32_t)(end[0] - start[2]) +
           (int)dsr_count_half(end) - (int)dsr_count_half(start);
}

static void dsr_restore(void)
{
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (refresh_read(regs[i]) != DSR_PACKET.saved[i])
            refresh_write(regs[i], DSR_PACKET.saved[i]);
}

static void dsr_capture(struct accu_result *result)
{
    struct dsr_packet *const p = &DSR_PACKET;
    p->elapsed = refresh_count() - p->elapsed;
    p->busy_after = accu_refresh_devices_busy();
    p->final_ri = refresh_read(RI_REFRESH);
    rfh_vi(p->restored);
    for (unsigned i = 0; i < VI_REGS; ++i)
        if (p->restored[i] != p->saved[i])
            p->flags |= BAD_RESTORE;
    if (p->busy_after != p->busy_before || !rfh_ri(p->final_ri, p->initial_ri))
        p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(RFH_ID, p, offsetof(struct dsr_packet, rows) + p->complete * p->stride);
}

static unsigned dsr_words(const struct dsr_trace *s, struct dsr_cut cut, bool paired, int shift,
                          bool remote_pen)
{
    const unsigned replaced = 4 * (cut.lines + s->tail);
    const unsigned written = shift > 0 ? 4 * cut.lines : replaced - (4 - cut.words);
    const unsigned first_victim = DSR_BIAS / 4;
    const unsigned terminal_word = (DSR_TERMINAL_VICTIM - DSR_VICTIM) / 4 + 3;
    const volatile uint32_t *const victim = (void *)(DSR_VICTIM | 0x20000000u);
    const volatile uint32_t *const target = (void *)(DSR_TARGET | 0x20000000u);
    const unsigned offsets[] = {first_victim + 3, first_victim + replaced - 1, first_victim + replaced + 3};
    for (unsigned i = 0; i < 3; ++i) {
        const bool dirty = paired ? offsets[i] == terminal_word && terminal_word < first_victim + replaced
                                 : i < 2;
        const uint32_t want = s->dirty && dirty ? DSR_DIRTY : dsr_seed(DSR_VICTIM + 4 * offsets[i]);
        if (s->words[i] != want)
            return DSR_BAD_WORDS;
    }
    for (int i = -4; i < DSR_VICTIM_WORDS + 4; ++i) {
        const bool dirty = paired ? i == (int)terminal_word :
            i >= 0 && i < DSR_VICTIM_WORDS && (i & 3) == 3;
        const uint32_t want = s->dirty && dirty ? DSR_DIRTY : dsr_seed(DSR_VICTIM + 4 * (intptr_t)i);
        if (victim[i] != want)
            return DSR_BAD_WORDS;
    }
    for (int i = -4; i < DSR_MAX_WORDS + 4; ++i) {
        const bool pen = i >= 4 * (DSR_ADMIT_PREFIX - 1) && i < 4 * DSR_ADMIT_PREFIX;
        const uint32_t want = i >= 0 && (unsigned)i < written && !(remote_pen && pen)
                              ? DSR_MARK : dsr_seed(DSR_TARGET + 4 * (intptr_t)i);
        if (target[i] != want)
            return DSR_BAD_WORDS;
    }
    if (shift >= 0) {
        const volatile uint32_t *const displaced = (void *)(DSR_DISPLACED | 0x20000000u);
        for (int i = -4; i < 8; ++i) {
            const uint32_t want = shift && i == 0 ? DSR_MARK : dsr_seed(DSR_DISPLACED + 4 * (intptr_t)i);
            if (displaced[i] != want)
                return DSR_BAD_WORDS;
        }
    }
    return 0;
}

static unsigned dsr_check(const struct dsr_row *r, bool cold, bool falling, uint32_t origin, uint32_t ri,
                          unsigned pre_errors, bool single_span, bool grid)
{
    const struct dsr_trace *const s = &r->trace;
    if (!s->done)
        return BAD_PROGRESS;
    unsigned flags = 0;
    const uint32_t age = s->open[2] - (grid ? s->cut[0] : s->pre.count.hi);
    const bool span_ok = single_span ? s->close[0] - s->open[2] <= 2048 :
        dsr_taps(s->cut, 3) && s->cut[0] - s->open[2] <= 2048 && s->close[0] - s->cut[2] <= 12000;
    if (!dsr_taps(s->open, 4) || !dsr_taps(s->close, 3) || !span_ok ||
        2 * ((s->open[2] - origin) % 3) + dsr_count_half(s->open) != r->phase ||
        age < s->lead || age > s->lead + 80 || s->post.count.lo - s->close[2] > 64)
        flags |= BAD_TRACE;
    if (!rfh_ri(s->pre.ri, ri) || !rfh_ri(s->post.ri, ri) || !rfh_ri(s->next.ri, ri) ||
        (s->pre.ri & BANK) != (falling ? 0 : BANK) || (s->post.ri ^ s->next.ri) != BANK ||
        s->pre.count.hi - s->pre.count.lo > 96 || s->post.count.hi - s->post.count.lo > 96 ||
        s->next.count.hi - s->next.count.lo > 96 || s->next.count.hi - s->post.count.hi > 6064)
        flags |= BAD_TRACE;
    if (s->lead == DSR_EARLY && s->tail != DSR_LONG &&
        (((s->pre.ri ^ s->post.ri) & BANK) || s->post.count.hi - s->pre.count.lo >= DSR_PERIOD - 8))
        flags |= BAD_TRACE;
    if (s->tail == DSR_LONG && s->close[0] - s->cut[2] < 2 * DSR_PERIOD)
        flags |= BAD_TRACE;
    if (s->d_errors[0] != pre_errors || s->d_errors[1] || (cold ? (s->i_tags[0] & 0x80) != 0 :
        !rfh_tag(s->i_tags[0], DSR_RESTART, 0x0fffff80, 0x80)) ||
        !rfh_tag(s->i_tags[1], DSR_RESTART, 0x0fffff80, 0x80))
        flags |= DSR_BAD_TAGS;
    return flags;
}

static void dsr_install(uint32_t image[DSR_CODE_BYTES / 4], const uint32_t *source, unsigned words)
{
    memcpy(image, source, DSR_CODE_BYTES);
    if (words < 4) {
        uint32_t *const branch = image + (dsr_store - dsr_image) + words;
        branch[0] = dsr_word_cut[0];
        branch[1] = dsr_word_cut[1];
    }
    accu_install_code(ACCU_SCRATCH(dsr_code), image, DSR_CODE_BYTES);
}

static void dsr_launch(const struct dsr_packet *p, struct dsr_row *r, struct dsr_cut cut,
                       bool cold, unsigned dwell, unsigned phase)
{
    DSR_WORK->trace = r->trace;
    DSR_WORK->limit = DSR_TARGET + 16 * cut.lines;
    DSR_WORK->dwell = dwell;
    ((void (*)(volatile struct dsr_live *, uintptr_t, uint32_t, unsigned))DSR_CODE)
        (DSR_WORK, cold ? DSR_RESTART : DSR_RESTART + 0x4000, p->origin, phase);
    r->trace = DSR_WORK->trace;
}

static void dsr_seed_train(void)
{
    dsr_seed_words(DSR_VICTIM, DSR_VICTIM_WORDS);
    dsr_seed_words(DSR_TARGET, DSR_MAX_WORDS);
}

static void dsr_measure(struct dsr_packet *p, struct dsr_row *r, struct dsr_cut cut,
                        bool cold, bool dwell, bool falling)
{
    dsr_seed_train();
    dsr_launch(p, r, cut, cold, dwell, r->phase);
    r->flags = dsr_check(r, cold, falling, p->origin, p->initial_ri, 0, false, false);
    if (r->trace.done)
        r->flags |= dsr_words(&r->trace, cut, p->version >= 5, -1, false);
    p->flags |= r->flags;
}

static void dsr_spacing_sweep(struct dsr_packet *p, unsigned parameter)
{
    const struct dsr_cut cut = {DSR_ADMIT_PREFIX, 1};
    const unsigned cells = DSR_SPACE_ROWS / VISITS;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != (parameter == DSR_SPACE_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - 1 - i : i;
            const unsigned arm = cell % DSR_SPACE_ARMS;
            const unsigned plan = cell / DSR_SPACE_ARMS;
            const unsigned gap = dsr_space_gaps[arm % DSR_SPACE_GAPS];
            const unsigned shift = arm >= DSR_SPACE_GAPS ? DSR_SPACE_ROW : 0;
            const unsigned phase = plan % DSR_PHASES;
            const unsigned lead = dsr_space_leads[plan / DSR_PHASES];
            struct dsr_space_row *const s = &p->space[p->complete++];
            struct dsr_row *const r = &s->row;
            *r = (struct dsr_row){.visit = visit, .plan = plan, .geometry = arm, .phase = phase,
                                 .trace = {.lead = lead == DSR_EARLY ? lead : lead - DSR_SPACE_GATE_SHIFT,
                                           .tail = 1}};
            dsr_seed_train();
            dsr_seed_words(DSR_DISPLACED, 4);
            DSR_WORK->shift = shift;
            dsr_launch(p, r, cut, false, 4 * gap, phase);
            s->offer = DSR_WORK->offer;
            r->flags = dsr_check(r, false, false, p->origin, p->initial_ri, 0, false, false);
            if (r->trace.done) {
                if (s->offer - r->trace.cut[0] > 128 || r->trace.close[0] - s->offer > 2048)
                    r->flags |= BAD_TRACE;
                r->flags |= dsr_words(&r->trace, cut, true, shift, false);
            }
            p->flags |= r->flags;
            if (p->flags)
                return;
        }
    }
}

static bool dsr_image_matches(const uint32_t image[DSR_CODE_BYTES / 4]);

static unsigned dsr_mix_words(const struct dsr_trace *s, unsigned cut)
{
    const uintptr_t victims[] = {DSR_PEN_VICTIM, DSR_TERMINAL_VICTIM};
    for (unsigned i = 0; i < ARRAY_COUNT(victims); ++i) {
        const bool dirty = s->dirty & (1u << i);
        const uint32_t expected = dirty && cut > i ? DSR_DIRTY : dsr_seed(victims[i] + 12);
        if (s->words[i] != expected)
            return DSR_BAD_WORDS;
    }

    const volatile uint32_t *const victim = UncachedAddr((const void *)DSR_VICTIM);
    for (int i = -4; i < DSR_VICTIM_WORDS + 4; ++i) {
        const uintptr_t address = DSR_VICTIM + 4 * (intptr_t)i;
        const bool pen = address == DSR_PEN_VICTIM + 12 && (s->dirty & DSR_MIX_DIRTY_PEN);
        const bool final = address == DSR_TERMINAL_VICTIM + 12 && (s->dirty & DSR_MIX_DIRTY_FINAL);
        if (victim[i] != (pen || final ? DSR_DIRTY : dsr_seed(address)))
            return DSR_BAD_WORDS;
    }

    const volatile uint32_t *const target = UncachedAddr((const void *)DSR_TARGET);
    const unsigned written = 4 * DSR_MIX_PREFIX + (cut == DSR_MIX_FINAL ? 5 : cut);
    for (int i = -4; i < DSR_MAX_WORDS + 4; ++i) {
        const uintptr_t address = DSR_TARGET + 4 * (intptr_t)i;
        const uint32_t expected = (unsigned)i < written ? DSR_MARK : dsr_seed(address);
        if (target[i] != expected)
            return DSR_BAD_WORDS;
    }
    return 0;
}

static void dsr_mix_install(uint32_t image[DSR_CODE_BYTES / 4], bool falling, bool grid)
{
    const uint32_t *const source = falling ? dsr_mix_fall_image : dsr_mix_image;
    if (!grid) {
        dsr_install(image, source, 4);
        return;
    }
    memcpy(image, source, DSR_CODE_BYTES);
    /* Both polarity images have the same layout. These three sites
       run outside the measured stores and closing triplet. */
    uint32_t *const load = image + (dsr_grid_load_slot - dsr_mix_image);
    load[0] = dsr_grid_load[0];
    load[1] = dsr_grid_load[1];
    image[dsr_grid_save_slot - dsr_mix_image] = dsr_grid_save[0];
    const int offset = dsr_grid_gate - dsr_grid_branch_slot - 1;
    image[dsr_grid_branch_slot - dsr_mix_image] = 0x10000000u | ((unsigned)offset & 0xffffu);
    accu_install_code(ACCU_SCRATCH(dsr_code), image, DSR_CODE_BYTES);
}

static void dsr_mix_sweep(struct dsr_packet *p, unsigned parameter, bool grid,
                          uint32_t image[DSR_CODE_BYTES / 4])
{
    const unsigned cells = DSR_MIX_ROWS / VISITS;
    bool installed_falling = false;
    uint32_t epoch = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != (parameter == DSR_MIX_REVERSE || parameter == DSR_GRID_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - 1 - i : i;
            const unsigned arm = cell % DSR_MIX_ARMS, plan = cell / DSR_MIX_ARMS;
            const unsigned phase = plan % DSR_PHASES;
            const unsigned history = arm / DSR_MIX_CUTS, cut = arm % DSR_MIX_CUTS;
            const unsigned dirty = history == 2 ? DSR_MIX_DIRTY_PEN | DSR_MIX_DIRTY_FINAL : history;
            const bool falling = plan >= DSR_MIX_BANK_PLANS;
            const unsigned lead = dsr_mix_leads[plan % DSR_MIX_BANK_PLANS / DSR_PHASES];
            if (falling != installed_falling) {
                if (!dsr_image_matches(image)) {
                    p->flags = DSR_BAD_WORDS;
                    return;
                }
                dsr_mix_install(image, falling, grid);
                installed_falling = falling;
            }
            struct dsr_row *const r = &p->mix[p->complete++];
            *r = (struct dsr_row){.visit = visit, .plan = plan, .geometry = arm, .phase = phase,
                .trace = {.lead = lead, .tail = cut, .dirty = dirty}};
            dsr_seed_train();
            const bool first = i % DSR_MIX_ARMS == 0;
            if (grid) {
                DSR_WORK->shift = epoch;
                DSR_WORK->pen_prime = !first;
            }
            dsr_launch(p, r, (struct dsr_cut){DSR_MIX_PREFIX, 4}, false, cut, phase);
            r->flags = dsr_check(r, false, falling, p->origin, p->initial_ri, 0, true, grid);
            if (grid && r->trace.done) {
                const uint32_t edge = r->trace.cut[0], pre = r->trace.pre.count.hi;
                if (first)
                    epoch = pre;
                const uint32_t distance = edge - epoch;
                /* BANK is sampled by dsr_check. The parity of elapsed
                   refresh periods does not determine that observation. */
                if ((first && edge != pre) || distance % DSR_PERIOD ||
                    !dsr_grid_near(edge, pre))
                    r->flags |= DSR_BAD_GRID;
            }
            if (r->trace.done)
                r->flags |= dsr_mix_words(&r->trace, cut);
            p->flags |= r->flags;
            if (p->flags)
                return;
        }
    }
}

static unsigned dsr_pen_words(bool remote)
{
    const volatile uint32_t *const ram = UncachedAddr((const void *)DSR_PEN_REMOTE);
    for (int i = -4; i < 8; ++i) {
        const uint32_t expected = remote && i >= 0 && i < 4 ? DSR_MARK :
                                  dsr_seed(DSR_PEN_REMOTE + 4 * (intptr_t)i);
        if (ram[i] != expected)
            return DSR_BAD_WORDS;
    }
    return 0;
}

static void dsr_pen_sweep(struct dsr_packet *p, unsigned parameter, uint32_t image[DSR_CODE_BYTES / 4])
{
    const struct dsr_cut cut = {DSR_ADMIT_PREFIX, 1};
    const unsigned cells = DSR_PEN_ROWS / VISITS;
    bool installed_falling = false;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != (parameter == DSR_PEN_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - 1 - i : i;
            const unsigned arm = cell % DSR_PEN_ARMS, plan = cell / DSR_PEN_ARMS;
            const unsigned phase = plan % DSR_PHASES;
            const unsigned placement = arm / 2, gap = 24 * (arm & 1);
            const bool falling = plan >= DSR_PEN_BANK_PLANS;
            const bool remote = placement == DSR_PEN_OTHER, resident = placement == DSR_PEN_RESIDENT;
            const unsigned lead = dsr_pen_leads[plan % DSR_PEN_BANK_PLANS / DSR_PHASES];
            const uintptr_t prime = resident ? DSR_PEN_TARGET : DSR_PEN_VICTIM;
            /* Match the predicted terminal opening without changing the
               CPU phase gate or the measured penultimate-to-SW schedule. */
            const int advance = DSR_SPACE_GATE_SHIFT + DSR_PEN_ROUTE_CLOCKS / 2 +
                                (remote ? 4 : resident ? -19 : 0);
            if (falling != installed_falling) {
                if (!dsr_image_matches(image)) {
                    p->flags = DSR_BAD_WORDS;
                    return;
                }
                dsr_install(image, falling ? dsr_pen_fall_image : dsr_pen_image, 4);
                installed_falling = falling;
            }
            struct dsr_pen_row *const entry = &p->pen[p->complete++];
            struct dsr_row *const r = &entry->shot.row;
            *entry = (struct dsr_pen_row){.shot.row = {.visit = visit, .plan = plan, .geometry = arm, .phase = phase,
                .trace = {.lead = lead == DSR_EARLY ? lead : lead - advance, .tail = 1}}};
            dsr_seed_train();
            dsr_seed_words(DSR_PEN_REMOTE, 4);
            DSR_WORK->shift = remote ? DSR_PEN_REMOTE : DSR_PEN_TARGET;
            DSR_WORK->pen_prime = prime;
            dsr_launch(p, r, cut, false, 4 * gap, phase);
            entry->shot.offer = DSR_WORK->offer;
            entry->prime_tag = DSR_WORK->pen_tag;
            r->flags = dsr_check(r, false, falling, p->origin, p->initial_ri, resident, false, false);
            if (r->trace.done) {
                if (entry->shot.offer - r->trace.cut[0] > 128 ||
                    r->trace.close[0] - entry->shot.offer > 2048)
                    r->flags |= BAD_TRACE;
                if (!rfh_tag(entry->prime_tag, prime, 0x0fffffc0, 0xc0))
                    r->flags |= DSR_BAD_TAGS;
                r->flags |= dsr_words(&r->trace, cut, true, -1, remote) | dsr_pen_words(remote);
            }
            p->flags |= r->flags;
            if (p->flags)
                return;
        }
    }
}

static void dsr_admission_sweep(struct dsr_packet *p, unsigned parameter, bool paired,
                                bool late, uint32_t image[DSR_CODE_BYTES / 4])
{
    const unsigned geometries = paired ? DSR_PAIR_GEOMETRIES : DSR_GEOMETRIES;
    const bool reverse_first = parameter == DSR_ADMIT_REVERSE || parameter == DSR_PAIR_REVERSE ||
                               parameter == DSR_LATE_REVERSE;
    bool installed_falling = false;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != reverse_first;
        const unsigned cells = p->expected / VISITS;
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - 1 - i : i;
            const unsigned slot = paired && !late ? cell / 2 % geometries : cell % geometries;
            const unsigned geometry = paired ? dsr_pair_geometries[slot] : slot;
            const unsigned dirty = late ? 0 : paired ? cell % 2 : cell / geometries % 2;
            const unsigned plan = cell / ((late ? 1 : 2) * geometries);
            const bool falling = late && plan >= DSR_LATE_BANK_PLANS;
            const unsigned lead = (late ? plan % DSR_LATE_BANK_PLANS : plan) / DSR_PHASES;
            const unsigned near = dirty ? 1356 : 1516;
            const struct dsr_admit_geometry *const g = &dsr_admit[geometry];
            if (falling != installed_falling) {
                if (!dsr_image_matches(image)) {
                    p->flags = DSR_BAD_WORDS;
                    return;
                }
                dsr_install(image, falling ? dsr_falling_image : dsr_pair_image, 4);
                installed_falling = falling;
            }
            struct dsr_row *const r = &p->rows[p->complete++];
            *r = (struct dsr_row){
                .visit = visit, .plan = plan, .geometry = geometry, .phase = plan % DSR_PHASES,
                .trace = {.lead = late ? dsr_late_leads[lead] : paired ? dsr_pair_leads[lead] :
                                  lead ? near + 6 * (lead - 1) : DSR_EARLY,
                          .tail = g->tail, .dirty = dirty},
            };
            dsr_measure(p, r, (struct dsr_cut){DSR_ADMIT_PREFIX, g->words}, false, g->dwell, falling);
            if (p->flags)
                return;
        }
    }
}

static bool dsr_image_matches(const uint32_t image[DSR_CODE_BYTES / 4])
{
    const volatile uint32_t *const code = (void *)(DSR_CODE | 0x20000000u);
    for (unsigned i = 0; i < DSR_CODE_BYTES / 4; ++i)
        if (code[i] != image[i])
            return false;
    return true;
}

static void dsr_score(struct accu_result *result, const struct dsr_packet *p)
{
    static const int prefix_expected[2][3] = {{785, 784, 786}, {1124, 1123, 1123}};
    const struct dsr_row *arms[VISITS][DSR_EARLY_PLANS][2][2];
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct dsr_row *const row = &p->rows[i];
        if (row->plan < DSR_EARLY_PLANS)
            arms[row->visit][row->plan][row->trace.dirty][row->cold] = row;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned plan = 0; plan < DSR_EARLY_PLANS; ++plan) {
            const unsigned phase = plan % 3;
            const unsigned tail = dsr_tails[plan / DSR_PHASES];
            int32_t latest_lo = INT32_MIN, earliest_hi = INT32_MAX;
            int prefix[2][2], resume[2][2];
            for (unsigned dirty = 0; dirty < 2; ++dirty)
                for (unsigned cold = 0; cold < 2; ++cold) {
                    const struct dsr_trace *const s = &arms[visit][plan][dirty][cold]->trace;
                    const int32_t lo = s->open[2] - s->pre.count.hi;
                    const int32_t hi = s->open[2] - s->pre.count.lo;
                    latest_lo = lo > latest_lo ? lo : latest_lo;
                    earliest_hi = hi < earliest_hi ? hi : earliest_hi;
                    prefix[dirty][cold] = dsr_clocks(s->open, s->cut);
                    resume[dirty][cold] = dsr_clocks(s->cut, s->close);
                    const int expected = prefix_expected[dirty][phase];
                    accu_timing_check(result, prefix[dirty][cold], expected, expected);
                }
            const int gap = latest_lo > earliest_hi ? 2 * (latest_lo - earliest_hi) : 0;
            accu_timing_check(result, gap, 0, 0);

            const int transition = prefix_expected[1][phase] - prefix_expected[0][phase];
            for (unsigned cold = 0; cold < 2; ++cold)
                accu_timing_check(result, prefix[1][cold] - prefix[0][cold], transition, transition);

            /* The two short intervals finish before the next refresh
               opportunity. Compare absolute times and matched penalties.
               A terminal train can differ even at equal nominal counts. */
            if (tail == DSR_LONG)
                continue;
            const int warm[] = {tail ? 397 : 7, tail ? 565 - (phase == 2) : 7};
            const int displaced[] = {tail ? 454 : 58, tail ? 616 : 61 + (phase == 2)};
            for (unsigned dirty = 0; dirty < 2; ++dirty) {
                accu_timing_check(result, resume[dirty][0], warm[dirty], warm[dirty]);
                accu_timing_check(result, resume[dirty][1], displaced[dirty], displaced[dirty]);
                const int delta = displaced[dirty] - warm[dirty];
                accu_timing_check(result, resume[dirty][1] - resume[dirty][0], delta, delta);
            }
        }
}

static void dsr_score_ladder(struct accu_result *result, const struct dsr_packet *p)
{
    /* CPU clocks by victim state and opening phase modulo three.
       Each line of the table is a separate terminal capture. */
    static const struct {
        uint16_t prefix[2][3];
        uint8_t cold[2][3];
    } expected[] __attribute__((section(".rodata.dsr_ladder_expected"))) = {
        {{  {57,   56,   57},   {57,   56,   57}}, {{57, 57, 58}, {71, 71, 70}}}, /* One word */
        {{  {59,   58,   59},   {59,   58,   59}}, {{58, 58, 58}, {69, 69, 68}}}, /* Two words */
        {{  {66,   65,   66},   {66,   65,   66}}, {{57, 57, 58}, {62, 62, 61}}}, /* One line */
        {{ {113,  112,  114},  {137,  136,  136}}, {{58, 58, 58}, {61, 61, 62}}},
        {{ {161,  160,  162},  {207,  206,  207}}, {{58, 58, 58}, {62, 62, 61}}},
        {{ {209,  208,  210},  {278,  277,  277}}, {{58, 58, 58}, {61, 61, 62}}},
        {{ {737,  736,  738}, {1053, 1052, 1053}}, {{58, 58, 58}, {62, 62, 61}}},
        {{ {785,  784,  786}, {1124, 1123, 1123}}, {{58, 58, 58}, {61, 61, 62}}},
    };
    _Static_assert(sizeof expected / sizeof *expected == sizeof dsr_ladder / sizeof *dsr_ladder,
                   "Each terminal cut has a timing contract");
    const int warm = 7;
    for (unsigned i = 0; i < p->complete; i += 4) {
        const unsigned phase = p->rows[i].phase % 3;
        const unsigned cut = p->rows[i].plan / DSR_PHASES;
        int32_t latest_lo = INT32_MIN, earliest_hi = INT32_MAX;
        int prefix[2][2], restart[2][2];
        for (unsigned j = i; j < i + 4; ++j) {
            const struct dsr_row *const r = &p->rows[j];
            const struct dsr_trace *const s = &r->trace;
            const unsigned dirty = s->dirty;
            const int prefix_ref = expected[cut].prefix[dirty][phase];
            const int restart_ref = r->cold ? expected[cut].cold[dirty][phase] : warm;
            prefix[dirty][r->cold] = dsr_clocks(s->open, s->cut);
            restart[dirty][r->cold] = dsr_clocks(s->cut, s->close);
            accu_timing_check(result, prefix[dirty][r->cold], prefix_ref, prefix_ref);
            accu_timing_check(result, restart[dirty][r->cold], restart_ref, restart_ref);
            const int32_t lo = s->open[2] - s->pre.count.hi;
            const int32_t hi = s->open[2] - s->pre.count.lo;
            latest_lo = lo > latest_lo ? lo : latest_lo;
            earliest_hi = hi < earliest_hi ? hi : earliest_hi;
        }
        const int gap = latest_lo > earliest_hi ? 2 * (latest_lo - earliest_hi) : 0;
        accu_timing_check(result, gap, 0, 0);

        const int dirty_penalty = expected[cut].prefix[1][phase] - expected[cut].prefix[0][phase];
        for (unsigned arm = 0; arm < 2; ++arm) {
            accu_timing_check(result, prefix[1][arm] - prefix[0][arm], dirty_penalty, dirty_penalty);
            const int refill = expected[cut].cold[arm][phase] - warm;
            accu_timing_check(result, restart[arm][1] - restart[arm][0], refill, refill);
        }
    }
}

static unsigned dsr_cut_phase(const struct dsr_trace *s, uint32_t origin)
{
    return (2 * ((s->cut[0] - origin) % 3) + dsr_count_half(s->cut)) % 3;
}

/* Compare the first BANK bracket advanced one period with the
   next observed toggle. A second-period toggle is projected back only
   when the first post-treatment read has already seen the opposite BANK. */
static bool dsr_bank_offer_age(const struct dsr_trace *s, int issue, int *lo, int *hi)
{
    const uint32_t opening = s->open[2];
    const int period = (s->next.count.hi - s->pre.count.hi + DSR_PERIOD / 2) / DSR_PERIOD;
    const bool crossed = ((s->pre.ri ^ s->post.ri) & BANK) != 0;
    if (period != (crossed ? 2 : 1))
        return false;
    int32_t edge_lo = (int32_t)(s->pre.count.lo - opening) + DSR_PERIOD - 2;
    int32_t edge_hi = (int32_t)(s->pre.count.hi - opening) + DSR_PERIOD + 2;
    const int shift = crossed ? DSR_PERIOD : 0;
    const int margin = crossed ? 2 : 0;
    const int32_t next_lo = (int32_t)(s->next.count.lo - opening) - shift - margin;
    const int32_t next_hi = (int32_t)(s->next.count.hi - opening) - shift + margin;
    edge_lo = next_lo > edge_lo ? next_lo : edge_lo;
    edge_hi = next_hi < edge_hi ? next_hi : edge_hi;
    const int32_t post_lo = s->post.count.lo - opening;
    const int32_t post_hi = s->post.count.hi - opening;
    if (crossed && post_hi < edge_hi)
        edge_hi = post_hi;
    if (!crossed && post_lo > edge_lo)
        edge_lo = post_lo;
    if (edge_lo > edge_hi)
        return false;

    const int offer = issue + dsr_count_half(s->open);
    *lo = offer - (2 * edge_hi + 1);
    *hi = offer - 2 * edge_lo;
    return true;
}

static bool dsr_offer_age(const struct dsr_trace *s, int prefix, int *lo, int *hi)
{
    /* The first SW is 18 CPU clocks after the first cut Count tap. */
    return dsr_bank_offer_age(s, prefix + 18, lo, hi);
}

static unsigned dsr_stream_words(const struct dsr_trace *s)
{
    const volatile uint32_t *const target = (const void *)(DSR_TARGET | 0x20000000u);
    const volatile uint32_t *const victim = (const void *)(DSR_STREAM_VICTIM | 0x20000000u);
    if (s->words[0] || s->words[1] != dsr_seed(DSR_STREAM_VICTIM - 4) ||
        s->words[2] != dsr_seed(DSR_TARGET - 4))
        return DSR_BAD_WORDS;
    for (int i = -4; i < 4 * DSR_STREAM_LINES + 4; ++i) {
        const bool active = (unsigned)i < 4 * DSR_STREAM_LINES;
        const bool dirty = active && (unsigned)i / 4 >= s->dirty && (i & 3) == 3;
        const uint32_t want = dirty ? DSR_DIRTY : dsr_seed(DSR_STREAM_VICTIM + 4 * (intptr_t)i);
        const uint32_t written = (unsigned)i < 4 * s->tail ? DSR_MARK : dsr_seed(DSR_TARGET + 4 * (intptr_t)i);
        if (victim[i] != want || target[i] != written)
            return DSR_BAD_WORDS;
    }
    return 0;
}

static unsigned dsr_check_stream(const struct dsr_packet *p, const struct dsr_space_row *entry, bool falling)
{
    const struct dsr_row *const r = &entry->row;
    const struct dsr_trace *const s = &r->trace;
    if (!s->done)
        return BAD_PROGRESS;
    unsigned flags = dsr_stream_words(s);
    const uint32_t age = s->open[2] - entry->offer;
    if (!dsr_taps(s->open, 4) || !dsr_taps(s->close, 3) || !dsr_taps(s->cut, 3) ||
        2 * ((s->open[2] - p->origin) % 3) + dsr_count_half(s->open) != r->phase ||
        age < s->lead || age > s->lead + 80 || s->cut[0] - s->open[2] > DSR_PERIOD - 256 ||
        s->cut[0] - s->close[2] > 96 || s->post.count.lo - s->cut[2] > 64 ||
        !dsr_grid_near(entry->offer, s->pre.count.hi))
        flags |= BAD_TRACE;
    if (!rfh_ri(s->pre.ri, p->initial_ri) || !rfh_ri(s->post.ri, p->initial_ri) ||
        !rfh_ri(s->next.ri, p->initial_ri) || (s->pre.ri & BANK) != (falling ? 0 : BANK) ||
        (s->post.ri ^ s->next.ri) != BANK || s->pre.count.hi - s->pre.count.lo > 96 ||
        s->post.count.hi - s->post.count.lo > 96 || s->next.count.hi - s->next.count.lo > 96 ||
        s->next.count.hi - s->post.count.hi > 6064)
        flags |= BAD_TRACE;
    if (s->lead == DSR_STREAM_QUIET &&
        (((s->pre.ri ^ s->post.ri) & BANK) || s->post.count.hi - s->pre.count.lo >= DSR_PERIOD - 8))
        flags |= BAD_TRACE;
    if (s->d_errors[0] || s->d_errors[1] ||
        !rfh_tag(s->i_tags[0], DSR_RESTART, 0x0fffff80, 0x80) || !rfh_tag(s->i_tags[1], DSR_RESTART, 0x0fffff80, 0x80))
        flags |= DSR_BAD_TAGS;
    return flags;
}

static void dsr_stream_sweep(struct dsr_packet *p, unsigned parameter, uint32_t image[DSR_CODE_BYTES / 4])
{
    const bool reverse = parameter == DSR_STREAM_REVERSE;
    bool installed_falling = false;
    uint32_t epoch = 0;
    for (unsigned i = 0; i < DSR_STREAM_ROWS; ++i) {
        const unsigned cell = reverse ? DSR_STREAM_ROWS - 1 - i : i;
        const unsigned arm = cell % DSR_STREAM_ARMS, plan = cell / DSR_STREAM_ARMS;
        const unsigned phase = 2 * (plan % DSR_STREAM_PHASES);
        const unsigned lines = dsr_stream_prefixes[arm % ARRAY_COUNT(dsr_stream_prefixes)];
        const unsigned dirty = dsr_stream_dirty_starts[arm / ARRAY_COUNT(dsr_stream_prefixes)];
        const bool falling = plan >= DSR_STREAM_BANK_PLANS;
        const unsigned lead = dsr_stream_leads[plan % DSR_STREAM_BANK_PLANS / DSR_STREAM_PHASES];
        if (falling != installed_falling) {
            dsr_install(image, falling ? dsr_stream_fall_image : dsr_stream_image, 4);
            installed_falling = falling;
        }
        struct dsr_space_row *const entry = &p->stream[p->complete++];
        struct dsr_row *const row = &entry->row;
        *row = (struct dsr_row){.visit = reverse, .plan = plan, .geometry = arm, .phase = phase,
                                 .trace = {.lead = lead, .tail = 0, .dirty = dirty}};
        dsr_seed_words(DSR_TARGET, 4 * DSR_STREAM_LINES);
        dsr_seed_words(DSR_STREAM_VICTIM, 4 * DSR_STREAM_LINES);
        const bool first = i % DSR_STREAM_ARMS == 0;
        DSR_WORK->shift = epoch;
        DSR_WORK->pen_prime = !first;
        dsr_launch(p, row, (struct dsr_cut){lines, 4}, false, 0, phase);
        row->trace.tail = lines;
        entry->offer = DSR_WORK->offer;
        if (first)
            epoch = row->trace.pre.count.hi;
        row->flags = dsr_check_stream(p, entry, falling);
        if ((entry->offer - epoch) % DSR_PERIOD || (first && entry->offer != epoch))
            row->flags |= DSR_BAD_GRID;
        p->flags |= row->flags;
        if (p->flags)
            return;
    }
}

static void dsr_score_stream_visit(struct accu_result *result, const struct dsr_row *row)
{
    const struct dsr_trace *const s = &row->trace;
    /* Quiet cadence in half-clocks: 93 per allocation and another 48
       for the preceding dirty replacement. The last replacement
       adds nothing at the terminal tap. The opening phase fixes
       the rounding. */
    const int lines = s->tail;
    const int dirty_returns = lines > s->dirty ? lines - s->dirty - 1 : 0;
    const int quiet = (93 * lines + 48 * dirty_returns + 1 - row->phase / 2) / 2;
    const int quiet_drain = quiet + 8;
    int age_lo, age_hi;
    if (s->lead == DSR_STREAM_QUIET ||
        (dsr_bank_offer_age(s, quiet_drain, &age_lo, &age_hi) && age_hi <= -16)) {
        accu_timing_check(result, dsr_clocks(s->open, s->close) - quiet, 0, 0);
        accu_timing_check(result, dsr_clocks(s->open, s->cut) - quiet_drain, 0, 0);
    }
}

static void dsr_score_stream(struct accu_result *result, const struct dsr_packet *p)
{
    for (unsigned i = 0; i < p->complete; i += DSR_STREAM_ARMS) {
        int lo = INT32_MAX, hi = INT32_MIN;
        for (unsigned j = i; j < i + DSR_STREAM_ARMS; ++j) {
            const struct dsr_space_row *const entry = &p->stream[j];
            const struct dsr_trace *const s = &entry->row.trace;
            const int opening = 2 * (int32_t)(s->open[2] - entry->offer) + dsr_count_half(s->open);
            lo = opening < lo ? opening : lo;
            hi = opening > hi ? opening : hi;

            dsr_score_stream_visit(result, &entry->row);
        }
        accu_timing_check(result, hi - lo, 0, 4);
    }
}

#include "ri_dirty_stream_clock.inc"

static void dsr_score_mix(struct accu_result *result, const struct dsr_packet *p, bool grid)
{
    static const uint16_t prefix[] __attribute__((section(".rodata.dsr_mix_prefix"))) = {689, 688, 690};
    static const uint8_t after[] __attribute__((section(".rodata.dsr_mix_cut"))) = {0, 44, 101};
    for (unsigned i = 0; i < p->complete; i += DSR_MIX_ARMS) {
        int latest_lo = INT32_MIN, earliest_hi = INT32_MAX;
        int grid_min = INT32_MAX, grid_max = INT32_MIN;
        for (unsigned j = i; j < i + DSR_MIX_ARMS; ++j) {
            const struct dsr_row *const r = &p->mix[j];
            const struct dsr_trace *const s = &r->trace;
            const int lo = s->open[2] - s->pre.count.hi;
            const int hi = s->open[2] - s->pre.count.lo;
            latest_lo = lo > latest_lo ? lo : latest_lo;
            earliest_hi = hi < earliest_hi ? hi : earliest_hi;
            if (grid) {
                const int opening = 2 * (int32_t)(s->open[2] - s->cut[0]) + dsr_count_half(s->open);
                grid_min = opening < grid_min ? opening : grid_min;
                grid_max = opening > grid_max ? opening : grid_max;
            }

            /* The dirty victim leaves the allocating SW's quiet cut
               unchanged. Its effect is observable at the next SW. */
            const int dirty_wait = s->tail == DSR_MIX_FINAL && (s->dirty & DSR_MIX_DIRTY_PEN) ? 13 : 0;
            const int quiet = prefix[r->phase % 3] + after[s->tail] + dirty_wait;
            const int extra = dsr_clocks(s->open, s->close) - quiet;
            if (s->lead == DSR_EARLY) {
                accu_timing_check(result, extra, 0, 0);
                continue;
            }

            /* The quiet duration places the expected close relative to
               the measured BANK edge. Using the actual close here would
               move a delayed cut into a later classification. */
            int age_lo, age_hi;
            if (!dsr_bank_offer_age(s, quiet, &age_lo, &age_hi))
                continue;
            if (age_hi <= -16)
                accu_timing_check(result, extra, 0, 0);
            else if (age_lo >= 42 && age_hi <= 244)
                accu_timing_check(result, extra, 36, 96);
        }
        const int skew = latest_lo > earliest_hi ? 2 * (latest_lo - earliest_hi) : 0;
        if (grid)
            accu_timing_check(result, grid_max - grid_min, 0, 4);
        else
            accu_timing_check(result, skew, 0, 0);
    }
}

static void dsr_score_spacing_phase(struct accu_result *result, const struct dsr_trace *t,
                                    int issue, int gap, int prefix_extra, int tail_extra,
                                    unsigned phase, bool displaced)
{
    int age_lo, age_hi;
    if (!dsr_bank_offer_age(t, issue, &age_lo, &age_hi))
        return;

    /* Remove elapsed prefix stalls and the known resident cut-to-SW
       path to bracket where the cut would have opened without refresh. */
    const int cut_offset = prefix_extra + DSR_SPACE_OFFER_BASE + gap + DSR_SPACE_SW_CLOCK;
    if (age_hi - cut_offset <= 36)
        accu_timing_check(result, prefix_extra, 0, 0);
    else if (age_lo - cut_offset >= 54 && age_hi - cut_offset <= 144)
        accu_timing_check(result, prefix_extra, 36, 96);

    /* A released SW can land on another bus phase after a prefix stall.
       The displaced line can then take one extra CPU clock. */
    if (age_lo >= 90) {
        accu_timing_check(result, tail_extra, 0, displaced && prefix_extra != 0);
    } else if (prefix_extra == 0 && phase == 2 && age_lo >= 0) {
        /* The early wait follows the BANK release aperture. Near the
           end of that wait the residual store floor shrinks with spacing. */
        const int floor = gap < 30 ? 30 - gap : 0;
        const int earliest = 66 - age_hi, latest = 96 - age_lo;
        const int min = age_hi <= 106 ? (earliest > floor ? earliest : floor) : 0;
        const int max = latest > floor ? latest : floor;
        accu_timing_check(result, tail_extra, min, max);
    }
}

static void dsr_score_spacing(struct accu_result *result, const struct dsr_packet *p)
{
    static const uint16_t quiet_prefix[] __attribute__((section(".rodata.dsr_space_quiet_prefix"))) = {
        737, 736, 738,
    };
    for (unsigned i = 0; i < p->complete; i += DSR_SPACE_ARMS) {
        int latest_lo = INT32_MIN, earliest_hi = INT32_MAX;
        for (unsigned j = i; j < i + DSR_SPACE_ARMS; ++j) {
            const struct dsr_space_row *const s = &p->space[j];
            const struct dsr_row *const r = &s->row;
            const struct dsr_trace *const t = &r->trace;
            const int gap = dsr_space_gaps[r->geometry % DSR_SPACE_GAPS];
            const bool displaced = r->geometry >= DSR_SPACE_GAPS;
            const int spacing = 2 * (int32_t)(s->offer - t->cut[0]);
            const int want = DSR_SPACE_OFFER_BASE + gap;
            const int prefix = dsr_clocks(t->open, t->cut);
            const int prefix_extra = prefix - quiet_prefix[r->phase % 3];
            const int tail_extra = dsr_clocks(t->cut, t->close) - gap - (displaced ? 64 : 57);
            const unsigned phase = dsr_cut_phase(t, p->origin);
            accu_timing_check(result, spacing, want, want);

            const int cut_half = dsr_count_half(t->cut);
            const int issue = 2 * (int32_t)(s->offer - t->open[2]) + cut_half -
                              (int)dsr_count_half(t->open) + DSR_SPACE_SW_CLOCK;
            const int planned = cut_half + DSR_SPACE_SW_CLOCK - prefix_extra;
            const int lo = 2 * (int32_t)(s->offer - t->pre.count.hi) + planned;
            const int hi = 2 * (int32_t)(s->offer - t->pre.count.lo) + planned + 1;
            latest_lo = lo > latest_lo ? lo : latest_lo;
            earliest_hi = hi < earliest_hi ? hi : earliest_hi;

            if (t->lead == DSR_EARLY) {
                accu_timing_check(result, prefix_extra, 0, 0);
                accu_timing_check(result, phase, 2, 2);
                accu_timing_check(result, tail_extra, 0, 0);
            } else {
                dsr_score_spacing_phase(result, t, issue, gap, prefix_extra, tail_extra, phase,
                                        displaced);
            }
        }
        /* Compare the predicted SW opening across all eight arms against
           the measured preceding BANK transition in each arm. */
        const int skew = latest_lo > earliest_hi ? latest_lo - earliest_hi : 0;
        accu_timing_check(result, skew, 0, 0);
    }
}

static void dsr_score_pen(struct accu_result *result, struct dsr_packet *p)
{
    static const uint16_t quiet[] __attribute__((section(".rodata.dsr_pen_quiet"))) = {749, 748, 750};
    unsigned covered[VISITS][2] = {{0}};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct dsr_space_row *const row = &p->pen[i].shot;
        const struct dsr_row *const r = &row->row;
        const struct dsr_trace *const t = &r->trace;
        const unsigned placement = r->geometry / 2;
        const bool resident = placement == DSR_PEN_RESIDENT;
        const int gap = 24 * (r->geometry & 1);
        const int spacing = 2 * (int32_t)(row->offer - t->cut[0]);
        const int expected = DSR_SPACE_OFFER_BASE + gap;
        const int prefix = dsr_clocks(t->open, t->cut);
        const int baseline = quiet[r->phase % 3] + (resident ? -38 : placement == DSR_PEN_OTHER ? 7 : 0);
        const int extra_prefix = prefix - baseline;
        const int extra_tail = dsr_clocks(t->cut, t->close) - gap - 57;
        accu_timing_check(result, spacing, expected, expected);
        if (t->lead == DSR_EARLY) {
            accu_timing_check(result, extra_prefix, 0, 0);
            accu_timing_check(result, extra_tail, 0, 0);
            continue;
        }
        accu_timing_check(result, extra_prefix, 0, 96);
        const int issue = prefix + spacing + DSR_SPACE_SW_CLOCK;
        int lo, hi;
        if (!dsr_bank_offer_age(t, issue, &lo, &hi))
            continue;
        if (resident && gap && lo >= 96) {
            /* The entire offer bracket is past the refresh release
               aperture. A stall in the preceding prefix can change
               the terminal CPU phase, including its quiet refill time. */
            const int released = dsr_cut_phase(t, p->origin) == 1;
            accu_timing_check(result, extra_tail, released, released);
            continue;
        }
        if (extra_prefix)
            continue;
        if (!resident && lo >= 0 && lo < 90 && hi <= 106) {
            const int floor = 30 - gap;
            const int limit = 96 - lo;
            accu_timing_check(result, extra_tail, floor, limit > floor ? limit : floor);
            covered[r->visit][r->plan >= DSR_PEN_BANK_PLANS] |= 1u << r->geometry;
        } else if (resident && !gap && lo >= 46 && hi <= 124) {
            accu_timing_check(result, extra_tail, 0, 8);
        }
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned falling = 0; falling < 2; ++falling)
            if (covered[visit][falling] != (1u << (2 * DSR_PEN_RESIDENT)) - 1)
                p->flags |= DSR_MISSING_PLATEAU;
}

static void dsr_score_admission(struct accu_result *result, const struct dsr_packet *p)
{
    static const uint16_t prefix_ref[2][3] = {{737, 736, 738}, {1053, 1052, 1053}};
    static const uint8_t tail_ref[2][3][DSR_GEOMETRIES] = {
        {[2] = {9, 57, 116, 81, 140}},
        {[0] = {9, 68, 142, 92, 162}, [2] = {9, 67, 142, 91, 161}},
    };
    static const uint8_t release[2][2] = {{72, 96}, {84, 120}};
    for (unsigned i = 0; i < p->complete; i += DSR_GEOMETRIES) {
        int32_t latest_lo = INT32_MIN, earliest_hi = INT32_MAX;
        for (unsigned j = 0; j < DSR_GEOMETRIES; ++j) {
            const struct dsr_row *const r = &p->rows[i + j];
            const struct dsr_trace *const s = &r->trace;
            const unsigned dirty = s->dirty, opening_phase = r->phase % 3;
            const unsigned phase = dsr_cut_phase(s, p->origin);
            const int prefix = dsr_clocks(s->open, s->cut);
            const int tail = dsr_clocks(s->cut, s->close);
            const int quiet_tail = tail_ref[dirty][phase][r->geometry];
            if (s->lead == DSR_EARLY) {
                const uint8_t quiet_phase = dirty && opening_phase != 2 ? 0 : 2;
                const int quiet_prefix = prefix_ref[dirty][opening_phase];
                const int want = tail_ref[dirty][quiet_phase][r->geometry];
                accu_timing_check(result, prefix, quiet_prefix, quiet_prefix);
                accu_timing_check(result, phase, quiet_phase, quiet_phase);
                accu_timing_check(result, tail, want, want);
                const int32_t lo = s->open[2] - s->pre.count.hi;
                const int32_t hi = s->open[2] - s->pre.count.lo;
                latest_lo = lo > latest_lo ? lo : latest_lo;
                earliest_hi = hi < earliest_hi ? hi : earliest_hi;
                continue;
            }
            if (r->geometry == DSR_BEFORE) {
                accu_timing_check(result, tail, 9, 9);
                continue;
            }
            int age_lo, age_hi;
            if (!quiet_tail || !dsr_offer_age(s, prefix, &age_lo, &age_hi))
                continue;
            if (age_lo >= 0 && age_hi <= 66) {
                /* Convert the allowed release aperture to excess clocks
                   for this offer bracket. Even its latest offer must wait. */
                accu_timing_check(result, tail - quiet_tail,
                                  release[dirty][0] - age_hi, release[dirty][1] - age_lo);
            } else if (age_hi <= -24 && !((s->pre.ri ^ s->post.ri) & BANK)) {
                accu_timing_check(result, tail, quiet_tail, quiet_tail);
            }
        }
        if (p->rows[i].trace.lead == DSR_EARLY) {
            const int gap = latest_lo > earliest_hi ? 2 * (latest_lo - earliest_hi) : 0;
            accu_timing_check(result, gap, 0, 0);
        }
    }
}

static void dsr_score_paired(struct accu_result *result, struct dsr_packet *p)
{
    static const uint16_t prefix_ref[] = {737, 736, 738};
    const bool late = p->version == 6;
    unsigned plateau = 0;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct dsr_row *const r = &p->rows[i];
        const struct dsr_trace *const s = &r->trace;
        const int prefix = dsr_clocks(s->open, s->cut);
        const int tail = dsr_clocks(s->cut, s->close);
        const int want_prefix = prefix_ref[r->phase % 3];
        const int want_tail = r->geometry == DSR_BEFORE ? 9 :
                              r->geometry == DSR_ALLOC ? 57 : 57 + DSR_ADMIT_WAIT;
        const unsigned phase = dsr_cut_phase(s, p->origin);
        if (r->geometry == DSR_BEFORE)
            accu_timing_check(result, tail, 9, 9);
        if (s->lead == DSR_EARLY) {
            accu_timing_check(result, prefix, want_prefix, want_prefix);
            accu_timing_check(result, phase, 2, 2);
            accu_timing_check(result, tail, want_tail, want_tail);
        }

        /* An undelayed prefix leaves one allocating store to absorb
           the wait. Only score when the entire offer bracket is in
           the qualified aperture. Prefix-delayed returns remain raw. */
        if (!late || s->lead < 1560 || s->lead > 1580 || r->geometry == DSR_BEFORE ||
            prefix != want_prefix || phase != 2)
            continue;
        int age_lo, age_hi;
        if (!dsr_offer_age(s, prefix, &age_lo, &age_hi) || age_lo < 0 || age_hi > 90)
            continue;
        const bool on_plateau = s->lead >= 1576 && age_lo >= 20;
        accu_timing_check(result, tail - want_tail, 30, on_plateau ? 30 : INT32_MAX);
        if (on_plateau) {
            const unsigned bank = r->plan / DSR_LATE_BANK_PLANS;
            plateau |= 1u << (2 * bank + (r->geometry == DSR_ALLOC_DWELL));
        }
    }
    if (late && plateau != 0xf) {
        /* Each polarity needs one valid late aperture for each
           endpoint. The result does not grade how often it opens. */
        p->flags |= DSR_MISSING_PLATEAU;
        accu_exact(result, p->flags, 0);
    }
}

void accu_ri_dirty_restart(struct accu_result *result, unsigned parameter)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != RFH_ID || selection.parameter != parameter || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const bool late = parameter == DSR_LATE_FORWARD || parameter == DSR_LATE_REVERSE;
    const bool spacing = parameter == DSR_SPACE_FORWARD || parameter == DSR_SPACE_REVERSE;
    const bool pen = parameter == DSR_PEN_FORWARD || parameter == DSR_PEN_REVERSE;
    const bool clock = parameter == DSR_CLOCK_FORWARD || parameter == DSR_CLOCK_REVERSE;
    const bool stream = clock || parameter == DSR_STREAM_FORWARD || parameter == DSR_STREAM_REVERSE;
    const bool grid = parameter == DSR_GRID_FORWARD || parameter == DSR_GRID_REVERSE;
    const bool mixed = grid || parameter == DSR_MIX_FORWARD || parameter == DSR_MIX_REVERSE;
    const bool paired = late || parameter == DSR_PAIR_FORWARD || parameter == DSR_PAIR_REVERSE;
    const bool admission = paired || parameter == DSR_ADMIT_FORWARD || parameter == DSR_ADMIT_REVERSE;
    const bool ladder = parameter == DSR_LADDER_FORWARD || parameter == DSR_LADDER_REVERSE;
    const unsigned plans = ladder ? DSR_LADDER_PLANS : DSR_PLANS;
    struct dsr_packet *const p = &DSR_PACKET;
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    memset(p, 0, offsetof(struct dsr_packet, rows));
    p->magic = DSR_MAGIC;
    p->version = clock ? 15 : stream ? 11 : grid ? 10 : mixed ? 9 : pen ? 8 : spacing ? 7 : late ? 6 : paired ? 5 :
                 admission ? 4 : ladder ? 3 : 2;
    p->parameter = parameter;
    p->expected = clock ? DSR_CLOCK_ROWS : stream ? DSR_STREAM_ROWS :
                  mixed ? DSR_MIX_ROWS : pen ? DSR_PEN_ROWS : spacing ? DSR_SPACE_ROWS : late ? DSR_LATE_ROWS :
                  paired ? DSR_PAIR_ROWS : admission ? DSR_ADMIT_ROWS : ladder ? DSR_LADDER_ROWS : DSR_ROWS;
    p->stride = clock ? sizeof(struct dsr_clock_row) : pen ? sizeof(struct dsr_pen_row) :
                spacing || stream ? sizeof(struct dsr_space_row) : sizeof(struct dsr_row);
    p->elapsed = refresh_count();
    p->code = DSR_CODE;
    const uint32_t *const source = stream ? dsr_stream_image : mixed ? dsr_mix_image : pen ? dsr_pen_image : spacing ? dsr_space_image :
                                   paired ? dsr_pair_image : admission ? dsr_admit_image : dsr_image;
    const uint32_t *const store = stream ? dsr_stream_store : mixed ? dsr_mix_store : pen ? dsr_pen_store : spacing ? dsr_space_store :
                                  paired ? dsr_pair_store : admission ? dsr_admit_store : dsr_store;
    const uint32_t *const restart = stream ? dsr_stream_restart : mixed ? dsr_mix_restart : pen ? dsr_pen_restart : spacing ? dsr_space_restart :
                                    paired ? dsr_pair_restart : admission ? dsr_admit_restart : dsr_restart;
    p->store = DSR_CODE + (uintptr_t)store - (uintptr_t)source;
    p->restart = DSR_CODE + (uintptr_t)restart - (uintptr_t)source;
    p->target = DSR_TARGET;
    p->victim = DSR_TARGET - DSR_CACHE;
    p->boot_stamp = boot[ACCU_BOOT_ENTRY_WORDS];
    p->boot_vertical = boot[boot_word_vi_v_sync];
    p->boot_horizontal = boot[boot_word_vi_h_sync];
    p->initial_ri = refresh_read(RI_REFRESH);
    p->busy_before = accu_refresh_devices_busy();
    rfh_vi(p->saved);
    accu_after_cleanup(dsr_capture);
    if (p->boot_stamp != ACCU_BOOT_ENTRY_STAMP || p->boot_vertical ||
        p->boot_horizontal != RFH_HORIZONTAL || p->saved[CONTROL] || p->saved[V_TOTAL] ||
        p->saved[H_TOTAL] != p->boot_horizontal || p->saved[LEAP] != boot[boot_word_vi_leap] ||
        p->busy_before || !(p->initial_ri & ENABLE)) {
        p->flags = BAD_ENTRY;
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(dsr_restore);
    refresh_write(regs[H_START], 0);
    refresh_write(regs[V_START], 0x03ff0000);
    refresh_write(regs[INTR], 1023);
    rfh_vi(p->before);
    /* The pre-field setup keeps the inherited LEAP. DPC preparation is
       complete before the instruction image and data tags are warmed. */
    const bool video_ok = !p->before[CONTROL] && !p->before[V_TOTAL] && !p->before[H_START] &&
                          !p->before[VI_REGS] && p->before[H_TOTAL] == RFH_HORIZONTAL &&
                          p->before[LEAP] == p->saved[LEAP] && p->before[V_START] == 0x03ff0000 &&
                          p->before[INTR] == 1023;
    if (!video_ok || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_CONFIG;
        return;
    }
    uint32_t image[DSR_CODE_BYTES / 4];
    unsigned installed_words = 4;
    if (grid)
        dsr_mix_install(image, false, true);
    else
        dsr_install(image, source, installed_words);
    if (clock)
        dsr_clock_sweep(p, parameter, image);
    else if (stream)
        dsr_stream_sweep(p, parameter, image);
    else if (mixed)
        dsr_mix_sweep(p, parameter, grid, image);
    else if (pen)
        dsr_pen_sweep(p, parameter, image);
    else if (spacing)
        dsr_spacing_sweep(p, parameter);
    else if (admission)
        dsr_admission_sweep(p, parameter, paired, late, image);
    for (unsigned visit = 0; !stream && !mixed && !pen && !spacing && !admission && visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != (parameter == DSR_REVERSE || parameter == DSR_LADDER_REVERSE);
        for (unsigned i = 0; i < 4 * plans; ++i) {
            const unsigned cell = reverse ? 4 * plans - 1 - i : i;
            const unsigned plan = cell / 4;
            const bool early = ladder || plan < DSR_EARLY_PLANS;
            const struct dsr_cut cut = ladder ? dsr_ladder[plan / DSR_PHASES] :
                                               (struct dsr_cut){DSR_PREFIX, 4};
            if (cut.words != installed_words) {
                if (!dsr_image_matches(image)) {
                    p->flags = DSR_BAD_WORDS;
                    return;
                }
                installed_words = cut.words;
                dsr_install(image, source, installed_words);
            }
            struct dsr_row *const r = &p->rows[p->complete++];
            *r = (struct dsr_row){.visit = visit, .plan = plan, .cold = cell & 1,
                                 .phase = early ? plan % DSR_PHASES : 0};
            r->trace = (struct dsr_trace){
                .lead = early ? DSR_EARLY : dsr_near_leads[plan - DSR_EARLY_PLANS],
                .tail = ladder ? 0 : early ? dsr_tails[plan / DSR_PHASES] : DSR_SHORT,
                .dirty = cell / 2 & 1,
            };
            dsr_measure(p, r, cut, r->cold, false, false);
            if (p->flags)
                return;
        }
    }

    rfh_vi(p->after);
    if (memcmp(p->before, p->after, sizeof p->before))
        p->flags |= BAD_CONFIG;
    if (!dsr_image_matches(image))
        p->flags |= DSR_BAD_WORDS;
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    if (clock)
        dsr_score_clock(result, p);
    else if (stream)
        dsr_score_stream(result, p);
    else if (mixed)
        dsr_score_mix(result, p, grid);
    else if (pen)
        dsr_score_pen(result, p);
    else if (spacing)
        dsr_score_spacing(result, p);
    else if (paired)
        dsr_score_paired(result, p);
    else if (admission)
        dsr_score_admission(result, p);
    else if (ladder)
        dsr_score_ladder(result, p);
    else
        dsr_score(result, p);
}
