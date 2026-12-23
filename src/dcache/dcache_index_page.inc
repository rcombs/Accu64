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
    IWP_VISITS = 2, IWP_PHASES = 6, IWP_PLANS = 6, IWK_PLANS = 9,
    IWP_ROWS = IWP_VISITS * IWP_PHASES * IWK_PLANS * 2,
    IWP_IN_PAGE = 0x680, IWP_SPLIT = 0x780, IWP_PRIME = 0x40, IWP_ORDERED = 0x1040,
    IWP_ON = 1u << 17, IWP_BANK = 1u << 16, IWP_PRIME_VALUE = 0x6ae015cf, IWP_ORDERED_VALUE = 0x3cbd781a,
    IWP_DEVICE = 1, IWP_CLOCK = 2, IWP_PREPARE = 4, IWP_INVALID = 8, IWP_MEMORY = 16,
};
struct iwp_plan { uint8_t dirty, first; uint16_t offset; };

static const struct iwp_plan iwp_plans[IWP_PLANS] = {
    {1, 0, IWP_IN_PAGE}, {2, 0, IWP_IN_PAGE}, {3, 0, IWP_IN_PAGE},
    {4, 0, IWP_IN_PAGE}, {16, 0, IWP_IN_PAGE}, {16, 0, IWP_SPLIT},
};
static const struct iwp_plan iwk_plans[IWK_PLANS] = {
    {4, 0, IWP_IN_PAGE}, {5, 0, IWP_IN_PAGE}, {6, 0, IWP_IN_PAGE}, {7, 0, IWP_IN_PAGE},
    {8, 0, IWP_IN_PAGE}, {12, 0, IWP_IN_PAGE}, {16, 0, IWP_IN_PAGE},
    {5, 11, IWP_IN_PAGE}, {8, 8, IWP_IN_PAGE},
};
static volatile const uint32_t *const iwp_ri = (void *)0xa4700010u;

struct iwp_live {
    uint32_t origin, phase, ordered, ri, busy, pre, post, prime, value, stamp[9], tags[2];
    uint64_t save[6];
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
typedef void iwp_worker(const uint32_t *, const volatile uint32_t *, unsigned, volatile struct iwp_live *);

_Static_assert(offsetof(struct iwp_live, ri) == IWP_RI && offsetof(struct iwp_live, busy) == IWP_BUSY &&
               offsetof(struct iwp_live, pre) == IWP_PRE && offsetof(struct iwp_live, post) == IWP_POST &&
               offsetof(struct iwp_live, phase) == IWP_PHASE && offsetof(struct iwp_live, ordered) == IWP_READ &&
               offsetof(struct iwp_live, prime) == IWP_PRIME_WORD && offsetof(struct iwp_live, value) == IWP_READ_WORD &&
               offsetof(struct iwp_live, stamp) == IWP_STAMP && offsetof(struct iwp_live, tags) == IWP_TAGS &&
               offsetof(struct iwp_live, save) == IWP_SAVE &&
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

static void iwp_seed(uint32_t *target)
{
    data_cache_hit_writeback_invalidate(target - 4, (IWP_LINES + 2) * LINE_BYTES);
    volatile uint32_t *const backing = UncachedAddr(target);
    for (int i = -1; i <= IWP_LINES; ++i)
        for (unsigned w = 0; w < 4; ++w)
            backing[i * 4 + (int)w] = iwp_word(i, w);
    __asm__ volatile("sync" ::: "memory");
}

static unsigned iwp_verify(const uint32_t *target, unsigned first, unsigned dirty)
{
    const volatile uint32_t *const backing = UncachedAddr(target);
    unsigned bad = 0;
    for (int i = -1; i <= IWP_LINES; ++i)
        for (unsigned w = 0; w < 4; ++w) {
            const uint32_t expected = (unsigned)i - first < dirty && !w
                ? 0x99000000u | (unsigned)i : iwp_word(i, w);
            bad += backing[i * 4 + (int)w] != expected;
        }
    return bad;
}

static unsigned iwp_check(struct iwp_trial *r, uint32_t origin)
{
    const uint32_t *s = r->stamp;
    const uint32_t whole[6] = {s[0], s[1], s[2], s[6], s[7], s[8]};
    uint32_t total = 0;
    unsigned flags = 0;
    if (!accu_count_phase_cycles(s, &r->issue) || !accu_count_phase_cycles(whole, &total) ||
        total <= r->issue || 2 * ((s[2] - origin) % 3) + (s[1] - s[0] - 1) != r->phase ||
        r->edge[1] - r->edge[0] > 128 || s[2] - r->edge[1] > 12000)
        flags |= IWP_CLOCK;
    r->drain = total > r->issue ? total - r->issue : 0;
    if ((r->ri_before & IWP_ON) || !(r->ri_after & IWP_ON) ||
        ((r->ri_before ^ r->ri_after) & ~(IWP_ON | IWP_BANK)) || r->busy || iwp_activity())
        flags |= IWP_DEVICE;
    if (r->pre || r->prime != IWP_PRIME_VALUE)
        flags |= IWP_PREPARE;
    if (r->post)
        flags |= IWP_INVALID;
    if (r->backing || r->value != IWP_ORDERED_VALUE)
        flags |= IWP_MEMORY;
    return flags;
}

static void iwp_install(size_t bytes, unsigned first)
{
    if (!first) {
        accu_install_code((void *)IWP_CODE, iwp_image, bytes);
        return;
    }
    uint32_t image[ACCU_refresh_field_code_BYTES / sizeof(uint32_t)];
    memcpy(image, iwp_image, bytes);
    image[iwp_tail_patch.limit.word] = iwp_tail_patch.limit.instruction;
    image[iwp_tail_patch.address.word] = iwp_tail_patch.address.instruction | (first * LINE_BYTES);
    image[iwp_tail_patch.index.word] = iwp_tail_patch.index.instruction | first;
    image[iwp_tail_patch.witness.word] = iwp_tail_patch.witness.instruction;
    accu_install_code((void *)IWP_CODE, image, bytes);
}

static bool iwp_visit(struct accu_result *result, struct iwp_packet *p, unsigned visit, unsigned phase,
                      unsigned plan, const struct iwp_plan *shape, bool dirty)
{
    uint32_t *const target = accu_dcache_scratch + shape->offset / 4;
    const unsigned first = dirty ? shape->first : 0;
    const volatile uint32_t *const prime = UncachedAddr(accu_dcache_scratch + IWP_PRIME / 4);
    struct iwp_trial *const r = &p->rows[p->count];
    *r = (struct iwp_trial){.visit = visit, .phase = phase, .plan = plan,
                           .dirty = dirty ? shape->dirty : 0, .target = PhysicalAddr(target)};
    iwp_seed(target);
    struct accu_refresh_edge edge;
    if (!accu_refresh_rising_window(result, false, &edge))
        return false;

    IWP_LIVE->origin = p->origin;
    IWP_LIVE->phase = phase;
    IWP_LIVE->ordered = (uintptr_t)UncachedAddr(accu_dcache_scratch + IWP_ORDERED / 4);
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
    r->backing = iwp_verify(target, first, r->dirty);
    r->flags = iwp_check(r, p->origin);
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

static void iwp_capture(struct accu_result *result)
{
    (void)result;
    struct iwp_packet *p = &IWP_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(IWP_ID, p, offsetof(struct iwp_packet, rows) + p->count * sizeof(*p->rows));
}

/* The established 512-operation sweep remains the ordinary #33 row.
   This scope uses only its first 16 loop iterations to isolate where
   startup gives way to sustained dirty writeback. */
static void iwp_test(struct accu_result *result, bool knee)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct iwp_packet *const p = &IWP_PACKET;
    const struct iwp_plan *const plans = knee ? iwk_plans : iwp_plans;
    const unsigned plan_count = knee ? IWK_PLANS : IWP_PLANS;
    const unsigned cells = IWP_PHASES * plan_count * 2;
    memset(p, 0, offsetof(struct iwp_packet, rows));
    p->magic = knee ? IWK_MAGIC : IWP_MAGIC;
    p->version = 1;
    p->stride = sizeof(*p->rows);
    p->expected = IWP_VISITS * cells;
    p->elapsed = TICKS_READ();
    p->worker = IWP_CODE;
    p->issue = IWP_CODE + 4 * (iwp_issue - iwp_image);
    p->read = IWP_CODE + 4 * (iwp_read - iwp_image);
    p->prime = PhysicalAddr(accu_dcache_scratch) + IWP_PRIME;
    p->ordered = PhysicalAddr(accu_dcache_scratch) + IWP_ORDERED;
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
    iwp_install(bytes, 0);
    volatile uint32_t *const scratch = UncachedAddr(accu_dcache_scratch);
    data_cache_hit_writeback_invalidate(accu_dcache_scratch + IWP_PRIME / 4, 4);
    data_cache_hit_writeback_invalidate(accu_dcache_scratch + IWP_ORDERED / 4, 4);
    scratch[IWP_PRIME / 4] = IWP_PRIME_VALUE;
    scratch[IWP_ORDERED / 4] = IWP_ORDERED_VALUE;

    unsigned installed_first = 0;
    for (unsigned visit = 0; visit < IWP_VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            const unsigned phase = cell / (plan_count * 2), plan = cell / 2 % plan_count;
            const bool dirty = cell & 1;
            const unsigned first = dirty ? plans[plan].first : 0;
            if (first != installed_first) {
                iwp_install(bytes, first);
                installed_first = first;
            }
            if (!iwp_visit(result, p, visit, phase, plan, &plans[plan], dirty))
                return;
        }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    if (knee)
        iwk_score(result, p);
    else
        iwp_score(result, p);
}

static const struct accu_parameter_range iwp_ranges[] = {
    {IWP_SCOPE, IWP_SCOPE, 1, "Matched 16-index prefixes and a halfway row turn"},
    {IWK_SCOPE, IWK_SCOPE, 1, "Indexed writeback startup and saturation"},
};
static const struct accu_parameters iwp_parameters = {
    .ranges = iwp_ranges, .range_count = sizeof iwp_ranges / sizeof *iwp_ranges,
};
const struct accu_test_meta accu_meta_33 = {.parameters = &iwp_parameters};
