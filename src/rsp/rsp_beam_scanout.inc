enum { BBV_ID = 2868, BBV_REVERSE = 6, BBV_PLACES = 2 };
enum { BBV_BLANK, BBV_VISIBLE, BBV_CLOSED, BBV_MODES };
enum { BBV_PER_MODE = BBS_PHASES * BBS_SPACINGS * BBV_PLACES * BBS_PLACE_ARMS,
       BBV_COHORT = BBV_MODES * BBV_PER_MODE, BBV_COMPACT = 3 * BBS_PLACE_ARMS * 2 };

struct bbv_mode { uint32_t line, horizontal; };
static const struct bbv_mode bbv_modes[BBV_MODES] = {
    [BBV_BLANK] = {BEAM_BLANK, BBS_VI_H},
    [BBV_VISIBLE] = {BEAM_VISIBLE, BBS_VI_H},
    [BBV_CLOSED] = {BEAM_VISIBLE, 0},
};

struct bbv_row {
    struct bbs_row sample;
    uint32_t mode, horizontal;
};
struct bbv_packet {
    uint32_t magic, version, profile, stride, count, expected, flags, elapsed;
    uint32_t origin, budget, source, skip, rows, scanout, load_pc, control, vertical;
    uint32_t ring[BBV_PLACES];
    struct bbv_mode mode[BBV_MODES];
    struct bbv_row row[BBS_VISITS * BBV_COHORT];
};
#define BBV_PACKET (*(struct bbv_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct bbv_row) == 168 && offsetof(struct bbv_packet, row) == 100 &&
               sizeof BBV_PACKET <= ACCU_probe_packet_BYTES, "Scanout comparison packet");

static void bbv_cell(struct bbv_row *row, unsigned slot, unsigned visit, bool full)
{
    const unsigned arm = (full ? slot : slot / 2) % BBS_PLACE_ARMS;
    unsigned place, spacing, phase;
    if (full) {
        row->mode = slot / BBV_PER_MODE;
        phase = 3 * (slot / (BBS_SPACINGS * BBV_PLACES * BBS_PLACE_ARMS) % BBS_PHASES);
        spacing = slot / (BBV_PLACES * BBS_PLACE_ARMS) % BBS_SPACINGS;
        place = slot / BBS_PLACE_ARMS % BBV_PLACES;
    } else {
        /* Measure active and blank in the same field whenever possible.
           The compact case samples the same-bank step and the other-bank
           zero-gap control, with both parked references. */
        const unsigned pair = slot / (2 * BBS_PLACE_ARMS);
        row->mode = slot & 1 ? BBV_BLANK : BBV_VISIBLE;
        phase = 0;
        spacing = pair == 1;
        place = pair == 2;
    }
    row->sample = (struct bbs_row){.visit = visit, .phase = phase, .spacing = spacing,
        .arm = place * BBS_ARMS + arm, .bytes_lo = -1, .bytes_hi = -1};
}

static bool bbv_sample(struct bbv_row *row, uint32_t origin, uint32_t *image, size_t size,
                       uint32_t *const *ring)
{
    struct bbs_row *const r = &row->sample;
    const struct bbv_mode *const mode = &bbv_modes[row->mode];
    const unsigned place = r->arm / BBS_ARMS;
    const bool dma = (r->arm % BBS_ARMS) != BBS_IDLE;
    if (vi_control[9] != mode->horizontal && !accu_vi_start_scanout(BBS_VI_CONTROL, mode->horizontal, BBS_VI_V)) {
        r->flags |= BBS_SETUP;
        return false;
    }

    bbs_install(image, size, r->spacing, dma, 0, mode->line);
    volatile const uint32_t *const load = UncachedAddr(ring[place]);
    const bool complete = bbs_visit(r, origin, load, &bbs_transfer[BBS_CLIPPED], false, 0, mode->line, BBS_PRE_AGE);
    row->horizontal = vi_control[9];
    if (vi_control[0] != BBS_VI_CONTROL || row->horizontal != mode->horizontal || vi_control[10] != BBS_VI_V)
        r->flags |= BBS_DEVICE;
    if (load[-1] != bbs_ring_guard || load[1024] != (place ? bbs_ring_guard : 0))
        r->flags |= BBS_RING;
    return complete;
}

static void bbv_grade(const struct bbv_packet *p)
{
    /* Keep the BBS1 placement bounds for blanking. On the active line,
       allow three extra completed loads about the physical extrema and
       round out each cursor bracket by at least one observed interval.
       The ratio includes both ends of each bracket. */
    static const struct bbs_output_limits live[BBV_MODES][BBV_PLACES][BBS_SPACINGS] = {
        [BBV_BLANK] = {
            {{387, 394, 48608, 50144, 122, 131}, {263, 269, 65792, 67456, 246, 255}, {263, 269, 65792, 67328, 246, 255}},
            {{319, 326, 77592, 79640, 239, 248}, {312, 319, 78104, 80152, 246, 256}, {312, 319, 78104, 80152, 246, 256}},
        },
        [BBV_VISIBLE] = {
            {{353, 359, 37960, 39296, 104, 113}, {265, 272, 50536, 51816, 186, 196}, {266, 272, 50536, 51816, 186, 195}},
            {{310, 318, 58744, 60792, 185, 196}, {288, 296, 60536, 62328, 205, 216}, {287, 295, 60664, 62456, 206, 217}},
        },
        [BBV_CLOSED] = {
            {{384, 390, 48224, 49760, 122, 131}, {261, 267, 65536, 67072, 246, 256}, {261, 267, 65536, 67072, 246, 256}},
            {{319, 327, 76824, 78616, 235, 246}, {310, 317, 77464, 79384, 245, 255}, {310, 317, 77464, 79512, 245, 255}},
        },
    };
    static const uint16_t parked[BBV_MODES][BBV_PLACES][BBS_SPACINGS] = {
        [BBV_BLANK] = {{546, 528, 528}, {546, 528, 528}},
        [BBV_VISIBLE] = {{481, 465, 463}, {489, 487, 485}},
        [BBV_CLOSED] = {{541, 524, 523}, {542, 524, 524}},
    };
    accu_timing_relative();
    for (unsigned i = 0; i < p->count; ++i) {
        const struct bbv_row *const row = &p->row[i];
        const struct bbs_row *const r = &row->sample;
        const unsigned place = r->arm / BBS_ARMS;
        if (r->arm % BBS_ARMS == BBS_IDLE) {
            const int32_t expected = parked[row->mode][place][r->spacing];
            accu_timing_in_range(r->sample.loads, expected - 4, expected + 4);
        } else {
            bbs_grade_output(r, &live[row->mode][place][r->spacing]);
        }
    }
}

static void bbs_scanout_profile(struct accu_result *result, unsigned profile)
{
    const unsigned start = TICKS_READ();
    const bool full_profile = profile != 0;
    const unsigned cohort = full_profile ? BBV_COHORT : BBV_COMPACT;
    const unsigned visits = full_profile ? BBS_VISITS : 1;
    const size_t size = (accu_bbs_end - accu_bbs_worker) * sizeof(uint32_t);
    struct bbv_packet *const p = &BBV_PACKET;
    *p = (struct bbv_packet){.magic = 0x42425332, /* BBS2 */
        .version = 1, .profile = profile, .stride = sizeof(struct bbv_row), .expected = cohort * visits,
        .budget = CPU_RSP_BEAM_BUDGET, .source = BEAM_FULL_SOURCE, .skip = PROGRESS_SKIP,
        .rows = PROGRESS_ROWS, .scanout = BEAM_FULL_SCANOUT, .control = BBS_VI_CONTROL, .vertical = BBS_VI_V,
        .load_pc = (uintptr_t)bbs_worker + 4 * (accu_bbs_load - accu_bbs_worker),
        .ring = {BEAM_FULL_LOAD, BBS_OTHER_BANK},
    };
    memcpy(p->mode, bbv_modes, sizeof bbv_modes);
    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    uint32_t *ring[BBV_PLACES];
    if (!full || !accu_guard_rcp_origin(&p->origin) || size > ACCU_cache_pressure_code_BYTES) {
        p->flags = BBS_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < BBV_PLACES; ++i) {
        uint32_t *const guard = accu_expansion_workspace(p->ring[i] - 4, sizeof beam_load_words + 8);
        if (!guard) {
            p->flags = BBS_SETUP;
            goto done;
        }
        ring[i] = guard + 1;
    }
    if (!bbs_prepare(result, full, ring, BBV_PLACES, false)) {
        p->flags = BBS_SETUP;
        goto done;
    }

    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    for (unsigned pass = 0; pass < visits; ++pass) {
        const unsigned visit = pass ^ (profile == BBV_REVERSE);
        for (unsigned i = 0; i < cohort; ++i) {
            const unsigned slot = visit ? cohort - i - 1 : i;
            struct bbv_row *const row = &p->row[p->count++];
            bbv_cell(row, slot, visit, full_profile);
            const bool captured = bbv_sample(row, p->origin, image, size, ring);
            p->flags |= row->sample.flags;
            if (!captured)
                goto done;
        }
    }
done:
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        p->flags |= BBS_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        bbv_grade(p);
    accu_probe_capture(profile ? BBS_ID : BBV_ID, p,
                       offsetof(struct bbv_packet, row) + p->count * sizeof p->row[0]);
}

static void bbv_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    bbs_scanout_profile(result, 0);
}
