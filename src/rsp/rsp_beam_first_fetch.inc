static const int8_t bbf_horizontal_offsets[] = {-24, -12, -6, 0, 6, 12, 24};
enum {
    BBF_PREFIXES = 24, BBF_SPACINGS = 2,
    BBF_CPU_CUT = 2, BBF_SP_VISIBLE_CUT = 17, BBF_SP_CLOSED_CUT = 14,
    BBF_PER_MODE = BBS_PHASES * BBF_SPACINGS * BBF_PREFIXES * BBS_PLACE_ARMS,
    BBF_COHORT = BBR_MODES * BBF_PER_MODE,
    BBF_SHIFT_PREFIXES = 3, BBF_REGISTER_STEPS = 8,
    BBF_SHIFT_CUTS = BBF_SHIFT_PREFIXES * BBS_PLACE_ARMS + 1,
    BBF_SHIFT_CLOSED = sizeof bbf_horizontal_offsets, BBF_SHIFT_STOCK = 3,
    BBF_SHIFT_LIVE_WINDOWS = BBF_SHIFT_CLOSED - 1,
    BBF_SHIFT_WINDOWS = BBF_SHIFT_CLOSED + 1,
    BBF_SHIFT_PER_PHASE = BBF_SHIFT_WINDOWS * BBF_SHIFT_CUTS,
    BBF_SHIFT_COHORT = BBS_PHASES * BBF_SHIFT_PER_PHASE,
};

struct bbf_shift_row { struct bbr_row measure; uint32_t horizontal; };
struct bbf_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, line, load_pc, load, scanout, source, skip, length, control, vertical, horizontal;
    union {
        struct bbr_row row[BBS_VISITS * BBF_COHORT];
        struct bbf_shift_row shift[BBS_VISITS * BBF_SHIFT_COHORT];
    };
};
#define BBF_PACKET (*(struct bbf_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct bbf_packet, row) == 76 && sizeof(struct bbf_shift_row) == 192 &&
               sizeof BBF_PACKET <= ACCU_probe_packet_BYTES, "BBF1 first fetch packet");
_Static_assert(BBF_REGISTER_STEPS % 2 == 0 && (BBS_VI_H >> 16) > 24 &&
               4 * ((BBS_VI_H & 0x3ff) + 24) < BBS_VI_HSYNC + 1,
               "Register-loop checksum and shifted NTSC window");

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

static uint32_t bbf_horizontal(unsigned window)
{
    if (window == BBF_SHIFT_CLOSED)
        return 0;
    const int offset = bbf_horizontal_offsets[window];
    /* VI_H_VIDEO uses whole VI pixels. Slide both 10-bit endpoints, keeping
       the original 640-pixel window inside the 0xc16-quarter-pixel line. */
    return ((uint32_t)((BBS_VI_H >> 16) + offset) << 16) | ((BBS_VI_H & 0x3ff) + offset);
}

static const struct bbr_row *bbf_shift_cut(const struct bbf_shift_row *phase, unsigned window, unsigned cut,
                                           bool reverse)
{
    const unsigned slot = window * BBF_SHIFT_CUTS + cut;
    return &phase[reverse ? BBF_SHIFT_PER_PHASE - 1 - slot : slot].measure;
}

static void bbf_score_shift(struct bbf_packet *p)
{
    /* Each bit denotes a parked prefix with a visible fetch hold. Prefix
       two has room for crossing jitter in each signed live band. At the
       stock start the established live-minus-parked inversion also applies. */
    static const uint8_t parked_holds[BBF_SHIFT_CLOSED] = {0, 0, 7, 6, 4, 0, 0};
    static const int8_t live_limits[BBF_SHIFT_LIVE_WINDOWS][2] = {
        {12, 64}, {-36, -3}, {8, 40}, {-36, 12}, {12, 64}, {-24, 24},
    };
    for (unsigned pass = 0; pass < BBS_VISITS; ++pass) {
        const struct bbf_shift_row *const cohort = &p->shift[pass * BBF_SHIFT_COHORT];
        const bool reverse = cohort->measure.sample.visit;
        for (unsigned phase = 0; phase < BBS_PHASES; ++phase) {
            const struct bbf_shift_row *const group = &cohort[phase * BBF_SHIFT_PER_PHASE];
            for (unsigned prefix = 1; prefix <= BBF_SHIFT_PREFIXES; ++prefix) {
                const unsigned cut = (prefix - 1) * BBS_PLACE_ARMS;
                const struct bbr_row *const cp = bbf_shift_cut(group, BBF_SHIFT_CLOSED, cut, reverse);
                const struct bbr_row *const cl = bbf_shift_cut(group, BBF_SHIFT_CLOSED, cut + 1, reverse);
                const unsigned idle = prefix == 1 ? 50 : 51 + 45 * (prefix - 1);
                accu_timing_in_range(cp->cycles, idle, idle);
                for (unsigned window = 0; window < BBF_SHIFT_CLOSED; ++window) {
                    const struct bbr_row *const vp = bbf_shift_cut(group, window, cut, reverse);
                    const struct bbr_row *const vl = bbf_shift_cut(group, window, cut + 1, reverse);
                    const struct bbr_row *const quartet[] = {vp, vl, cp, cl};
                    if (!bbr_same_opening(quartet, 4) || !bbf_match_live(&vl->sample.sample, &cl->sample.sample)) {
                        p->flags |= BBS_MATCH;
                        continue;
                    }
                    const int parked_delay = (int)vp->cycles - (int)cp->cycles;
                    if (window == 0 && prefix == 3) {
                        /* The -24 third read can cross the fetch with the
                           same observed opening and refresh state. */
                        accu_timing_in_range(parked_delay, 0, 56);
                    } else if (parked_holds[window] & (1u << (prefix - 1))) {
                        const int minimum = window == BBF_SHIFT_STOCK && prefix == BBF_CPU_CUT ? 18 : 12;
                        accu_timing_in_range(parked_delay, minimum, 56);
                    } else {
                        accu_timing_in_range(parked_delay, 0, 0);
                    }
                    /* At +24 the live return crosses different SP cursor
                       states inside the same beam aperture. Keep that cut
                       available with its offer and cursor observations. */
                    if (prefix == BBF_CPU_CUT && window < BBF_SHIFT_LIVE_WINDOWS) {
                        const int live_delay = (int)vl->cycles - (int)cl->cycles;
                        accu_timing_in_range(live_delay, live_limits[window][0], live_limits[window][1]);
                        if (window == BBF_SHIFT_STOCK)
                            accu_timing_at_most(live_delay - parked_delay, -24);
                    }
                }
            }
            const unsigned delay = BBF_SHIFT_CUTS - 1;
            const struct bbr_row *const closed = bbf_shift_cut(group, BBF_SHIFT_CLOSED, delay, reverse);
            accu_timing_in_range(closed->cycles, 108, 108);
            for (unsigned window = 0; window < BBF_SHIFT_CLOSED; ++window) {
                const struct bbr_row *const visible = bbf_shift_cut(group, window, delay, reverse);
                const struct bbr_row *const pair[] = {visible, closed};
                if (!bbr_same_opening(pair, 2) || !bbf_match_live(&visible->sample.sample, &closed->sample.sample))
                    p->flags |= BBS_MATCH;
                /* The eight register-only loop iterations span the second
                   read's fetch window with identical CPU execution time. */
                accu_timing_in_range(visible->cycles, 108, 108);
            }
        }
    }
}

static bool bbf_sample_shift(struct bbf_shift_row *sample, unsigned slot, unsigned visit, uint32_t origin,
                             uint32_t *image, size_t size, const uint32_t *ring)
{
    const unsigned cut = slot % BBF_SHIFT_CUTS;
    const unsigned window = slot / BBF_SHIFT_CUTS % BBF_SHIFT_WINDOWS;
    const bool register_delay = cut == BBF_SHIFT_CUTS - 1;
    const uint32_t horizontal = bbf_horizontal(window);
    /* Each prefix and the register-only delay use their own field visit.
       The latter replaces just the LW and uses an even loop count so its
       all-zero checksum has the usual BBS parity. */
    sample->measure = (struct bbr_row){
        .sample = {.visit = visit, .phase = 3 * (slot / BBF_SHIFT_PER_PHASE), .spacing = 2,
                   .arm = register_delay ? BBS_DMEM : cut % BBS_PLACE_ARMS, .bytes_lo = -1, .bytes_hi = -1},
        .prefix = register_delay ? BBF_REGISTER_STEPS : 1 + cut / BBS_PLACE_ARMS,
        .mode = horizontal ? BBV_VISIBLE : BBV_CLOSED, .pre_age = BBS_PRE_AGE,
    };
    const bool complete = bbr_sample_window(&sample->measure, origin, image, size, ring, 1024, 0,
                                            BEAM_VISIBLE, BBS_VI_V, horizontal, register_delay);
    sample->horizontal = vi_control[9];
    return complete;
}

static void bbf_profile(struct accu_result *result, unsigned profile)
{
    const unsigned start = TICKS_READ();
    const size_t size = (accu_bbr_end - accu_bbs_worker) * sizeof(uint32_t);
    const bool shifted = profile >= BBF_SHIFT_FORWARD;
    const bool reverse = profile == BBF_REVERSE || profile == BBF_SHIFT_REVERSE;
    const unsigned cohort = shifted ? BBF_SHIFT_COHORT : BBF_COHORT;
    struct bbf_packet *const p = &BBF_PACKET;
    memset(p, 0, offsetof(struct bbf_packet, row));
    p->magic = 0x42424631; /* BBF1 */
    p->version = shifted ? 2 : 1;
    p->stride = shifted ? sizeof *p->shift : sizeof *p->row;
    p->profile = profile;
    p->expected = BBS_VISITS * cohort;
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
        const unsigned visit = pass ^ reverse;
        for (unsigned i = 0; i < cohort; ++i) {
            const unsigned slot = visit ? cohort - 1 - i : i;
            if (shifted) {
                struct bbf_shift_row *const sample = &p->shift[p->count++];
                const bool complete = bbf_sample_shift(sample, slot, visit, p->origin, image, size, rings[0]);
                p->flags |= sample->measure.sample.flags;
                if (!complete)
                    goto done;
                continue;
            }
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
    if (!p->flags) {
        if (shifted)
            bbf_score_shift(p);
        else
            bbf_score(p);
    }
    accu_exact(result, p->flags, 0);
    accu_probe_capture(BBS_ID, p, offsetof(struct bbf_packet, row) + p->count * p->stride);
}

#undef BBF_PACKET
