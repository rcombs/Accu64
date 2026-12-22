#include "vi_off_victim_banks_layout.h"

enum {
    VSB_MAGIC = 0x56534231, /* VSB1 */
    VSB_FORWARD = 3, VSB_REVERSE = 4, VSB_CODE_BYTES = 0x1000,
    VSB_DATA_SEED = 0x5ea140c9, VSB_ALIAS_SEED = 0x68e5fa32, VSB_GUARD = 0x2e6b1a8f,
};
enum { VSB_ONE, VSB_FOUR, VSB_FIVE, VSB_FIVE_FOUR, VSB_GAP, VSB_GAP_FOUR, VSB_I, VSB_I_FOUR, VSB_SPLIT };
enum { VSB_TIGHT, VSB_DRAIN, VSB_REFILL_I, VSB_BURST };

struct vsb_plan { uint8_t lines, words, path; };
static const struct vsb_plan vsb_plans[] = {
    [VSB_ONE] = {1, 1, VSB_TIGHT}, [VSB_FOUR] = {1, 4, VSB_TIGHT},
    [VSB_FIVE] = {5, 1, VSB_TIGHT}, [VSB_FIVE_FOUR] = {5, 4, VSB_TIGHT},
    [VSB_GAP] = {5, 1, VSB_DRAIN}, [VSB_GAP_FOUR] = {5, 4, VSB_DRAIN},
    [VSB_I] = {5, 1, VSB_REFILL_I}, [VSB_I_FOUR] = {5, 4, VSB_REFILL_I},
    [VSB_SPLIT] = {5, 4, VSB_BURST},
};
static const uint32_t vsb_aliases[] = {VSB_NEAR, VSB_BANK, VSB_DEVICE};
enum { VSB_WORDS = 4 * VSB_LINES, VSB_PER_VISIT = ARRAY_COUNT(vsb_plans) * ARRAY_COUNT(vsb_aliases) * 2 };

struct vsb_trace {
    struct edge fall, rise;
    uint32_t previous_ri, gate, open, first, last_open, last, issue, ordered, witness, after_ri, after_count, anchored;
    uint32_t pre_tags[VSB_LINES], post_tags[VSB_LINES], victim0, victim4;
};
struct vsb_row {
    uint32_t visit, plan, placement, dirty, flags, data_errors, alias_errors, guard_errors;
    struct vsb_trace trace;
};
struct vsb_packet {
    uint32_t magic, version, parameter, flags, count, expected, stride, elapsed;
    uint32_t code, first_pc, last_pc, ifill_pc, split_pc, target, alias[3], lead;
    uint32_t boot_stamp, boot_vertical, boot_horizontal, boot_leap;
    uint32_t initial_ri, final_ri, busy_before, busy_after;
    uint32_t saved[RFH_VI_WORDS], before[RFH_VI_WORDS], after[RFH_VI_WORDS], restored[RFH_VI_WORDS];
    struct vsb_row rows[VISITS * VSB_PER_VISIT];
};

#define VSB_PACKET (*(struct vsb_packet *)(void *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
#define VSB_IMAGE ACCU_SCRATCH(cache_probe_arena)
extern const uint32_t vsb_runner[], vsb_end[], vsb_enter[], vsb_split[], vsb_first[], vsb_last[], vsb_ifill[], vsb_done[];
extern const uint32_t vsb_store0[], vsb_store1[], vsb_store2[], vsb_store3[], vsb_store4[];
extern const uint32_t vsb_gap0[], vsb_gap1[], vsb_gap2[], vsb_gap3[];
typedef void vsb_runner_fn(struct vsb_trace *, uintptr_t, bool, bool);
_Static_assert(sizeof(struct vsb_trace) == VSB_TRACE_BYTES &&
               offsetof(struct vsb_trace, pre_tags) == VSB_PRE_TAGS &&
               offsetof(struct vsb_trace, ordered) == VSB_ORDERED && sizeof(struct vsb_row) == 152 &&
               offsetof(struct vsb_packet, rows) == 232 && sizeof VSB_PACKET <= ACCU_probe_packet_BYTES,
               "VSB1 trace and packet layout");
_Static_assert(VSB_CODE == ACCU_SCRATCH_BASE + ACCU_cache_probe_arena_OFFSET &&
               (size_t)VSB_CODE_BYTES <= ACCU_cache_probe_arena_BYTES && !(VSB_CODE & 31) &&
               (VSB_NEAR & 0x1fff) == (VSB_TARGET & 0x1fff) &&
               (VSB_BANK & 0x1fff) == (VSB_TARGET & 0x1fff) &&
               (VSB_DEVICE & 0x1fff) == (VSB_TARGET & 0x1fff),
               "VSB1 fixed I-cache code and congruent D-cache aliases");

static uint32_t vsb_pc(const uint32_t *label)
{
    return VSB_CODE + 4 * (label - vsb_runner);
}

static uint32_t vsb_branch(const uint32_t *from, const uint32_t *to)
{
    return 0x10000000u | ((to - from - 1) & 0xffffu);
}

static void vsb_install(const struct vsb_plan *plan, unsigned bytes)
{
    static const uint32_t *const hits[] = {vsb_store0, vsb_store1, vsb_store2, vsb_store3, vsb_store4};
    static const uint32_t *const gaps[] = {vsb_gap0, vsb_gap1, vsb_gap2, vsb_gap3};
    uint32_t image[VSB_CODE_BYTES / 4];
    memcpy(image, vsb_runner, bytes);
    if (plan->words == 1)
        for (unsigned i = 0; i < ARRAY_COUNT(hits); ++i)
            memset(image + (hits[i] - vsb_runner), 0, 3 * sizeof image[0]);
    if (plan->path == VSB_DRAIN)
        for (unsigned i = 0; i < ARRAY_COUNT(gaps); ++i)
            image[gaps[i] - vsb_runner] = vsb_branch(gaps[i], gaps[i] + 2);
    if (plan->lines == 1)
        image[vsb_gap0 - vsb_runner] = vsb_branch(vsb_gap0, vsb_done);
    if (plan->path == VSB_BURST)
        image[vsb_enter - vsb_runner] = vsb_branch(vsb_enter, vsb_split);
    accu_install_code(VSB_IMAGE, image, bytes);
}

static volatile uint32_t *vsb_uncached(uint32_t address)
{
    return UncachedAddr((void *)(uintptr_t)address);
}

static void vsb_arm(struct vsb_row *r)
{
    const struct vsb_plan *const plan = &vsb_plans[r->plan];
    const uint32_t address = vsb_aliases[r->placement];
    volatile uint32_t *const alias_guard = vsb_uncached(address - 16);
    volatile uint32_t *const data_guard = vsb_uncached(VSB_TARGET - 16);
    volatile uint32_t *const alias = alias_guard + 4;
    volatile uint32_t *const data = data_guard + 4;
    for (unsigned i = 0; i < VSB_WORDS; ++i) {
        alias[i] = VSB_ALIAS_SEED ^ i;
        data[i] = VSB_DATA_SEED ^ i;
    }
    for (int i = 0; i < 4; ++i) {
        alias_guard[i] = data_guard[i] = VSB_GUARD + i;
        alias[VSB_WORDS + i] = data[VSB_WORDS + i] = ~VSB_GUARD - i;
    }
    ((vsb_runner_fn *)VSB_IMAGE)(&r->trace, address, r->dirty, plan->path == VSB_REFILL_I);
    const struct vsb_trace *const s = &r->trace;
    for (unsigned i = 0; i < VSB_LINES; ++i) {
        const unsigned offset = i * 16;
        const bool replaced = i < plan->lines;
        /* Index Load Tag reports the same valid state for clean and
           dirty on VR4300. Backing witnesses check the writeback. */
        if (!rfh_tag(s->pre_tags[i], address + offset, 0x0fffffc0, 0xc0) ||
            !rfh_tag(s->post_tags[i], (replaced ? VSB_TARGET : address) + offset, 0x0fffffc0, 0xc0))
            r->flags |= VSC_BAD_CACHE;
    }
    for (unsigned i = 0; i < VSB_WORDS; ++i) {
        const bool stored = plan->path == VSB_BURST ? i >= 3 && i < 19 : i / 4 < plan->lines && i % 4 < plan->words;
        r->data_errors += data[i] != (stored ? VSB_WORD : VSB_DATA_SEED ^ i);
        r->alias_errors += alias[i] != (r->dirty ? VSB_DIRTY_WORD : VSB_ALIAS_SEED ^ i);
    }
    for (int i = 0; i < 4; ++i) {
        r->guard_errors += alias_guard[i] != VSB_GUARD + i;
        r->guard_errors += data_guard[i] != VSB_GUARD + i;
        r->guard_errors += alias[VSB_WORDS + i] != ~VSB_GUARD - i;
        r->guard_errors += data[VSB_WORDS + i] != ~VSB_GUARD - i;
    }
    const uint32_t expected0 = r->dirty ? VSB_DIRTY_WORD : VSB_ALIAS_SEED;
    const uint32_t expected4 = r->dirty && plan->lines == 5 ? VSB_DIRTY_WORD : VSB_ALIAS_SEED ^ 16u;
    if (r->data_errors || r->alias_errors || r->guard_errors || s->witness != ~VSB_GUARD ||
        s->victim0 != expected0 || s->victim4 != expected4)
        r->flags |= VSC_BAD_PAYLOAD;
    if (!s->anchored || (s->rise.ri ^ s->fall.ri) != BANK || s->previous_ri != s->fall.ri ||
        !(s->rise.ri & BANK) || !rfh_ri(s->rise.ri, VSB_PACKET.initial_ri) || s->after_ri != s->rise.ri ||
        s->rise.count.hi - s->rise.count.lo > 80 || s->fall.count.hi - s->fall.count.lo > 80 ||
        s->rise.count.hi - s->fall.count.hi < 1870 || s->rise.count.hi - s->fall.count.hi > 2070 ||
        s->gate != s->rise.count.hi + VSB_LEAD || s->open - s->gate > 12 ||
        s->first - s->open > s->issue - s->open || s->last - s->last_open > s->issue - s->open ||
        s->issue - s->open > 1024 || s->ordered - s->issue > 128 || s->after_count - s->ordered > 80)
        r->flags |= BAD_TRACE;
}

struct vsb_range { int16_t lo, hi; };

static int32_t vsb_issue(const struct vsb_row *r)
{
    return (int32_t)(r->trace.issue - r->trace.open);
}

static bool vsb_match(const struct vsb_row *a, const struct vsb_row *b)
{
    const struct vsb_trace *const x = &a->trace, *const y = &b->trace;
    return x->rise.ri == y->rise.ri &&
           x->open - x->rise.count.hi <= y->open - y->rise.count.lo &&
           y->open - y->rise.count.hi <= x->open - x->rise.count.lo;
}

static void vsb_score(struct accu_result *result, struct vsb_packet *p)
{
    /* Early BANK apertures. The half-rate Count observation can round
       the open and close on opposite halves (VR4300 UM §6.3.3). */
    static const struct vsb_range issue[][2][2] = {
        [VSB_ONE]       = {{{27,29}, {27,29}}, {{23,25}, {23,25}}},
        [VSB_FOUR]      = {{{27,30}, {27,30}}, {{24,26}, {24,26}}},
        [VSB_FIVE]      = {{{115,117}, {167,169}}, {{111,113}, {127,129}}},
        [VSB_FIVE_FOUR] = {{{121,123}, {167,170}}, {{117,120}, {128,130}}},
        [VSB_GAP]       = {{{370,372}, {391,393}}, {{366,368}, {366,368}}},
        [VSB_GAP_FOUR]  = {{{376,378}, {397,399}}, {{373,375}, {373,375}}},
        [VSB_I]         = {{{139,141}, {192,194}}, {{136,138}, {152,155}}},
        [VSB_I_FOUR]    = {{{146,148}, {193,195}}, {{141,144}, {154,156}}},
        [VSB_SPLIT]     = {{{112,115}, {166,169}}, {{109,111}, {127,129}}},
    };
    /* The placement interaction removes the corresponding clean
       placement difference, including the change in the first SW. */
    static const struct vsb_range interaction[] = {
        [VSB_ONE] = {-2,2}, [VSB_FOUR] = {-2,2},
        [VSB_FIVE] = {-38,-34}, [VSB_FIVE_FOUR] = {-39,-33},
        [VSB_GAP] = {-23,-19}, [VSB_GAP_FOUR] = {-23,-19},
        [VSB_I] = {-39,-34}, [VSB_I_FOUR] = {-37,-32},
        [VSB_SPLIT] = {-38,-34},
    };
    const struct vsb_row *cells[VISITS][ARRAY_COUNT(vsb_plans)][ARRAY_COUNT(vsb_aliases)][2] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct vsb_row *const r = &p->rows[i];
        cells[r->visit][r->plan][r->placement][r->dirty] = r;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct vsb_row *const r = &p->rows[i];
        const struct vsb_trace *const s = &r->trace;
        const bool remote = r->placement != 0;
        const struct vsb_range band = issue[r->plan][remote][r->dirty];
        accu_timing_check(result, vsb_issue(r), band.lo, band.hi);
        accu_timing_check(result, s->first - s->open, remote ? 19 : 22, remote ? 21 : 25);
        accu_timing_check(result, s->ordered - s->issue,
                          !r->dirty ? 16 : remote ? 18 : 27, !r->dirty ? 19 : remote ? 23 : 32);

        if (r->dirty) {
            const struct vsb_row *const clean = cells[r->visit][r->plan][r->placement][0];
            const struct vsb_row *const near_clean = cells[r->visit][r->plan][0][0];
            const struct vsb_row *const near_dirty = cells[r->visit][r->plan][0][1];
            if (!clean || !near_clean || !near_dirty || !vsb_match(r, clean) ||
                !vsb_match(r, near_dirty) || !vsb_match(clean, near_clean) || !vsb_match(near_dirty, near_clean)) {
                p->flags |= BAD_TRACE;
                continue;
            }
            const int32_t first_delta = (int32_t)(s->first - s->open) -
                                        (int32_t)(clean->trace.first - clean->trace.open);
            accu_timing_check(result, first_delta, -2, 2);
            if (remote) {
                const struct vsb_range delta = interaction[r->plan];
                const int32_t signed_issue = (vsb_issue(r) - vsb_issue(clean)) -
                                             (vsb_issue(near_dirty) - vsb_issue(near_clean));
                accu_timing_check(result, signed_issue, delta.lo, delta.hi);
            }
        }
    }
}

static void vsb_restore(void)
{
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (refresh_read(regs[i]) != VSB_PACKET.saved[i])
            refresh_write(regs[i], VSB_PACKET.saved[i]);
}

static void vsb_capture(struct accu_result *result)
{
    struct vsb_packet *const p = &VSB_PACKET;
    p->elapsed = refresh_count() - p->elapsed;
    rfh_vi(p->restored);
    for (unsigned i = 0; i < VI_REGS; ++i)
        if (p->restored[i] != p->saved[i])
            p->flags |= BAD_RESTORE;
    p->busy_after = accu_refresh_devices_busy();
    p->final_ri = refresh_read(RI_REFRESH);
    if (p->busy_after != p->busy_before || !rfh_ri(p->final_ri, p->initial_ri))
        p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    if (accu_has_timing(result) && accu_outside(result))
        p->flags |= VSC_BAD_TIMING;
    accu_probe_capture(RFH_ID, p, offsetof(struct vsb_packet, rows) + p->count * sizeof(struct vsb_row));
}

static void vsb_run(struct accu_result *result, unsigned parameter)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (get_memory_size() < 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof VSB_PACKET);
    struct vsb_packet *const p = &VSB_PACKET;
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    *p = (struct vsb_packet){
        .magic = VSB_MAGIC, .version = 1, .parameter = parameter, .expected = VISITS * VSB_PER_VISIT,
        .stride = sizeof(struct vsb_row), .elapsed = refresh_count(), .code = VSB_CODE,
        .first_pc = vsb_pc(vsb_first), .last_pc = vsb_pc(vsb_last), .ifill_pc = vsb_pc(vsb_ifill),
        .split_pc = vsb_pc(vsb_split) + 4, .target = VSB_TARGET,
        .alias = {VSB_NEAR, VSB_BANK, VSB_DEVICE}, .lead = VSB_LEAD,
        .boot_stamp = boot[ACCU_BOOT_ENTRY_WORDS], .boot_vertical = boot[boot_word_vi_v_sync],
        .boot_horizontal = boot[boot_word_vi_h_sync], .boot_leap = boot[boot_word_vi_leap],
        .initial_ri = refresh_read(RI_REFRESH), .busy_before = accu_refresh_devices_busy(),
    };
    rfh_vi(p->saved);
    accu_after_cleanup(vsb_capture);
    const unsigned bytes = 4 * (vsb_end - vsb_runner);
    if (p->boot_stamp != ACCU_BOOT_ENTRY_STAMP || p->boot_vertical || p->boot_horizontal != RFH_HORIZONTAL ||
        p->saved[CONTROL] || p->saved[V_TOTAL] || p->saved[H_TOTAL] != p->boot_horizontal ||
        p->saved[LEAP] != p->boot_leap || p->busy_before || !(p->initial_ri & ENABLE) ||
        bytes > VSB_CODE_BYTES || !accu_expansion_workspace((VSB_TARGET & 0x1fffffff) - 16,
                                                            VSB_DEVICE - VSB_TARGET + 112)) {
        p->flags = BAD_ENTRY;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(vsb_restore);
    refresh_write(regs[H_START], 0);
    refresh_write(regs[V_START], 0x03ff0000);
    refresh_write(regs[INTR], 1023);
    rfh_vi(p->before);
    if (!vsc_video(p->before, p->boot_leap)) {
        p->flags = BAD_CONFIG;
        return;
    }
    data_cache_hit_writeback_invalidate((void *)(VSB_TARGET - 16), 112);
    for (unsigned i = 0; i < ARRAY_COUNT(vsb_aliases); ++i)
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(vsb_aliases[i] - 16), 112);

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = visit ^ (parameter == VSB_REVERSE);
        for (unsigned i = 0; i < VSB_PER_VISIT; ++i) {
            const unsigned cell = reverse ? VSB_PER_VISIT - 1 - i : i;
            const unsigned plan = cell / (2 * ARRAY_COUNT(vsb_aliases));
            if (i % (2 * ARRAY_COUNT(vsb_aliases)) == 0)
                vsb_install(&vsb_plans[plan], bytes);
            struct vsb_row *const r = &p->rows[p->count++];
            *r = (struct vsb_row){.visit = visit, .plan = plan, .placement = (cell / 2) % ARRAY_COUNT(vsb_aliases),
                                  .dirty = cell % 2};
            vsb_arm(r);
            p->flags |= r->flags;
        }
    }
    rfh_vi(p->after);
    if (!vsc_video(p->after, p->boot_leap))
        p->flags |= BAD_CONFIG;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        vsb_score(result, p);
}
