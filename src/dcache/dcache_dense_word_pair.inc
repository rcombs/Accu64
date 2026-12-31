enum {
    DCP_MAGIC = 0x44435031, /* DCP1 */
    DCP_FORWARD = 7, DCP_REVERSE = 8,
    DCP_PHASES = 6, DCP_TRANSLATIONS = 2,
    DCP_CELLS = DCP_PHASES * DCP_TRANSLATIONS + 2,
    DCP_ROWS = DCP_CELLS * 2 * 2,
    DCP_LATE_TURNS = 1690, DCP_TRANSLATION_TURNS = 128,
};

extern const uint32_t dcp_image[], dcp_loop[], dcp_image_pad_end[];

struct dcp_live {
    struct dcf_live fine;
    uint32_t turns;
    struct { uint32_t lo, hi, old_word, word; } bank;
};

struct dcp_report {
    uint32_t magic, version, complete, expected, flags, stride, parameter;
    uint32_t target, victim, scan, code, first_pc, dpc_origin, refresh, scan_hash;
    uint32_t vi[VI_REGS];
    struct dcf_row rows[DCP_ROWS];
};

struct dcp_band {
    uint32_t span_min[2], span_max[2];
    int16_t shift_min, shift_max;
    uint16_t end_beam[2];
};

/* Add the NOP offset back to each closed span before comparing the
   absolute closes. The two density visits can see different delivery
   slots within the six-clock Cause bracket. Include that uncertainty
   around the qualified close and shift apertures. */
static const struct dcp_band dcp_bands[] DWS_DATA = {
    {{73550, 73588}, {73569, 73608}, 28, 49, {216, 218}},
    {{73448, 73555}, {73467, 73576}, 98, 119, {216, 218}},
    {{36813, 36852}, {36831, 36870}, 28, 49, {204, 206}},
    {{83610, 83550}, {83625, 83568}, -69, -51, {220, 220}},
};

_Static_assert(sizeof(struct dcp_live) == DCP_WORK_BYTES &&
               offsetof(struct dcp_live, turns) == DCP_DELAY &&
               offsetof(struct dcp_live, bank) == DCP_BANK_LO &&
               offsetof(struct dcp_live, bank.word) == DCP_BANK_NEW &&
               offsetof(struct dcp_report, rows) == 116 &&
               2 * DCP_IMAGE_BYTES <= DCF_LIVE_OFFSET &&
               DCF_LIVE_OFFSET + DCP_WORK_BYTES <= ACCU_cache_probe_arena_BYTES &&
               sizeof(struct dcp_report) <= ACCU_probe_packet_BYTES - 64,
               "DCP1 fixed image, trace and wire layouts");

static DWS_CODE void dcp_measure(const struct dcp_report *p, struct dcf_row *r,
                                 unsigned lines, unsigned offset, unsigned late, unsigned translated)
{
    uint32_t *const code = (void *)p->code;
    uint32_t *const image = code + DCP_IMAGE_BYTES / sizeof *code;
    uint32_t *const target = &regions[0].words[DWS_TARGET_OFFSET / 4];
    uint32_t *const victim = &regions[0].words[DWS_VICTIM_OFFSET / 4];
    volatile struct dcp_live *const live = UncachedAddr((uint8_t *)code + DCF_LIVE_OFFSET);
    const unsigned words = 4 * lines, original = DWS_CACHE_BYTES / 4;
    const unsigned turns = DCP_LATE_TURNS * late + DCP_TRANSLATION_TURNS * translated;
    /* The alternate image adds a two-clock branch and a three-clock
       counted turn. The NOP runway completes ages 48 and 5120. */
    const unsigned nop_pad = 24 + 2 * late + offset;
    r->pad = 2 + 3 * turns + nop_pad;
    memcpy(image, dcp_image, DCP_IMAGE_BYTES);
    if (!r->store.dense)
        dws_sparse_slots(image + (dcp_loop - dcp_image));
    accu_install_code(code, image, DCP_IMAGE_BYTES);
    dws_seed(target, words, 0);
    dws_seed(victim, original, 1);
    const uint32_t *const witness = lines == DWS_LONG_LINES ? target + original - 4 : victim + original - 1;
    *live = (struct dcp_live){
        .fine = {
            .sample = {.lines = lines, .age = (22 + r->pad) / 2, .anchor = DCF_ANCHOR,
                       .witness = (uintptr_t)UncachedAddr(witness)},
            .clock = {.origin = p->dpc_origin,
                      .jump = (uintptr_t)code + 4 * (dcp_image_pad_end - dcp_image - nop_pad)},
        },
        .turns = turns,
    };

    /* Clear the preceding field's interrupt before the worker warms
       and dirties its victims. The copied worker arms only after the
       preceding line's BANK survey. */
    if (!wait_line(160)) {
        r->store.flags |= BAD_VIDEO;
        return;
    }
    vi[4] = 0;
    fence();
    struct devices before, after;
    sample_devices(&before);
    r->store.mi_before = before.mi;
    r->store.h_start = vi[9];
    if (!quiet(&before) || ai[2] || (before.mi & DCF_MI_VI) || *dcf_mi_mask != DCF_MI_VI) {
        r->store.flags |= BAD_DEVICE;
        return;
    }

    const unsigned failed = ((dws_run)code)(target, victim, &live->fine.sample);
    r->clock = live->fine.clock;
    r->store.sample = live->fine.sample;
    r->bank = (struct dcf_ri){live->bank.lo, live->bank.hi, live->bank.word};
    r->old_bank = live->bank.old_word;
    if (failed) {
        r->store.flags |= BAD_EDGE;
        return;
    }
    sample_devices(&after);
    r->store.mi_after = after.mi;
    r->store.ri_before = r->clock.before.word;
    r->store.ri_after = r->clock.after.word;
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || (before.mi | DCF_MI_VI) != after.mi)
        r->store.flags |= BAD_DEVICE;
    if (r->store.h_start != gate[r->store.visible] || vi[9] != r->store.h_start || vi[1] != p->scan ||
        vi[0] != VI_CONTROL || vi[2] != 320 || vi[3] != DCF_ANCHOR ||
        vi[10] != 0x002501ff || vi[12] != 512 || vi[13] != 1024)
        r->store.flags |= BAD_VIDEO;
    dcf_stamps(r, p->dpc_origin, p->refresh);
    /* Visible scanout can delay the observed BANK transition by lines.
       Keep that edge as a witness when present. The closed pairs need
       a recent edge to compare their refresh ages. */
    const bool bank_present = (r->old_bank | r->bank.word) != 0;
    if (r->clock.arm_beam != DCF_ANCHOR - 2 || (!bank_present && !r->store.visible) ||
        (bank_present && ((r->old_bank ^ r->bank.word) != DCF_BANK ||
                          ((r->bank.word ^ p->refresh) & ~(uint32_t)DCF_BANK) ||
                          r->bank.hi - r->bank.lo > 128 ||
                          r->clock.before.lo - r->bank.hi > (r->store.visible ? 9000u : 5600u))))
        r->store.flags |= DCF_BAD_BANK;
    dws_check_payload(&r->store, target, victim, words, original);
}

static DWS_CODE const struct dcf_row *dcp_arm(const struct dcp_report *p, unsigned cell, unsigned arm)
{
    const unsigned ordinal = cell * 4 + arm;
    return &p->rows[p->parameter == DCP_REVERSE ? DCP_ROWS - 1 - ordinal : ordinal];
}

static DWS_CODE bool dcp_matched(const struct dcf_row *a, const struct dcf_row *b)
{
    /* The launches share the checked Count phase and VI age. Their
       independently surveyed BANK age intervals must also intersect.
       BANK polarity is retained as a witness across reciprocal orders. */
    const uint32_t a_open = a->store.sample.open, b_open = b->store.sample.open;
    return a_open - a->bank.hi <= b_open - b->bank.lo && b_open - b->bank.hi <= a_open - a->bank.lo;
}

static DWS_CODE void dcp_score(struct accu_result *result, struct dcp_report *p)
{
    if (!p->flags)
        for (unsigned cell = 0; cell < DCP_CELLS - 1; ++cell)
            for (unsigned early_late = 0; early_late < 2; ++early_late)
                if (!dcp_matched(dcp_arm(p, cell, 2 * early_late), dcp_arm(p, cell, 2 * early_late + 1)))
                    p->flags |= DWS_PHASE_ERROR;
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;

    for (unsigned cell = 0; cell < DCP_CELLS; ++cell) {
        const struct dcp_band *const band = &dcp_bands[cell / DCP_PHASES + (cell == DCP_CELLS - 1)];
        const unsigned offset = cell < DCP_CELLS - 2 ? cell % DCP_PHASES : 0;
        int32_t clocks[4];
        for (unsigned arm = 0; arm < 4; ++arm) {
            const struct dcf_row *const r = dcp_arm(p, cell, arm);
            clocks[arm] = r->clocks;
            accu_timing_check(result, r->store.sample.end_beam, band->end_beam[arm / 2], band->end_beam[arm / 2]);
            accu_timing_check(result, clocks[arm] + offset, band->span_min[arm / 2], band->span_max[arm / 2]);
        }
        const int32_t early_density = clocks[1] - clocks[0], late_density = clocks[3] - clocks[2];
        accu_timing_check(result, early_density, -7, 14);
        accu_timing_check(result, late_density, -7, 14);
        accu_timing_check(result, clocks[2] - clocks[0], band->shift_min, band->shift_max);
        accu_timing_check(result, clocks[3] - clocks[1], band->shift_min, band->shift_max);
        /* Grading the shifts separately can miss opposite errors in
           their density contrast. Allow the observed eight-clock split
           plus one six-clock aperture at each launch. */
        accu_timing_check(result, late_density - early_density, -20, 20);
    }
}

static DWS_CODE void dcp_test(struct accu_result *result, unsigned parameter)
{
    struct dcp_report *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    const uint32_t mask = *dcf_mi_mask;
    const bool reverse = parameter == DCP_REVERSE;
    *p = (struct dcp_report){
        .magic = DCP_MAGIC, .version = 1, .expected = DCP_ROWS, .stride = sizeof(struct dcf_row),
        .parameter = parameter, .target = PhysicalAddr(&regions[0].words[DWS_TARGET_OFFSET / 4]),
        .victim = PhysicalAddr(&regions[0].words[DWS_VICTIM_OFFSET / 4]), .scan = PhysicalAddr(screen),
        .code = (uintptr_t)code, .first_pc = (uintptr_t)code + 4 * (dcp_loop - dcp_image),
        .refresh = *wvs_ri,
    };
    uint32_t setup[VI_REGS], origin;
    if (!(p->refresh & WVS_REFRESH_ENABLED) || !drain_empty_ai() || !accu_probe_quiet_ntsc_video() ||
        !accu_rdp_entry_phase(&origin) || !configure_vi_at(setup, p->scan)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    p->dpc_origin = origin;
    p->scan_hash = dws_fill_scanout(screen);
    vi[3] = DCF_ANCHOR;
    vi[4] = 0;
    *dcf_mi_mask = 0x595;
    fence();
    for (unsigned i = 0; i < VI_REGS; ++i)
        p->vi[i] = vi[i];
    for (unsigned i = 0; i < DCP_CELLS; ++i) {
        const unsigned cell = reverse ? DCP_CELLS - 1 - i : i;
        const bool visible = cell == DCP_CELLS - 1;
        const unsigned lines = cell == DCP_CELLS - 2 ? DCF_LINES : DWS_LONG_LINES;
        const bool sweep = cell < DCP_PHASES * DCP_TRANSLATIONS;
        const unsigned offset = sweep ? cell % DCP_PHASES : 0;
        const unsigned translated = sweep ? cell / DCP_PHASES : 0;
        if (!dws_window(visible)) {
            p->flags |= BAD_VIDEO;
            goto finish;
        }
        for (unsigned j = 0; j < 4; ++j) {
            const unsigned ordinal = reverse ? 3 - j : j;
            struct dcf_row *const r = &p->rows[p->complete++];
            *r = (struct dcf_row){.store = {.visit = translated, .visible = visible,
                                          .dense = ordinal % 2, .phase = ordinal / 2}};
            dcp_measure(p, r, lines, offset, ordinal / 2, translated);
            p->flags |= r->store.flags;
            if (r->store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DCF_BAD_BANK))
                goto finish;
        }
    }
    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;
finish:
    vi[4] = 0;
    uint32_t restore = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        restore |= ((mask & (1u << bit)) ? 2u : 1u) << (2 * bit);
    *dcf_mi_mask = restore;
    fence();
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    dcp_score(result, p);
    accu_probe_capture(DWS_ID, p, offsetof(struct dcp_report, rows) + p->complete * sizeof(struct dcf_row));
}
