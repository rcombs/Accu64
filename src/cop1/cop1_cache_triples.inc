#include "cop1_cache_triples_layout.h"

#define DCT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.97.cache_triples")))

enum {
    DCT_MAGIC = 0x44435431, /* DCT1 */
    DCT_BYTES = DCT_RECORDS * DCT_STRIDE, DCT_FP_OFFSET = 4, DCT_TARGET_OFFSET = 0x1c0,
    DCT_VISIBLE_V = 0x002501ff, DCT_EMPTY_V = 0x03ff0000,
    DCT_VI_H = 0x006c02ec, DCT_VI_CONTROL = 0x13016,
    DCT_VISITS = 2, DCT_STATES = 4, DCT_ARMS = 2 * 2 * DCT_STATES,
    DCT_BAD_SETUP = 1, DCT_BAD_PHASE = 2, DCT_BAD_DATA = 4, DCT_BAD_TAG = 8,
    DCT_GUARD = 0x61aa40e3,
};

struct dct_cut { uint32_t lo, value, hi; };
struct dct_clock {
    uint32_t previous, beam, edge_lo, edge_hi;
    struct dct_cut before;
    uint32_t opening, issue, ordered;
    struct dct_cut after;
    uint32_t link_sum, mid_sum, end_sum, spill_sum, next, fcsr, reserved;
    uint32_t pre_tags[DCT_LINES], post_tags[DCT_LINES];
};
struct dct_row {
    uint32_t visit, visible, descending, cache, flags;
    struct mix_state before, after;
    uint32_t v_start, demand_hash, victim_hash, mismatches, bad_tags, duration;
    struct dct_clock clock;
};
struct dct_report {
    uint32_t magic, version, rows, complete, flags, stride;
    uint32_t demand, alias, scanout, spill, live, code, loop, middle, last;
    uint32_t records, record_stride, line, launch, scan_hash;
    struct dct_row row[DCT_VISITS * DCT_ARMS];
};

_Static_assert(DCT_TARGET_OFFSET + DCT_ALIAS + DCT_BYTES + 4 <= ACCU_cop1_cache_window_BYTES &&
               DCT_TARGET_OFFSET >= 4 && DCT_TARGET_OFFSET % DCT_LINE == 0 && COP1_WINDOW_ALIAS == DCT_ALIAS &&
               COP1_WINDOW_LINE == DCT_LINE, "Triples and their guards fit in the COP1 window");
_Static_assert(ACCU_fill_end_code_BYTES >= DCT_CODE_BYTES &&
               ACCU_SCRATCH_BASE + ACCU_fill_end_work_OFFSET == DCT_SPILL &&
               (ACCU_cache_triples_live_OFFSET & 0x1fff) == 0x1000 &&
               (ACCU_cop1_cache_window_OFFSET & 0x1fff) == 0 &&
               DCT_TARGET_OFFSET + DCT_BYTES <= 0x1000 &&
               (DCT_SPILL & 0x1fff) >= 0x1000 + DCT_CLOCK_BYTES,
               "Triples code, resident spill and stores use disjoint scratch and data indices");
ACCU_SCRATCH_BEFORE(fill_end_work, cop1_cache_window);
ACCU_SCRATCH_BEFORE(cop1_cache_window, timed_scanout);
ACCU_SCRATCH_BEFORE(timed_scanout, cache_triples_live);
_Static_assert(ACCU_probe_packet_OFFSET + sizeof(struct dct_report) <= ACCU_cache_triples_live_OFFSET &&
               ACCU_cache_triples_live_OFFSET + ACCU_cache_triples_live_BYTES <=
               ACCU_probe_packet_OFFSET + ACCU_probe_packet_BYTES, "Triples live data follows the raw packet");
_Static_assert(offsetof(struct dct_clock, previous) == DCT_EDGE &&
               offsetof(struct dct_clock, before) == DCT_BEFORE &&
               offsetof(struct dct_clock, opening) == DCT_OPEN &&
               offsetof(struct dct_clock, after) == DCT_AFTER &&
               offsetof(struct dct_clock, link_sum) == DCT_CHECKSUMS &&
               offsetof(struct dct_clock, pre_tags) == DCT_PRE_TAGS &&
               offsetof(struct dct_clock, post_tags) == DCT_POST_TAGS &&
               sizeof(struct dct_clock) == DCT_CLOCK_BYTES &&
               sizeof(struct dct_clock) <= ACCU_cache_triples_live_BYTES &&
               offsetof(struct dct_report, row) == 80 && sizeof(struct dct_row) == 964 &&
               sizeof(struct dct_report) <= ACCU_probe_packet_BYTES, "Triples packet layout");

extern const uint32_t accu_triples_image[], accu_triples_loop[], accu_triples_middle[];
extern const uint32_t accu_triples_last[], accu_triples_end[];

#define dct_live (*(struct dct_clock *)ACCU_SCRATCH(cache_triples_live))

static inline uint32_t dct_hash_word(uint32_t hash, uint32_t value)
{
    return (hash ^ value) * 16777619u;
}

static DCT_CODE uint32_t dct_scan_hash(const uint32_t *scan)
{
    const volatile uint32_t *const backing = UncachedAddr(scan);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < MIX_SCAN_BYTES / 4; ++i)
        hash = dct_hash_word(hash, backing[i]);
    return hash;
}

static DCT_CODE bool dct_video(bool visible, uint32_t scan)
{
    if (!accu_probe_quiet_ntsc_video())
        return false;
    vi[1] = scan;
    vi[2] = 320;
    vi[3] = 1023;
    vi[11] = 0x000e0204;
    vi[12] = 0x200;
    vi[13] = 0x400;
    return accu_vi_start_scanout(DCT_VI_CONTROL, DCT_VI_H, visible ? DCT_VISIBLE_V : DCT_EMPTY_V);
}

static DCT_CODE bool dct_devices_window(struct mix_state *sample, uint32_t scan, bool visible, uint32_t horizontal)
{
    return snapshot(sample, true) && (sample->ri & 0x20000) && vi[1] == scan && vi[2] == 320 &&
           vi[9] == horizontal && vi[10] == (visible ? DCT_VISIBLE_V : DCT_EMPTY_V) &&
           vi[12] == 512 && vi[13] == 1024;
}

static inline bool dct_devices(struct mix_state *sample, uint32_t scan, bool visible)
{
    return dct_devices_window(sample, scan, visible, DCT_VI_H);
}

static inline uint32_t dct_float(unsigned record, bool middle)
{
    return (middle ? 0x3f800000u : 0x40000000u) + record * 0x8000u;
}

static inline uint32_t dct_demand(uint32_t base, unsigned i)
{
    const unsigned line = (i * 4 % DCT_STRIDE) / DCT_LINE;
    if (line < DCT_ACTIVE_LINES) {
        if (i % 4 == 0)
            return base + 4 * i;
        if (i % 4 == DCT_FP_OFFSET / 4)
            return dct_float(i * 4 / DCT_STRIDE, line == 1);
    }
    return 0x95e62b30u ^ (i * 0x01020305u);
}

static inline uint32_t dct_victim(unsigned i)
{
    return 0x73c40ada ^ (i * 0x02040103u);
}

static inline bool dct_dirty(unsigned mode, unsigned line)
{
    return mode == DCT_DIRTY || (mode == DCT_MIXED && line == 1);
}

static inline uint32_t dct_demand_word(uint32_t base, unsigned i, bool mirror_first)
{
    /* The first line can expose the same link at both word offsets. */
    const bool mirror = mirror_first && i % (DCT_STRIDE / 4) == DCT_FP_OFFSET / 4;
    return dct_demand(base, i - mirror);
}

static DCT_CODE void dct_seed_layout(uint32_t *target, uint32_t *alias, bool mirror_first)
{
    data_cache_hit_writeback_invalidate(target, DCT_BYTES);
    data_cache_hit_writeback_invalidate(alias, DCT_BYTES);
    volatile uint32_t *const ram = UncachedAddr(target);
    volatile uint32_t *const backing = UncachedAddr(alias);
    ram[-1] = backing[-1] = DCT_GUARD;
    ram[DCT_BYTES / 4] = backing[DCT_BYTES / 4] = ~DCT_GUARD;
    const uint32_t base = (uintptr_t)target;
    for (unsigned i = 0; i < DCT_BYTES / 4; ++i) {
        ram[i] = dct_demand_word(base, i, mirror_first);
        backing[i] = dct_victim(i);
    }
    __asm__ volatile("sync" ::: "memory");
}

static inline void dct_seed(uint32_t *target, uint32_t *alias)
{
    dct_seed_layout(target, alias, false);
}

static DCT_CODE void dct_check_payload(struct dct_row *r, uint32_t *target, uint32_t *alias)
{
    const uint32_t base = (uintptr_t)target, mode = r->cache;
    const volatile uint32_t *const ram = UncachedAddr(target);
    const volatile uint32_t *const backing = UncachedAddr(alias);
    uint32_t hd = 2166136261u, hv = hd;
    uint32_t links = 0, middles = 0, ends = 0;
    for (unsigned g = 0; g < DCT_RECORDS; ++g) {
        links += base + g * DCT_STRIDE + (r->descending ? 2 * DCT_LINE : 0);
        middles += dct_float(g, true);
        ends += dct_float(g, false);
        for (unsigned l = 0; l < DCT_ACTIVE_LINES; ++l) {
            const unsigned index = g * DCT_ACTIVE_LINES + l;
            const uint32_t phys = PhysicalAddr(target) + g * DCT_STRIDE + l * DCT_LINE;
            const uint32_t before = phys + (mode == DCT_HOT ? 0 : DCT_ALIAS);
            /* Index Load Tag reports validity here. The separate dirty
               state is witnessed by the changed backing word below. */
            const uint32_t expect_pre = ((before >> 4) & 0xffffff00u) | 0xc0;
            const uint32_t expect_post = ((phys >> 4) & 0xffffff00u) | 0xc0;
            r->bad_tags += (r->clock.pre_tags[index] & 0xffffffc0u) != expect_pre;
            r->bad_tags += (r->clock.post_tags[index] & 0xffffffc0u) != expect_post;
        }
    }
    for (unsigned i = 0; i < DCT_BYTES / 4; ++i) {
        const unsigned l = (i * 4 % DCT_STRIDE) / DCT_LINE;
        const bool dirty = l < DCT_ACTIVE_LINES && i % 4 == 0 && dct_dirty(mode, l);
        const uint32_t observed_d = ram[i], observed_v = backing[i];
        r->mismatches += observed_d != dct_demand(base, i);
        r->mismatches += observed_v != (dct_victim(i) ^ (dirty ? 0xffffu : 0));
        hd = dct_hash_word(hd, observed_d);
        hv = dct_hash_word(hv, observed_v);
    }
    r->demand_hash = hd;
    r->victim_hash = hv;
    if (r->mismatches || ram[-1] != DCT_GUARD || backing[-1] != DCT_GUARD ||
        ram[DCT_BYTES / 4] != ~DCT_GUARD || backing[DCT_BYTES / 4] != ~DCT_GUARD ||
        r->clock.link_sum != links || r->clock.mid_sum != middles || r->clock.end_sum != ends ||
        r->clock.spill_sum != links || r->clock.fcsr ||
        r->clock.next != base + DCT_BYTES + (r->descending ? 2 * DCT_LINE : 0))
        r->flags |= DCT_BAD_DATA;
    if (r->bad_tags)
        r->flags |= DCT_BAD_TAG;
}

static inline __attribute__((always_inline)) bool dct_clock_at_launch(const struct dct_clock *c, uint32_t duration, unsigned launch)
{
    return (c->previous & 0x3fe) == DCT_BEAM - 2 && (c->beam & 0x3fe) == DCT_BEAM &&
           (c->before.value & 0x3fe) == DCT_BEAM && c->edge_hi - c->edge_lo <= 128 &&
           c->before.lo - c->edge_hi >= launch - 128 && c->before.hi - c->before.lo <= 128 &&
           c->opening - c->edge_hi >= launch && c->opening - c->edge_hi <= launch + 32 &&
           duration && duration <= 24000 && c->ordered - c->issue <= 256 &&
           c->after.lo - c->ordered <= 32 && c->after.hi - c->after.lo <= 128 &&
           (c->after.value & 0x3fe) >= DCT_BEAM && (c->after.value & 0x3fe) <= DCT_BEAM + 32;
}

static inline __attribute__((always_inline)) bool dct_clock_valid(const struct dct_clock *c, uint32_t duration)
{
    return dct_clock_at_launch(c, duration, DCT_LAUNCH);
}

static DCT_CODE void dct_visit(struct dct_row *r, const struct dct_report *report)
{
    uint32_t *const target = (void *)(uintptr_t)(report->demand | 0x80000000u);
    uint32_t *const alias = (void *)(uintptr_t)(report->alias | 0x80000000u);
    memset(&dct_live, 0, sizeof dct_live);
    dct_seed(target, alias);
    r->v_start = vi[10];
    if (!dct_devices(&r->before, report->scanout, r->visible)) {
        r->flags = DCT_BAD_SETUP;
        return;
    }
    typedef unsigned (*worker)(uint32_t *, unsigned, unsigned, struct dct_clock *);
    if (((worker)(uintptr_t)report->code)(target, r->cache, r->descending ? 2 * DCT_LINE : 0, &dct_live)) {
        r->flags = DCT_BAD_PHASE;
        return;
    }
    r->clock = dct_live;
    const struct dct_clock *const c = &r->clock;
    r->duration = c->issue - c->opening;
    if (!dct_clock_valid(c, r->duration))
        r->flags |= DCT_BAD_PHASE;
    if (!dct_devices(&r->after, report->scanout, r->visible) ||
        (r->before.ri ^ r->after.ri) & ~0x10000u)
        r->flags |= DCT_BAD_SETUP;
    dct_check_payload(r, target, alias);
}

static DCT_CODE unsigned dct_phase_match(const struct dct_report *report)
{
    for (unsigned visit = 0; visit < DCT_VISITS; ++visit) {
        uint32_t earliest = 0, latest = UINT32_MAX;
        for (unsigned arm = 0; arm < DCT_ARMS; ++arm) {
            const struct dct_clock *const c = &report->row[visit * DCT_ARMS + arm].clock;
            const uint32_t lo = c->opening - c->edge_hi, hi = c->opening - c->edge_lo;
            if (lo > earliest)
                earliest = lo;
            if (hi < latest)
                latest = hi;
        }
        if (earliest > latest)
            return DCT_BAD_PHASE;
    }
    return 0;
}

static DCT_CODE void descending_triples(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct dct_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = ACCU_SCRATCH_ARRAY(fill_end_code, uint32_t);
    uint32_t *const scan = ACCU_SCRATCH_ARRAY(timed_scanout, uint32_t);
    memset(report, 0, sizeof *report);
    report->magic = DCT_MAGIC;
    report->version = 1;
    report->rows = DCT_VISITS * DCT_ARMS;
    report->stride = sizeof(struct dct_row);
    report->demand = PhysicalAddr((uint8_t *)accu_cop1_cache_window + DCT_TARGET_OFFSET);
    report->alias = report->demand + DCT_ALIAS;
    report->scanout = PhysicalAddr(scan);
    report->spill = DCT_SPILL;
    report->live = (uintptr_t)&dct_live;
    report->code = (uintptr_t)code;
    report->loop = (uintptr_t)(code + (accu_triples_loop - accu_triples_image));
    report->middle = (uintptr_t)(code + (accu_triples_middle - accu_triples_image));
    report->last = (uintptr_t)(code + (accu_triples_last - accu_triples_image));
    report->records = DCT_RECORDS;
    report->record_stride = DCT_STRIDE;
    report->line = DCT_BEAM;
    report->launch = DCT_LAUNCH;

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if (4 * (accu_triples_end - accu_triples_image) != DCT_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        report->flags = DCT_BAD_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < MIX_SCAN_BYTES / 4; ++i)
        scan[i] = (i / 1280 & 1) ? 0x52495249 : 0x29492949;
    data_cache_hit_writeback_invalidate(scan, MIX_SCAN_BYTES);
    report->scan_hash = dct_scan_hash(scan);
    accu_install_code(code, accu_triples_image, DCT_CODE_BYTES);
    for (unsigned i = 0; i < report->rows; ++i) {
        struct dct_row *const r = &report->row[i];
        r->visit = i / DCT_ARMS;
        const unsigned arm = r->visit ? report->rows - 1 - i : i;
        r->visible = arm / (2 * DCT_STATES);
        r->descending = arm / DCT_STATES % 2;
        r->cache = arm % DCT_STATES;
        if (!(i % (2 * DCT_STATES)) && !dct_video(r->visible, report->scanout)) {
            report->flags |= DCT_BAD_SETUP;
            break;
        }
        dct_visit(r, report);
        report->flags |= r->flags;
        ++report->complete;
        if (r->flags & (DCT_BAD_SETUP | DCT_BAD_PHASE))
            break;
    }
    if (report->complete == report->rows)
        report->flags |= dct_phase_match(report);
    if (dct_scan_hash(scan) != report->scan_hash)
        report->flags |= DCT_BAD_DATA;
done:
    const size_t size = offsetof(struct dct_report, row) + report->complete * sizeof(struct dct_row);
    data_cache_hit_writeback(report, size);
    accu_probe_capture(COP1_EDGE_ID, report, size);
    accu_exact(result, report->flags, 0);
}

#undef DCT_CODE
