#include "dcache_index_page_layout.h"
#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <string.h>

enum {
    IWP_ID = 33, IWP_SCOPE = 1, IWP_MAGIC = 0x49575031,
    IWP_VISITS = 2, IWP_PHASES = 6, IWP_PLANS = 6, IWP_ROWS = IWP_VISITS * IWP_PHASES * IWP_PLANS * 2,
    IWP_IN_PAGE = 0x680, IWP_SPLIT = 0x780, IWP_PRIME = 0x40, IWP_ORDERED = 0x1040,
    IWP_ON = 1u << 17, IWP_BANK = 1u << 16, IWP_PRIME_VALUE = 0x6ae015cf, IWP_ORDERED_VALUE = 0x3cbd781a,
    IWP_DEVICE = 1, IWP_CLOCK = 2, IWP_PREPARE = 4, IWP_INVALID = 8, IWP_MEMORY = 16,
};
static const uint8_t iwp_prefix[IWP_PLANS] = {1, 2, 3, 4, 16, 16};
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

static unsigned iwp_verify(const uint32_t *target, unsigned dirty)
{
    const volatile uint32_t *const backing = UncachedAddr(target);
    unsigned bad = 0;
    for (int i = -1; i <= IWP_LINES; ++i)
        for (unsigned w = 0; w < 4; ++w) {
            const uint32_t expected = (unsigned)i < dirty && !w ? 0x99000000u | (unsigned)i : iwp_word(i, w);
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

static bool iwp_visit(struct accu_result *result, struct iwp_packet *p, unsigned visit, unsigned phase,
                      unsigned plan, bool dirty)
{
    uint32_t *const target = accu_dcache_scratch + (plan == IWP_PLANS - 1 ? IWP_SPLIT : IWP_IN_PAGE) / 4;
    const volatile uint32_t *const prime = UncachedAddr(accu_dcache_scratch + IWP_PRIME / 4);
    struct iwp_trial *const r = &p->rows[p->count];
    *r = (struct iwp_trial){.visit = visit, .phase = phase, .plan = plan,
                           .dirty = dirty ? iwp_prefix[plan] : 0, .target = PhysicalAddr(target)};
    iwp_seed(target);
    struct accu_refresh_edge edge;
    if (!accu_refresh_rising_window(result, false, &edge))
        return false;

    IWP_LIVE->origin = p->origin;
    IWP_LIVE->phase = phase;
    IWP_LIVE->ordered = (uintptr_t)UncachedAddr(accu_dcache_scratch + IWP_ORDERED / 4);
    IWP_LIVE->ri = *iwp_ri;
    IWP_LIVE->busy = iwp_activity();
    ((iwp_worker *)IWP_CODE)(target, prime, r->dirty, IWP_LIVE);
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
    r->backing = iwp_verify(target, r->dirty);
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
static void iwp_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct iwp_packet *const p = &IWP_PACKET;
    memset(p, 0, offsetof(struct iwp_packet, rows));
    p->magic = IWP_MAGIC;
    p->version = 1;
    p->stride = sizeof(*p->rows);
    p->expected = IWP_ROWS;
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
    accu_install_code((void *)IWP_CODE, iwp_image, bytes);
    volatile uint32_t *const scratch = UncachedAddr(accu_dcache_scratch);
    data_cache_hit_writeback_invalidate(accu_dcache_scratch + IWP_PRIME / 4, 4);
    data_cache_hit_writeback_invalidate(accu_dcache_scratch + IWP_ORDERED / 4, 4);
    scratch[IWP_PRIME / 4] = IWP_PRIME_VALUE;
    scratch[IWP_ORDERED / 4] = IWP_ORDERED_VALUE;

    for (unsigned visit = 0; visit < IWP_VISITS; ++visit)
        for (unsigned i = 0; i < IWP_PHASES * IWP_PLANS * 2; ++i) {
            const unsigned cell = visit ? IWP_PHASES * IWP_PLANS * 2 - 1 - i : i;
            const unsigned phase = cell / (IWP_PLANS * 2), plan = cell / 2 % IWP_PLANS;
            if (!iwp_visit(result, p, visit, phase, plan, cell & 1))
                return;
        }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        iwp_score(result, p);
}

static const struct accu_parameter_range iwp_ranges[] = {
    {IWP_SCOPE, IWP_SCOPE, 1, "Matched 16-index prefixes and a halfway row turn"},
};
static const struct accu_parameters iwp_parameters = {.ranges = iwp_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_33 = {.parameters = &iwp_parameters};
