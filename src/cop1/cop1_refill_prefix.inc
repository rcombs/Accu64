#define RSOP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.132.refill_prefix")))
#define RSOP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.132.refill_prefix")))

enum { RSO_PREFIX_MAGIC = 0x52534f32, RSO_PREFIX_PHASE = 2 };
static const uint8_t rso_prefix_lengths[] RSOP_DATA = {1, 2, 3, 4, 5, 6, 7, 8, 16, 32};
enum { RSO_PREFIX_LENGTHS = sizeof rso_prefix_lengths, RSO_PREFIX_ROWS = 8 * RSO_PREFIX_LENGTHS };
static const uint8_t rso_bank_lengths[] RSOP_DATA = {1, 2, 8, 16, 32};
static const uint8_t rso_mirror_lengths[] RSOP_DATA = {8, 16};
static const int8_t rso_beam_offsets[] RSOP_DATA = {-16, -8, 0, 8, 16, 32};
static const int8_t rso_one_row_offsets[] RSOP_DATA = {16, 32};
static const uint16_t rso_h_end_widths[] RSOP_DATA = {48, 56, 60, 64, 72, 80, 88, 92, 96, 640};
struct rso_h_end_cut { uint16_t age, records; };
static const struct rso_h_end_cut rso_h_end_core[] RSOP_DATA = {
    {272, 2}, {272, 5}, {272, 6}, {272, 7}, {272, 8}, {288, 4}, {288, 5}, {288, 6},
};
static const struct rso_h_end_cut rso_h_end_flank[] RSOP_DATA = {{272, 2}, {272, 5}, {272, 6}};
static const struct rso_h_end_cut rso_h_end_ladder[] RSOP_DATA = {{272, 6}};
static const uint16_t rso_threshold_widths[] RSOP_DATA = {60, 61, 62, 63, 64, 92, 93, 94, 95, 96};
static const uint16_t rso_witness_widths[] RSOP_DATA = {60, 64};
static const struct rso_h_end_cut rso_threshold_late[] RSOP_DATA = {{272, 6}, {272, 8}};
static const uint16_t rso_translate_widths[] RSOP_DATA = {61, 93, 94};
static const uint8_t rso_first_group_prefixes[] RSOP_DATA = {2, 3, 6};
struct rso_first_launch { uint16_t age; uint8_t phase, cuts; };
static const struct rso_first_launch rso_first_launches[] RSOP_DATA = {
    {266, 2, 2}, {269, 2, 2}, {272, 1, 2}, {272, 2, 3},
    {272, 3, 2}, {275, 2, 2}, {278, 2, 2},
};
enum {
    RSO_BANKS = 2, RSO_BANK_LAYOUTS = 4, RSO_SINGLE_CUTS = 2, RSO_BANK_REPLAYS = 2,
    RSO_BANK_ROWS = 4 * RSO_BANKS * RSO_BANK_REPLAYS * (sizeof rso_bank_lengths + RSO_SINGLE_CUTS),
    RSO_MIRROR_LAYOUTS = 6, RSO_MIRROR_CLEAN_FIELDS = 4,
    RSO_MIRROR_ROWS = RSO_MIRROR_LAYOUTS * 2 * sizeof rso_mirror_lengths * (RSO_MIRROR_CLEAN_FIELDS + 1),
    RSO_BEAM_FIELDS = 2, RSO_BEAM_ROWS = 4 * 2 * RSO_BEAM_FIELDS * sizeof rso_beam_offsets,
    RSO_ONE_ROW_LENGTHS = 16,
    RSO_ONE_ROW_ROWS = RSO_ONE_ROW_LENGTHS * 2 * RSO_BEAM_FIELDS * sizeof rso_one_row_offsets,
    RSO_H_END_WIDTHS = sizeof rso_h_end_widths / sizeof *rso_h_end_widths,
    RSO_H_END_CORE = sizeof rso_h_end_core / sizeof *rso_h_end_core,
    RSO_H_END_FLANK = sizeof rso_h_end_flank / sizeof *rso_h_end_flank,
    RSO_H_END_ROWS = RSO_BEAM_FIELDS * (3 * 2 * RSO_H_END_CORE + 4 * RSO_H_END_FLANK + 4),
    RSO_THRESHOLD_FIELDS = 4,
    RSO_THRESHOLD_ROWS = 2 * RSO_THRESHOLD_FIELDS * (sizeof rso_threshold_widths / sizeof *rso_threshold_widths + 3),
    RSO_WITNESS_ROWS = 2 * sizeof rso_witness_widths / sizeof *rso_witness_widths,
    RSO_TRANSLATE_FIRST = 105, RSO_TRANSLATE_LAST = 111,
    RSO_TRANSLATE_ROWS = 2 * (7 * 2 * 3 + 3 * (2 * 2 + 2)),
    RSO_FIRST_GROUP_START = 104, RSO_FIRST_GROUP_END = 112,
    RSO_FIRST_GROUP_ROWS = 2 * (9 * 2 * 2 + 4 * 2 + 2 * 3 * 2 + 2 * 2 * 2),
    RSO_FIRST_LAUNCHES = sizeof rso_first_launches / sizeof *rso_first_launches,
    RSO_FIRST_LAUNCH_FIELDS = 4,
    RSO_FIRST_LAUNCH_ROWS = 2 * RSO_FIRST_LAUNCH_FIELDS * (2 * RSO_FIRST_LAUNCHES + 1),
    RSO_FRAME = ACCU_SCRATCH_BASE + ACCU_timed_scanout_OFFSET,
    RSO_OTHER_FRAME = 0x800ded80, /* Original opaque fixture used by RPB1. */
    RSO_SCAN_PAGE = 2048, RSO_SCAN_PITCH = 320 * sizeof(uint16_t),
    /* BBR1's progressive unit-scale calculation for the previous,
       center and following AA0 source lines at the opening. The
       three-line filter is described in the N64 Performance Tuning Guide. */
    RSO_TAP_FIRST = RSO_FRAME + ((DCT_BEAM - (DCT_VISIBLE_V >> 16)) / 2 - 1) * RSO_SCAN_PITCH,
    RSO_SCAN_SHIFT = RSO_TAP_FIRST % RSO_SCAN_PAGE,
    RSO_MIRROR_SHIFT = 0x600,
    RSO_TAP_PRELOAD = 32, RSO_GROUP_BYTES = 32,
    RSO_HIGH_FIRST = RSO_SCAN_SHIFT + RSO_TAP_PRELOAD,
    RSO_LOW_FIRST = (RSO_HIGH_FIRST + RSO_SCAN_PAGE - RSO_MIRROR_SHIFT) % RSO_SCAN_PAGE,
    RSO_MIRROR_BYTES = RSO_SCAN_PAGE - (RSO_HIGH_FIRST + RSO_SCAN_PITCH),
};

_Static_assert(RSO_TRANSLATE_ROWS <= RSO_ONE_ROW_ROWS, "Translated window fits the RSO2 packet");
_Static_assert(RSO_FIRST_GROUP_ROWS <= RSO_ONE_ROW_ROWS, "First-group visits fit the RSO2 packet");
_Static_assert(RSO_FIRST_LAUNCH_ROWS <= RSO_ONE_ROW_ROWS, "First-group launch visits fit the RSO2 packet");

_Static_assert(((RSO_FRAME ^ RSO_OTHER_FRAME) & 0xffff) == 0 &&
               ((RSO_FRAME ^ RSO_OTHER_FRAME) & 0x100000) != 0 &&
               ((RSO_FRAME ^ RSO_OTHER_FRAME) & ~0x1fffff) == 0 &&
               RSO_OTHER_FRAME + MIX_SCAN_BYTES <= ACCU_ORIGINAL_OPAQUE_BASE + ACCU_ORIGINAL_OPAQUE_BYTES &&
               RSO_OTHER_FRAME - RSO_SCAN_SHIFT >= ACCU_ORIGINAL_OPAQUE_BASE &&
               RSO_FRAME - RSO_SCAN_SHIFT >= ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET +
                                            ACCU_cop1_cache_window_BYTES &&
               RSO_SCAN_SHIFT % 64 == 0 && 3 * RSO_SCAN_PITCH <= RSO_SCAN_PAGE &&
               RSO_SCAN_SHIFT + 3 * RSO_SCAN_PITCH > RSO_SCAN_PAGE,
               "Framebanks preserve address phase and one-row taps fit in their workspace");

/* Compare page membership of the same 15 nominal groups after the
   preload. The minus shift keeps writes below the next scratch region. */
_Static_assert(RSO_MIRROR_SHIFT % 64 == 0 &&
               RSO_OTHER_FRAME - RSO_MIRROR_SHIFT >= ACCU_ORIGINAL_OPAQUE_BASE &&
               RSO_FRAME - RSO_MIRROR_SHIFT >= ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET +
                                              ACCU_cop1_cache_window_BYTES &&
               RSO_MIRROR_BYTES == 15 * RSO_GROUP_BYTES &&
               RSO_HIGH_FIRST + 2 * RSO_SCAN_PITCH >= RSO_SCAN_PAGE &&
               RSO_HIGH_FIRST + 2 * RSO_SCAN_PITCH + RSO_MIRROR_BYTES <= 2 * RSO_SCAN_PAGE &&
               RSO_LOW_FIRST + RSO_MIRROR_BYTES <= RSO_SCAN_PAGE &&
               RSO_LOW_FIRST + RSO_SCAN_PITCH >= RSO_SCAN_PAGE &&
               RSO_LOW_FIRST + 2 * RSO_SCAN_PITCH + RSO_MIRROR_BYTES <= 2 * RSO_SCAN_PAGE &&
               RSO_TAP_PRELOAD + 2 * RSO_SCAN_PITCH + RSO_MIRROR_BYTES <= RSO_SCAN_PAGE,
               "The high and low outer taps exchange pages over the same prefix");

struct rso_prefix_bus {
    uint32_t origin, open[2], edge[2], ri[2], prime;
};
struct rso_prefix_live {
    struct rso_observer trace;
    uint32_t origin, phase_or_open0, records_or_open1, edge[2], before, prime, after;
    uint32_t beam[2], cause[2];
};
struct rso_prefix_row {
    struct rso_row rso;
    struct rso_prefix_bus bus;
    uint32_t phase, records;
    uint32_t beam[2], cause[2];
};
struct rso_prefix_report {
    uint32_t magic, version, complete, flags, stride, expected, argument, elapsed;
    uint32_t demand, alias, scan, spill, live, code, loop, middle, last, consumer, tail;
    uint32_t record_stride, line, scan_hash;
    struct rso_prefix_row rows[RSO_ONE_ROW_ROWS];
};

_Static_assert(sizeof(struct rso_prefix_live) <= ACCU_cache_triples_live_BYTES &&
               offsetof(struct rso_prefix_live, origin) == RSPX_ORIGIN &&
               offsetof(struct rso_prefix_live, records_or_open1) == RSPX_RECORDS &&
               offsetof(struct rso_prefix_live, after) == RSPX_RI_AFTER &&
               offsetof(struct rso_prefix_live, beam) == RSPX_BEAM_LO &&
               offsetof(struct rso_prefix_live, cause) == RSPX_CAUSE_CLEAR &&
               offsetof(struct rso_prefix_report, rows) == 88 &&
               offsetof(struct rso_prefix_row, beam) == 260 && sizeof(struct rso_prefix_row) == 276 &&
               RSO_BEAM_ROWS <= RSO_ONE_ROW_ROWS && RSO_MIRROR_ROWS <= RSO_ONE_ROW_ROWS &&
               RSO_H_END_ROWS <= RSO_ONE_ROW_ROWS && RSO_THRESHOLD_ROWS <= RSO_ONE_ROW_ROWS &&
               sizeof(struct rso_prefix_report) <= ACCU_cache_triples_live_OFFSET - ACCU_probe_packet_OFFSET &&
               RSPX_CODE == ACCU_SCRATCH_BASE + ACCU_wide_arbiter_code_OFFSET &&
               RSPX_CODE_BYTES <= ACCU_wide_arbiter_code_BYTES &&
               (RSPX_CODE & 0x3fff) + RSPX_CODE_BYTES <= (ACCU_fill_end_code_OFFSET & 0x3fff),
               "Prefix observer and RSO1 body use disjoint cache indices and scratch");

extern const uint32_t rso_beam_setup[], rso_save_open[], rso_tail_load[], rso_tail_tag[], rso_restore_registers[];
extern const uint32_t rso_prefix_image[], rso_prefix_body[], rso_prefix_save[], rso_prefix_resume[];
extern const uint32_t rso_prefix_abort[], rso_prefix_tail[], rso_phase_body[];

static inline uint32_t rso_prefix_jump(const uint32_t *address)
{
    return 0x08000000u | ((uintptr_t)address >> 2 & 0x03ffffffu);
}

static RSOP_CODE void rso_prefix_install(uint32_t *code, bool precise)
{
    uint32_t support[RSPX_CODE_BYTES / 4];
    uint32_t body[DCT_CODE_BYTES / 4];
    uint32_t *const entry = (void *)RSPX_CODE;
    memcpy(support, rso_prefix_image, sizeof support);
    memcpy(body, rso_image, sizeof body);
    const uint32_t *const launch = precise ? rso_phase_body : rso_prefix_body;
    support[launch - rso_prefix_image] = rso_prefix_jump(code + (rso_loop - rso_image));
    support[rso_prefix_resume - rso_prefix_image] = rso_prefix_jump(code + (rso_save_open - rso_image) + 2);
    support[rso_prefix_abort - rso_prefix_image] = rso_prefix_jump(code + (rso_restore_registers - rso_image));
    body[rso_beam_setup - rso_image] = rso_prefix_jump(entry + (precise ? RSPX_BEAM_ENTRY / 4 : 0));
    body[rso_save_open - rso_image] = rso_prefix_jump(entry + (rso_prefix_save - rso_prefix_image));
    /* Keep the original cold witness at the same address for every
       length. Its tag is prepared by the original 32-record setup. */
    body[rso_tail_load - rso_image] = rso_prefix_tail[0];
    body[rso_tail_tag - rso_image] = rso_prefix_tail[1];
    accu_install_code(entry, support, precise ? sizeof support : RSPX_BEAM_ENTRY);
    accu_install_code(code, body, sizeof body);
}

static RSOP_CODE void rso_prefix_measure(struct rso_prefix_row *r, uint32_t *code, unsigned scan,
                                         unsigned origin, bool precise, uint32_t horizontal)
{
    struct rso_prefix_live *const live = (void *)ACCU_SCRATCH(cache_triples_live);
    *live = (struct rso_prefix_live){
        .origin = origin, .phase_or_open0 = r->phase, .records_or_open1 = r->records,
    };
    const unsigned masks = r->rso.dti.alias | (r->rso.launch - DCT_LAUNCH) << 16;
    rso_sample_window(&r->rso, code, &live->trace, scan, masks, r->records, false, r->rso.dti.alias, horizontal);
    r->bus = (struct rso_prefix_bus){
        .origin = live->origin, .open = {live->phase_or_open0, live->records_or_open1},
        .edge = {live->edge[0], live->edge[1]}, .ri = {live->before, live->after}, .prime = live->prime,
    };
    if (precise) {
        memcpy(r->beam, live->beam, sizeof r->beam);
        memcpy(r->cause, live->cause, sizeof r->cause);
    }
    if (r->rso.dti.flags) {
        memcpy(r->rso.dti.clock, &live->trace.clock, sizeof r->rso.dti.clock);
        return;
    }
    const struct dct_clock *const c = &live->trace.clock;
    const unsigned half = r->bus.open[1] - r->bus.open[0] - 1;
    const unsigned phase = (2 * ((c->opening - origin) % 3) + half) % 6;
    /* The BANK witness can predate halfline 192 by a scanline during
       visible fetch. Bound the two-line observation window itself. */
    if (half > 1 || c->opening - r->bus.open[0] != 4 || phase != r->phase || r->bus.prime != DCT_GUARD ||
        r->bus.edge[1] - r->bus.edge[0] > 192 || c->opening - r->bus.edge[0] > 7000 ||
        ((r->bus.ri[0] ^ r->rso.dti.ri_before) & ~0x10000u) ||
        ((r->bus.ri[1] ^ r->bus.ri[0]) & ~0x10000u))
        r->rso.dti.flags |= DCT_BAD_PHASE;
    if (precise && ((r->cause[0] & 0x400) || !(r->cause[1] & 0x400) ||
        c->edge_hi - c->edge_lo > 8 || c->edge_lo - r->beam[0] > 176 ||
        r->beam[1] - c->edge_hi > 96 || c->opening - c->edge_hi - r->rso.launch > 2))
        r->rso.dti.flags |= DCT_BAD_PHASE;
}

static RSOP_CODE void rso_prefix_grade(struct accu_result *result, const struct rso_prefix_report *report)
{
    for (unsigned i = 0; i < report->complete; ++i) {
        const struct rso_prefix_row *const r = &report->rows[i];
        const struct dti_row *const d = &r->rso.dti;
        const int32_t count = dti_issue(d);
        if (!d->alias) {
            /* 26 loop instructions and two dependent slots per resident
               record, plus the four-clock opening runway. */
            const int32_t nominal = 14 * r->records + 2;
            accu_timing_check(result, count, nominal, nominal);
        } else if (!d->visible && r->records <= 16) {
            /* The one-page empty control reaches a steady 66 Count per
               record after the primer, with one Count of setup. */
            const int32_t nominal = 66 * r->records + 1;
            accu_timing_check(result, count, nominal - 4, nominal + 4);
        } else if (report->version < 5 && d->visible && r->rso.launch == DCT_LAUNCH &&
                   (!d->visit || d->visit == report->scan)) {
            /* The nearby onset cuts and the second launch retain raw
               measurements. Grade the quiet flank and the established
               recurrent cost at cuts well inside the visible train. */
            switch (r->records) {
                case 1: accu_timing_check(result, count, 64, 72); break;
                case 8: accu_timing_check(result, count, 570, 670); break;
                case 16: accu_timing_check(result, count, 1200, 1380); break;
                case 32: accu_timing_check(result, count, 2420, 2700); break;
            }
        }
    }
}

static RSOP_CODE void rso_mirror_grade(struct accu_result *result, const struct rso_prefix_report *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct rso_prefix_row *const r = &p->rows[i];
        const struct dti_row *const d = &r->rso.dti;
        if (!d->alias)
            continue;

        const int32_t total = d->clock[DCT_OPEN / 4 + 2] - d->clock[DCT_OPEN / 4];
        const int32_t quiet_issue = 66 * r->records + 1;
        const int32_t quiet_total = quiet_issue + 25;
        if (!d->visible) {
            accu_timing_check(result, total, quiet_total - 4, quiet_total + 4);
        } else if (r->records == 8) {
            /* The other-bank one-row arm can return earlier within
               the same opening aperture. Use the quiet floor. */
            accu_timing_check(result, dti_issue(d), quiet_issue - 4, 668);
            accu_timing_check(result, total, quiet_total - 4, 705);
        } else if (d->visit == p->scan) {
            /* Both orders leave a gap between the same-bank high split
               and the other placements through SYNC. Grade each visit
               without requiring it to land in a particular BANK phase. */
            accu_timing_check(result, total, 1260, 1420);
        } else {
            accu_timing_check(result, dti_issue(d), quiet_issue - 4, 1244);
            accu_timing_check(result, total, quiet_total - 4, 1258);
        }
    }
}

static RSOP_CODE void rso_beam_grade(struct accu_result *result, const struct rso_prefix_report *p)
{
    const unsigned other_one_row = PhysicalAddr((void *)(RSO_OTHER_FRAME - RSO_SCAN_SHIFT));
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct rso_prefix_row *const r = &p->rows[i];
        const struct dti_row *const d = &r->rso.dti;
        const int32_t issue = dti_issue(d);
        const int32_t close = d->clock[DCT_OPEN / 4 + 2] - d->clock[DCT_OPEN / 4 + 1];
        const int32_t quiet_issue = 66 * r->records + 1;
        if (!d->visible) {
            const int32_t quiet_total = quiet_issue + 25;
            accu_timing_check(result, issue + close, quiet_total - 4, quiet_total + 4);
        } else if (d->visit == other_one_row && r->records == 16) {
            /* At the late cuts the one-row train finishes its VI wait
               before the cold tail. Earlier cuts can move delay past
               issue even with a common beam and refresh aperture. */
            if (r->rso.launch >= DCT_LAUNCH + 16)
                accu_timing_check(result, close, 24, 28);
            if (r->rso.launch == DCT_LAUNCH + 32) {
                /* Matched openings can still admit different VI service
                   before issue close. Use the one-page quiet floor and
                   retain the visible issue measurement and upper bound. */
                accu_timing_check(result, issue, quiet_issue - 4, 1244);
            }
        }
    }
}

static RSOP_CODE void rso_threshold_grade(struct accu_result *result, const struct rso_prefix_report *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct rso_prefix_row *const r = &p->rows[i];
        const struct dti_row *const d = &r->rso.dti;
        const unsigned width = (d->descending & 0x3ffu) - (DCT_VI_H >> 16);
        if (!d->visible || r->records != 6 || width > 64)
            continue;
        /* Both launch BANK values admit a separated issue interval
           across 61 to 62. Grade every visit at the actual H width.
           The later crossing can still race this CPU cut. */
        const bool admitted = width >= 62;
        accu_timing_check(result, dti_issue(d), admitted ? 411 : 401, admitted ? 421 : 408);
    }
}

static RSOP_CODE bool rso_prefix_vertical(bool visible)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == 522) {
            /* Hold the horizontal window and sync timing across the pair. */
            vi[10] = visible ? DCT_VISIBLE_V : DCT_EMPTY_V;
            dma_barrier();
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static RSOP_CODE uint32_t rso_prefix_seed_scan(uint32_t *scan)
{
    for (unsigned i = 0; i < MIX_SCAN_BYTES / 4; ++i)
        scan[i] = i / 1280 & 1 ? 0x52495249 : 0x29492949;
    data_cache_hit_writeback_invalidate(scan, MIX_SCAN_BYTES);
    return dct_scan_hash(scan);
}

static RSOP_CODE bool rso_prefix_video(uint32_t scan, bool visible, bool precise, uint32_t horizontal)
{
    vi[1] = scan;
    vi[2] = 320;
    vi[3] = precise ? DCT_BEAM : 1023;
    vi[11] = 0x000e0204;
    vi[12] = 0x200;
    vi[13] = 0x400;
    return accu_vi_start_scanout(DCT_VI_CONTROL, horizontal, visible ? DCT_VISIBLE_V : DCT_EMPTY_V);
}

static RSOP_CODE bool rso_bank_cell(struct rso_prefix_report *p, uint32_t *code, uint32_t origin,
                                    uint32_t scan, bool visible, bool clean, unsigned records,
                                    unsigned fields, unsigned launch, unsigned phase, uint32_t horizontal)
{
    /* Consecutive fields vary refresh phase. Each visit independently
       retains the opening, BANK and its own verdict. */
    for (unsigned field = 0; field < fields; ++field) {
        struct rso_prefix_row *const r = &p->rows[p->complete++];
        /* Echo the VI origin, which rso_sample checks on both sides. */
        r->rso.dti.visit = scan;
        r->rso.dti.visible = visible;
        r->rso.dti.profile = clean;
        r->rso.dti.alias = clean ? 7 : 0;
        r->rso.launch = launch;
        r->records = records;
        r->phase = phase;
        rso_prefix_measure(r, code, scan, origin, p->version >= 5, horizontal);
        /* H-end visits run ascending. These packets use that slot
           for the H register value checked around the worker. */
        if (p->version >= 6)
            r->rso.dti.descending = horizontal;
        p->flags |= r->rso.dti.flags;
        if (r->rso.dti.flags & (DCT_BAD_SETUP | DCT_BAD_PHASE))
            return false;
    }
    return true;
}

static RSOP_CODE void rso_bank_visits(struct rso_prefix_report *p, uint32_t *code,
                                     uint32_t origin, bool reverse, bool mirror)
{
    const unsigned layouts = mirror ? RSO_MIRROR_LAYOUTS : RSO_BANK_LAYOUTS;
    const unsigned shifts[] = {0, mirror ? RSO_MIRROR_SHIFT : RSO_SCAN_SHIFT, RSO_SCAN_SHIFT};
    const uint8_t *const lengths = mirror ? rso_mirror_lengths : rso_bank_lengths;
    for (unsigned group = 0; group < layouts; ++group) {
        const unsigned layout = reverse ? layouts - 1 - group : group;
        const unsigned kind = layout / RSO_BANKS;
        const unsigned cuts = mirror ? sizeof rso_mirror_lengths
                                    : kind ? RSO_SINGLE_CUTS : sizeof rso_bank_lengths;
        const uintptr_t frame = (layout & 1 ? RSO_OTHER_FRAME : RSO_FRAME) - shifts[kind];
        uint32_t *const scan = (void *)frame;
        const uint32_t phys = PhysicalAddr(scan);

        /* The shifted and unshifted images overlap. Retire fetches
           before reseeding, then settle the same VI state per origin. */
        accu_vi_stop_scanout();
        const uint32_t hash = rso_prefix_seed_scan(scan);
        if (!group)
            p->scan_hash = hash;
        if (hash != p->scan_hash || !rso_prefix_video(phys, reverse, false, DCT_VI_H)) {
            p->flags |= hash != p->scan_hash ? DCT_BAD_DATA : DCT_BAD_SETUP;
            return;
        }
        for (unsigned mode = 0; mode < 2; ++mode) {
            const bool visible = mode ^ reverse;
            if (mode && !rso_prefix_vertical(visible)) {
                p->flags |= DCT_BAD_SETUP;
                return;
            }
            for (unsigned arm = 0; arm < 2; ++arm) {
                const bool clean = arm ^ reverse;
                const unsigned fields = mirror ? (clean ? RSO_MIRROR_CLEAN_FIELDS : 1) : RSO_BANK_REPLAYS;
                for (unsigned i = 0; i < cuts; ++i) {
                    const unsigned records = lengths[reverse ? cuts - 1 - i : i];
                    if (!rso_bank_cell(p, code, origin, phys, visible, clean, records,
                                       fields, DCT_LAUNCH, RSO_PREFIX_PHASE, DCT_VI_H))
                        return;
                }
            }
        }
        if (dct_scan_hash(scan) != p->scan_hash)
            p->flags |= DCT_BAD_DATA;
    }
}

static RSOP_CODE void rso_beam_visits(struct rso_prefix_report *p, uint32_t *code, uint32_t origin,
                                     bool reverse, bool sweep)
{
    static const uintptr_t frames[] RSOP_DATA = {
        RSO_OTHER_FRAME - RSO_SCAN_SHIFT, RSO_OTHER_FRAME, RSO_FRAME - RSO_SCAN_SHIFT,
    };
    const unsigned placements = sweep ? 1 : sizeof frames / sizeof *frames;
    const int8_t *const offsets = sweep ? rso_one_row_offsets : rso_beam_offsets;
    const unsigned cuts = sweep ? sizeof rso_one_row_offsets : sizeof rso_beam_offsets;
    for (unsigned group = 0; group < placements; ++group) {
        const unsigned placement = reverse ? placements - 1 - group : group;
        uint32_t *const scan = (void *)frames[placement];
        const uint32_t phys = PhysicalAddr(scan);
        const unsigned lengths = sweep ? RSO_ONE_ROW_LENGTHS : placement ? 1 : sizeof rso_mirror_lengths;

        accu_vi_stop_scanout();
        const uint32_t hash = rso_prefix_seed_scan(scan);
        if (!group)
            p->scan_hash = hash;
        if (hash != p->scan_hash || !rso_prefix_video(phys, reverse, true, DCT_VI_H)) {
            p->flags |= hash != p->scan_hash ? DCT_BAD_DATA : DCT_BAD_SETUP;
            return;
        }
        for (unsigned mode = 0; mode < 2; ++mode) {
            const bool visible = mode ^ reverse;
            if (mode && !rso_prefix_vertical(visible)) {
                p->flags |= DCT_BAD_SETUP;
                return;
            }
            for (unsigned arm = 0; arm < lengths; ++arm) {
                const unsigned length = reverse ? lengths - 1 - arm : arm;
                /* End at the existing issue, cold-tail and SYNC taps.
                   Only the original loop counter selects a prefix. */
                const unsigned records = sweep ? length + 1 : placement ? 16 : rso_mirror_lengths[length];
                for (unsigned cut = 0; cut < cuts; ++cut) {
                    const unsigned cell = reverse ? cuts - 1 - cut : cut;
                    const unsigned launch = DCT_LAUNCH + offsets[cell];
                    if (!rso_bank_cell(p, code, origin, phys, visible, true, records,
                                       RSO_BEAM_FIELDS, launch, RSO_PREFIX_PHASE, DCT_VI_H))
                        return;
                }
            }
        }
        if (dct_scan_hash(scan) != p->scan_hash)
            p->flags |= DCT_BAD_DATA;
    }
}

static RSOP_CODE void rso_h_end_visits(struct rso_prefix_report *p, uint32_t *code, uint32_t origin, bool reverse)
{
    uint32_t *const scan = (void *)(uintptr_t)(RSO_OTHER_FRAME - RSO_SCAN_SHIFT);
    const uint32_t phys = PhysicalAddr(scan);
    const bool threshold = p->version == 7, witness = p->argument == COP1_REFILL_H_WITNESS;
    const uint16_t *const widths = witness ? rso_witness_widths : threshold ? rso_threshold_widths : rso_h_end_widths;
    const unsigned widths_count = witness ? sizeof rso_witness_widths / sizeof *rso_witness_widths :
                                  threshold ? sizeof rso_threshold_widths / sizeof *rso_threshold_widths : RSO_H_END_WIDTHS;
    const unsigned fields = witness ? 1 : threshold ? RSO_THRESHOLD_FIELDS : RSO_BEAM_FIELDS;
    p->scan_hash = rso_prefix_seed_scan(scan);
    for (unsigned i = 0; i < widths_count; ++i) {
        const unsigned width = widths[reverse ? widths_count - 1 - i : i];
        const unsigned start = DCT_VI_H >> 16;
        const uint32_t horizontal = (start << 16) | (start + width);
        const bool core = !threshold && (width == 48 || width == 80 || width == 640);
        const bool flank = !threshold && (width == 72 || width == 88 || width == 96);
        const bool late = threshold && (width == 92 || width == 94 || width == 96);
        const bool paired = threshold || core || width == 96;
        const struct rso_h_end_cut *const cuts = late ? rso_threshold_late :
                                              core ? rso_h_end_core : flank ? rso_h_end_flank : rso_h_end_ladder;
        const unsigned count = late ? sizeof rso_threshold_late / sizeof *rso_threshold_late :
                               core ? RSO_H_END_CORE : flank ? RSO_H_END_FLANK : 1;

        /* Settle every H range after an empty field before taking
           the fresh compare edge. Keep H start, scale and pitch fixed
           (N64 RCP register reference, VI_H_START_REG). */
        if (!rso_prefix_video(phys, !paired || reverse, true, horizontal)) {
            p->flags |= DCT_BAD_SETUP;
            return;
        }
        for (unsigned mode = 0; mode < (paired ? 2u : 1u); ++mode) {
            const bool visible = !paired || (mode ^ reverse);
            if (mode && !rso_prefix_vertical(visible)) {
                p->flags |= DCT_BAD_SETUP;
                return;
            }
            for (unsigned cut = 0; cut < count; ++cut) {
                const struct rso_h_end_cut *const c = &cuts[reverse ? count - 1 - cut : cut];
                if (!rso_bank_cell(p, code, origin, phys, visible, true, c->records,
                                   fields, c->age, RSO_PREFIX_PHASE, horizontal))
                    return;
            }
        }
    }
    if (dct_scan_hash(scan) != p->scan_hash)
        p->flags |= DCT_BAD_DATA;
}

static RSOP_CODE void rso_translate_visits(struct rso_prefix_report *p, uint32_t *code, uint32_t origin, bool reverse)
{
    uint32_t *const scan = (void *)(uintptr_t)(RSO_OTHER_FRAME - RSO_SCAN_SHIFT);
    const uint32_t phys = PhysicalAddr(scan);
    p->scan_hash = rso_prefix_seed_scan(scan);
    for (unsigned dot = RSO_TRANSLATE_FIRST; dot <= RSO_TRANSLATE_LAST; ++dot) {
        const unsigned start = reverse ? RSO_TRANSLATE_FIRST + RSO_TRANSLATE_LAST - dot : dot;
        const bool middle = start >= 107 && start <= 109;
        const unsigned first = middle ? 0 : 1;
        for (unsigned i = first; i < 3; ++i) {
            const unsigned width = rso_translate_widths[reverse ? 2 + first - i : i];
            const uint32_t horizontal = (start << 16) | (start + width);
            const unsigned cuts = middle && width != 61 ? 2 : 1;

            /* Move the request window relative to the same fresh VI compare
               and CPU opening. Settle each changed H range in empty V. */
            if (!rso_prefix_video(phys, reverse, true, horizontal)) {
                p->flags |= DCT_BAD_SETUP;
                return;
            }
            for (unsigned mode = 0; mode < 2; ++mode) {
                const bool visible = mode ^ reverse;
                if (mode && !rso_prefix_vertical(visible)) {
                    p->flags |= DCT_BAD_SETUP;
                    return;
                }
                for (unsigned cut = 0; cut < cuts; ++cut) {
                    const unsigned records = 6 + 2 * (reverse ? cuts - 1 - cut : cut);
                    const unsigned fields = records == 6 && width != 61 ? 3 : 2;
                    if (!rso_bank_cell(p, code, origin, phys, visible, true, records,
                                       fields, 272, RSO_PREFIX_PHASE, horizontal))
                        return;
                }
            }
        }
    }
    if (dct_scan_hash(scan) != p->scan_hash)
        p->flags |= DCT_BAD_DATA;
}

static RSOP_CODE void rso_first_group_visits(struct rso_prefix_report *p, uint32_t *code, uint32_t origin, bool reverse)
{
    uint32_t *const scan = (void *)(uintptr_t)(RSO_OTHER_FRAME - RSO_SCAN_SHIFT);
    const uint32_t phys = PhysicalAddr(scan);
    p->scan_hash = rso_prefix_seed_scan(scan);
    for (unsigned dot = RSO_FIRST_GROUP_START; dot <= RSO_FIRST_GROUP_END; ++dot) {
        const unsigned start = reverse ? RSO_FIRST_GROUP_START + RSO_FIRST_GROUP_END - dot : dot;
        const bool short_control = start == 105 || start == 110;
        const unsigned widths = short_control ? 2 : 1;
        const unsigned cuts = short_control || start == 109 || start == 111 ? 3 : 2;
        for (unsigned i = 0; i < widths; ++i) {
            const unsigned width = short_control && (i ^ reverse) == 0 ? 29 : 61;
            const uint32_t horizontal = (start << 16) | (start + width);

            /* Move H start and end together relative to the same line-192
               compare edge (N64 RCP register reference, VI_H_START_REG). */
            if (!rso_prefix_video(phys, reverse, true, horizontal)) {
                p->flags |= DCT_BAD_SETUP;
                return;
            }
            for (unsigned mode = 0; mode < 2; ++mode) {
                const bool visible = mode ^ reverse;
                if (mode && !rso_prefix_vertical(visible)) {
                    p->flags |= DCT_BAD_SETUP;
                    return;
                }
                for (unsigned cut = 0; cut < cuts; ++cut) {
                    /* Two records put the cold probe after six demand loads.
                       Three records retain load seven at the original PC. */
                    const unsigned records = rso_first_group_prefixes[reverse ? cuts - 1 - cut : cut];
                    const unsigned fields = width == 61 && records != 6 && (start == 109 || start == 110) ? 4 : 2;
                    if (!rso_bank_cell(p, code, origin, phys, visible, true, records,
                                       fields, 272, RSO_PREFIX_PHASE, horizontal))
                        return;
                }
            }
        }
    }
    if (dct_scan_hash(scan) != p->scan_hash)
        p->flags |= DCT_BAD_DATA;
}

static RSOP_CODE void rso_first_launch_visits(struct rso_prefix_report *p, uint32_t *code, uint32_t origin, bool reverse)
{
    uint32_t *const scan = (void *)(uintptr_t)(RSO_OTHER_FRAME - RSO_SCAN_SHIFT);
    const uint32_t phys = PhysicalAddr(scan);
    const uint32_t horizontal = (111u << 16) | (111u + 61);
    p->scan_hash = rso_prefix_seed_scan(scan);
    if (!rso_prefix_video(phys, reverse, true, horizontal)) {
        p->flags |= DCT_BAD_SETUP;
        return;
    }
    for (unsigned mode = 0; mode < 2; ++mode) {
        const bool visible = mode ^ reverse;
        if (mode && !rso_prefix_vertical(visible)) {
            p->flags |= DCT_BAD_SETUP;
            return;
        }
        for (unsigned i = 0; i < RSO_FIRST_LAUNCHES; ++i) {
            const struct rso_first_launch *const launch = &rso_first_launches[reverse ? RSO_FIRST_LAUNCHES - 1 - i : i];
            for (unsigned cut = 0; cut < launch->cuts; ++cut) {
                const unsigned records = rso_first_group_prefixes[reverse ? launch->cuts - 1 - cut : cut];
                /* The phase gate shifts the opening alone. The seventh
                   demand and the cold probe retain their original PCs. */
                if (!rso_bank_cell(p, code, origin, phys, visible, true, records,
                                   RSO_FIRST_LAUNCH_FIELDS, launch->age, launch->phase, horizontal))
                    return;
            }
        }
    }
    if (dct_scan_hash(scan) != p->scan_hash)
        p->flags |= DCT_BAD_DATA;
}

static RSOP_CODE void refill_visible_prefix(struct accu_result *result, unsigned argument)
{
    const uint32_t start = TICKS_READ();
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct rso_prefix_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(fill_end_code);
    uint32_t *const scan = (void *)ACCU_SCRATCH(timed_scanout);
    const bool bank = argument >= COP1_REFILL_BANK;
    const bool mirror = argument >= COP1_REFILL_MIRROR;
    const bool precise = argument >= COP1_REFILL_BEAM;
    const bool sweep = argument >= COP1_REFILL_ONE_ROW;
    const bool h_end = argument >= COP1_REFILL_H_END;
    const bool threshold = argument >= COP1_REFILL_H_THRESHOLD;
    const bool translated = argument >= COP1_REFILL_H_TRANSLATE;
    const bool first_group = argument >= COP1_REFILL_H_FIRST_GROUP;
    const bool first_launch = argument >= COP1_REFILL_H_FIRST_LAUNCH;
    const bool reverse = argument == COP1_REFILL_MIRROR_REVERSE || argument == COP1_REFILL_BANK_REVERSE ||
                         argument == COP1_REFILL_PREFIX_REVERSE || argument == COP1_REFILL_BEAM_REVERSE ||
                         argument == COP1_REFILL_ONE_ROW_REVERSE || argument == COP1_REFILL_H_END_REVERSE ||
                         argument == COP1_REFILL_H_THRESHOLD_REVERSE || argument == COP1_REFILL_H_TRANSLATE_REVERSE ||
                         argument == COP1_REFILL_H_FIRST_GROUP_REVERSE || argument == COP1_REFILL_H_FIRST_LAUNCH_REVERSE;
    const unsigned expected = first_launch ? RSO_FIRST_LAUNCH_ROWS :
                              first_group ? RSO_FIRST_GROUP_ROWS : translated ? RSO_TRANSLATE_ROWS :
                              argument == COP1_REFILL_H_WITNESS ? RSO_WITNESS_ROWS :
                              threshold ? RSO_THRESHOLD_ROWS : h_end ? RSO_H_END_ROWS :
                              sweep ? RSO_ONE_ROW_ROWS : precise ? RSO_BEAM_ROWS :
                              mirror ? RSO_MIRROR_ROWS : bank ? RSO_BANK_ROWS : RSO_PREFIX_ROWS;
    memset(p, 0, offsetof(struct rso_prefix_report, rows) + expected * sizeof(struct rso_prefix_row));
    p->magic = RSO_PREFIX_MAGIC;
    p->version = first_launch ? 10 : first_group ? 9 : translated ? 8 : threshold ? 7 :
                 h_end ? 6 : precise ? 5 : mirror ? 4 : bank ? 3 : 1;
    p->argument = argument;
    p->expected = expected;
    p->stride = precise ? sizeof(struct rso_prefix_row) : offsetof(struct rso_prefix_row, beam);
    p->demand = PhysicalAddr(ACCU_SCRATCH(cop1_cache_window) + DCT_TARGET_OFFSET);
    p->alias = p->demand + DCT_ALIAS;
    p->scan = PhysicalAddr(scan);
    p->spill = DCT_SPILL;
    p->live = (uintptr_t)ACCU_SCRATCH(cache_triples_live);
    p->code = (uintptr_t)code;
    p->loop = (uintptr_t)(code + (rso_loop - rso_image));
    p->middle = (uintptr_t)(code + (rso_middle - rso_image));
    p->last = (uintptr_t)(code + (rso_last - rso_image));
    p->consumer = (uintptr_t)(code + (rso_consumer - rso_image));
    p->tail = p->demand + DCT_BYTES - DCT_LINE;
    p->record_stride = DCT_STRIDE;
    p->line = DCT_BEAM;

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    uint32_t origin;
    accu_probe_park_ntsc_video();
    if (!accu_rdp_entry_phase(&origin)) {
        p->flags |= DCT_BAD_SETUP;
        goto done;
    }
    if (!bank)
        p->scan_hash = rso_prefix_seed_scan(scan);
    rso_prefix_install(code, precise);
    if (first_launch) {
        rso_first_launch_visits(p, code, origin, reverse);
        goto done;
    }
    if (first_group) {
        rso_first_group_visits(p, code, origin, reverse);
        goto done;
    }
    if (translated) {
        rso_translate_visits(p, code, origin, reverse);
        goto done;
    }
    if (h_end) {
        rso_h_end_visits(p, code, origin, reverse);
        goto done;
    }
    if (precise) {
        rso_beam_visits(p, code, origin, reverse, sweep);
        goto done;
    }
    if (bank) {
        rso_bank_visits(p, code, origin, reverse, mirror);
        goto done;
    }
    if (!rso_prefix_video(p->scan, reverse, false, DCT_VI_H)) {
        p->flags |= DCT_BAD_SETUP;
        goto done;
    }

    for (unsigned mode = 0; mode < 2; ++mode) {
        const bool visible = mode ^ reverse;
        if (mode && !rso_prefix_vertical(visible)) {
            p->flags |= DCT_BAD_SETUP;
            goto done;
        }
        for (unsigned l = 0; l < 2; ++l)
            for (unsigned arm = 0; arm < 2; ++arm)
                for (unsigned i = 0; i < RSO_PREFIX_LENGTHS; ++i) {
                    struct rso_prefix_row *const r = &p->rows[p->complete++];
                    r->rso.dti.visible = visible;
                    r->rso.dti.profile = arm ^ reverse;
                    r->rso.dti.alias = r->rso.dti.profile ? 7 : 0;
                    r->rso.launch = DCT_LAUNCH + RSO_LATE * (l ^ reverse);
                    r->records = rso_prefix_lengths[reverse ? RSO_PREFIX_LENGTHS - 1 - i : i];
                    r->phase = RSO_PREFIX_PHASE;
                    rso_prefix_measure(r, code, p->scan, origin, false, DCT_VI_H);
                    p->flags |= r->rso.dti.flags;
                    if (r->rso.dti.flags & (DCT_BAD_SETUP | DCT_BAD_PHASE))
                        goto done;
                }
    }
    if (dct_scan_hash(scan) != p->scan_hash)
        p->flags |= DCT_BAD_DATA;

done:
    if (!p->flags && p->complete != expected)
        p->flags |= DCT_BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        rso_prefix_grade(result, p);
        if (precise)
            rso_beam_grade(result, p);
        else if (mirror)
            rso_mirror_grade(result, p);
        if (p->version == 7)
            rso_threshold_grade(result, p);
    }
    if (!precise) {
        /* Older selectors still publish the original 260-byte rows. */
        uint8_t *const rows = (void *)p->rows;
        for (unsigned i = 1; i < p->complete; ++i)
            memmove(rows + i * p->stride, &p->rows[i], p->stride);
    }
    const size_t bytes = offsetof(struct rso_prefix_report, rows) + p->complete * p->stride;
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(COP1_EDGE_ID, p, bytes);
}

#undef RSOP_DATA
#undef RSOP_CODE
