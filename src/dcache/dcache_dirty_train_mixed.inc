enum {
    DPM_SCOPE = 5, DPM_MAGIC = 0x44504d31, /* DPM1 */
    DPM_AGES = 2, DPM_GAPS = 2, DPM_DONORS = 4,
    DPM_CELLS = DPM_AGES * DPM_GAPS * DPM_DONORS, DPM_ROWS = 2 * DPM_CELLS,
};

enum {
    DPM_ACTIVE_SCOPE = 8, DPM_ACTIVE_MAGIC = 0x44504d32, /* DPM2 */
    DPM_EMPTY_V = 0, DPM_CLOSED_H, DPM_VISIBLE_H, DPM_VIDEO_MODES,
    DPM_ACTIVE_CELLS = 2 * DPM_VIDEO_MODES * DPM_AGES * DPM_DONORS,
    DPM_ACTIVE_ROWS = 2 * DPM_ACTIVE_CELLS,
    DPM_VISIBLE = 0x006c02ec, DPM_EARLY_AGE = 768, DPM_LATE_AGE = 1500,
};

struct dpm_fresh {
    uint32_t prior_count, pending, prior_beam, ack, clear_lo, clear_hi, clear_cause;
};

struct dpm_live {
    struct dsv_prefix_live train;
    uint32_t stamps[5], pre_tag[3], post_tag[3];
    struct dpm_fresh fresh;
};

struct dpm_row {
    uint32_t order, gap, donors, flags;
    struct dws_sample sample;
    struct dsv_bank bank;
    uint32_t opening[2], stamps[5], pre_tag[3], post_tag[3];
    uint32_t donor_before[3], donor_after[3], ri_before, ri_after;
    uint32_t payload_errors, donor_errors, donor_words[2], gap_word;
};

struct dpm_header {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, clock_origin;
    uint32_t target, victim, origin, code, first_pc, second_pc, third_pc, initial_vi[VI_REGS];
};

struct dpm_report {
    struct dpm_header header;
    struct dpm_row rows[DPM_ROWS];
};

struct dpm_active_row {
    struct dpm_row sample;
    uint32_t mode, origin, fourth[2], cause_after;
    struct dpm_fresh fresh;
};

struct dpm_active_report {
    struct dpm_header header;
    struct dpm_active_row rows[DPM_ACTIVE_ROWS];
};

_Static_assert(offsetof(struct dpm_live, stamps) == DPM_RETURN &&
               offsetof(struct dpm_live, pre_tag) == DPM_PRE_TAG &&
               offsetof(struct dpm_live, post_tag) == DPM_POST_TAG &&
               offsetof(struct dpm_live, fresh) == DPM_FRESH &&
               sizeof(struct dpm_live) <= ACCU_cache_triples_live_BYTES &&
               DPM_LINES * 16 < 0x800 && DPM_ACTIVE_IMAGE_BYTES * 2 <= ACCU_cache_probe_arena_BYTES &&
               sizeof(struct dpm_report) <= ACCU_cache_triples_live_OFFSET - ACCU_probe_packet_OFFSET,
               "The mixed donor actor uses the DPT1 scratch, arena and same-page prefix");
_Static_assert(offsetof(struct dpm_report, rows) == 116 && sizeof(struct dpm_row) == 256,
               "Mixed donor capture layout");
_Static_assert(offsetof(struct dpm_active_report, rows) == 116 && sizeof(struct dpm_active_row) == 304 &&
               sizeof(struct dpm_active_report) <= ACCU_cache_triples_live_OFFSET - ACCU_probe_packet_OFFSET &&
               LOW_REGION + REGION_BYTES + SCREEN_OFFSET + 320 * 240 * 2 <= ACCU_EXPANSION_FIXTURE_END,
               "Active mixed donor packet and disjoint scan surfaces");

extern const uint32_t dpt_mixed_image[], dpt_mixed_image_first[], dpt_mixed_image_donors[];
extern const uint32_t dpt_mixed_image_gap[], dpt_mixed_image_resume[];
extern const uint32_t dpt_active_image[], dpt_active_image_first[], dpt_active_image_donors[];
extern const uint32_t dpt_active_image_gap[], dpt_active_image_resume[];

static DSV_CODE void dpm_install(uint32_t *code, struct dpm_row *r, bool active)
{
    const unsigned size = active ? DPM_ACTIVE_IMAGE_BYTES : DPM_IMAGE_BYTES;
    const uint32_t *const source = active ? dpt_active_image : dpt_mixed_image;
    const uint32_t *const donors = active ? dpt_active_image_donors : dpt_mixed_image_donors;
    const uint32_t *const gap = active ? dpt_active_image_gap : dpt_mixed_image_gap;
    const uint32_t *const resume = active ? dpt_active_image_resume : dpt_mixed_image_resume;
    uint32_t *const image = code + size / sizeof *code;
    memcpy(image, source, size);
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t *const store = image + (donors - source) + i;
        if (!(r->donors & (1u << i)))
            *store = 0;
        r->donor_words[i] = *store;
    }
    r->gap_word = image[gap - source] = dph_branch(gap, resume - 2 * r->gap);
    accu_install_code(code, image, size);
}

static DSV_CODE void dpm_measure(const struct dpm_header *p, struct dpm_row *r, uint32_t *code,
                                 unsigned age, struct dpm_active_row *active)
{
    const unsigned words = 4 * DPM_LINES;
    uint32_t *const target = (void *)(uintptr_t)(0x80000000u | DPT_TARGET);
    uint32_t *const victim = (void *)(uintptr_t)(0x80000000u | DPT_VICTIM);
    volatile uint32_t *const donor_ram = UncachedAddr(victim);
    volatile struct dpm_live *const live = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    dpm_install(code, r, active != NULL);
    dws_seed(target, words, 0);
    dws_seed(victim, words, 1);

    /* Clean and dirty arms contain identical cached data. Only the
       dirty donors retain the original word in backing at launch. */
    for (unsigned i = 0; i < 3; ++i)
        if (!(r->donors & (1u << i)))
            donor_ram[4 * i + 3] = DWS_VICTIM_VALUE;
    fence();
    for (unsigned i = 0; i < 3; ++i)
        r->donor_before[i] = donor_ram[4 * i + 3];

    live->train.stream.sample.lines = DPM_LINES;
    live->train.stream.sample.age = age;
    live->train.stream.sample.anchor = DWS_ANCHOR_LINE;
    live->train.stream.sample.witness = (uintptr_t)UncachedAddr(victim + words - 1);
    live->train.stream.tail.prefix = DPM_LINES;
    live->train.stream.tail.sink = 0;
    live->train.stream.tail.phase = 0;
    live->train.bank.sync_open = p->clock_origin;
    live->train.gap_entry = 0;

    if (active) {
        vi[3] = DWS_ANCHOR_LINE - 4;
        vi[4] = 0;
        fence();
    }
    struct devices before, after;
    sample_devices(&before);
    r->ri_before = *wvs_ri;
    if (!(r->ri_before & WVS_REFRESH_ENABLED) || !quiet(&before) || ai[2]) {
        r->flags |= BAD_DEVICE;
        return;
    }
    if (((dws_run)code)(target, victim, &live->train.stream.sample)) {
        r->flags |= BAD_EDGE;
        return;
    }

    if (active) {
        active->fresh = live->fresh;
        active->cause_after = C0_CAUSE();
        active->fourth[0] = live->train.stream.tail.next_close;
        active->fourth[1] = live->train.stream.tail.post_close;
    }
    r->sample = live->train.stream.sample;
    r->bank = live->train.bank;
    for (unsigned i = 0; i < 2; ++i)
        r->opening[i] = live->train.stream.tail.pre_stamp[i];
    for (unsigned i = 0; i < 5; ++i)
        r->stamps[i] = live->stamps[i];
    for (unsigned i = 0; i < 3; ++i) {
        r->pre_tag[i] = live->pre_tag[i];
        r->post_tag[i] = live->post_tag[i];
        r->donor_after[i] = donor_ram[4 * i + 3];
    }

    sample_devices(&after);
    r->ri_after = *wvs_ri;
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || ((r->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= BAD_DEVICE;
    const uint32_t horizontal = active && active->mode != DPM_CLOSED_H ? DPM_VISIBLE : 0;
    const uint32_t vertical = active && active->mode != DPM_EMPTY_V ? DSV_PASS : DSV_EMPTY;
    const uint32_t origin = active ? active->origin : p->origin;
    if (vi[9] != horizontal || vi[10] != vertical || vi[1] != origin || vi[2] != 320 || vi[0] != VI_CONTROL)
        r->flags |= BAD_VIDEO;

    const struct dws_sample *const c = &r->sample;
    const uint32_t half = r->opening[1] - r->opening[0];
    const uint32_t phase = (2 * ((c->open - p->clock_origin) % 3) + half - 1) % 6;
    const uint32_t *const bank = r->bank.edge;
    if (c->beam != DWS_ANCHOR_LINE || c->previous + 2 != c->beam ||
        c->edge_hi - c->edge_lo != 3 || c->open - c->edge_hi - age - 7 > 2 ||
        half < 1 || half > 2 || c->open - r->opening[0] != 4 ||
        (c->end_beam != c->beam && c->end_beam != c->previous && (!active || c->end_beam != c->beam + 2)) || c->end_hi - c->end_lo > 128 ||
        ((bank[2] ^ r->ri_before) & ~0x10000u) || bank[1] - bank[0] > 128 ||
        c->open - bank[1] > 24000 || r->bank.next_beam[2] != c->end_beam + 2 ||
        r->bank.next_beam[1] - r->bank.next_beam[0] > 256)
        r->flags |= BAD_EDGE;
    if (phase != DPT_OPEN_PHASE)
        r->flags |= DWS_PHASE_ERROR;

    uint32_t last = c->open;
    for (unsigned i = 0; i < 5; ++i) {
        if (r->stamps[i] - last > DPM_GAP_COUNT + 128 || r->stamps[i] == last)
            r->flags |= BAD_EDGE;
        last = r->stamps[i];
    }
    if (active) {
        const struct dpm_fresh *const f = &active->fresh;
        if (!(f->pending & 0x400u) || (f->clear_cause & 0x400u) || !(active->cause_after & 0x400u) ||
            (f->prior_beam & 0x3feu) != DWS_ANCHOR_LINE - 2 || f->ack - f->prior_count > 128 ||
            f->clear_hi - f->ack > 128 || f->clear_hi - f->clear_lo > 8 ||
            c->edge_lo - f->clear_hi - 2400 > 900 || vi[3] != DWS_ANCHOR_LINE ||
            active->fourth[0] - last > 128 || active->fourth[1] - active->fourth[0] > 128 ||
            active->fourth[0] == last || active->fourth[1] == active->fourth[0])
            r->flags |= BAD_EDGE;
        last = active->fourth[1];
    }
    if (c->close - last - 1 > (active ? 3600 : 2800) || c->close - c->open > (active ? 3800 : 2850))
        r->flags |= BAD_EDGE;

    if (c->pre_errors || c->post_errors)
        r->flags |= DWS_TAG_ERROR;
    /* Index Load Tag reports 0xc0 for either valid state (VR4300 UM
       Figure 5-18). The load-only preparation and backing witnesses
       distinguish the two states independently of the address tag. */
    const uint32_t pre = ((DPT_VICTIM >> 4) & 0x01ffff00u) | 0xc0u;
    const uint32_t post = ((DPT_TARGET >> 4) & 0x01ffff00u) | 0xc0u;
    for (unsigned i = 0; i < 3; ++i) {
        const bool dirty = r->donors & (1u << i);
        if ((r->pre_tag[i] & ~63u) != pre || (r->post_tag[i] & ~63u) != post)
            r->flags |= DWS_TAG_ERROR;
        r->donor_errors += r->donor_before[i] != (dirty ? wvs_seed(1, 4 * i + 3) : DWS_VICTIM_VALUE);
    }
    r->donor_errors += dws_words(donor_ram, -GUARDS, words + GUARDS, words, 1, false);
    r->donor_errors += c->word != DWS_VICTIM_VALUE;
    if (r->donor_errors)
        r->flags |= DWS_EVICTION_ERROR;

    data_cache_hit_writeback_invalidate(target, words * sizeof *target);
    const volatile uint32_t *const target_ram = UncachedAddr(target);
    r->payload_errors = dws_words(target_ram, -GUARDS, words + GUARDS, words, 0, true);
    r->payload_errors += c->prime != wvs_seed(0, 1);
    if (r->payload_errors)
        r->flags |= BAD_DATA;
}

static DSV_CODE void dpm_collect(struct dpm_report *p, uint32_t *code)
{
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned visit = 0; visit < DPM_CELLS; ++visit) {
            const unsigned cell = order ? DPM_CELLS - 1 - visit : visit;
            struct dpm_row *const r = &p->rows[p->header.complete++];
            *r = (struct dpm_row){
                .order = order, .gap = (cell / DPM_DONORS % DPM_GAPS) * DPM_GAP_COUNT,
                .donors = cell % DPM_DONORS,
            };
            dpm_measure(&p->header, r, code, cell < DPM_CELLS / 2 ? DPH_AGE : DPE_LATE_AGE, NULL);
            p->header.flags |= r->flags;
            if (p->header.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DWS_PHASE_ERROR))
                return;
        }
}

/* At stock NTSC geometry consecutive BANK changes are roughly 2979
   Count apart. Carry the entire older bracket forward with an interval
   for each line, then leave room for the refresh service to finish.
   Score the donor prefix only while the interval lies between edges. */
static bool dpm_refresh_clear(const struct dpm_row *r, const uint32_t video[VI_REGS], uint32_t close)
{
    if (video[7] != 3093 || video[8] != 0x0c150c15 ||
        (r->bank.edge[2] & ~0x10000u) != 0x007e3634u ||
        r->opening[1] - r->opening[0] != 1)
        return false;
    const uint32_t open = r->sample.open;
    const uint32_t age_lo = open - r->bank.edge[1], age_hi = open - r->bank.edge[0];
    const uint32_t lines = age_lo / 2979;
    const uint32_t latest_edge = lines * 2981;
    const uint32_t earliest_edge = lines * 2977;
    return age_lo >= latest_edge + 128 &&
           age_hi - earliest_edge + (close - open) < 2850;
}

static void dpm_difference(int32_t active, int32_t control, int32_t want, bool exact)
{
    const unsigned slop = !exact;
    accu_timing_in_range(active - control, want - (int32_t)slop, want + (int32_t)slop);
}

static DSV_CODE void dpm_score(struct dpm_report *p)
{
    for (unsigned i = 0; i < p->header.complete; i += DPM_DONORS) {
        const struct dpm_row *const visit = &p->rows[i];
        /* The reciprocal visit walks the same quartet in reverse. */
        const int offset = visit->order ? DPM_DONORS - 1 : 0;
        const int direction = visit->order ? -1 : 1;
        int32_t second[DPM_DONORS], third[DPM_DONORS];
        bool clear[DPM_DONORS];
        uint32_t lo = 0, hi = UINT32_MAX;
        for (unsigned arm = 0; arm < DPM_DONORS; ++arm) {
            const struct dpm_row *const r = visit + (offset + (int)arm * direction);
            const struct dws_sample *const c = &r->sample;
            const uint32_t low = c->open - c->edge_hi, high = c->open - c->edge_lo;
            lo = low > lo ? low : lo;
            hi = high < hi ? high : hi;

            const unsigned carry = r->gap ? 5 : 12;
            const unsigned second_cost = arm & 1 ? carry : 0;
            const unsigned third_cost = arm & 2 ? 12 : 0;
            const unsigned train = 2206 + r->gap + second_cost + third_cost + (!!(arm & 1) && !r->gap);
            second[arm] = r->stamps[2] - r->stamps[1];
            third[arm] = r->stamps[4] - r->stamps[3];
            clear[arm] = dpm_refresh_clear(r, p->header.initial_vi, r->stamps[4]);
            accu_timing_in_range(r->stamps[0] - c->open, 18, 20);
            accu_timing_in_range(r->stamps[1] - r->stamps[0], r->gap + 3, r->gap + 3);
            accu_timing_in_range(second[arm], 19 + second_cost, 21 + second_cost);
            accu_timing_in_range(third[arm], 19 + third_cost, 21 + third_cost);
            accu_timing_in_range(r->stamps[2] - r->stamps[0], 22 + r->gap + second_cost,
                                 24 + r->gap + second_cost);
            accu_timing_in_range(r->stamps[4] - r->stamps[2], 22 + third_cost, 25 + third_cost);
            accu_timing_in_range(c->close - c->open, train - 4, train + 4);
        }
        if (lo > hi)
            p->header.flags |= DWS_PHASE_ERROR;

        /* Changing the victim for the current SW does not delay that
           return. The preceding replacement accounts for the contrast.
           The 96-Count gap attenuates the first-to-second carry. */
        const int32_t carry = visit->gap ? 5 : 12;
        dpm_difference(second[1], second[0], carry, clear[1] && clear[0]);
        dpm_difference(second[3], second[2], carry, clear[3] && clear[2]);
        dpm_difference(second[2], second[0], 0, clear[2] && clear[0]);
        dpm_difference(second[3], second[1], 0, clear[3] && clear[1]);
        dpm_difference(third[2], third[0], 12, clear[2] && clear[0]);
        dpm_difference(third[3], third[1], 12, clear[3] && clear[1]);
    }
}

static DSV_CODE bool dpm_claim(struct accu_result *result)
{
    if (!accu_probe_claim_ai_video(result))
        return false;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    sas_saved_mask = *sas_mi_mask;
    accu_on_cleanup(sas_restore);
    *sas_mi_mask = 0x555;
    *sas_mi_mask = 0x080;
    fence();
    return true;
}

static DSV_CODE void dpm_test(struct accu_result *result)
{
    if (!dpm_claim(result))
        return;
    struct dpm_report *const report = UncachedAddr(ACCU_SCRATCH(probe_packet));
    struct dpm_header *const p = &report->header;
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    const uint32_t start = TICKS_READ();
    memset(p, 0, sizeof *p);
    p->magic = DPM_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct dpm_row);
    p->expected = DPM_ROWS;
    p->target = DPT_TARGET;
    p->victim = DPT_VICTIM;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->first_pc = p->code + 4 * (dpt_mixed_image_first - dpt_mixed_image);
    p->second_pc = p->code + 4 * (dpt_mixed_image_resume - dpt_mixed_image + 1);
    p->third_pc = p->second_pc + 8 * sizeof *code;
    const uint32_t scan_hash = dws_fill_scanout(screen);
    uint32_t origin;
    if (drain_empty_ai() && accu_probe_quiet_ntsc_video() && accu_rdp_entry_phase(&origin) &&
        configure_vi_at(p->initial_vi, p->origin) && dsv_vertical_window(DSV_EMPTY)) {
        p->clock_origin = origin;
        dpm_collect(report, code);
    } else {
        p->flags |= BAD_DEVICE;
    }
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (dws_scanout_hash(screen) != scan_hash)
        p->flags |= BAD_DATA;
    if (!p->flags)
        dpm_score(report);
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(DPT_ID, report, offsetof(struct dpm_report, rows) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
}

static DSV_CODE void dpm_active_collect(struct dpm_active_report *report, uint32_t *code)
{
    struct dpm_header *const p = &report->header;
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned visit = 0; visit < DPM_ACTIVE_CELLS; ++visit) {
            const unsigned cell = order ? DPM_ACTIVE_CELLS - 1 - visit : visit;
            const unsigned group = cell / (DPM_AGES * DPM_DONORS);
            const unsigned mode = group % DPM_VIDEO_MODES;
            const unsigned scan = p->origin + group / DPM_VIDEO_MODES * REGION_BYTES;
            const unsigned age = cell / DPM_DONORS % DPM_AGES ? DPM_LATE_AGE : DPM_EARLY_AGE;
            if (visit % (DPM_AGES * DPM_DONORS) == 0) {
                if (!wait_line(514)) {
                    p->flags |= BAD_VIDEO;
                    return;
                }
                vi[1] = scan;
                fence();
                if (!dsv_vertical_window(mode == DPM_EMPTY_V ? DSV_EMPTY : DSV_PASS)) {
                    p->flags |= BAD_VIDEO;
                    return;
                }
                vi[9] = mode == DPM_CLOSED_H ? 0 : DPM_VISIBLE;
                fence();
            }
            struct dpm_active_row *const r = &report->rows[p->complete++];
            *r = (struct dpm_active_row){
                .sample = {.order = order, .donors = cell % DPM_DONORS}, .mode = mode, .origin = scan,
            };
            dpm_measure(p, &r->sample, code, age, r);
            p->flags |= r->sample.flags;
            if (p->flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DWS_PHASE_ERROR))
                return;
        }
}

static DSV_CODE void dpm_active_score(struct dpm_active_report *report)
{
    struct dpm_header *const p = &report->header;
    for (unsigned i = 0; i < p->complete; i += DPM_DONORS) {
        const struct dpm_active_row *const group = &report->rows[i];
        /* An open H window can admit a moving sequence of fetches.
           Keep those apertures diagnostic. With H closed, a pending
           V fetch can still turn the row in the shared bank. */
        if (group->mode == DPM_VISIBLE_H)
            continue;
        const bool turned = group->mode == DPM_CLOSED_H && group->origin == p->origin;
        uint32_t lo = 0, hi = UINT32_MAX;
        for (unsigned arm = 0; arm < DPM_DONORS; ++arm) {
            const struct dpm_active_row *const row = group + arm;
            const struct dpm_row *const r = &row->sample;
            const uint32_t low = r->sample.open - r->sample.edge_hi;
            const uint32_t high = r->sample.open - r->sample.edge_lo;
            lo = low > lo ? low : lo;
            hi = high < hi ? high : hi;
            if (!dpm_refresh_clear(r, p->initial_vi, row->fourth[1])) {
                p->flags |= BAD_EDGE;
                continue;
            }
            const bool first_dirty = r->donors & 1, second_dirty = r->donors & 2;
            const unsigned first = turned ? 23 : 19;
            const unsigned second = first_dirty ? 32 : 20 - turned;
            const unsigned third = 20 + 12 * second_dirty - (turned && first_dirty);
            const unsigned fourth = 19 + (turned && first_dirty);
            const unsigned later = 42 + 12 * second_dirty;
            accu_timing_in_range(r->stamps[0] - r->sample.open, first, first);
            accu_timing_in_range(r->stamps[2] - r->stamps[1], second, second);
            accu_timing_in_range(r->stamps[4] - r->stamps[3], third, third);
            accu_timing_in_range(row->fourth[1] - row->fourth[0], fourth, fourth);
            /* The one-Count shift between returns three and four in
               the turned row cancels in their common enclosure. */
            accu_timing_in_range(row->fourth[1] - r->stamps[3], later, later);
        }
        if (lo > hi)
            p->flags |= DWS_PHASE_ERROR;
    }
}

static DSV_CODE void dpm_active_test(struct accu_result *result)
{
    if (!dpm_claim(result))
        return;
    struct dpm_active_report *const report = UncachedAddr(ACCU_SCRATCH(probe_packet));
    struct dpm_header *const p = &report->header;
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const same = &regions[0].words[SCREEN_OFFSET / 4];
    uint32_t *const other = &regions[1].words[SCREEN_OFFSET / 4];
    const uint32_t start = TICKS_READ();
    *p = (struct dpm_header){
        .magic = DPM_ACTIVE_MAGIC, .version = 2, .stride = sizeof *report->rows, .expected = DPM_ACTIVE_ROWS,
        .target = DPT_TARGET, .victim = DPT_VICTIM, .origin = PhysicalAddr(same), .code = (uintptr_t)code,
        .first_pc = (uintptr_t)code + 4 * (dpt_active_image_first - dpt_active_image),
        .second_pc = (uintptr_t)code + 4 * (dpt_active_image_resume - dpt_active_image + 1),
        .third_pc = (uintptr_t)code + 4 * (dpt_active_image_resume - dpt_active_image + 9),
    };
    const uint32_t same_hash = dws_fill_scanout(same), other_hash = dws_fill_scanout(other);
    uint32_t origin;
    if (drain_empty_ai() && accu_probe_quiet_ntsc_video() && accu_rdp_entry_phase(&origin) &&
        configure_vi_at(p->initial_vi, p->origin)) {
        p->clock_origin = origin;
        dpm_active_collect(report, code);
    } else {
        p->flags |= BAD_DEVICE;
    }
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (dws_scanout_hash(same) != same_hash || dws_scanout_hash(other) != other_hash)
        p->flags |= BAD_DATA;
    if (!p->flags)
        dpm_active_score(report);
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(DPT_ID, report, offsetof(struct dpm_active_report, rows) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
}
