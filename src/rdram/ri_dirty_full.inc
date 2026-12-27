#include "ri_dirty_full_layout.h"

enum { DFS_MAGIC = 0x44465331, DFS_BAD_CLOCK = 0x1000, DFS_BAD_MASK = 0x2000, DFS_BAD_TIMING = 0x4000 };
enum { DFS_QUIET = 768, DFS_SHIFTED = 1536, DFS_SHORT = 32 };
static const uint16_t dfs_cuts[] = {DFS_SHORT, 511, 512, 513, 1024, 4096, DFS_LINES};
static const uint16_t dfs_leads[] = {DFS_QUIET, DFS_SHIFTED};
static const uint8_t dfs_phases[] = {1, 4};
enum {
    DFS_CUTS = ARRAY_COUNT(dfs_cuts), DFS_BODIES = 2 * DFS_CUTS,
    DFS_PLANS = ARRAY_COUNT(dfs_leads) * ARRAY_COUNT(dfs_phases),
    DFS_GROUP = DFS_PLANS * DFS_BODIES, DFS_ROWS = 2 * DFS_GROUP,
};

struct dfs_sample {
    uint32_t lead, end, epoch, options;
    struct edge anchor;
    uint32_t grid, open[3], entry[3], terminal[3], drain[3];
    struct edge post;
    uint32_t prime[3], mask, evicted, retained, tags, i_before, i_after, done;
};
struct dfs_row {
    uint32_t bank, phase, lines, flags;
    int32_t first_lo, first_hi;
    struct dfs_sample sample;
};
struct dfs_packet {
    uint32_t magic, version, parameter, flags, count, expected, marker_count, elapsed;
    uint32_t code, entry, store, target, origin, ri, final_ri, busy_before, busy_after;
    uint32_t saved[RFH_VI_WORDS], before[RFH_VI_WORDS], restored[RFH_VI_WORDS];
    struct dfs_row rows[DFS_ROWS];
    struct dsh_marker markers[DSH_MARKERS];
};

extern const uint32_t dfs_image[];
#define DFS_PACKET (*(struct dfs_packet *)ACCU_SCRATCH(probe_packet))
#define DFS_WORK ((volatile struct dfs_sample *)UncachedAddr(ACCU_SCRATCH(dsr_live)))
#define DFS_RAM ((volatile uint32_t *)UncachedAddr((void *)DFS_TARGET))
_Static_assert(offsetof(struct dfs_sample, anchor) == DFS_ANCHOR &&
               offsetof(struct dfs_sample, open) == DFS_OPEN &&
               offsetof(struct dfs_sample, post) == DFS_POST &&
               offsetof(struct dfs_sample, done) == DFS_DONE && sizeof(struct dfs_sample) <= DFS_SAVED &&
               DFS_WORK_BYTES <= DSR_WORK_BYTES && DFS_ROWS <= (unsigned)DSH_ROWS &&
               offsetof(struct dfs_packet, rows) == 164 && sizeof(struct dfs_row) == 156 &&
               sizeof(struct dfs_packet) + sizeof(struct dsh_fit) <= ACCU_probe_packet_BYTES,
               "DFS1 live launcher, packet and independent fitting workspace");
_Static_assert(DFS_TARGET - 16 >= ACCU_SCRATCH_BASE + ACCU_dsr_live_OFFSET + DSR_WORK_BYTES &&
               DFS_TARGET - 16 >= ACCU_SCRATCH_BASE + ACCU_grant_release_code_OFFSET +
                   ACCU_grant_release_code_BYTES &&
               DFS_TARGET + DFS_LINES * 16 + 16 <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
               (DFS_TARGET & 0x7ff) == 0x580 && DFS_LINES > DSR_CACHE / 16,
               "DFS1 disjoint marker, runner and guarded stream extents");

static unsigned dfs_check(const struct dfs_row *r, const struct dfs_packet *p)
{
    const struct dfs_sample *const s = &r->sample;
    const bool cold = s->options & 1;
    const unsigned resident = r->lines < DSR_CACHE / 16 ? r->lines : DSR_CACHE / 16;
    const uint32_t planned = s->grid + s->lead;
    const uint32_t opening = planned + ((r->phase >> 1) + 3 - (planned - p->origin) % 3) % 3;
    unsigned flags = 0;
    if (!s->done || !dsr_taps(s->open, 4) || !dsr_taps(s->entry, 4) ||
        !dsr_taps(s->terminal, 3) || !dsr_taps(s->drain, 3) ||
        s->open[2] != opening || 2 * ((opening - p->origin) % 3) + dsr_count_half(s->open) != r->phase ||
        !dsr_grid_near(s->grid, s->anchor.count.hi) ||
        (s->options & 2 && (s->grid - s->epoch) % (3 * DSR_BANK_PERIOD)) ||
        !rfh_ri(s->anchor.ri, p->ri) || !!(s->anchor.ri & BANK) != r->bank ||
        s->anchor.count.hi - s->anchor.count.lo > 96 ||
        s->prime[1] - s->prime[0] > 64 || s->prime[1] - s->anchor.count.hi >= s->lead ||
        s->prime[2] != DSR_SEED || !rfh_ri(s->post.ri, p->ri) ||
        s->post.count.hi - s->post.count.lo > 64 || s->post.count.lo - s->drain[2] > 16)
        flags |= BAD_TRACE;
    if (s->mask & 0xff00u)
        flags |= DFS_BAD_MASK;
    if ((cold ? s->i_before & 0x80 :
         !rfh_tag(s->i_before, p->entry, 0x0fffff80u, 0x80)) ||
        !rfh_tag(s->i_after, p->entry, 0x0fffff80u, 0x80) || s->tags != resident)
        flags |= DSR_BAD_TAGS;
    if (s->evicted != r->lines - resident || s->retained != resident)
        flags |= DSR_BAD_WORDS;
    /* The sampler wrote back and invalidated all remaining stream
       lines. The first read from each line now fetches backing RAM. */
    const volatile uint32_t *const ram = (const volatile uint32_t *)DFS_TARGET;
    for (int i = -4; i < 4 * (DFS_LINES + 1); ++i) {
        const uint32_t expected = i >= 0 && i < (int)(4 * r->lines) ? DSR_MARK : DSR_SEED;
        if (ram[i] != expected)
            return flags | DSR_BAD_WORDS;
    }
    return flags;
}

static void dfs_visit(struct dfs_packet *p, struct dfs_row *r)
{
    /* Seed the same entire extent for every cut. The fixed sampler
       clears the D-cache and scrubs the row history after this work. */
    for (int i = -4; i < 4 * (DFS_LINES + 1); ++i)
        DFS_RAM[i] = DSR_SEED;
    *DFS_WORK = r->sample;
    ((void (*)(volatile struct dfs_sample *, uint32_t, unsigned, unsigned))DSR_CODE)
        (DFS_WORK, p->origin, r->phase, r->bank);
    r->sample = *DFS_WORK;
    r->flags = dfs_check(r, p);
    p->flags |= r->flags;
}

static void dfs_project(struct dfs_packet *p)
{
    /* Only the separate register shots contribute cutoff bounds.
       A raw stream anchor labels an opportunity without training
       the oscillator or assigning phase from elapsed stream time. */
    struct dsh_fit *const fit = (void *)(p + 1);
    const uint32_t zero = p->rows[0].sample.anchor.count.hi;
    uint32_t prior = zero;
    unsigned line = 0, marker = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        if (!dsh_label(p->rows[i].sample.anchor.count.hi, &prior, &line))
            goto bad_clock;
        fit->line[i] = line + 1;
        const unsigned emitted = (i / DFS_GROUP) * DSR_CLOCK_MARKERS +
            (i % DFS_GROUP + 1) * DSR_CLOCK_MARKERS / DFS_GROUP;
        for (; marker < emitted; ++marker) {
            const struct dsr_clock_marker *const m = &p->markers[marker].sample;
            for (unsigned j = 0; j < RCS_PRE_COUNT; ++j)
                if (!dsh_label(m->pre[j].hi, &prior, &line))
                    goto bad_clock;
            if (!dsh_marker_bound(&fit->strobe[marker], m, zero, line + 1,
                                  marker % DSR_CLOCK_MARKERS % 5 == 4))
                goto bad_clock;
            for (unsigned j = 0; j < RCS_POST_COUNT; ++j)
                if (!dsh_label(m->post[j].hi, &prior, &line))
                    goto bad_clock;
        }
    }
    if (marker != DSH_MARKERS || p->marker_count != marker || !dsh_fit_projections(fit))
        goto bad_clock;
    for (unsigned i = 0; i < p->count; ++i) {
        struct dfs_row *const r = &p->rows[i];
        const unsigned first = fit->line[i];
        const struct dsh_window edge = dsh_project(fit, first);
        if (edge.lo == INT32_MIN || edge.hi == INT32_MAX || edge.lo > edge.hi)
            goto bad_clock;
        const int shifted = (int)first * DSH_PERIOD_HALF -
            4 * (int32_t)(r->sample.open[2] - zero) - 2 * (int)dsr_count_half(r->sample.open);
        r->first_lo = edge.lo + shifted;
        r->first_hi = edge.hi + shifted;
        if (r->first_lo <= 0)
            goto bad_clock;
        if (r->sample.lead == DFS_QUIET && r->lines == DFS_SHORT) {
            /* The independently projected first strobe must fall
               beyond the quiet prefix and its drain. */
            const struct dfs_sample *const s = &r->sample;
            const unsigned terminal = 1598 + 51 * (s->options & 1);
            if (r->first_lo <= (int)(2 * (terminal + 8)))
                goto bad_clock;
            if (dsr_clocks(s->open, s->terminal) != terminal)
                r->flags |= DFS_BAD_TIMING;
        }
        if (dsr_clocks(r->sample.open, r->sample.entry) != (r->sample.options & 1 ? 55 : 5) ||
            dsr_clocks(r->sample.terminal, r->sample.drain) != 2)
            r->flags |= DFS_BAD_TIMING;
        p->flags |= r->flags;
    }
    return;
bad_clock:
    p->flags |= DFS_BAD_CLOCK;
}

static void dfs_restore(void)
{
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (refresh_read(regs[i]) != DFS_PACKET.saved[i])
            refresh_write(regs[i], DFS_PACKET.saved[i]);
}

static void dfs_capture(struct accu_result *result)
{
    struct dfs_packet *const p = &DFS_PACKET;
    p->elapsed = refresh_count() - p->elapsed;
    p->final_ri = refresh_read(RI_REFRESH);
    p->busy_after = accu_refresh_devices_busy();
    rfh_vi(p->restored);
    if (memcmp(p->saved, p->restored, sizeof p->saved) ||
        !rfh_ri(p->ri, p->final_ri) || p->busy_before != p->busy_after)
        p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(RFH_ID, p, offsetof(struct dfs_packet, markers) + p->marker_count * sizeof p->markers[0]);
}

static void dfs_run(struct accu_result *result, unsigned parameter)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != RFH_ID || selection.parameter != parameter || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC || !is_memory_expanded()) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct dfs_packet *const p = &DFS_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = DFS_MAGIC;
    p->version = 2;
    p->parameter = parameter;
    p->expected = DFS_ROWS;
    p->elapsed = refresh_count();
    p->code = DSR_CODE;
    p->entry = DSR_CODE + DFS_ENTRY_OFF;
    p->store = DSR_CODE + DFS_STORE_OFF;
    p->target = DFS_TARGET;
    p->ri = refresh_read(RI_REFRESH);
    p->busy_before = accu_refresh_devices_busy();
    rfh_vi(p->saved);
    accu_after_cleanup(dfs_capture);
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    if (boot[ACCU_BOOT_ENTRY_WORDS] != ACCU_BOOT_ENTRY_STAMP ||
        boot[boot_word_vi_v_sync] || boot[boot_word_vi_h_sync] != RFH_HORIZONTAL ||
        p->saved[CONTROL] || p->saved[V_TOTAL] || p->saved[H_TOTAL] != RFH_HORIZONTAL ||
        p->saved[LEAP] != boot[boot_word_vi_leap] || p->busy_before || !(p->ri & ENABLE)) {
        p->flags = BAD_ENTRY;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(dfs_restore);
    refresh_write(regs[H_START], 0);
    refresh_write(regs[V_START], 0x03ff0000);
    refresh_write(regs[INTR], 1023);
    rfh_vi(p->before);
    if (p->before[VI_REGS] || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_CONFIG;
        return;
    }
    data_cache_hit_writeback_invalidate((void *)(DFS_TARGET - 16), DFS_LINES * 16 + 32);
    accu_install_code(ACCU_SCRATCH(dsr_code), dfs_image, DSR_CODE_BYTES);
    accu_install_code(ACCU_SCRATCH(grant_release_code), ros_sampler, RCD_BYTES);
    const bool reverse = parameter == DFS_REVERSE;
    uint32_t epoch = 0;
    unsigned mark = 0;
    for (unsigned i = 0; i < DFS_ROWS; ++i) {
        if (i % DFS_GROUP == 0)
            mark = 0;
        const unsigned cell = reverse ? DFS_ROWS - 1 - i : i;
        const unsigned slot = cell % DFS_GROUP;
        const unsigned plan = slot / DFS_BODIES;
        const bool first = i % DFS_BODIES == 0;
        struct dfs_row *const r = &p->rows[p->count++];
        r->bank = cell / DFS_GROUP;
        r->phase = dfs_phases[plan / ARRAY_COUNT(dfs_leads)];
        r->lines = dfs_cuts[slot / 2 % DFS_CUTS];
        r->sample.lead = dfs_leads[plan % ARRAY_COUNT(dfs_leads)];
        r->sample.end = DFS_TARGET + 16 * r->lines;
        r->sample.epoch = first ? 0 : epoch;
        r->sample.options = (slot & 1) | (!first ? 2 : 0);
        dfs_visit(p, r);
        if (first)
            epoch = r->sample.anchor.count.hi;

        const unsigned emitted = (i % DFS_GROUP + 1) * DSR_CLOCK_MARKERS / DFS_GROUP;
        for (; mark < emitted; ++mark) {
            struct dsh_marker *const m = &p->markers[p->marker_count++];
            m->flags = dsr_clock_mark(&m->sample, p->origin, p->ri, mark, r->bank);
            p->flags |= m->flags;
        }
    }
    if (!p->flags)
        dfs_project(p);
    accu_exact(result, p->flags, 0);
}
