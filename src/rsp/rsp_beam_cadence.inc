static const uint8_t cadence_prefixes[] = {1, 2, 6, 7, 11, 12, 16, 17, 19, 20, 21, 22, 35, BBR_PREFIXES};
enum {
    CADENCE_GAPS = 4, CADENCE_CUTS = sizeof cadence_prefixes,
    CADENCE_CELLS = CADENCE_GAPS * BRR_PLACES,
    CADENCE_GROUPS = BBS_PHASES * CADENCE_CUTS * CADENCE_CELLS,
    CADENCE_COHORT = BBR_MODES * CADENCE_GROUPS,
    CADENCE_ROWS = BBS_VISITS * CADENCE_COHORT,
};

struct cadence_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, line, load_pc, control, vertical, horizontal, pitch, scale_x, scale_y;
    struct brr_layout layout;
    struct bbr_row row[CADENCE_ROWS];
};
#define CADENCE_PACKET (*(struct cadence_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct cadence_packet, row) == 96 &&
               sizeof CADENCE_PACKET <= ACCU_probe_packet_BYTES, "BBR1 cadence capture");
_Static_assert(BRR_SHARED_LOAD + (BBR_PREFIXES + 1) * sizeof(uint32_t) <= BRR_ROW + BRR_PAGE &&
               BRR_SHARED_LOAD - sizeof(uint32_t) >= BRR_CENTER + 2 * BRR_PITCH,
               "The shared CPU ring and guards stay on the VI row beyond the scanlines");

static unsigned cadence_closed_cycles(unsigned prefix, unsigned gap)
{
    /* The 0- and 3-NOP loops alternate short and long returns. The
       2-NOP loop adds one clock on the first back edge and then takes
       the same 45 clocks per load as the 1-NOP loop. */
    static const unsigned two_steps[CADENCE_GAPS] = {87, 90, 90, 93};
    return 50 + two_steps[gap] * (prefix - 1) / 2 + (gap == 2 && prefix > 1);
}

static void cadence_score(struct cadence_packet *p)
{
    for (unsigned pass = 0; pass < BBS_VISITS; ++pass) {
        const struct bbr_row *const rows = &p->row[pass * CADENCE_COHORT];
        const bool reverse = rows->sample.visit;
        for (unsigned group = 0; group < BBS_PHASES * CADENCE_CUTS; ++group) {
            const unsigned base = group * CADENCE_CELLS;
            const unsigned prefix = cadence_prefixes[group % CADENCE_CUTS];
            const struct bbs_live *const ref = &rows[reverse ? CADENCE_COHORT - 1 - base : base].sample.sample;
            uint32_t lo = 0, hi = UINT32_MAX;
            int32_t bank[CADENCE_GAPS];
            for (unsigned gap = 0; gap < CADENCE_GAPS; ++gap) {
                int32_t cycles[BBR_MODES][BRR_PLACES];
                for (unsigned mode = 0; mode < BBR_MODES; ++mode)
                    for (unsigned place = 0; place < BRR_PLACES; ++place) {
                        const unsigned slot = base + mode * CADENCE_GROUPS + gap * BRR_PLACES + place;
                        const struct bbr_row *const row = &rows[reverse ? CADENCE_COHORT - 1 - slot : slot];
                        const struct bbs_live *const s = &row->sample.sample;
                        const uint32_t youngest = s->open[2] - s->beam_hi, oldest = s->open[2] - s->beam_lo;
                        if (youngest > lo)
                            lo = youngest;
                        if (oldest < hi)
                            hi = oldest;
                        if (((s->before.ri ^ ref->before.ri) | (s->after.ri ^ ref->after.ri)) & ~0x10000u)
                            p->flags |= BBS_MATCH;
                        cycles[mode][place] = row->cycles;
                        if (mode || prefix == 1) {
                            const unsigned expected = cadence_closed_cycles(prefix, gap);
                            accu_timing_in_range(row->cycles, expected, expected);
                        }
                    }
                bank[gap] = (cycles[0][BRR_SAME_BANK] - cycles[1][BRR_SAME_BANK]) -
                            (cycles[0][BRR_OTHER_BANK] - cycles[1][BRR_OTHER_BANK]);
            }
            if (lo > hi) {
                p->flags |= BBS_MATCH;
                continue;
            }
            /* The stock path can already collide at 11, so use the
               zero-NOP path as the early control. At 21 score each
               middle spacing against its own bank control. Their
               accumulated excess separates from zero NOPs at 36. */
            if (prefix == 11)
                accu_timing_in_range(bank[3] - bank[0], 24, INT32_MAX);
            if (prefix == 21) {
                accu_timing_in_range(bank[1], 45, INT32_MAX);
                accu_timing_in_range(bank[2], 45, INT32_MAX);
            }
            if (prefix == BBR_PREFIXES) {
                accu_timing_in_range(bank[1] - bank[0], 36, INT32_MAX);
                accu_timing_in_range(bank[2] - bank[0], 36, INT32_MAX);
            }
        }
    }
}

static void bbr_cadence_profile(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    const size_t bytes = (accu_bbr_end - accu_bbs_worker) * sizeof(uint32_t);
    struct cadence_packet *const p = &CADENCE_PACKET;
    memset(p, 0, offsetof(struct cadence_packet, row));
    p->magic = 0x42425231;
    p->version = 4;
    p->stride = sizeof *p->row;
    p->profile = profile;
    p->expected = CADENCE_ROWS;
    p->line = BEAM_VISIBLE;
    p->load_pc = (uintptr_t)bbs_worker + 4 * (accu_bbs_load - accu_bbs_worker);
    p->control = BBS_VI_CONTROL;
    p->vertical = BBS_VI_V;
    p->horizontal = BBS_VI_H;
    p->pitch = BRR_PITCH;
    p->scale_x = BBS_VI_X;
    p->scale_y = BBS_VI_Y;
    p->layout = (struct brr_layout){
        .scanout = BEAM_FULL_SCANOUT,
        .tap = {BRR_CENTER - BRR_PITCH, BRR_CENTER, BRR_CENTER + BRR_PITCH},
        .load = {BRR_SHARED_LOAD, BEAM_FULL_LOAD, BBS_OTHER_BANK},
    };

    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    uint32_t *rings[BRR_PLACES];
    const unsigned words[BRR_PLACES] = {BBR_PREFIXES, 1024, 1024};
    const uint32_t trailing[BRR_PLACES] = {bbs_ring_guard, 0, bbs_ring_guard};
    if (!full || bytes > ACCU_cache_pressure_code_BYTES || !accu_guard_rcp_origin(&p->origin))
        goto done;
    for (unsigned place = 0; place < BRR_PLACES; ++place) {
        uint32_t *const guard = accu_expansion_workspace(p->layout.load[place] - 4, (words[place] + 2) * 4);
        if (!guard)
            goto done;
        rings[place] = guard + 1;
    }
    if (!bbs_prepare_stopped(result, full, rings + BRR_SAME_BANK, BBV_PLACES, false))
        goto done;
    brr_seed(rings[BRR_SHARED], BBR_PREFIXES, true);

    volatile const uint32_t *const park_scanout = UncachedAddr(rings[BRR_SAME_BANK] + words[BRR_SAME_BANK]);
    volatile const uint32_t *const park_other = UncachedAddr(rings[BRR_OTHER_BANK] + words[BRR_OTHER_BANK]);
    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    unsigned previous_mode = 0;
    for (unsigned pass = 0; pass < BBS_VISITS; ++pass) {
        const unsigned visit = pass ^ (profile == BBR_CADENCE_REVERSE);
        for (unsigned i = 0; i < CADENCE_COHORT; ++i) {
            const unsigned slot = visit ? CADENCE_COHORT - 1 - i : i;
            const unsigned place = slot % BRR_PLACES, gap = slot / BRR_PLACES % CADENCE_GAPS;
            const unsigned cut = slot / CADENCE_CELLS % CADENCE_CUTS;
            const unsigned phase = 3 * (slot / (CADENCE_CELLS * CADENCE_CUTS) % BBS_PHASES);
            const unsigned mode = BBV_VISIBLE + slot / CADENCE_GROUPS;
            if (mode != previous_mode) {
                if (!accu_vi_start_scanout(BBS_VI_CONTROL, mode == BBV_VISIBLE ? BBS_VI_H : 0, BBS_VI_V))
                    goto done;
                previous_mode = mode;
            }
            struct bbr_row *const row = &p->row[p->count++];
            *row = (struct bbr_row){
                .sample = {.visit = visit, .phase = phase, .spacing = gap, .arm = place * BBS_ARMS,
                           .bytes_lo = -1, .bytes_hi = -1},
                .prefix = cadence_prefixes[cut], .mode = mode, .pre_age = BBS_PRE_AGE,
            };
            /* Both bank primes follow any VI mode transition. The cached
               worker keeps the same first iteration and load PC in every arm. */
            const uint32_t parked_scanout = *park_scanout;
            const uint32_t parked_other = *park_other;
            if (parked_scanout || parked_other != bbs_ring_guard)
                row->sample.flags |= BBS_RING;
            const bool complete = bbr_sample(row, p->origin, image, bytes, rings[place], words[place], trailing[place]);
            if (vi_control[1] != p->layout.scanout || vi_control[2] != BBS_VI_WIDTH ||
                vi_control[12] != BBS_VI_X || vi_control[13] != BBS_VI_Y)
                row->sample.flags |= BBS_DEVICE;
            p->flags |= row->sample.flags;
            if (!complete)
                goto done;
        }
    }
done:
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        p->flags |= BBS_SETUP;
    if (!p->flags)
        cadence_score(p);
    accu_exact(result, p->flags, 0);
    accu_probe_capture(BBS_ID, p, offsetof(struct cadence_packet, row) + p->count * sizeof *p->row);
}

#undef CADENCE_PACKET
