#include "dcache_index_page_layout.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <string.h>

enum {
    IWP_ID = 33, IWP_SCOPE = 1, IWP_MAGIC = 0x49575031,
    IWK_SCOPE = 2, IWK_MAGIC = 0x49574b31, /* IWK1 */
    IWL_SCOPE = 3, IWL_MAGIC = 0x49574c31, /* IWL1 */
    IWR_SCOPE = 4, IWR_MAGIC = 0x49575231, /* IWR1 */
    IWP_VISITS = 2, IWP_PHASES = 6, IWP_PLANS = 6, IWK_PLANS = 9, IWL_PLANS = 6,
    IWR_PLANS = 4,
    IWP_ROWS = IWP_VISITS * IWP_PHASES * IWK_PLANS * 2,
    IWP_IN_PAGE = 0x680, IWP_SPLIT = 0x780, IWP_PRIME = 0x40, IWP_ORDERED = 0x1040,
    IWL_PRIME = 0x40, IWL_ORDERED = 0x2040, IWL_MAX_LEAD = 48000,
    IWR_SPLIT = 0x400, IWR_ORDERED = 0x2440,
    IWP_ON = 1u << 17, IWP_BANK = 1u << 16, IWP_PRIME_VALUE = 0x6ae015cf, IWP_ORDERED_VALUE = 0x3cbd781a,
    IWP_DEVICE = 1, IWP_CLOCK = 2, IWP_PREPARE = 4, IWP_INVALID = 8, IWP_MEMORY = 16,
};
struct iwp_plan { uint16_t dirty, first, offset; };

static const struct iwp_plan iwp_plans[IWP_PLANS] = {
    {1, 0, IWP_IN_PAGE}, {2, 0, IWP_IN_PAGE}, {3, 0, IWP_IN_PAGE},
    {4, 0, IWP_IN_PAGE}, {16, 0, IWP_IN_PAGE}, {16, 0, IWP_SPLIT},
};
static const struct iwp_plan iwk_plans[IWK_PLANS] = {
    {4, 0, IWP_IN_PAGE}, {5, 0, IWP_IN_PAGE}, {6, 0, IWP_IN_PAGE}, {7, 0, IWP_IN_PAGE},
    {8, 0, IWP_IN_PAGE}, {12, 0, IWP_IN_PAGE}, {16, 0, IWP_IN_PAGE},
    {5, 11, IWP_IN_PAGE}, {8, 8, IWP_IN_PAGE},
};
enum { IWL_508_LEADING = 3, IWL_508_TRAILING = 4 };
static const struct iwp_plan iwl_plans[IWL_PLANS] = {
    {128, 0, 0}, {256, 0, 0}, {384, 0, 0},
    [IWL_508_LEADING] = {508, 0, 0}, [IWL_508_TRAILING] = {508, 4, 0},
    {512, 0, 0},
};
static const struct iwp_plan iwr_plans[IWR_PLANS] = {
    {96, 0, 0}, {96, 0, IWR_SPLIT}, {128, 0, 0}, {128, 0, IWR_SPLIT},
};
static volatile const uint32_t *const iwp_ri = (void *)0xa4700010u;

struct iwp_live {
    uint32_t origin, phase, ordered, ri, busy, pre, post, prime, value, stamp[9], tags[2];
    uint64_t save[6];
    uint32_t burst_launch_floor;
};

struct iwp_trial {
    uint32_t visit, phase, plan, dirty, target, flags, edge[2];
    uint32_t ri_before, ri_after, busy, pre, post, backing, prime, value;
    uint32_t issue, drain, stamp[9];
};

struct iwp_packet {
    uint32_t magic, version, stride, count, expected, flags, elapsed;
    uint32_t origin, reference, worker, issue, read, prime, ordered;
    struct iwp_trial rows[IWP_ROWS];
};

#define IWP_PACKET (*(struct iwp_packet *)ACCU_SCRATCH(probe_packet))
#define IWP_LIVE ((volatile struct iwp_live *)UncachedAddr(ACCU_SCRATCH(dcache_index_sample)))
extern const uint32_t iwp_image[], iwp_end[], iwp_issue[], iwp_read[];
struct iwp_code_patch { uint32_t word, instruction; };
extern const struct {
    struct iwp_code_patch limit, address, index, witness;
} iwp_tail_patch;
extern const struct iwp_code_patch iwl_patch[IWL_PATCHES];
typedef void iwp_worker(const uint32_t *, const volatile uint32_t *, unsigned, volatile struct iwp_live *);

_Static_assert(offsetof(struct iwp_live, ri) == IWP_RI && offsetof(struct iwp_live, busy) == IWP_BUSY &&
               offsetof(struct iwp_live, pre) == IWP_PRE && offsetof(struct iwp_live, post) == IWP_POST &&
               offsetof(struct iwp_live, phase) == IWP_PHASE && offsetof(struct iwp_live, ordered) == IWP_READ &&
               offsetof(struct iwp_live, prime) == IWP_PRIME_WORD && offsetof(struct iwp_live, value) == IWP_READ_WORD &&
               offsetof(struct iwp_live, stamp) == IWP_STAMP && offsetof(struct iwp_live, tags) == IWP_TAGS &&
               offsetof(struct iwp_live, save) == IWP_SAVE &&
               offsetof(struct iwp_live, burst_launch_floor) == IWB_LAUNCH_FLOOR &&
               sizeof(struct iwp_live) <= ACCU_dcache_index_sample_BYTES &&
               sizeof(IWP_PACKET) <= ACCU_probe_packet_BYTES && sizeof(struct iwp_trial) == 108 &&
               offsetof(struct iwp_packet, rows) == 56, "IWP1 sampler and wire layout");
_Static_assert(IWP_CODE == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET &&
               IWP_IN_PAGE + IWP_LINES * LINE_BYTES < DCACHE_INDEX_RDRAM_PAGE_BYTES &&
               IWP_SPLIT + IWP_LINES / 2 * LINE_BYTES == DCACHE_INDEX_RDRAM_PAGE_BYTES &&
               IWP_SPLIT + IWP_LINES * LINE_BYTES < IWP_ORDERED && (unsigned)IWP_ORDERED < (unsigned)CACHE_BYTES &&
               ACCU_dcache_scratch_OFFSET % CACHE_BYTES == 0 &&
               (ACCU_SCRATCH_BASE + ACCU_dcache_scratch_OFFSET) / 0x100000 ==
               (ACCU_SCRATCH_BASE + ACCU_dcache_scratch_OFFSET + IWP_ORDERED) / 0x100000,
               "IWP1 spans one bank with equal starting rows");
_Static_assert(IWL_LINES == DCACHE_INDICES && IWL_PLANS <= IWK_PLANS &&
               IWL_PRIME < DCACHE_INDEX_RDRAM_PAGE_BYTES && IWL_ORDERED >= CACHE_BYTES + LINE_BYTES &&
               ACCU_dcache_scratch_OFFSET + IWL_ORDERED + sizeof(uint32_t) < ACCU_dcache_index_sample_OFFSET &&
               (ACCU_SCRATCH_BASE + ACCU_dcache_scratch_OFFSET) / 0x100000 ==
               (ACCU_SCRATCH_BASE + ACCU_dcache_scratch_OFFSET + IWL_ORDERED) / 0x100000,
               "IWL1 uses the whole cache, uncached guards and a separate suffix page");
_Static_assert(IWR_PLANS <= IWK_PLANS && IWR_SPLIT % LINE_BYTES == 0 &&
               IWR_SPLIT + 64 * LINE_BYTES == DCACHE_INDEX_RDRAM_PAGE_BYTES &&
               CACHE_BYTES + IWR_SPLIT + LINE_BYTES <= IWR_ORDERED &&
               ACCU_dcache_scratch_OFFSET + IWR_ORDERED + sizeof(uint32_t) < ACCU_dcache_index_sample_OFFSET &&
               IWR_ORDERED / DCACHE_INDEX_RDRAM_PAGE_BYTES == IWL_ORDERED / DCACHE_INDEX_RDRAM_PAGE_BYTES,
               "IWR1 keeps the primer and suffix fixed across both placements");

static void iwp_restore(void)
{
    ai[2] = saved_ai;
    accu_probe_restore_video();
}

static uint32_t iwp_activity(void)
{
    static volatile uint32_t *const vi = (void *)0xa4400000u;
    return accu_refresh_devices_busy() | ((vi[0] || vi[9] || vi[10] != 0x03ff0000u) ? 0x80000000u : 0);
}

static uint32_t iwp_word(int line, unsigned word)
{
    return 0x11000000u | ((unsigned)(line + 1) * 4 + word);
}

static void iwp_seed(uint32_t *target, unsigned lines)
{
    uint32_t *const guarded = (void *)((uintptr_t)target - LINE_BYTES);
    data_cache_hit_writeback_invalidate(guarded, (lines + 2) * LINE_BYTES);
    volatile uint32_t *const backing = UncachedAddr(guarded);
    for (unsigned i = 0; i < lines + 2; ++i)
        for (unsigned w = 0; w < 4; ++w)
            backing[i * 4 + w] = iwp_word((int)i - 1, w);
    __asm__ volatile("sync" ::: "memory");
}

static unsigned iwp_verify(const uint32_t *target, unsigned lines, unsigned first, unsigned dirty)
{
    const volatile uint32_t *const backing = UncachedAddr((uintptr_t)target - LINE_BYTES);
    unsigned bad = 0;
    for (unsigned i = 0; i < lines + 2; ++i)
        for (unsigned w = 0; w < 4; ++w) {
            const unsigned index = i - 1;
            const uint32_t expected = index - first < dirty && !w
                ? 0x99000000u | index : iwp_word((int)i - 1, w);
            bad += backing[i * 4 + w] != expected;
        }
    return bad;
}

static unsigned iwp_check(struct iwp_trial *r, uint32_t origin, bool long_train)
{
    const uint32_t *s = r->stamp;
    const uint32_t whole[6] = {s[0], s[1], s[2], s[6], s[7], s[8]};
    uint32_t total = 0;
    unsigned flags = 0;
    if (!accu_count_phase_cycles(s, &r->issue) || !accu_count_phase_cycles(whole, &total) ||
        total <= r->issue || 2 * ((s[2] - origin) % 3) + (s[1] - s[0] - 1) != r->phase ||
        r->edge[1] - r->edge[0] > 128 || s[2] - r->edge[1] > (long_train ? IWL_MAX_LEAD : 12000))
        flags |= IWP_CLOCK;
    r->drain = total > r->issue ? total - r->issue : 0;
    if ((r->ri_before & IWP_ON) || !(r->ri_after & IWP_ON) ||
        ((r->ri_before ^ r->ri_after) & ~(IWP_ON | IWP_BANK)) || r->busy || iwp_activity())
        flags |= IWP_DEVICE;
    const uint32_t prime = long_train ? iwp_word(IWL_PRIME / LINE_BYTES, 0) : IWP_PRIME_VALUE;
    if (r->pre || r->prime != prime)
        flags |= IWP_PREPARE;
    if (r->post)
        flags |= IWP_INVALID;
    if (r->backing || r->value != IWP_ORDERED_VALUE)
        flags |= IWP_MEMORY;
    return flags;
}

static void iwp_install(size_t bytes, unsigned first, bool long_train)
{
    if (!first && !long_train) {
        accu_install_code((void *)IWP_CODE, iwp_image, bytes);
        return;
    }
    uint32_t image[ACCU_refresh_field_code_BYTES / sizeof(uint32_t)];
    memcpy(image, iwp_image, bytes);
    if (long_train)
        for (unsigned i = 0; i < IWL_PATCHES; ++i)
            image[iwl_patch[i].word] = iwl_patch[i].instruction;
    if (first) {
        image[iwp_tail_patch.limit.word] = (iwp_tail_patch.limit.instruction & 0xffff0000u) |
                                           (long_train ? IWL_LINES : IWP_LINES);
        image[iwp_tail_patch.address.word] = iwp_tail_patch.address.instruction | (first * LINE_BYTES);
        image[iwp_tail_patch.index.word] = iwp_tail_patch.index.instruction | first;
        image[iwp_tail_patch.witness.word] = iwp_tail_patch.witness.instruction;
    }
    accu_install_code((void *)IWP_CODE, image, bytes);
}

static bool iwp_visit(struct accu_result *result, struct iwp_packet *p, unsigned visit, unsigned phase,
                      unsigned plan, const struct iwp_plan *shape, bool dirty)
{
    const bool row_turn = p->magic == IWR_MAGIC;
    const bool long_train = row_turn || p->magic == IWL_MAGIC;
    const unsigned lines = long_train ? IWL_LINES : IWP_LINES;
    uint32_t *const target = (void *)(accu_scratch + ACCU_dcache_scratch_OFFSET + shape->offset);
    const unsigned first = dirty ? shape->first : 0;
    const volatile uint32_t *const prime = (void *)(uintptr_t)(0xa0000000u | p->prime);
    struct iwp_trial *const r = &p->rows[p->count];
    *r = (struct iwp_trial){.visit = visit, .phase = phase, .plan = plan,
                           .dirty = dirty ? shape->dirty : 0, .target = PhysicalAddr(target)};
    iwp_seed(target, lines);
    if (row_turn) {
        /* The aligned dirty train writes back this word. The shifted
           train leaves it outside its seeded range. Reset it in both. */
        *(volatile uint32_t *)UncachedAddr(0x80000000u | p->prime) = iwp_word(IWL_PRIME / LINE_BYTES, 0);
        __asm__ volatile("sync" ::: "memory");
    }
    struct accu_refresh_edge edge;
    if (!accu_refresh_rising_window(result, false, &edge))
        return false;

    IWP_LIVE->origin = p->origin;
    IWP_LIVE->phase = phase;
    IWP_LIVE->ordered = 0xa0000000u | p->ordered;
    IWP_LIVE->ri = *iwp_ri;
    IWP_LIVE->busy = iwp_activity();
    ((iwp_worker *)IWP_CODE)(target, prime, first ? first - 1 : r->dirty, IWP_LIVE);
    if (!accu_refresh_resume(result))
        return false;

    r->edge[0] = edge.lower;
    r->edge[1] = edge.upper;
    r->ri_before = IWP_LIVE->ri;
    r->ri_after = *iwp_ri;
    r->busy = IWP_LIVE->busy;
    r->pre = IWP_LIVE->pre;
    r->post = IWP_LIVE->post;
    r->prime = IWP_LIVE->prime;
    r->value = IWP_LIVE->value;
    for (unsigned i = 0; i < sizeof r->stamp / sizeof *r->stamp; ++i)
        r->stamp[i] = IWP_LIVE->stamp[i];
    r->backing = iwp_verify(target, lines, first, r->dirty);
    r->flags = iwp_check(r, p->origin, long_train);
    p->flags |= r->flags;
    ++p->count;
    return true;
}

static void iwp_timing(struct accu_result *result, int clocks, const int expected[3],
                       unsigned phase, bool reference)
{
    int lo = expected[phase % 3], hi = lo;
    if (!reference)
        for (unsigned i = 0; i < 3; ++i) {
            if (expected[i] < lo)
                lo = expected[i];
            if (expected[i] > hi)
                hi = expected[i];
        }
    accu_timing_check(result, clocks, lo, hi);
}

static void iwp_score(struct accu_result *result, const struct iwp_packet *p)
{
    /* The two Count halves in each RCP phase gave the same clocks.
       Each phase selects its own saturation and row-turn timing. */
    static const int ordered_clean[] = {50, 50, 51};
    static const int issue[IWP_PLANS][3] = {
        {4, 4, 4}, {8, 8, 8}, {12, 12, 12}, {16, 16, 16}, {137, 136, 136}, {147, 146, 147},
    };
    static const int drain[IWP_PLANS][3] = {
        {3, 4, 2}, {4, 3, 2}, {3, 3, 3}, {3, 4, 2}, {37, 37, 36}, {37, 37, 36},
    };
    static const int turn_issue[] = {10, 10, 11};
    for (unsigned first = 0; first < p->count; first += IWP_PLANS * 2) {
        int extra_issue[IWP_PLANS], extra_drain[IWP_PLANS];
        const unsigned phase = p->rows[first].phase;
        for (unsigned offset = 0; offset < IWP_PLANS * 2; offset += 2) {
            const struct iwp_trial *pair = &p->rows[first + offset];
            const struct iwp_trial *clean = &pair[!!pair[0].dirty];
            const struct iwp_trial *dirty = &pair[!pair[0].dirty];
            const unsigned plan = clean->plan;
            extra_issue[plan] = (int)dirty->issue - (int)clean->issue;
            extra_drain[plan] = (int)dirty->drain - (int)clean->drain;
            accu_timing_check(result, clean->issue, 162, 162);
            iwp_timing(result, clean->drain, ordered_clean, phase, p->reference);
            iwp_timing(result, extra_issue[plan], issue[plan], phase, p->reference);
            iwp_timing(result, extra_drain[plan], drain[plan], phase, p->reference);
        }
        const unsigned turn = IWP_PLANS - 1, within = turn - 1;
        iwp_timing(result, extra_issue[turn] - extra_issue[within], turn_issue, phase, p->reference);
        accu_timing_check(result, extra_drain[turn] - extra_drain[within], 0, 0);
    }
}

static void iwk_score(struct accu_result *result, const struct iwp_packet *p)
{
    /* VR4300 User's Manual §4.9 describes buffering. The CACHE loop
       measures the added issue clocks and the ordered read separately
       once the writeback train reaches sustained service. These bands
       come from the refresh-free original-console phase sweep. */
    static const int clean_drain[] = {50, 50, 51};
    static const struct { int issue[3], drain[3]; } expected[IWK_PLANS] = {
        {{16, 16, 16}, {3, 4, 2}},
        {{20, 20, 20}, {4, 3, 2}},
        {{27, 26, 26}, {3, 3, 2}},
        {{38, 37, 37}, {4, 4, 2}},
        {{49, 48, 48}, {3, 3, 3}},
        {{93, 92, 92}, {3, 3, 2}},
        {{137, 136, 136}, {37, 37, 36}},
        {{20, 20, 20}, {32, 33, 31}},
        {{48, 49, 48}, {37, 37, 36}},
    };
    for (unsigned first = 0; first < p->count; first += 2) {
        const struct iwp_trial *const pair = &p->rows[first];
        const struct iwp_trial *const clean = &pair[!!pair[0].dirty];
        const struct iwp_trial *const dirty = &pair[!pair[0].dirty];
        const unsigned plan = clean->plan, phase = clean->phase;
        accu_timing_check(result, clean->issue, 162, 162);
        iwp_timing(result, clean->drain, clean_drain, phase, p->reference);
        iwp_timing(result, (int)dirty->issue - (int)clean->issue, expected[plan].issue, phase, p->reference);
        iwp_timing(result, (int)dirty->drain - (int)clean->drain, expected[plan].drain, phase, p->reference);
    }
}

struct iwl_band { int low, high; };

static void iwl_timing(struct accu_result *result, int clocks, const struct iwl_band bands[3],
                       unsigned phase, bool reference, int margin)
{
    struct iwl_band band = bands[phase % 3];
    if (!reference)
        for (unsigned i = 0; i < 3; ++i) {
            if (bands[i].low < band.low)
                band.low = bands[i].low;
            if (bands[i].high > band.high)
                band.high = bands[i].high;
        }
    accu_timing_check(result, clocks, band.low - margin, band.high + margin);
}

static void iwl_score(struct accu_result *result, const struct iwp_packet *p)
{
    /* Compared with 16 indices, 496 extra iterations add 4960 CPU
       clocks. This rotates the clean suffix by one RCP phase. */
    static const int clean_drain[] = {50, 51, 50};
    /* VR4300 User's Manual §4.9 documents write buffering. Original-console
       cold and warm captures establish the issue spans and increments here.
       Each column combines the two CPU Count halves of one RCP phase. */
    static const struct iwl_band issue_bands[IWL_PLANS][3] = {
        {{1369, 1375}, {1368, 1374}, {1368, 1374}},
        {{2787, 2796}, {2786, 2795}, {2787, 2796}},
        {{4206, 4218}, {4205, 4217}, {4205, 4216}},
        {{5583, 5592}, {5582, 5590}, {5583, 5592}},
        {{5579, 5591}, {5581, 5592}, {5580, 5592}},
        {{5626, 5636}, {5625, 5635}, {5624, 5636}},
    };
    static const struct iwl_band step_bands[][3] = {
        {{1414, 1427}, {1412, 1427}, {1413, 1428}},
        {{1416, 1431}, {1410, 1428}, {1411, 1429}},
    };
    const bool row_turn = p->magic == IWR_MAGIC;
    const unsigned group = (row_turn ? IWR_PLANS : IWL_PLANS) * 2;
    for (unsigned start = 0; start < p->count; start += group) {
        const unsigned phase = p->rows[start].phase;
        int issue[IWL_PLANS], suffix[IWL_PLANS];
        for (unsigned i = 0; i < group; i += 2) {
            const struct iwp_trial *const pair = &p->rows[start + i];
            const struct iwp_trial *const clean = &pair[!!pair[0].dirty];
            const struct iwp_trial *const dirty = &pair[!pair[0].dirty];
            accu_timing_check(result, clean->issue, 5122, 5122);
            iwp_timing(result, clean->drain, clean_drain, phase, p->reference);
            const unsigned plan = clean->plan;
            issue[plan] = (int)dirty->issue - (int)clean->issue;
            suffix[plan] = (int)dirty->drain - (int)clean->drain;
            if (!row_turn)
                iwl_timing(result, issue[plan], issue_bands[plan], phase, p->reference, 5);
        }
        if (row_turn) {
            /* The same dirty prefix adds a page turn at the shifted
               placement. Allow for the observed issue phase variation. */
            for (unsigned i = 0; i < IWR_PLANS; i += 2)
                accu_timing_check(result, issue[i + 1] - issue[i], 1, 24);
            continue;
        }

        for (unsigned i = 0; i < sizeof step_bands / sizeof *step_bands; ++i)
            iwl_timing(result, issue[i + 1] - issue[i], step_bands[i], phase, p->reference, 6);

        /* Equal dirty populations isolate the state at the end of the
           loop. The two separately timed issue spans can vary even
           after matching the launch and primer phases. */
        const int tail = suffix[IWL_508_TRAILING] - suffix[IWL_508_LEADING];
        accu_timing_check(result, tail, 34, 34);
    }
}

static void iwp_capture(struct accu_result *result)
{
    (void)result;
    struct iwp_packet *p = &IWP_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(IWP_ID, p, offsetof(struct iwp_packet, rows) + p->count * sizeof(*p->rows));
}

/* IWL1 and IWR1 use the same warmed loop and ordered read as the short
   scopes, across the full cache. */
static void iwp_test(struct accu_result *result, unsigned scope)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct iwp_packet *const p = &IWP_PACKET;
    const bool row_turn = scope == IWR_SCOPE, knee = scope == IWK_SCOPE;
    const bool long_train = row_turn || scope == IWL_SCOPE;
    const struct iwp_plan *const plans = row_turn ? iwr_plans : long_train ? iwl_plans : knee ? iwk_plans : iwp_plans;
    const unsigned plan_count = row_turn ? IWR_PLANS : long_train ? IWL_PLANS : knee ? IWK_PLANS : IWP_PLANS;
    const unsigned cells = IWP_PHASES * plan_count * 2;
    memset(p, 0, offsetof(struct iwp_packet, rows));
    p->magic = row_turn ? IWR_MAGIC : long_train ? IWL_MAGIC : knee ? IWK_MAGIC : IWP_MAGIC;
    p->version = 1;
    p->stride = sizeof(*p->rows);
    p->expected = IWP_VISITS * cells;
    p->elapsed = TICKS_READ();
    p->worker = IWP_CODE;
    p->issue = IWP_CODE + 4 * (iwp_issue - iwp_image);
    p->read = IWP_CODE + 4 * (iwp_read - iwp_image);
    p->prime = PhysicalAddr(accu_dcache_scratch) + (long_train ? IWL_PRIME : IWP_PRIME);
    p->ordered = PhysicalAddr(accu_dcache_scratch) + (row_turn ? IWR_ORDERED : long_train ? IWL_ORDERED : IWP_ORDERED);
    accu_after_cleanup(iwp_capture);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved_ai = (ai[3] & AI_ENABLED) != 0;
    accu_probe_save_video();
    accu_on_cleanup(iwp_restore);
    ai[2] = 0;
    const size_t bytes = (iwp_end - iwp_image) * 4;
    if (bytes > ACCU_refresh_field_code_BYTES || !accu_probe_quiet_ntsc_video() || iwp_activity()) {
        p->flags = IWP_DEVICE;
        accu_exact(result, p->flags, 0);
        return;
    }
    p->reference = accu_rdp_entry_phase(&p->origin);
    if (!p->reference)
        p->origin = TICKS_READ();
    if (!accu_refresh_begin(result))
        return;
    iwp_install(bytes, 0, long_train);
    uint32_t *const read = (void *)(uintptr_t)(0x80000000u | p->ordered);
    data_cache_hit_writeback_invalidate(read, sizeof *read);
    *(volatile uint32_t *)UncachedAddr(read) = IWP_ORDERED_VALUE;
    if (!long_train) {
        uint32_t *const prime = (void *)(uintptr_t)(0x80000000u | p->prime);
        data_cache_hit_writeback_invalidate(prime, sizeof *prime);
        *(volatile uint32_t *)UncachedAddr(prime) = IWP_PRIME_VALUE;
    }

    unsigned installed_first = 0;
    for (unsigned visit = 0; visit < IWP_VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            const unsigned phase = cell / (plan_count * 2), plan = cell / 2 % plan_count;
            const bool dirty = cell & 1;
            const unsigned first = dirty ? plans[plan].first : 0;
            if (first != installed_first) {
                iwp_install(bytes, first, long_train);
                installed_first = first;
            }
            if (!iwp_visit(result, p, visit, phase, plan, &plans[plan], dirty))
                return;
        }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    if (long_train)
        iwl_score(result, p);
    else if (knee)
        iwk_score(result, p);
    else
        iwp_score(result, p);
}

#include "dcache_index_burst.inc"
#include "dcache_index_vertical.inc"

enum { IPR_SCOPE = 7, IPR_REFRESH_SCOPE = 8 };
void accu_index_primer_test(struct accu_result *, unsigned id, bool near_refresh);

static const struct accu_parameter_range iwp_ranges[] = {
    {INDEX_PREFIX_BASE + 1, INDEX_PREFIX_BASE + DCACHE_INDICES, 1, "Clock an indexed writeback prefix"},
    {IWP_SCOPE, IWP_SCOPE, 1, "Matched 16-index prefixes and a halfway row turn"},
    {IWK_SCOPE, IWK_SCOPE, 1, "Indexed writeback startup and saturation"},
    {IWL_SCOPE, IWL_SCOPE, 1, "Full indexed writeback train"},
    {IWR_SCOPE, IWR_SCOPE, 1, "Full indexed writeback equal-population page turn"},
    {IWB_SCOPE, IWB_SCOPE, 1, "Interrupted indexed writeback bursts"},
    {IVW_SCOPE, IVW_SCOPE, 1, "Indexed writeback at a closed-H video line"},
    {IPR_SCOPE, IPR_SCOPE, 1, "Uncached posted writes before a row primer"},
    {IPR_REFRESH_SCOPE, IPR_REFRESH_SCOPE, 1, "Single posted word and row primer near refresh"},
};
static const struct accu_parameters iwp_parameters = {
    .ranges = iwp_ranges, .range_count = sizeof iwp_ranges / sizeof *iwp_ranges,
};
const struct accu_test_meta accu_meta_33 = {.parameters = &iwp_parameters};
