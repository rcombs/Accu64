enum {
    BBF_PREFIXES = 24, BBF_SPACINGS = 2,
    BBF_CPU_CUT = 2, BBF_SP_VISIBLE_CUT = 17, BBF_SP_CLOSED_CUT = 14,
    BBF_PER_MODE = BBS_PHASES * BBF_SPACINGS * BBF_PREFIXES * BBS_PLACE_ARMS,
    BBF_COHORT = BBR_MODES * BBF_PER_MODE,
};

struct bbf_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, line, load_pc, load, scanout, source, skip, length, control, vertical, horizontal;
    struct bbr_row row[BBS_VISITS * BBF_COHORT];
};
#define BBF_PACKET (*(struct bbf_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct bbf_packet, row) == 76 &&
               sizeof BBF_PACKET <= ACCU_probe_packet_BYTES, "BBF1 first fetch packet");

static bool bbf_match_live(const struct bbs_live *a, const struct bbs_live *b)
{
    /* Require intersecting VI-relative offer windows and initial
       DRAM_ADDR brackets in the first 4 KiB source row. */
    return a->before.dram_hi < BEAM_FULL_SOURCE + PROGRESS_WIDTH &&
           b->before.dram_hi < BEAM_FULL_SOURCE + PROGRESS_WIDTH &&
           a->before.dram_lo <= b->before.dram_hi && b->before.dram_lo <= a->before.dram_hi &&
           a->offer - a->beam_hi <= b->offer_hi - b->beam_lo &&
           b->offer - b->beam_hi <= a->offer_hi - a->beam_lo;
}

static void bbf_score(struct bbf_packet *p)
{
    for (unsigned pass = 0; pass < BBS_VISITS; ++pass) {
        const struct bbr_row *const cohort = p->row + pass * BBF_COHORT;
        const bool reverse = cohort->sample.visit;
        for (unsigned i = 0; i < BBF_PER_MODE; i += BBS_PLACE_ARMS) {
            const struct bbr_row *rows[BBR_MODES * BBS_PLACE_ARMS];
            for (unsigned mode = 0; mode < BBR_MODES; ++mode)
                for (unsigned arm = 0; arm < BBS_PLACE_ARMS; ++arm) {
                    const unsigned cell = mode * BBS_PLACE_ARMS + arm;
                    const unsigned slot = mode * BBF_PER_MODE + i + arm;
                    rows[cell] = &cohort[reverse ? BBF_COHORT - 1 - slot : slot];
                }
            const struct bbr_row *const parked = rows[2];
            const struct bbs_live *const a = &rows[1]->sample.sample, *const b = &rows[3]->sample.sample;
            const unsigned prefix = parked->prefix;
            if (!bbr_same_opening(rows, sizeof rows / sizeof *rows) || !bbf_match_live(a, b)) {
                p->flags |= BBS_MATCH;
                continue;
            }

            /* With H closed, /5's spacings have the same sustained
               recurrence. The second spacer costs one clock on the
               first loop-back edge. The first parked read is quiet. */
            const unsigned closed = 50 + 45 * (prefix - 1) + (parked->sample.spacing == 2 && prefix > 1);
            accu_timing_in_range(parked->cycles, closed, closed);
            if (prefix == 1)
                accu_timing_in_range(rows[0]->cycles, closed, closed);
            if (prefix == BBF_CPU_CUT) {
                const int32_t parked_delay = (int32_t)rows[0]->cycles - (int32_t)parked->cycles;
                const int32_t live_delay = (int32_t)rows[1]->cycles - (int32_t)rows[3]->cycles;
                accu_timing_at_least(parked_delay, 18);
                accu_timing_at_most(live_delay - parked_delay, -24);
            }
            if (prefix == BBF_SP_VISIBLE_CUT) {
                const unsigned slot = BBF_PER_MODE + i + BBS_DMEM -
                                      (BBF_SP_VISIBLE_CUT - BBF_SP_CLOSED_CUT) * BBS_PLACE_ARMS;
                const struct bbr_row *const quiet = &cohort[reverse ? BBF_COHORT - 1 - slot : slot];
                const struct bbr_row *const pair[] = {rows[1], quiet};
                const struct bbs_live *const earlier = &quiet->sample.sample;
                if (!bbr_same_opening(pair, 2) || !bbf_match_live(a, earlier)) {
                    p->flags |= BBS_MATCH;
                    continue;
                }
                /* Even after allowing for the complete offer and
                   cursor brackets, the visible sample is later. Its
                   upper bound on progress still trails the closed
                   lower bound, including uncertainty at both starts. */
                const int32_t visible_age = a->after.lo - a->offer_hi;
                const int32_t closed_age = earlier->after.hi - earlier->offer;
                accu_timing_at_least(visible_age - closed_age, 0);
                accu_timing_at_least(quiet->sample.bytes_lo - rows[1]->sample.bytes_hi, 128);
            }
        }
    }
}

static void bbf_profile(struct accu_result *result, unsigned profile)
{
    const unsigned start = TICKS_READ();
    const size_t size = (accu_bbr_end - accu_bbs_worker) * sizeof(uint32_t);
    struct bbf_packet *const p = &BBF_PACKET;
    memset(p, 0, offsetof(struct bbf_packet, row));
    p->magic = 0x42424631; /* BBF1 */
    p->version = 1;
    p->stride = sizeof *p->row;
    p->profile = profile;
    p->expected = BBS_VISITS * BBF_COHORT;
    p->line = BEAM_VISIBLE;
    p->load_pc = (uintptr_t)bbs_worker + 4 * (accu_bbs_load - accu_bbs_worker);
    p->load = BEAM_FULL_LOAD;
    p->scanout = BEAM_FULL_SCANOUT;
    p->source = BEAM_FULL_SOURCE;
    p->skip = PROGRESS_SKIP;
    p->length = ((uint32_t)PROGRESS_SKIP << 20) | ((PROGRESS_ROWS - 1) << 12) | (PROGRESS_WIDTH - 1);
    p->control = BBS_VI_CONTROL;
    p->vertical = BBS_VI_V;
    p->horizontal = BBS_VI_H;

    /* Use the complete /5 setup, including its unused other-bank ring.
       Each prefix is a new launch. The worker performs only one cursor
       snapshot after the final CPU stamp, so it cannot affect later loads. */
    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    uint32_t *rings[BBV_PLACES];
    if (!full || size > ACCU_cache_pressure_code_BYTES || !accu_guard_rcp_origin(&p->origin))
        goto done;
    for (unsigned place = 0; place < BBV_PLACES; ++place) {
        const unsigned address = place ? BBS_OTHER_BANK : BEAM_FULL_LOAD;
        uint32_t *const guard = accu_expansion_workspace(address - 4, sizeof beam_load_words + 8);
        if (!guard)
            goto done;
        rings[place] = guard + 1;
    }
    if (!bbs_prepare(result, full, rings, BBV_PLACES, false))
        goto done;

    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    for (unsigned pass = 0; pass < BBS_VISITS; ++pass) {
        const unsigned visit = pass ^ (profile == BBF_REVERSE);
        for (unsigned i = 0; i < BBF_COHORT; ++i) {
            const unsigned slot = visit ? BBF_COHORT - 1 - i : i;
            const unsigned pair = slot / BBS_PLACE_ARMS;
            const unsigned spacing = 2 - pair / BBF_PREFIXES % BBF_SPACINGS;
            struct bbr_row *const row = &p->row[p->count++];
            *row = (struct bbr_row){
                .sample = {.visit = visit, .phase = 3 * (pair / (BBF_PREFIXES * BBF_SPACINGS) % BBS_PHASES),
                           .spacing = spacing, .arm = slot % BBS_PLACE_ARMS, .bytes_lo = -1, .bytes_hi = -1},
                .prefix = 1 + pair % BBF_PREFIXES,
                .mode = BBV_VISIBLE + slot / BBF_PER_MODE, .pre_age = BBS_PRE_AGE,
            };
            const bool complete = bbr_sample(row, p->origin, image, size, rings[0], 1024, 0);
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
        bbf_score(p);
    accu_exact(result, p->flags, 0);
    accu_probe_capture(BBS_ID, p, offsetof(struct bbf_packet, row) + p->count * sizeof *p->row);
}

#undef BBF_PACKET
