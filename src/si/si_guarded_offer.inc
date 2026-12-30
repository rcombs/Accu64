#include "si_guarded_offer_layout.h"
#include "si_pxs_history.h"

enum { GSO_FORWARD = 0x18, GSO_REVERSE, GSO_MAGIC = 0x47534f31 }; /* GSO1 */
enum { GSO_REF_STORE = 1104, GSO_REF_CANDIDATE = 78, GSO_MARKER_LEAD = 104 };
enum {
    GSO_LW_FLOOR = 1957, GSO_LW_APERTURE = 1960, GSO_EARLY_SHAM = 384,
    GSO_READ_WORDS = 30, GSO_POSTED_WORDS = 64, GSO_STORE_WORDS = 27,
    GSO_TERMINAL_MARGIN = 5,
};

static const uint32_t gso_signatures[][2] = {SI_PXS_HISTORY_75, SI_PXS_HISTORY_76};
static const struct {
    uint8_t route, state;
} gso_paths[] = {
    {SUL_DELAY, SUL_WARM}, {SUL_DELAY, SUL_SECOND_COLD}, {SUL_BEFORE, SUL_SECOND_COLD},
};
static const struct rsc_arm gso_arms[] = {
    {GSO_EARLY_SHAM, SWE_STORE_CUT_ARM, false}, {SWE_EARLY, SWE_REPLY, true},
    {SWE_EARLY, SWE_NO_STORE, false}, {GSO_EARLY_SHAM, SWE_NO_READ, true},
    {1860, SWE_STATUS, true}, {1860, SWE_MI, true},
    {1930, SWE_STATUS, true}, {1930, SWE_MI, true},
};
static const struct {
    uint8_t guard, candidate, arms;
    int8_t skew;
} gso_cells[] = {
    {76, 77, 8, 0}, {76, 78, 8, 0}, {76, 79, 8, 0},
    {76, 78, 2, -6}, {76, 78, 2, 6},
    {75, 78, 4, 0}, {76, 81, 4, 0},
};
enum { GSO_PATHS = sizeof gso_paths / sizeof gso_paths[0], GSO_ROWS = 108 };

struct gso_reply {
    uint32_t open[3], close[3], data;
};

struct gso_live {
    struct sul_row base;
    uint32_t signatures[2], steps, signature, bank_before[3], bank_after[3];
    struct dlh_guard guard[DLH_GUARDS];
    struct gso_reply recovery[GSO_READS];
};

struct gso_row {
    struct gso_live live;
    uint32_t guard, candidate, route, error;
    int32_t skew;
};

struct gso_packet {
    uint32_t magic, version, parameter, origin, count, flags, missing;
    uint32_t sw_pc, tap_pc, starting_status, tag, saved[WORDS];
    struct gso_row rows[GSO_ROWS];
};

extern const uint32_t gso_caller[], gso_caller_end[];
extern const uint32_t gso_worker[], gso_end[], gso_store[], gso_read[], gso_observer_base[];
extern const uint32_t gso_jump[], gso_after_jump[], gso_recovery[], gso_skip_recovery[];

_Static_assert(ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + sizeof(struct gso_packet) <= SLR_CACHED &&
               SLR_CACHED + 0x400 + sizeof(struct slr_owner) <= GSO_LIVE &&
               GSO_LIVE + sizeof(struct gso_live) <= GSO_CALLER &&
               GSO_CALLER + GSO_CALLER_BYTES <= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + ACCU_probe_packet_BYTES &&
               offsetof(struct gso_live, signatures) - offsetof(struct sul_row, sample.t) == GSO_SIGNATURES &&
               offsetof(struct gso_live, steps) - offsetof(struct sul_row, sample.t) == GSO_STEPS &&
               offsetof(struct gso_live, signature) - offsetof(struct sul_row, sample.t) == GSO_SIGNATURE &&
               offsetof(struct gso_live, bank_before) - offsetof(struct sul_row, sample.t) == GSO_BANK_PRE &&
               offsetof(struct gso_live, bank_after) - offsetof(struct sul_row, sample.t) == GSO_BANK_POST &&
               offsetof(struct gso_live, guard) - offsetof(struct sul_row, sample.t) == GSO_HISTORY &&
               offsetof(struct gso_live, recovery) - offsetof(struct sul_row, sample.t) == GSO_RECOVERY &&
               sizeof(struct gso_live) - offsetof(struct sul_row, sample.t) == GSO_TRACE_BYTES &&
               sizeof(struct gso_reply) == GSO_READ_BYTES,
               "GSO1 packet, cached worker and warmed live trace are disjoint");

static void gso_install(unsigned route, const struct rsc_arm *arm, unsigned bytes)
{
    uint32_t image[0x400 / sizeof(uint32_t)];
    memcpy(image, gso_worker, bytes);
    if (route == SUL_BEFORE) {
        image[gso_jump - gso_worker] = 0;
        image[gso_after_jump - gso_worker] = *gso_jump;
    }
    if (!arm->post)
        image[gso_store - gso_worker] = arm->arm == SWE_STORE_CUT_ARM ? *swe_cut : 0;
    if (arm->arm == SWE_STATUS) {
        uint32_t *const base = image + (gso_observer_base - gso_worker);
        *base = (*base & 0xffff0000u) | 0xa480;
    }
    const bool sham = arm->arm == SWE_STORE_CUT_ARM || arm->arm == SWE_NO_READ;
    image[gso_read - gso_worker] = arm->arm == SWE_STATUS ? *sul_status : arm->arm == SWE_MI ? *swe_mi :
                                   sham ? *swe_sham : *swe_read;
    if (arm->arm != SWE_REPLY && arm->arm != SWE_NO_STORE)
        image[gso_recovery - gso_worker] = 0x10000000 | (gso_skip_recovery - gso_recovery - 1);
    accu_install_code((void *)SLR_CACHED, image, bytes);
}

static int gso_clocks(const uint32_t first[3], const uint32_t last[3])
{
    return 2 * (int32_t)(last[0] - first[0]) + (int)(last[1] - last[0]) - (int)(first[1] - first[0]);
}

static bool gso_serial_close(int clocks)
{
    return (clocks + 4) % DLH_PERIOD <= 8;
}

static bool gso_close_in_word(int clocks, int word)
{
    return accu_timing_in_range(clocks, DLH_PERIOD * word - 4, DLH_PERIOD * word + 4);
}

static unsigned gso_grade(const struct gso_row *row, uint32_t origin, uint32_t expected)
{
    const struct gso_live *const live = &row->live;
    const struct swe_row *const r = &live->base.sample;
    const struct slr_trace *const t = &r->t;
    const uint32_t *const ref = si_pxs_reference(live->guard, live->steps, t->marker,
                                              live->signature, gso_signatures[row->guard - 75]);
    if (!ref || memcmp(ref, t->reference, sizeof t->reference) || live->steps >= DLH_LIMIT)
        return BAD_PHASE;
    const int half = reference_phase(t, origin) & 1;
    const unsigned pre = t->train + t->stagger;
    const unsigned pre_half = (pre + half) & 1;
    const uint32_t open[3] = {t->reply_open, r->extra.open_middle, r->extra.open_last};
    const uint32_t close[3] = {t->reply_close, r->extra.close_middle, r->extra.close_last};
    if (t->stagger >= 6 || 2 * (t->offer - ref[0]) != pre + half - pre_half ||
        (2 * ((t->offer - origin) % 3) + pre_half) % 6 ||
        !si_pxs_taps(open) || !si_pxs_taps(close) || r->extra.late ||
        gso_clocks(ref, open) != (int)(t->old + t->stagger))
        return BAD_PHASE;
    if (!(live->bank_before[1] & RI_ENABLE) ||
        ((live->bank_before[1] ^ live->bank_after[1]) & ~RI_BANK) ||
        live->bank_before[2] - live->bank_before[0] > 128 ||
        live->bank_after[2] - live->bank_after[0] > 128 ||
        t->offer - live->bank_before[2] < 32 || t->offer - live->bank_before[2] > 128)
        return BAD_SETUP;
    const unsigned failed = sul_check_tags(&live->base) |
                            sul_check_target(&live->base, row->route, pre_half);
    if (failed)
        return failed;
    const int duration = gso_clocks(open, close) - SWE_TAP_OFFSET;
    if (r->arm == SWE_STORE_CUT_ARM || r->arm == SWE_NO_READ) {
        if (t->value)
            return BAD_WORD;
        if (!accu_timing_in_range(duration, 2, 2))
            return SUL_BAD_TIMING;
        if (r->arm == SWE_STORE_CUT_ARM) {
            const int replacement = 2 * (int32_t)(r->extra.store_cut - t->offer);
            const bool cold = row->route == SUL_DELAY && live->base.state == SUL_SECOND_COLD;
            if (!accu_timing_in_range(replacement, cold ? SUL_REFILL_MIN : 2, cold ? SUL_REFILL_MAX : 2))
                return SUL_BAD_TIMING;
        }
    }
    const int first_close = gso_clocks(ref, close);
    const int guard = (int)row->guard - SI_PXS_SLOT_ZERO;
    const int nominal_store = (int)row->candidate - SI_PXS_SLOT_ZERO;
    const int prompt = si_pxs_next(nominal_store);
    if (r->arm == SWE_STATUS || r->arm == SWE_MI) {
        /* PST1's prompt terminal is a lower bound even if the SW
           enters a later word. Use the end of the sampled aperture. */
        const int terminal = (GSO_STORE_WORDS + prompt - guard) * DLH_PERIOD + DLH_PERIOD / 2;
        if (first_close < terminal - GSO_TERMINAL_MARGIN) {
            if (r->arm == SWE_STATUS && !(t->value & IO_BUSY))
                return BAD_STATUS;
            if (r->arm == SWE_MI && (t->value & MI_SI))
                return BAD_IRQ;
        }
        return 0;
    }
    if (r->arm != SWE_REPLY && r->arm != SWE_NO_STORE)
        return 0;
    if (!accu_timing_in_range(duration, GSO_LW_FLOOR, 10000) || !gso_serial_close(first_close))
        return SUL_BAD_TIMING;
    const bool posted = r->arm == SWE_REPLY;
    /* DLH1's direct LW aperture and PST1's early recovery furnish
       separate controls. PXS1 determines the local eligible words.
       A posted reply can take a later legal slot, so only its floor
       is scored here. The no-store train knows its full continuation. */
    const int advance = (gso_clocks(ref, open) + GSO_LW_APERTURE + DLH_PERIOD - 1) / DLH_PERIOD -
                        GSO_READ_WORDS;
    int bg = posted ? si_pxs_next(prompt + 1) : si_pxs_next(guard + advance);
    if (posted) {
        if (!accu_timing_in_range(first_close, DLH_PERIOD * (GSO_POSTED_WORDS + bg - guard) - 4, 12000))
            return SUL_BAD_TIMING;
    } else if (!gso_close_in_word(first_close, GSO_READ_WORDS + bg - guard)) {
        return SUL_BAD_TIMING;
    }
    const uint32_t *prior = close;
    for (unsigned i = 0; i < GSO_READS; ++i) {
        const struct gso_reply *const next = &live->recovery[i];
        if (next->data != expected)
            return BAD_WORD;
        if (!si_pxs_taps(next->open) || !si_pxs_taps(next->close) ||
            !gso_serial_close(gso_clocks(ref, next->close)))
            return BAD_PHASE;
        if (!accu_timing_in_range(gso_clocks(prior, next->open), 8, DLH_PERIOD - 1) ||
            !accu_timing_in_range(gso_clocks(next->open, next->close) - SWE_TAP_OFFSET,
                                  GSO_LW_FLOOR, 10000))
            return SUL_BAD_TIMING;
        if (!posted) {
            bg = si_pxs_next(bg + 1);
            if (!gso_close_in_word(gso_clocks(ref, next->close), GSO_READ_WORDS * (i + 2) + bg - guard))
                return SUL_BAD_TIMING;
        }
        prior = next->close;
    }
    return 0;
}

static unsigned gso_run(struct gso_row *row, struct gso_packet *p, const struct rsc_arm *arm,
                        unsigned bytes)
{
    struct gso_live *const live = (void *)GSO_LIVE;
    *live = (struct gso_live){0};
    struct swe_row *const r = &live->base.sample;
    struct slr_trace *const t = &r->t;
    const unsigned path = row->live.base.state;
    live->base.state = path;
    memcpy(live->signatures, gso_signatures[row->guard - 75], sizeof live->signatures);
    r->cut = arm->cut;
    r->arm = arm->arm;
    t->marker = p->saved[2];
    t->age = p->origin;
    t->tag = p->tag;
    t->train = GSO_REF_STORE - 2 + DLH_PERIOD * ((int)row->candidate - GSO_REF_CANDIDATE + 76 - (int)row->guard)
               + row->skew;
    t->old = t->train + 2 - GSO_MARKER_LEAD + r->cut;
    r->ri_before = *ri;
    if ((*si_status & (DMA_BUSY | IO_BUSY | SI_IRQ)) || (*mi & MI_SI))
        return BAD_SETUP;
    gso_install(row->route, arm, bytes);
    owner.changed = arm->post;
    row->error = ((unsigned (*)(struct slr_trace *))GSO_CALLER)(t);
    r->ri_after = *ri;
    if (row->error == DLH_NO_HISTORY || row->error == DLH_PAYLOAD_ERROR)
        owner.changed = false;
    unsigned flags = 0;
    if (row->error == DLH_NO_HISTORY)
        ++p->missing;
    else if (row->error)
        flags = row->error == DLH_PAYLOAD_ERROR ? BAD_WORD : BAD_PHASE;
    else
        flags = swe_finish_visit(r, arm->post, p->tag, p->starting_status, p->saved);
    row->live = *live;
    if (!flags && !row->error)
        flags = gso_grade(row, p->origin, arm->post ? p->tag : p->saved[1]);
    return flags;
}

static void gso_sweep(struct accu_result *result, unsigned parameter)
{
    struct gso_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct gso_packet){.magic = GSO_MAGIC, .version = 1, .parameter = parameter};
    const unsigned caller_bytes = 4 * (gso_caller_end - gso_caller);
    const unsigned bytes = 4 * (gso_end - gso_worker);
    const unsigned imem_bytes = slp_offset(slp_worker_end);
    if (caller_bytes > GSO_CALLER_BYTES || sul_target_image_end - sul_target_image != 16) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    if (!swe_prepare_fixture(result, &p->origin, &p->starting_status, p->saved, imem_bytes, bytes))
        return;
    accu_install_code((void *)GSO_CALLER, gso_caller, caller_bytes);
    accu_install_code((void *)SUL_LINE, sul_target_image, 64);
    p->sw_pc = SLR_CACHED + 4 * (gso_store - gso_worker);
    p->tap_pc = SLR_CACHED + 4 * (gso_read - gso_worker);
    p->tag = p->saved[1] ^ SI_POSTED_TAG;
    for (unsigned i = 0; i < GSO_ROWS; ++i) {
        unsigned visit = parameter == GSO_REVERSE ? GSO_ROWS - 1 - i : i;
        unsigned cell = 0;
        while (visit >= GSO_PATHS * gso_cells[cell].arms)
            visit -= GSO_PATHS * gso_cells[cell++].arms;
        const unsigned path = visit / gso_cells[cell].arms;
        const struct rsc_arm *const arm = &gso_arms[visit % gso_cells[cell].arms];
        struct gso_row *const row = &p->rows[p->count++];
        row->guard = gso_cells[cell].guard;
        row->candidate = gso_cells[cell].candidate;
        row->skew = gso_cells[cell].skew;
        row->route = gso_paths[path].route;
        row->live.base.state = gso_paths[path].state;
        const unsigned flags = gso_run(row, p, arm, bytes);
        row->live.base.sample.flags = flags;
        p->flags |= flags;
        if (flags & (BAD_SETUP | BAD_RESTORE))
            break;
    }
    p->flags |= slr_restore(p->saved, imem_bytes);
    if (!p->flags && p->missing)
        accu_observe(result, p->missing);
    else
        accu_exact_scored(result, p->flags, SUL_BAD_TIMING);
    accu_probe_capture(SLR_ID, p, offsetof(struct gso_packet, rows) + p->count * sizeof p->rows[0]);
}
