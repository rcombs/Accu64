enum { BRR_NOMINAL, BRR_MATCHED_OFFSET, BRR_ONE_ROW, BRR_LAYOUTS };
enum { BRR_SHARED, BRR_SAME_BANK, BRR_OTHER_BANK, BRR_PLACES };
enum {
    BRR_PAGE = 2048, BRR_PITCH = BBS_VI_WIDTH * sizeof(uint16_t), BRR_WORDS = 23,
    /* Progressive scanout at unit Y scale. Map the beam's halfline
       to the center scanline, with its neighbors on either side. */
    BRR_CENTER_OFFSET = ((BEAM_VISIBLE - (BBS_VI_V >> 16)) / 2) * BRR_PITCH,
    BRR_CENTER = BEAM_FULL_SCANOUT + BRR_CENTER_OFFSET,
    BRR_ROW = BRR_CENTER & ~(BRR_PAGE - 1),
    BRR_ORIGIN_SHIFT = BRR_ROW - (BRR_CENTER - BRR_PITCH),
    BRR_SHARED_LOAD = BRR_ROW + BEAM_FULL_LOAD % BRR_PAGE,
    BRR_SHIFTED_LOAD = BRR_ROW + BRR_PAGE - (BRR_WORDS + 1) * sizeof(uint32_t),
};
static const uint8_t brr_prefixes[] = {1, 2, 3, 19, 20, 21, 22, BRR_WORDS};
enum { BRR_CUTS = sizeof brr_prefixes, BRR_GROUPS = BBR_MODES * BBS_PHASES * BRR_CUTS * BRR_PLACES,
       BRR_COHORT = BRR_LAYOUTS * BRR_GROUPS, BRR_ROWS = BBS_VISITS * BRR_COHORT,
       BRR_CLOSED_RECURRENCE = 45 };

struct brr_layout { uint32_t scanout, tap[3], load[BRR_PLACES]; };
struct brr_row {
    struct bbr_row measure;
    uint32_t layout;
    int32_t visible_excess;
};
struct brr_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, line, load_pc, control, vertical, horizontal, gap, pitch, scale_x, scale_y;
    struct brr_layout layout[BRR_LAYOUTS];
    struct brr_row row[BRR_ROWS];
};
#define BRR_PACKET (*(struct brr_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct brr_packet, row) == 156 && sizeof(struct brr_row) == 196 &&
               sizeof BRR_PACKET <= ACCU_probe_packet_BYTES, "BBR1 row-reuse capture");
_Static_assert(BRR_CENTER - BRR_PITCH < BRR_ROW && BRR_CENTER + 2 * BRR_PITCH < BRR_SHARED_LOAD - 4 &&
               BRR_ROW + 3 * BRR_PITCH < BRR_SHIFTED_LOAD - 4 &&
               BRR_SHARED_LOAD + (BRR_WORDS + 1) * 4 <= BRR_SHIFTED_LOAD - 4 &&
               (BRR_ORIGIN_SHIFT & 63) == 0 && BRR_SHARED_LOAD / BBS_BANK_BYTES == BEAM_FULL_LOAD / BBS_BANK_BYTES &&
               BEAM_FULL_SCANOUT + BRR_ORIGIN_SHIFT + sizeof beam_counter_scanout <= BEAM_FULL_SOURCE,
               "The guarded CPU loads stay outside the three scanlines");

static void brr_seed(uint32_t *ring, unsigned count, bool active)
{
    data_cache_hit_writeback_invalidate(ring - 1, (count + 2) * sizeof *ring);
    volatile uint32_t *const words = UncachedAddr(ring);
    words[-1] = active ? bbs_ring_guard : 0;
    for (unsigned i = 0; i < count; ++i)
        words[i] = active ? beam_cpu_value : 0;
    words[count] = active ? bbs_ring_guard : 0;
}

static bool brr_select_layout(const struct brr_layout *layout, uint32_t *shared, uint32_t *old, unsigned horizontal)
{
    accu_vi_stop_scanout();
    if (old)
        brr_seed(old, BRR_WORDS, false);
    brr_seed(shared, BRR_WORDS, true);
    vi_control[1] = layout->scanout;
    return accu_vi_start_scanout(BBS_VI_CONTROL, horizontal, BBS_VI_V);
}

static unsigned brr_slot(unsigned layout, unsigned mode, unsigned phase, unsigned cut, unsigned place)
{
    return layout * BRR_GROUPS + ((mode * BBS_PHASES + phase) * BRR_CUTS + cut) * BRR_PLACES + place;
}

struct brr_fit { uint32_t lo, hi, before_ri, after_ri; };

static void brr_match_origin_shift(struct brr_packet *p, const struct brr_fit *outside, const struct brr_fit *inside)
{
    if (outside->lo > inside->hi || inside->lo > outside->hi ||
        (((outside->before_ri ^ inside->before_ri) | (outside->after_ri ^ inside->after_ri)) & ~0x10000u))
        p->flags |= BBS_MATCH;
}

static void brr_score(struct brr_packet *p)
{
    for (unsigned pass = 0; pass < BBS_VISITS; ++pass) {
        struct brr_row *const rows = &p->row[pass * BRR_COHORT];
        const bool reverse = rows[0].measure.sample.visit;
        struct brr_fit fit[BRR_LAYOUTS][BBS_PHASES] = {0};
        for (unsigned layout = 0; layout < BRR_LAYOUTS; ++layout)
            for (unsigned phase = 0; phase < BBS_PHASES; ++phase)
                for (unsigned cut = 0; cut < BRR_CUTS; ++cut) {
                    struct brr_row *set[BBR_MODES][BRR_PLACES];
                    uint32_t lo = 0, hi = UINT32_MAX;
                    const unsigned base = brr_slot(layout, 0, phase, cut, 0);
                    const struct bbs_live *const ref = &rows[reverse ? BRR_COHORT - 1 - base : base].measure.sample.sample;
                    const unsigned prefix = brr_prefixes[cut];
                    for (unsigned mode = 0; mode < BBR_MODES; ++mode)
                        for (unsigned place = 0; place < BRR_PLACES; ++place) {
                            const unsigned slot = brr_slot(layout, mode, phase, cut, place);
                            struct brr_row *const row = &rows[reverse ? BRR_COHORT - 1 - slot : slot];
                            set[mode][place] = row;
                            const struct bbs_live *const s = &row->measure.sample.sample;
                            const uint32_t youngest = s->open[2] - s->beam_hi, oldest = s->open[2] - s->beam_lo;
                            if (youngest > lo)
                                lo = youngest;
                            if (oldest < hi)
                                hi = oldest;
                            if (((s->before.ri ^ ref->before.ri) | (s->after.ri ^ ref->after.ri)) & ~0x10000u)
                                p->flags |= BBS_MATCH;
                            if (mode) {
                                /* H closed retains the programmed V window. With
                                   the one-page layout the shared first load still
                                   comes back eight clocks sooner. The empty-V
                                   control returns it to 50 clocks. */
                                const unsigned first = layout == BRR_ONE_ROW && place == BRR_SHARED ? 42 : 50;
                                const unsigned idle = first + BRR_CLOSED_RECURRENCE * (prefix - 1);
                                accu_timing_in_range(row->measure.cycles, idle, idle);
                            }
                        }
                    if (lo > hi)
                        p->flags |= BBS_MATCH;
                    for (unsigned place = 0; place < BRR_PLACES; ++place)
                        set[0][place]->visible_excess = (int32_t)set[0][place]->measure.cycles -
                                                        (int32_t)set[1][place]->measure.cycles;
                    if (prefix == 1)
                        for (unsigned place = 0; place < BRR_PLACES; ++place)
                            accu_timing_in_range(set[0][place]->visible_excess, 0, 0);
                    if (prefix == 21) {
                        /* The row-reuse arm still waits at least one closed-loop
                           iteration. Only the split footprint has a repeatable
                           additional different-row penalty at this cut. */
                        const int32_t shared = set[0][BRR_SHARED]->visible_excess;
                        const int32_t row_cost = set[0][BRR_SAME_BANK]->visible_excess - shared;
                        accu_timing_in_range(shared, BRR_CLOSED_RECURRENCE, INT32_MAX);
                        if (layout != BRR_ONE_ROW)
                            accu_timing_in_range(row_cost, BRR_CLOSED_RECURRENCE, INT32_MAX);
                        fit[layout][phase] = (struct brr_fit){lo, hi, ref->before.ri, ref->after.ri};
                    }
                }
        for (unsigned phase = 0; phase < BBS_PHASES; ++phase)
            brr_match_origin_shift(p, &fit[BRR_MATCHED_OFFSET][phase], &fit[BRR_ONE_ROW][phase]);
    }
}

static bool brr_workspace(struct brr_packet *p, uint32_t *rings[BRR_LAYOUTS][BRR_PLACES])
{
    for (unsigned i = 0; i < BRR_LAYOUTS; ++i) {
        struct brr_layout *const l = &p->layout[i];
        const unsigned bias = i == BRR_ONE_ROW ? BRR_ORIGIN_SHIFT : 0;
        const unsigned offset = i == BRR_NOMINAL ? 0 : BRR_SHIFTED_LOAD - BRR_SHARED_LOAD;
        *l = (struct brr_layout){
            .scanout = BEAM_FULL_SCANOUT + bias,
            .tap = {BRR_CENTER + bias - BRR_PITCH, BRR_CENTER + bias, BRR_CENTER + bias + BRR_PITCH},
            .load = {BRR_SHARED_LOAD + offset, BEAM_FULL_LOAD + offset, BBS_OTHER_BANK + offset},
        };
        for (unsigned place = 0; place < BRR_PLACES; ++place) {
            uint32_t *const guard = accu_expansion_workspace(l->load[place] - 4, (BRR_WORDS + 2) * 4);
            if (!guard)
                return false;
            rings[i][place] = guard + 1;
        }
    }
    return true;
}

static void bbr_reuse_profile(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    const size_t bytes = (accu_bbr_end - accu_bbs_worker) * sizeof(uint32_t);
    struct brr_packet *const p = &BRR_PACKET;
    memset(p, 0, offsetof(struct brr_packet, row));
    p->magic = 0x42425231;
    p->version = 3;
    p->stride = sizeof *p->row;
    p->profile = profile;
    p->expected = BRR_ROWS;
    p->line = BEAM_VISIBLE;
    p->load_pc = (uintptr_t)bbs_worker + 4 * (accu_bbs_load - accu_bbs_worker);
    p->control = BBS_VI_CONTROL;
    p->vertical = BBS_VI_V;
    p->horizontal = BBS_VI_H;
    p->gap = BBR_GAP;
    p->pitch = BRR_PITCH;
    p->scale_x = BBS_VI_X;
    p->scale_y = BBS_VI_Y;

    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    uint32_t *rings[BRR_LAYOUTS][BRR_PLACES];
    if (!full || !accu_guard_rcp_origin(&p->origin) || bytes > ACCU_cache_pressure_code_BYTES ||
        !brr_workspace(p, rings) || !bbs_prepare_stopped(result, full, rings[BRR_NOMINAL] + BRR_SAME_BANK, BBV_PLACES, false)) {
        p->flags = BBS_SETUP;
        goto done;
    }
    volatile const uint32_t *const park_scanout = UncachedAddr(full + (BEAM_FULL_SCANOUT - BEAM_FULL_LOAD));
    volatile const uint32_t *const park_other = UncachedAddr(rings[BRR_NOMINAL][BRR_OTHER_BANK] + sizeof beam_load_words / 4);
    uint8_t *const margin = full + (BEAM_FULL_SCANOUT - BEAM_FULL_LOAD) + sizeof beam_counter_scanout;
    memset(margin, 0, BRR_ORIGIN_SHIFT);
    data_cache_hit_writeback(margin, BRR_ORIGIN_SHIFT);
    for (unsigned i = 0; i <= BRR_MATCHED_OFFSET; ++i)
        for (unsigned place = BRR_SAME_BANK; place < BRR_PLACES; ++place)
            brr_seed(rings[i][place], BRR_WORDS, true);

    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    uint32_t *old_ring = NULL;
    for (unsigned pass = 0; pass < BBS_VISITS; ++pass) {
        const unsigned visit = pass ^ (profile == BBR_REUSE_REVERSE);
        unsigned previous = BRR_LAYOUTS;
        for (unsigned i = 0; i < BRR_COHORT; ++i) {
            const unsigned slot = visit ? BRR_COHORT - 1 - i : i;
            const unsigned layout = slot / BRR_GROUPS, place = slot % BRR_PLACES;
            const unsigned cut = slot / BRR_PLACES % BRR_CUTS;
            const unsigned phase = 3 * (slot / (BRR_PLACES * BRR_CUTS) % BBS_PHASES);
            const unsigned mode = BBV_VISIBLE + (slot % BRR_GROUPS) / (BRR_GROUPS / BBR_MODES);
            if (layout != previous) {
                uint32_t *const shared = rings[layout][BRR_SHARED];
                if (!brr_select_layout(&p->layout[layout], shared, old_ring, mode == BBV_VISIBLE ? BBS_VI_H : 0)) {
                    p->flags |= BBS_SETUP;
                    goto done;
                }
                old_ring = shared;
                previous = layout;
            }
            struct brr_row *const row = &p->row[p->count++];
            *row = (struct brr_row){
                .measure = {.sample = {.visit = visit, .phase = phase, .spacing = BBR_GAP,
                             .arm = place * BBS_ARMS, .bytes_lo = -1, .bytes_hi = -1},
                            .prefix = brr_prefixes[cut], .mode = mode, .pre_age = BBS_PRE_AGE},
                .layout = layout,
            };
            /* The nearby payload guards leave the just-probed row open.
               Establish the same other-row history on both banks before
               waiting for the beam, irrespective of visit order. */
            const uint32_t parked_scanout = *park_scanout;
            const uint32_t parked_other = *park_other;
            if (parked_scanout || parked_other != bbs_ring_guard)
                row->measure.sample.flags |= BBS_RING;
            const bool complete = bbr_sample(&row->measure, p->origin, image, bytes, rings[layout][place],
                                             BRR_WORDS, bbs_ring_guard);
            if (vi_control[1] != p->layout[layout].scanout || vi_control[2] != BBS_VI_WIDTH ||
                vi_control[12] != BBS_VI_X || vi_control[13] != BBS_VI_Y)
                row->measure.sample.flags |= BBS_DEVICE;
            p->flags |= row->measure.sample.flags;
            if (!complete)
                goto done;
        }
    }
done:
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        p->flags |= BBS_SETUP;
    if (!p->flags)
        brr_score(p);
    accu_exact(result, p->flags, 0);
    accu_probe_capture(BBS_ID, p, offsetof(struct brr_packet, row) + p->count * sizeof *p->row);
}

#undef BRR_PACKET
