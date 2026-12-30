enum { MWB_ID = 2680, MWB_MAGIC = 0x4d574231 }; /* MWB1 */
enum { DVR_FORWARD = 3, DVR_REVERSE = 4, DVR_COMPACT_SCOPE = 5, DVR_HIT_FORWARD = 6, DVR_HIT_REVERSE = 7 };
enum { DVR_PUBLICATION_FORWARD = 8, DVR_PUBLICATION_REVERSE = 9 };
enum { MWR_FORWARD = 10, MWR_REVERSE = 11 };
enum { DVR_RELEASE_FORWARD = 0x0c, DVR_RELEASE_REVERSE = 0x0d };
enum { DVR_REGISTER_FORWARD = 0x20, DVR_REGISTER_REVERSE = 0x21 };
enum { DVR_CONT_FORWARD = 0x22, DVR_CONT_REVERSE = 0x23, DVR_THIRD_FORWARD = 0x24, DVR_THIRD_REVERSE = 0x25 };
enum { DVR_LAUNCH_FORWARD = 0x26, DVR_LAUNCH_REVERSE = 0x27 };
enum { DVR_REPLY_FORWARD = 0x28, DVR_REPLY_REVERSE = 0x29 };
enum { DVR_WIDTH_FORWARD = 0x2a, DVR_WIDTH_REVERSE = 0x2b };
enum { DVR_LOCAL_FORWARD = 0x2c, DVR_LOCAL_REVERSE = 0x2d };
enum { DVR_BEAT_FORWARD = 0x2e, DVR_BEAT_REVERSE = 0x2f, DVR_BEAT_LONG_FORWARD = 0x30, DVR_BEAT_LONG_REVERSE = 0x31 };
enum { DVR_CROSS_FORWARD = 0x32, DVR_CROSS_REVERSE = 0x33 };
static void dvr_run(struct accu_result *result, unsigned profile);
static void dvr_publication_run(struct accu_result *result, unsigned profile);
static bool dvr_default(struct accu_result *result);
static void dvr_default_score(struct accu_result *result);
static void mwr_run(struct accu_result *result, unsigned profile);
enum mwb_target { MWB_VERSION, MWB_INTR, MWB_VI, MWB_RAM, MWB_PEER_RAM, MWB_REGISTER };
enum mwb_arm { MWB_SHAM, MWB_CLEAN, MWB_DIRTY, MWB_CLEAN_REF, MWB_DIRTY_REF, MWB_ARMS };
enum mwb_history { MWB_SAME, MWB_DISPLACED, MWB_QUIET };

static const struct mwb_case { uint8_t target, slots; } mwb_cases[] = {
    {MWB_VERSION, 0}, {MWB_VERSION, 1}, {MWB_VERSION, 2}, {MWB_VERSION, 4},
    {MWB_VERSION, 8}, {MWB_VERSION, 16}, {MWB_VERSION, 32},
    {MWB_INTR, 0}, {MWB_INTR, 32}, {MWB_VI, 0}, {MWB_VI, 32},
    {MWB_RAM, 0}, {MWB_RAM, 32}, {MWB_PEER_RAM, 0}, {MWB_PEER_RAM, 32},
    {MWB_REGISTER, 0}, {MWB_REGISTER, 32},
};
enum {
    MWB_CASES = sizeof mwb_cases / sizeof *mwb_cases,
    MWB_HITS = MWB_CASES * 4, MWB_GROUPS = MWB_HITS + 8, MWB_ROWS = PROFILES * MWB_GROUPS * MWB_ARMS,
    MWB_PRIMARY = ACCU_SCRATCH_BASE + HCM_DATA_OFFSET, MWB_PEER = ACCU_SCRATCH_BASE + HCM_PEER_OFFSET,
    MWB_LAST = HWP_LAST * HWP_STEP, MWB_VICTIM = 1u << HWP_LAST, MWB_PRIOR = 1u << HWP_EARLY,
};

struct mwb_group {
    unsigned lead, target, slots;
    enum mwb_history history;
    bool sync, eviction;
};
struct mwb_row {
    uint32_t lead, arm, target, slots, sync, history, eviction, flags, backing_errors;
    struct hwp_trace trace;
};
struct mwb_packet {
    uint32_t magic, version, profile, count, expected, stride, flags, elapsed;
    uint32_t code, slot, read_pc, data, peer, intr, width, reserved;
    struct bus saved, before, after, restored;
    struct mwb_row rows[MWB_ROWS];
};

_Static_assert(sizeof(struct mwb_row) == 292 && offsetof(struct mwb_packet, rows) == 192 &&
               sizeof(struct mwb_packet) <= ACCU_probe_packet_BYTES, "MWB1 packet layout");
#define MWB_PACKET (*(volatile struct mwb_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
extern const uint32_t hwp_sync[], hwp_gap[], hwp_read[], hwp_load[];

static volatile const uint32_t *const mwb_pending = (void *)0xa4300008u;
static const uint32_t mwb_addresses[] = {
    [MWB_VERSION] = 0xa4300004u, [MWB_INTR] = 0xa4300008u, [MWB_VI] = 0xa4400008u,
    [MWB_RAM] = (MWB_PRIMARY | 0x20000000u) + MWB_LAST,
    [MWB_PEER_RAM] = (MWB_PEER | 0x20000000u) + MWB_LAST,
};

static bool mwb_sham(enum mwb_arm arm)
{
    return arm == MWB_SHAM || arm == MWB_CLEAN_REF || arm == MWB_DIRTY_REF;
}

static void mwb_install(const struct mwb_group *g, enum mwb_arm arm, size_t bytes)
{
    uint32_t image[HCM_CODE_BYTES / 4];
    memcpy(image, hwp_image, bytes);

    /* VR4300 User's Manual chapter 16, CACHE and SYNC. Keep the CACHE,
       SYNC, gap branch and successor PCs fixed in every copied image. */
    if (mwb_sham(arm)) {
        for (unsigned i = 0; i < HWP_SLOTS; ++i)
            image[HWP_SLOT / 4 + 4 * i] = 0;
    } else if (g->eviction) {
        const unsigned last = HWP_SLOT / 4 + 4 * HWP_LAST;
        image[last] = 0x8e420000u | MWB_LAST; /* LW v0, last(s2), congruent peer. */
        image[last + 1] = 0x00401025u;       /* OR v0, v0, zero, wait for refill data. */
    }
    if (!g->sync)
        image[hwp_sync - hwp_image] = 0;
    const int offset = hwp_read - hwp_gap - g->slots - 1;
    image[hwp_gap - hwp_image] = 0x10000000u | (offset & 0xffffu);
    if (g->target == MWB_REGISTER)
        image[hwp_load - hwp_image] = 0x00001025u; /* OR v0, zero, zero. */
    accu_install_code(ACCU_SCRATCH(hcm_code), image, bytes);
}

static uint32_t mwb_expected(unsigned target, bool written)
{
    switch (target) {
    case MWB_VERSION: return 0x02020102;
    case MWB_INTR: return MWB_PACKET.intr;
    case MWB_VI: return MWB_PACKET.width;
    case MWB_RAM: return written ? HCM_DIRTY_WORD : seed(MWB_PRIMARY + MWB_LAST);
    case MWB_PEER_RAM: return seed(MWB_PEER + MWB_LAST);
    default: return 0;
    }
}

static volatile struct mwb_row *mwb_measure(volatile struct mwb_packet *p, const struct mwb_group *g,
                                            enum mwb_arm arm, unsigned lead, size_t bytes)
{
    const bool dirty = arm != MWB_CLEAN && arm != MWB_CLEAN_REF;
    const bool active = !mwb_sham(arm);
    const unsigned prior = g->history == MWB_QUIET ? 0 : MWB_PRIOR;
    const bool displaced = g->history == MWB_DISPLACED;
    const unsigned tag_placement = g->eviction || displaced ? MWB_PEER : MWB_PRIMARY;
    const struct hwp_plan plan = {MWB_PRIMARY, tag_placement, prior | (dirty ? MWB_VICTIM : 0),
                                  lead, 0, g->target == MWB_REGISTER ? 0 : mwb_addresses[g->target]};
    volatile struct mwb_row *const r = &p->rows[p->count++];
    *r = (struct mwb_row){.lead = lead, .arm = arm, .target = g->target, .slots = g->slots,
                         .sync = g->sync, .history = g->history, .eviction = g->eviction};

    /* Seed both congruent placements before installing the shared worker.
       It loads the plan and saves registers, primes data and records pre-tags,
       then warms the complete image before acquiring the refresh edge.
       The live train uses registers and prepared cache lines through the
       successor stamp. The backing witness and trace stores follow it. */
    uint32_t *const primary = (void *)(uintptr_t)MWB_PRIMARY;
    uint32_t *const peer = (void *)(uintptr_t)MWB_PEER;
    fill(primary);
    fill(peer);
    mwb_install(g, arm, bytes);
    ((hwp_worker *)ACCU_SCRATCH(hcm_code))(&r->trace, &plan);

    const volatile struct hwp_trace *const t = &r->trace;
    const uint32_t gap_count = t->read_open - t->sync;
    if (!(t->edge_ri & BANK) || (t->edge_ri ^ t->prior_ri) != BANK ||
        ((t->edge_ri ^ p->before.ri) & ~BANK) || t->final_ri != t->edge_ri ||
        !((t->edge_hi - t->edge_lo) && t->edge_hi - t->edge_lo <= 80) ||
        t->gate != t->edge_hi + lead || t->open - t->gate > 12 || t->issue - t->open > 512 ||
        t->sync - t->issue > 8 || gap_count < g->slots / 2 + 1 || gap_count > g->slots / 2 + 3 ||
        t->read_close - t->read_open > 160 || t->witness_close - t->read_close > 192)
        r->flags |= BAD_PHASE;

    for (unsigned i = 0; i < HWP_SLOTS; ++i) {
        const unsigned expected = (i == HWP_EARLY ? tag_placement : MWB_PRIMARY) + i * HWP_STEP;
        const unsigned replaced = active && g->eviction && i == HWP_LAST ? MWB_PEER + MWB_LAST : expected;
        if ((t->pre[i] & TAG_MASK) != tag(expected, D_VALID) ||
            (t->post[i] & TAG_MASK) != tag(replaced, D_VALID))
            r->flags |= BAD_TAG;
    }
    const bool written = active && dirty;
    const unsigned primary_written = (written ? MWB_VICTIM : 0) | (active && !displaced ? prior : 0);
    const unsigned peer_written = active && displaced ? prior : 0;
    r->backing_errors = backing_errors(primary, primary_written) + backing_errors(peer, peer_written);
    if (r->backing_errors || t->value != mwb_expected(g->target, written) ||
        t->witness_value != (written ? HCM_DIRTY_WORD : seed(MWB_PRIMARY + MWB_LAST)))
        r->flags |= BAD_BACKING;
    p->flags |= r->flags;
    return r;
}

static int32_t mwb_age(const volatile struct hwp_trace *t)
{
    return (int32_t)(t->read_open - t->edge_hi);
}

static void mwb_group(volatile struct mwb_packet *p, const struct mwb_group *g, bool reverse, size_t bytes)
{
    const volatile struct mwb_row *const sham = mwb_measure(p, g, MWB_SHAM, g->lead, bytes);
    for (unsigned i = 0; i < 2 && !p->flags; ++i) {
        const bool dirty = (i != 0) ^ reverse;
        const volatile struct mwb_row *const active = mwb_measure(p, g, dirty ? MWB_DIRTY : MWB_CLEAN,
                                                                  g->lead, bytes);
        if (p->flags)
            break;

        /* Move the idle read to the active read's observed age instead of
           charging a different part of the refresh cycle to writeback. */
        const int32_t adjusted = (int32_t)g->lead + mwb_age(&active->trace) - mwb_age(&sham->trace);
        if (adjusted < 0 || adjusted > 4096) {
            p->flags |= BAD_PHASE;
            break;
        }
        volatile struct mwb_row *const reference = mwb_measure(p, g, dirty ? MWB_DIRTY_REF : MWB_CLEAN_REF,
                                                               adjusted, bytes);
        const int32_t age_delta = mwb_age(&active->trace) - mwb_age(&reference->trace);
        if (age_delta < -4 || age_delta > 4 || active->trace.edge_ri != reference->trace.edge_ri) {
            reference->flags |= BAD_PHASE;
            p->flags |= BAD_PHASE;
        }
    }
}

struct mwb_band { int lo, hi; };

static int32_t mwb_service(const volatile struct hwp_trace *t)
{
    return (int32_t)(t->read_close - t->read_open);
}

static struct mwb_band mwb_residual(const volatile struct mwb_row *r)
{
    /* The immediate residual remains after matching the read age. It
       decays sooner when both dirty lines are on the final-writeback page.
       Keep room for Count rounding and the admitted launch aperture. */
    if (r->eviction)
        return r->slots ? (struct mwb_band){-2, 2} : (struct mwb_band){7, 12};
    if (r->target == MWB_VI) {
        if (r->slots)
            return (struct mwb_band){-2, 2};
        return r->history == MWB_DISPLACED ? (struct mwb_band){4, 9} : (struct mwb_band){-1, 3};
    }
    if (r->slots >= 16)
        return (struct mwb_band){-2, 2};
    if (r->history == MWB_QUIET)
        return (struct mwb_band){5, 10};
    if (r->history == MWB_DISPLACED) {
        if (r->slots <= 2)
            return (struct mwb_band){r->slots <= 1 ? 6 : 5, 11};
        return r->slots == 4 ? (struct mwb_band){4, 9} : (struct mwb_band){2, 7};
    }
    if (r->slots <= 2)
        return (struct mwb_band){r->slots <= 1 ? 1 : 0, 5};
    return r->slots == 4 ? (struct mwb_band){-2, 3} : (struct mwb_band){-2, 2};
}

static void mwb_score(struct accu_result *result, const volatile struct mwb_packet *p)
{
    static const struct mwb_band idle_read[] = {
        [MWB_VERSION] = {6, 9}, [MWB_INTR] = {6, 9}, [MWB_VI] = {11, 14},
        [MWB_RAM] = {20, 23}, [MWB_PEER_RAM] = {20, 23}, [MWB_REGISTER] = {1, 2},
    };
    for (unsigned start = 0; start < p->count; start += MWB_ARMS) {
        const volatile struct mwb_row *rows[MWB_ARMS];
        for (unsigned i = 0; i < MWB_ARMS; ++i) {
            const volatile struct mwb_row *r = &p->rows[start + i];
            const volatile struct hwp_trace *t = &r->trace;
            rows[r->arm] = r;
            const bool sham = mwb_sham(r->arm);
            struct mwb_band issue = {50, 51};
            if (!sham) {
                if (r->eviction) {
                    issue = (struct mwb_band){116, 123};
                } else {
                    const int center = 103 + (r->arm == MWB_DIRTY ? 3 : 0) - (r->history == MWB_QUIET ? 3 : 0);
                    issue = (struct mwb_band){center - 1, center + 2};
                }
            }
            accu_timing_check(result, t->issue - t->open, issue.lo, issue.hi);
            accu_timing_check(result, t->sync - t->issue, 1, 1);
            accu_timing_check(result, t->read_open - t->sync, r->slots / 2 + 1, r->slots / 2 + 2);
            if (sham || r->target == MWB_REGISTER || (r->arm == MWB_CLEAN && r->target <= MWB_VI))
                accu_timing_check(result, mwb_service(t), idle_read[r->target].lo, idle_read[r->target].hi);
        }

        const volatile struct mwb_row *const dirty = rows[MWB_DIRTY];
        const volatile struct hwp_trace *d = &dirty->trace, *c = &rows[MWB_CLEAN]->trace;
        const volatile struct hwp_trace *dc = &rows[MWB_DIRTY_REF]->trace, *cc = &rows[MWB_CLEAN_REF]->trace;
        const int32_t pre_delta = (int32_t)(d->read_open - d->open) - (int32_t)(c->read_open - c->open);
        accu_timing_check(result, pre_delta, dirty->eviction ? -2 : 2, dirty->eviction ? 2 : 5);
        if (dirty->target <= MWB_VI) {
            const struct mwb_band residual = mwb_residual(dirty);
            accu_timing_check(result, mwb_service(c) - mwb_service(cc), -2, 2);
            accu_timing_check(result, mwb_service(d) - mwb_service(dc), residual.lo, residual.hi);
        } else if (dirty->target == MWB_RAM || dirty->target == MWB_PEER_RAM) {
            /* Opening a different RDRAM row also changes an isolated RAM
               read. Compare the two active operations for this target. */
            struct mwb_band delta = dirty->slots ? (struct mwb_band){-2, 2} : (struct mwb_band){0, 4};
            if (dirty->history == MWB_DISPLACED && dirty->target == MWB_PEER_RAM)
                delta = dirty->slots ? (struct mwb_band){3, 7} : (struct mwb_band){9, 15};
            if (dirty->history == MWB_DISPLACED && dirty->target == MWB_RAM && dirty->slots)
                delta = (struct mwb_band){-8, -3};
            accu_timing_check(result, mwb_service(d) - mwb_service(c), delta.lo, delta.hi);
        }
    }
}

static void mwb_capture(struct accu_result *result)
{
    volatile struct mwb_packet *const p = &MWB_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->restored = snapshot();
    if (p->count != p->expected || p->saved.control != p->restored.control ||
        p->saved.h_start != p->restored.h_start || p->saved.v_start != p->restored.v_start ||
        p->saved.h_sync != p->restored.h_sync || p->saved.v_sync != p->restored.v_sync ||
        p->saved.leap != p->restored.leap ||
        ((p->saved.ri ^ p->restored.ri) & ~BANK) || p->restored.busy)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            mwb_score(result, p);
            if (!p->profile)
                dvr_default_score(result);
            if (accu_has_timing(result) && accu_outside(result))
                p->flags |= BAD_TIMING;
        }
    }
    accu_probe_capture(MWB_ID, ACCU_SCRATCH(probe_packet),
                       offsetof(struct mwb_packet, rows) + p->count * sizeof(struct mwb_row));
}

static struct mwb_group mwb_case_group(unsigned cell)
{
    const unsigned index = cell % MWB_GROUPS;
    const bool single = index >= MWB_HITS;
    const struct mwb_case c = single ? (struct mwb_case){MWB_VERSION, index & 2 ? 32 : 0} : mwb_cases[index / 4];
    return (struct mwb_group){
        .lead = leads[cell / MWB_GROUPS], .target = c.target, .slots = c.slots,
        .sync = index & 1, .history = single ? MWB_QUIET : index & 2 ? MWB_DISPLACED : MWB_SAME,
        .eviction = index >= MWB_HITS + 4,
    };
}

static bool mwb_compact(const struct mwb_group *g)
{
    const bool late = g->lead == leads[1];
    if (g->history == MWB_QUIET)
        return g->sync == late;
    if (g->target == MWB_VERSION)
        return (g->slots == 0 || g->slots == 4 || g->slots == 8 || g->slots == 32) &&
               (!late || g->sync == (g->slots != 0));
    return !late && g->sync == (g->slots != 0);
}

static void mwb_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const unsigned profile = accu_test_argument();
    if (profile == MWR_FORWARD || profile == MWR_REVERSE) {
        mwr_run(result, profile);
        return;
    }
    if (profile == DVR_PUBLICATION_FORWARD || profile == DVR_PUBLICATION_REVERSE ||
        profile == DVR_RELEASE_FORWARD || profile == DVR_RELEASE_REVERSE ||
        (profile >= DVR_REGISTER_FORWARD && profile <= DVR_CROSS_REVERSE)) {
        dvr_publication_run(result, profile);
        return;
    }
    if (profile >= DVR_FORWARD) {
        dvr_run(result, profile);
        return;
    }
    const bool reverse = profile == 2;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof MWB_PACKET);
    volatile struct mwb_packet *const p = &MWB_PACKET;
    memset((void *)p, 0, offsetof(struct mwb_packet, rows));
    p->magic = MWB_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->stride = sizeof(struct mwb_row);
    p->elapsed = TICKS_READ();
    p->code = HCM_CODE;
    p->slot = HCM_CODE + HWP_SLOT;
    p->read_pc = HCM_CODE + 4 * (hwp_load - hwp_image);
    p->data = MWB_PRIMARY;
    p->peer = MWB_PEER;
    p->saved = snapshot();
    for (unsigned i = 0; i < PROFILES * MWB_GROUPS; ++i) {
        const struct mwb_group group = mwb_case_group(i);
        if (profile || mwb_compact(&group))
            p->expected += MWB_ARMS;
    }
    accu_after_cleanup(mwb_capture);
    if (!profile) {
        if (!accu_probe_claim_sp_video(result)) {
            p->flags = BAD_SETUP;
            return;
        }
    } else {
        accu_probe_save_video();
        accu_on_cleanup(accu_probe_restore_video);
    }
    const size_t bytes = (hwp_end - hwp_image) * sizeof(uint32_t);
    if (p->saved.busy || bytes > HCM_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->before = snapshot();
    if (!quiet(&p->before) || ((p->before.ri ^ p->saved.ri) & ~BANK)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->intr = *mwb_pending;
    p->width = vi[2];
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_data), ACCU_hcm_data_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hcm_peer), ACCU_hcm_peer_BYTES);

    for (unsigned i = 0; i < PROFILES * MWB_GROUPS && !p->flags; ++i) {
        const unsigned cell = reverse ? PROFILES * MWB_GROUPS - i - 1 : i;
        const struct mwb_group group = mwb_case_group(cell);
        if (profile || mwb_compact(&group))
            mwb_group(p, &group, reverse, bytes);
    }
    p->after = snapshot();
    if (!quiet(&p->after) || ((p->before.ri ^ p->after.ri) & ~BANK) ||
        p->intr != *mwb_pending || p->width != vi[2])
        p->flags |= BAD_SETUP;
    if (!profile && !p->flags && !dvr_default(result))
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range mwb_ranges[] = {
    {1, 2, 1, "MWB1 writeback sweep"},
    {DVR_FORWARD, DVR_REVERSE, 1, "Dirty victim and SP lead"},
    {DVR_COMPACT_SCOPE, DVR_COMPACT_SCOPE, 1, "Compact DVR1"},
    {DVR_HIT_FORWARD, DVR_HIT_REVERSE, 1, "Hit Writeback D and SP lead"},
    {DVR_PUBLICATION_FORWARD, DVR_PUBLICATION_REVERSE, 1, "SP cursor and payload"},
    {MWR_FORWARD, MWR_REVERSE, 1, "Writeback return paths"},
    {DVR_RELEASE_FORWARD, DVR_RELEASE_REVERSE, 1, "SP local memory and DMA BUSY release"},
    {DVR_REGISTER_FORWARD, DVR_REGISTER_REVERSE, 1, "SP DMA cursor and register returns"},
    {DVR_CONT_FORWARD, DVR_CONT_REVERSE, 1, "Second SP DMA parcel and register returns"},
    {DVR_THIRD_FORWARD, DVR_THIRD_REVERSE, 1, "Third SP DMA parcel and register returns"},
    {DVR_LAUNCH_FORWARD, DVR_LAUNCH_REVERSE, 1, "SP posted store and DMA launch"},
    {DVR_REPLY_FORWARD, DVR_REPLY_REVERSE, 1, "DPC and VI replies across SP DMA"},
    {DVR_WIDTH_FORWARD, DVR_WIDTH_REVERSE, 1, "SP DMA launch by descriptor length"},
    {DVR_LOCAL_FORWARD, DVR_LOCAL_REVERSE, 1, "SP local release by descriptor length"},
    {DVR_BEAT_FORWARD, DVR_BEAT_REVERSE, 1, "SP local release for short DMA beat counts"},
    {DVR_BEAT_LONG_FORWARD, DVR_BEAT_LONG_REVERSE, 1, "SP local release around a full DMA parcel"},
    {DVR_CROSS_FORWARD, DVR_CROSS_REVERSE, 1, "SP local read through DMA launch"},
};
static const struct accu_parameters mwb_parameters = {
    .ranges = mwb_ranges, .range_count = sizeof mwb_ranges / sizeof *mwb_ranges,
};
const struct accu_test_meta accu_mwb_meta = {.parameters = &mwb_parameters};

#undef MWB_PACKET
