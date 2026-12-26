#include "cop1_refill_overlap_layout.h"

#define RSO_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.103.refill_overlap")))
#define RSO_DATA __attribute__((section(".rodata.accu64.after_scopes.final.103.refill_overlap")))

enum {
    RSO_MAGIC = 0x52534f31, /* RSO1 */
    RSO_LATE = 640, RSO_VISITS = 2, RSO_VISIBLE_PHASES = 2,
    RSO_VISIBLE_CASES = 3, RSO_VISIBLE_POINTS = 2,
};

static const uint8_t rso_advance[] RSO_DATA = {0, 1, 2, 3, 4, 6, 8};

struct rso_case { uint8_t alias, dirty; };
static const struct rso_case rso_cases[] RSO_DATA = {{0, 0}, {7, 0}, {6, 0}, {4, 0}, {7, 2}, {7, 6}};
static const uint8_t rso_visible_cases[] RSO_DATA = {1, 4, 5};
enum {
    RSO_EMPTY_ROWS = 10 * sizeof rso_advance,
    RSO_PHASE_ROWS = RSO_VISIBLE_CASES * RSO_VISIBLE_POINTS,
    RSO_VISIT_ROWS = RSO_EMPTY_ROWS + RSO_VISIBLE_PHASES * RSO_PHASE_ROWS,
    RSO_ROWS = RSO_VISITS * RSO_VISIT_ROWS,
};

struct rso_observer {
    struct dct_clock clock;
    uint32_t tail_pre, tail_close, tail_value, tail_post;
};
struct rso_row {
    struct dti_row dti;
    uint32_t launch, independent;
    uint32_t tail_pre, tail_close, tail_value, tail_post;
};
struct rso_report {
    uint32_t magic, version, complete, flags, stride, visits, visit_rows;
    uint32_t demand, alias, scan, spill, live, code, loop, middle, runway, consumer, tail;
    uint32_t records, record_stride, line, scan_hash;
    struct rso_row rows[RSO_ROWS];
};

_Static_assert(sizeof(struct rso_observer) <= ACCU_cache_triples_live_BYTES &&
               offsetof(struct rso_observer, tail_post) == RSO_TAIL_POST &&
               offsetof(struct rso_row, tail_pre) == 204 && sizeof(struct rso_row) == 220 &&
               offsetof(struct rso_report, rows) == 88 &&
               ACCU_probe_packet_OFFSET + sizeof(struct rso_report) <= ACCU_cache_triples_live_OFFSET,
               "Refill overlap packet and tag observer must be disjoint");

extern const uint32_t rso_image[], rso_end[], rso_loop[], rso_middle[], rso_runway[], rso_last[], rso_consumer[];
#define rso_live (*(struct rso_observer *)ACCU_SCRATCH(cache_triples_live))

static inline void rso_patch_body(uint32_t *image, unsigned last, unsigned consumer,
                                  unsigned advance, bool independent)
{
    const uint32_t load = image[last];
    image[last] = 0;
    image[last - advance] = load;
    /* Move from preloaded f4 instead of the final load's f2. */
    if (independent)
        image[consumer] ^= (0x2 ^ 0x4) << 11;
}

static RSO_CODE void rso_install(uint32_t *code, unsigned advance, bool independent)
{
    uint32_t image[DCT_CODE_BYTES / 4];
    memcpy(image, rso_image, sizeof image);
    rso_patch_body(image, rso_last - rso_image, rso_consumer - rso_image, advance, independent);
    accu_install_code(code, image, sizeof image);
}

static RSO_CODE void rso_sample_window(struct rso_row *r, uint32_t *code, struct rso_observer *live,
                                       uint32_t scan, unsigned masks, unsigned records,
                                       bool mirror_first, unsigned odd_alias, uint32_t horizontal)
{
    uint32_t *const target = (void *)(ACCU_SCRATCH(cop1_cache_window) + DCT_TARGET_OFFSET);
    uint32_t *const alias = target + DCT_ALIAS / sizeof *target;
    struct dti_row *const d = &r->dti;
    struct mix_state state;
    memset(live, 0, sizeof *live);
    dct_seed_layout(target, alias, mirror_first);
    if (!dct_devices_window(&state, scan, d->visible, horizontal)) {
        d->flags = DCT_BAD_SETUP;
        return;
    }
    d->mi_before = state.mi;
    d->ri_before = state.ri;
    typedef unsigned (*worker)(uint32_t *, unsigned, unsigned, struct dct_clock *);
    const struct dct_clock *const c = &live->clock;
    if (((worker)code)(target, masks, 0, &live->clock)) {
        d->flags = DCT_BAD_PHASE;
        return;
    }
    memcpy(d->clock, c, sizeof d->clock);
    for (unsigned i = 0; i < DTI_TAP_TAGS; ++i) {
        const unsigned index = i < DCT_ACTIVE_LINES ? i : DCT_LINES - DTI_TAP_TAGS + i;
        d->tag_before[i] = c->pre_tags[index];
        d->tag_after[i] = c->post_tags[index];
    }
    r->tail_pre = live->tail_pre;
    r->tail_close = live->tail_close;
    r->tail_value = live->tail_value ^ 0x1234;
    r->tail_post = live->tail_post;
    if (!dct_clock_at_launch(c, c->issue - c->opening, r->launch) ||
        r->tail_close == c->issue || r->tail_close - c->issue > 256 ||
        c->ordered - r->tail_close > 256)
        d->flags |= DCT_BAD_PHASE;
    if (!dct_devices_window(&state, scan, d->visible, horizontal) || (d->ri_before ^ state.ri) & ~0x10000u)
        d->flags |= DCT_BAD_SETUP;
    d->mi_after = state.mi;
    d->ri_after = state.ri;
    dti_payload_layout(d, target, alias, c, r->independent, records, DCT_RECORDS, mirror_first, odd_alias);
    d->data_errors += r->tail_value != dct_demand((uintptr_t)target, (DCT_BYTES - DCT_LINE) / 4);
    d->data_errors += c->reserved != dct_float(records - 1, false);
    const uint32_t tail = PhysicalAddr(target) + DCT_BYTES - DCT_LINE;
    const uint32_t tag = (tail >> 4 & 0xffffff00u) | 0xc0;
    d->tag_errors += (r->tail_pre & 0xc0) != 0;
    d->tag_errors += (r->tail_post & 0xffffffc0u) != tag;
    if (d->data_errors)
        d->flags |= DCT_BAD_DATA;
    if (d->tag_errors)
        d->flags |= DCT_BAD_TAG;
}

static inline void rso_sample_layout(struct rso_row *r, uint32_t *code, struct rso_observer *live,
                                     uint32_t scan, unsigned masks, unsigned records,
                                     bool mirror_first, unsigned odd_alias)
{
    rso_sample_window(r, code, live, scan, masks, records, mirror_first, odd_alias, DCT_VI_H);
}

static inline void rso_sample(struct rso_row *r, uint32_t *code, struct rso_observer *live,
                              uint32_t scan, unsigned masks, unsigned records)
{
    rso_sample_layout(r, code, live, scan, masks, records, false, r->dti.alias);
}

static RSO_CODE void rso_measure(struct rso_row *r, const struct rso_report *report, uint32_t *code)
{
    rso_install(code, r->dti.gaps, r->independent);
    const unsigned masks = r->dti.alias | r->dti.dirty << 4 | (r->launch - DCT_LAUNCH) << 16;
    rso_sample(r, code, &rso_live, report->scan, masks, DCT_RECORDS);
}

static RSO_CODE void rso_configure(struct rso_row *r, unsigned visit, unsigned cell)
{
    struct dti_row *const d = &r->dti;
    d->visit = visit;
    r->launch = DCT_LAUNCH;
    if (cell < RSO_EMPTY_ROWS) {
        const unsigned group = cell / sizeof rso_advance;
        d->profile = group < 8 ? group / 2 : group - 4;
        r->independent = group < 8 && (group & 1);
        d->gaps = rso_advance[cell % sizeof rso_advance];
    } else {
        cell -= RSO_EMPTY_ROWS;
        d->visible = true;
        r->launch += RSO_LATE * (cell / RSO_PHASE_ROWS);
        d->profile = rso_visible_cases[cell % RSO_PHASE_ROWS / RSO_VISIBLE_POINTS];
        d->gaps = cell % RSO_VISIBLE_POINTS ? RSO_MAX_ADVANCE : 0;
    }
    d->alias = rso_cases[d->profile].alias;
    d->dirty = rso_cases[d->profile].dirty;
}

static RSO_CODE void rso_score(struct accu_result *result, const struct rso_report *report)
{
    for (unsigned i = 0; i < report->complete; ++i) {
        const struct rso_row *const r = &report->rows[i];
        if (r->dti.alias)
            continue;
        const int32_t nominal = !r->independent && !r->dti.gaps ? 450 : 434;
        accu_timing_check(result, dti_issue(&r->dti), nominal, nominal);
    }
}

static RSO_CODE void refill_spacing_overlap(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct rso_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(fill_end_code);
    uint32_t *const scan = (void *)ACCU_SCRATCH(timed_scanout);
    memset(report, 0, sizeof *report);
    report->magic = RSO_MAGIC;
    report->version = 1;
    report->stride = sizeof(struct rso_row);
    report->visits = RSO_VISITS;
    report->visit_rows = RSO_VISIT_ROWS;
    report->demand = PhysicalAddr(ACCU_SCRATCH(cop1_cache_window) + DCT_TARGET_OFFSET);
    report->alias = report->demand + DCT_ALIAS;
    report->scan = PhysicalAddr(scan);
    report->spill = DCT_SPILL;
    report->live = (uintptr_t)&rso_live;
    report->code = (uintptr_t)code;
    report->loop = (uintptr_t)(code + (rso_loop - rso_image));
    report->middle = (uintptr_t)(code + (rso_middle - rso_image));
    report->runway = (uintptr_t)(code + (rso_runway - rso_image));
    report->consumer = (uintptr_t)(code + (rso_consumer - rso_image));
    report->tail = report->demand + DCT_BYTES - DCT_LINE;
    report->records = DCT_RECORDS;
    report->record_stride = DCT_STRIDE;
    report->line = DCT_BEAM;

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if (sizeof *code * (rso_end - rso_image) != DCT_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        report->flags = DCT_BAD_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < MIX_SCAN_BYTES / 4; ++i)
        scan[i] = i / 1280 & 1 ? 0x52495249 : 0x29492949;
    data_cache_hit_writeback_invalidate(scan, MIX_SCAN_BYTES);
    report->scan_hash = dct_scan_hash(scan);

    for (unsigned visit = 0; visit < RSO_VISITS; ++visit) {
        bool visible = false;
        for (unsigned i = 0; i < RSO_VISIT_ROWS; ++i) {
            struct rso_row *const r = &report->rows[report->complete];
            rso_configure(r, visit, visit ? RSO_VISIT_ROWS - 1 - i : i);
            if (!i || visible != r->dti.visible) {
                visible = r->dti.visible;
                if (!dct_video(visible, report->scan)) {
                    report->flags |= DCT_BAD_SETUP;
                    goto done;
                }
            }
            rso_measure(r, report, code);
            report->flags |= r->dti.flags;
            ++report->complete;
            if (r->dti.flags & (DCT_BAD_SETUP | DCT_BAD_PHASE))
                goto done;
        }
    }
    if (dct_scan_hash(scan) != report->scan_hash)
        report->flags |= DCT_BAD_DATA;

done:
    const size_t bytes = offsetof(struct rso_report, rows) + report->complete * sizeof(struct rso_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(COP1_EDGE_ID, report, bytes);
    accu_exact(result, report->flags, 0);
    if (!report->flags && report->complete == RSO_ROWS)
        rso_score(result, report);
}

#undef rso_live
#undef RSO_DATA
#undef RSO_CODE
