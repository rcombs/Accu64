enum {
    DPM_SCOPE = 5, DPM_MAGIC = 0x44504d31, /* DPM1 */
    DPM_AGES = 2, DPM_GAPS = 2, DPM_DONORS = 4,
    DPM_CELLS = DPM_AGES * DPM_GAPS * DPM_DONORS, DPM_ROWS = 2 * DPM_CELLS,
};

struct dpm_live {
    struct dsv_prefix_live train;
    uint32_t stamps[5], pre_tag[3], post_tag[3];
};

struct dpm_row {
    uint32_t order, gap, donors, flags;
    struct dws_sample sample;
    struct dsv_bank bank;
    uint32_t opening[2], stamps[5], pre_tag[3], post_tag[3];
    uint32_t donor_before[3], donor_after[3], ri_before, ri_after;
    uint32_t payload_errors, donor_errors, donor_words[2], gap_word;
};

struct dpm_report {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, clock_origin;
    uint32_t target, victim, origin, code, first_pc, second_pc, third_pc, initial_vi[VI_REGS];
    struct dpm_row rows[DPM_ROWS];
};

_Static_assert(offsetof(struct dpm_live, stamps) == DPM_RETURN &&
               offsetof(struct dpm_live, pre_tag) == DPM_PRE_TAG &&
               offsetof(struct dpm_live, post_tag) == DPM_POST_TAG &&
               sizeof(struct dpm_live) <= ACCU_cache_triples_live_BYTES &&
               DPM_LINES * 16 < 0x800 && DPM_IMAGE_BYTES * 2 <= ACCU_cache_probe_arena_BYTES &&
               sizeof(struct dpm_report) <= ACCU_cache_triples_live_OFFSET - ACCU_probe_packet_OFFSET,
               "The mixed donor actor uses the DPT1 scratch, arena and same-page prefix");
_Static_assert(offsetof(struct dpm_report, rows) == 116 && sizeof(struct dpm_row) == 256,
               "Mixed donor capture layout");

extern const uint32_t dpt_mixed_image[], dpt_mixed_first[], dpt_mixed_donors[];
extern const uint32_t dpt_mixed_gap[], dpt_mixed_resume[];

static DSV_CODE void dpm_install(uint32_t *code, struct dpm_row *r)
{
    uint32_t *const image = code + DPM_IMAGE_BYTES / sizeof *code;
    memcpy(image, dpt_mixed_image, DPM_IMAGE_BYTES);
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t *const store = image + (dpt_mixed_donors - dpt_mixed_image) + i;
        if (!(r->donors & (1u << i)))
            *store = 0;
        r->donor_words[i] = *store;
    }
    uint32_t *const gap = image + (dpt_mixed_gap - dpt_mixed_image);
    *gap = dph_branch(dpt_mixed_gap, dpt_mixed_resume - 2 * r->gap);
    r->gap_word = *gap;
    accu_install_code(code, image, DPM_IMAGE_BYTES);
}

static DSV_CODE void dpm_measure(struct dpm_report *p, struct dpm_row *r, uint32_t *code, unsigned age)
{
    const unsigned words = 4 * DPM_LINES;
    uint32_t *const target = (void *)(uintptr_t)(0x80000000u | DPT_TARGET);
    uint32_t *const victim = (void *)(uintptr_t)(0x80000000u | DPT_VICTIM);
    volatile uint32_t *const donor_ram = UncachedAddr(victim);
    volatile struct dpm_live *const live = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    dpm_install(code, r);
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
    if (vi[9] || vi[10] != DSV_EMPTY || vi[1] != p->origin || vi[2] != 320 || vi[0] != VI_CONTROL)
        r->flags |= BAD_VIDEO;

    const struct dws_sample *const c = &r->sample;
    const uint32_t half = r->opening[1] - r->opening[0];
    const uint32_t phase = (2 * ((c->open - p->clock_origin) % 3) + half - 1) % 6;
    const uint32_t *const bank = r->bank.edge;
    if (c->beam != DWS_ANCHOR_LINE || c->previous + 2 != c->beam ||
        c->edge_hi - c->edge_lo != 3 || c->open - c->edge_hi - age - 7 > 2 ||
        half < 1 || half > 2 || c->open - r->opening[0] != 4 ||
        (c->end_beam != c->beam && c->end_beam != c->previous) || c->end_hi - c->end_lo > 128 ||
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
    if (c->close - last - 1 > 2800 || c->close - c->open > 2850)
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
            struct dpm_row *const r = &p->rows[p->complete++];
            *r = (struct dpm_row){
                .order = order, .gap = (cell / DPM_DONORS % DPM_GAPS) * DPM_GAP_COUNT,
                .donors = cell % DPM_DONORS,
            };
            dpm_measure(p, r, code, cell < DPM_CELLS / 2 ? DPH_AGE : DPE_LATE_AGE);
            p->flags |= r->flags;
            if (p->flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DWS_PHASE_ERROR))
                return;
        }
}

static DSV_CODE void dpm_score(struct dpm_report *p)
{
    for (unsigned i = 0; i < p->complete; i += DPM_DONORS) {
        const struct dpm_row *const visit = &p->rows[i];
        /* The reciprocal visit walks the same quartet in reverse. */
        const int offset = visit->order ? DPM_DONORS - 1 : 0;
        const int direction = visit->order ? -1 : 1;
        int32_t second[DPM_DONORS], third[DPM_DONORS];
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
            p->flags |= DWS_PHASE_ERROR;

        /* Changing the victim for the current SW does not delay that
           return. The preceding replacement accounts for the contrast.
           The 96-Count gap attenuates the first-to-second carry. */
        const int32_t carry = visit->gap ? 5 : 12;
        accu_timing_in_range(second[1] - second[0], carry - 1, carry + 1);
        accu_timing_in_range(second[3] - second[2], carry - 1, carry + 1);
        accu_timing_in_range(second[2] - second[0], -1, 1);
        accu_timing_in_range(second[3] - second[1], -1, 1);
        accu_timing_in_range(third[2] - third[0], 11, 13);
        accu_timing_in_range(third[3] - third[1], 11, 13);
    }
}

static DSV_CODE void dpm_test(struct accu_result *result)
{
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    sas_saved_mask = *sas_mi_mask;
    accu_on_cleanup(sas_restore);
    *sas_mi_mask = 0x555;
    *sas_mi_mask = 0x080;
    fence();

    struct dpm_report *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    const uint32_t start = TICKS_READ();
    memset(p, 0, offsetof(struct dpm_report, rows));
    p->magic = DPM_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct dpm_row);
    p->expected = DPM_ROWS;
    p->target = DPT_TARGET;
    p->victim = DPT_VICTIM;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->first_pc = p->code + 4 * (dpt_mixed_first - dpt_mixed_image);
    p->second_pc = p->code + 4 * (dpt_mixed_resume - dpt_mixed_image + 1);
    p->third_pc = p->second_pc + 8 * sizeof *code;
    const uint32_t scan_hash = dws_fill_scanout(screen);
    uint32_t origin;
    if (drain_empty_ai() && accu_probe_quiet_ntsc_video() && accu_rdp_entry_phase(&origin) &&
        configure_vi_at(p->initial_vi, p->origin) && dsv_vertical_window(DSV_EMPTY)) {
        p->clock_origin = origin;
        dpm_collect(p, code);
    } else {
        p->flags |= BAD_DEVICE;
    }
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (dws_scanout_hash(screen) != scan_hash)
        p->flags |= BAD_DATA;
    if (!p->flags)
        dpm_score(p);
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(DPT_ID, p, offsetof(struct dpm_report, rows) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
}
