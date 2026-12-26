#define DTI_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.100.triple_issue")))
#define DTI_DATA __attribute__((section(".rodata.accu64.after_scopes.final.100.triple_issue")))

enum {
    DTI_MAGIC = 0x44544931, /* DTI1 */
    DTI_GAP_LW_SW = 1, DTI_GAP_SW_LW = 2, DTI_GAP_FP = 4, DTI_GAPS = 7,
    DTI_VISITS = 2, DTI_ORDERS = 2, DTI_VIDEO = 2,
};

struct dti_case { uint8_t alias, invalid, dirty, gaps; };

/* Masks here name first, middle and last in issue order. The runner
 * receives the corresponding physical line masks for this direction. */
#define DTI_SPACING(alias, invalid) \
    {alias, invalid, 0, 0}, {alias, invalid, 0, DTI_GAP_LW_SW}, \
    {alias, invalid, 0, DTI_GAP_SW_LW}, {alias, invalid, 0, DTI_GAP_FP}, \
    {alias, invalid, 0, DTI_GAPS}

static const struct dti_case dti_cases[] DTI_DATA = {
    DTI_SPACING(0, 0),
    DTI_SPACING(7, 0),
    DTI_SPACING(0, 7),
    {1, 0, 0, 0}, {1, 0, 0, DTI_GAP_LW_SW},
    {4, 0, 0, 0}, {4, 0, 0, DTI_GAP_FP},
    {7, 0, 1, 0}, {7, 0, 2, 0}, {7, 0, 4, 0}, {7, 0, 7, 0},
};
#undef DTI_SPACING

enum {
    DTI_CASES = sizeof dti_cases / sizeof *dti_cases,
    DTI_ROWS = DTI_VISITS * DTI_VIDEO * DTI_ORDERS * DTI_CASES,
    DTI_TAP_TAGS = 2 * DCT_ACTIVE_LINES,
};

struct dti_row {
    uint32_t visit, visible, descending, profile, gaps, alias, invalid, dirty, flags;
    uint32_t ri_before, ri_after, mi_before, mi_after;
    uint32_t backing_hash, demand_hash, data_errors, tag_errors;
    uint32_t clock[DCT_PRE_TAGS / 4];
    uint32_t tag_before[DTI_TAP_TAGS], tag_after[DTI_TAP_TAGS];
};

struct dti_report {
    uint32_t magic, version, complete, flags, stride, cases;
    uint32_t demand, alias, scan, spill, live, code, loop, middle, last, consumer;
    uint32_t record_count, record_stride, line, launch, scan_hash;
    struct dti_row row[DTI_ROWS];
};

_Static_assert(sizeof(struct dti_row) == 196 && offsetof(struct dti_report, row) == 84 &&
               ACCU_probe_packet_OFFSET + sizeof(struct dti_report) <= ACCU_cache_triples_live_OFFSET,
               "Triple issue packet ends before the live DCT1 observer");

extern const uint32_t dti_image[], dti_end[], dti_loop[], dti_middle[], dti_last[], dti_late_gap[];

static inline unsigned dti_lines(unsigned mask, bool descending)
{
    return descending ? ((mask & 1) << 2) | (mask & 2) | ((mask & 4) >> 2) : mask;
}

static inline __attribute__((always_inline)) void dti_patch(uint32_t *image, unsigned gaps)
{
    uint32_t *const early = image + (dti_loop - dti_image);
    const uint32_t store = early[1], reload = early[2];
    const unsigned before_store = !!(gaps & DTI_GAP_LW_SW);
    const unsigned before_reload = !!(gaps & DTI_GAP_SW_LW);
    for (unsigned i = 1; i <= 4; ++i)
        early[i] = 0;
    early[1 + before_store] = store;
    early[2 + before_store + before_reload] = reload;

    /* The last MFC1 and its dependent ADDU keep their original issue PCs
       in both late variants. The LWC1 moves inside one instruction line. */
    if (gaps & DTI_GAP_FP) {
        image[dti_late_gap - dti_image] = image[dti_last - dti_image];
        image[dti_last - dti_image] = 0;
    }
}

static DTI_CODE void dti_install(uint32_t *code, unsigned gaps)
{
    uint32_t image[DCT_CODE_BYTES / 4];
    memcpy(image, dti_image, sizeof image);
    dti_patch(image, gaps);
    accu_install_code(code, image, sizeof image);
}

static DTI_CODE void dti_payload_layout(struct dti_row *r, const uint32_t *target, const uint32_t *alias,
                                        const struct dct_clock *c, bool independent, unsigned records,
                                        unsigned tagged_records, bool mirror_first, unsigned odd_alias)
{
    const uint32_t base = (uintptr_t)target;
    const volatile uint32_t *const ram = UncachedAddr(target);
    const volatile uint32_t *const backing = UncachedAddr(alias);
    uint32_t links = 0, middles = 0, ends = 0;
    for (unsigned g = 0; g < tagged_records; ++g) {
        if (g < records) {
            links += base + g * DCT_STRIDE + (r->descending ? 2 * DCT_LINE : 0);
            middles += dct_float(g, true);
            ends += dct_float(g, false);
        }
        for (unsigned l = 0; l < DCT_ACTIVE_LINES; ++l) {
            const unsigned bit = 1u << l;
            const unsigned index = g * DCT_ACTIVE_LINES + l;
            const uint32_t phys = PhysicalAddr(target) + g * DCT_STRIDE + l * DCT_LINE;
            const unsigned aliases = g & 1 ? odd_alias : r->alias;
            const uint32_t before = phys + (aliases & bit ? DCT_ALIAS : 0);
            const uint32_t pre = c->pre_tags[index], post = c->post_tags[index];
            r->tag_errors += (r->invalid & bit) ? (pre & 0xc0) != 0 :
                             (pre & 0xffffffc0u) != (((before >> 4) & 0xffffff00u) | 0xc0);
            const uint32_t after = g < records ? phys : before;
            r->tag_errors += (post & 0xffffffc0u) != (((after >> 4) & 0xffffff00u) | 0xc0);
        }
    }
    uint32_t hd = 2166136261u, hv = 2166136261u;
    for (unsigned i = 0; i < DCT_BYTES / 4; ++i) {
        const unsigned line = (4 * i % DCT_STRIDE) / DCT_LINE;
        const bool written = i < records * DCT_STRIDE / 4 && i % 4 == 0 && (r->dirty & (1u << line));
        const uint32_t x = ram[i], y = backing[i];
        r->data_errors += x != dct_demand_word(base, i, mirror_first);
        r->data_errors += y != (dct_victim(i) ^ (written ? 0xffffu : 0));
        hd = dct_hash_word(hd, x);
        hv = dct_hash_word(hv, y);
    }
    r->demand_hash = hd;
    r->backing_hash = hv;
    r->data_errors += ram[-1] != DCT_GUARD || backing[-1] != DCT_GUARD ||
                      ram[DCT_BYTES / 4] != ~DCT_GUARD || backing[DCT_BYTES / 4] != ~DCT_GUARD;
    r->data_errors += c->link_sum != links || c->spill_sum != links ||
                      c->mid_sum != middles || c->end_sum != (independent ? 0 : ends) || c->fcsr ||
                      c->next != base + records * DCT_STRIDE + (r->descending ? 2 * DCT_LINE : 0);
    if (r->data_errors)
        r->flags |= DCT_BAD_DATA;
    if (r->tag_errors)
        r->flags |= DCT_BAD_TAG;
}

static inline void dti_payload(struct dti_row *r, const uint32_t *target, const uint32_t *alias,
                               const struct dct_clock *c, bool independent, unsigned records)
{
    dti_payload_layout(r, target, alias, c, independent, records, DCT_RECORDS, false, r->alias);
}

static DTI_CODE void dti_measure(struct dti_row *r, const struct dti_report *report, uint32_t *code)
{
    uint32_t *const target = (void *)(uintptr_t)(report->demand | 0x80000000u);
    uint32_t *const alias = (void *)(uintptr_t)(report->alias | 0x80000000u);
    struct mix_state state;
    memset(&dct_live, 0, sizeof dct_live);
    dti_install(code, r->gaps);
    dct_seed(target, alias);
    if (!dct_devices(&state, report->scan, r->visible)) {
        r->flags = DCT_BAD_SETUP;
        return;
    }
    r->mi_before = state.mi;
    r->ri_before = state.ri;
    const unsigned masks = r->alias | r->dirty << 4 | r->invalid << 8;
    typedef unsigned (*worker)(uint32_t *, unsigned, unsigned, struct dct_clock *);
    if (((worker)code)(target, masks, r->descending ? 2 * DCT_LINE : 0, &dct_live)) {
        r->flags = DCT_BAD_PHASE;
        return;
    }

    const struct dct_clock *const c = &dct_live;
    memcpy(r->clock, c, sizeof r->clock);
    for (unsigned i = 0; i < DTI_TAP_TAGS; ++i) {
        const unsigned tag_index = i < DCT_ACTIVE_LINES ? i : DCT_LINES - DTI_TAP_TAGS + i;
        r->tag_before[i] = c->pre_tags[tag_index];
        r->tag_after[i] = c->post_tags[tag_index];
    }
    if (!dct_clock_valid(c, c->issue - c->opening))
        r->flags |= DCT_BAD_PHASE;
    if (!dct_devices(&state, report->scan, r->visible) || (r->ri_before ^ state.ri) & ~0x10000u)
        r->flags |= DCT_BAD_SETUP;
    r->mi_after = state.mi;
    r->ri_after = state.ri;
    dti_payload(r, target, alias, c, false, DCT_RECORDS);
}

static inline uint32_t dti_issue(const struct dti_row *r)
{
    return r->clock[DCT_OPEN / 4 + 1] - r->clock[DCT_OPEN / 4];
}

static DTI_CODE void dti_score(struct accu_result *result, const struct dti_report *report)
{
    /* The first five profiles are the resident adjacent, single-edge and
       combined-gap controls. Live refresh and scanout remain in the raw
       replacement observations, with separate tag and backing checks. */
    static const int32_t difference[] DTI_DATA = {0, 0, -16, -16, -32};
    for (unsigned i = 0; i < report->complete; i += DTI_CASES) {
        const bool reverse = report->row[i].visit & 1;
        const unsigned first = i + (reverse ? DTI_CASES - 1 : 0);
        const int32_t adjacent = dti_issue(&report->row[first]);
        accu_timing_check(result, adjacent, 338, 338);
        for (unsigned slot = 1; slot < sizeof difference / sizeof *difference; ++slot) {
            const unsigned index = reverse ? first - slot : first + slot;
            const int32_t paired = (int32_t)dti_issue(&report->row[index]) - adjacent;
            accu_timing_check(result, paired, difference[slot], difference[slot]);
        }
    }
}

static DTI_CODE void triple_issue_writeback(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct dti_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(fill_end_code);
    uint32_t *const scan = (void *)ACCU_SCRATCH(timed_scanout);
    memset(report, 0, sizeof *report);
    report->magic = DTI_MAGIC;
    report->version = 1;
    report->stride = sizeof(struct dti_row);
    report->cases = DTI_CASES;
    report->demand = PhysicalAddr(ACCU_SCRATCH(cop1_cache_window) + DCT_TARGET_OFFSET);
    report->alias = report->demand + DCT_ALIAS;
    report->scan = PhysicalAddr(scan);
    report->spill = DCT_SPILL;
    report->live = (uintptr_t)&dct_live;
    report->code = (uintptr_t)code;
    report->loop = (uintptr_t)(code + (dti_loop - dti_image));
    report->middle = (uintptr_t)(code + (dti_middle - dti_image));
    report->last = (uintptr_t)(code + (dti_last - dti_image));
    report->consumer = report->last + 4;
    report->record_count = DCT_RECORDS;
    report->record_stride = DCT_STRIDE;
    report->line = DCT_BEAM;
    report->launch = DCT_LAUNCH;

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if (sizeof *code * (dti_end - dti_image) != DCT_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        report->flags = DCT_BAD_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < MIX_SCAN_BYTES / 4; ++i)
        scan[i] = i / 1280 & 1 ? 0x52495249 : 0x29492949;
    data_cache_hit_writeback_invalidate(scan, MIX_SCAN_BYTES);
    report->scan_hash = dct_scan_hash(scan);

    for (unsigned visit = 0; visit < DTI_VISITS; ++visit) {
        for (unsigned video = 0; video < DTI_VIDEO; ++video) {
            const bool visible = video ^ visit;
            if (!dct_video(visible, report->scan)) {
                report->flags |= DCT_BAD_SETUP;
                goto done;
            }
            for (unsigned order = 0; order < DTI_ORDERS; ++order) {
                const bool descending = order ^ visit;
                uint32_t lower = 0, upper = UINT32_MAX;
                for (unsigned i = 0; i < DTI_CASES; ++i) {
                    const unsigned profile = visit ? DTI_CASES - 1 - i : i;
                    const struct dti_case *const arm = &dti_cases[profile];
                    struct dti_row *const r = &report->row[report->complete];
                    r->visit = visit;
                    r->visible = visible;
                    r->descending = descending;
                    r->profile = profile;
                    r->gaps = arm->gaps;
                    r->alias = dti_lines(arm->alias, descending);
                    r->invalid = dti_lines(arm->invalid, descending);
                    r->dirty = dti_lines(arm->dirty, descending);
                    dti_measure(r, report, code);
                    report->flags |= r->flags;
                    ++report->complete;
                    if (r->flags & (DCT_BAD_SETUP | DCT_BAD_PHASE))
                        goto done;
                    const uint32_t lo = dct_live.opening - dct_live.edge_hi;
                    const uint32_t hi = dct_live.opening - dct_live.edge_lo;
                    if (lo > lower)
                        lower = lo;
                    if (hi < upper)
                        upper = hi;
                }
                if (lower > upper)
                    report->flags |= DCT_BAD_PHASE;
            }
        }
    }
    if (dct_scan_hash(scan) != report->scan_hash)
        report->flags |= DCT_BAD_DATA;

done:
    const size_t bytes = offsetof(struct dti_report, row) + report->complete * sizeof(struct dti_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(COP1_EDGE_ID, report, bytes);
    accu_exact(result, report->flags, 0);
    if (!report->flags && report->complete == DTI_ROWS)
        dti_score(result, report);
}

#undef DTI_CODE
#undef DTI_DATA
