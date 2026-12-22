enum {
    PVP_ID = 2506, PVP_MAGIC = 0x50565031, /* PVP1 */
    PVP_MODES = 2,
};
static const uint16_t pvp_lengths[] = {128, 512, 1024, 1168, 1536, 2048, 2560, 3072, 4096};
/* Bracket CART_ADDR near the nominal 1024-, 1152-, 1536- and 3072-byte
   boundaries with independent visits to the same 4096-byte transfer. */
static const uint16_t pvp_tap_ages[] = {9120, 10264, 10312, 13680, 13728, 27328, 27424};
static const uint16_t pvp_tap_centers[] = {1024, 1152, 1152, 1536, 1536, 3072, 3072};
static const uint16_t pvp_default[] = {10, 14}; /* 2048 and 3072 B, early. */
enum {
    PVP_POLLS = LEN(pvp_lengths) * PBV_PHASES,
    PVP_CELLS = PVP_POLLS + LEN(pvp_tap_ages) * PBV_PHASES,
};
_Static_assert(PBD_VISITS * PVP_MODES * PVP_CELLS <= PBV_ROWS &&
               LEN(pvp_tap_centers) == LEN(pvp_tap_ages), "PVP1 packet scratch and tap schedule");

static void pvp_capture(struct accu_result *result)
{
    (void)result;
    struct pbv_packet *const p = &PBV_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PVP_ID, p, offsetof(struct pbv_packet, rows) + p->header.complete * sizeof(struct pbv_row));
}

static bool pvp_visit(struct pbv_packet *p, unsigned visit, unsigned video, unsigned cell)
{
    const bool tap = cell >= PVP_POLLS;
    const unsigned length = tap ? LEN(pvp_lengths) - 1 : cell / PBV_PHASES;
    const unsigned age = tap ? pvp_tap_ages[(cell - PVP_POLLS) / PBV_PHASES] : 0;
    struct pbv_row *const r = &p->rows[p->header.complete++];
    *r = (struct pbv_row){
        .base = {.visit = visit, .bytes = pvp_lengths[length], .probe = tap ? PBD_CART_SAMPLE : PBD_POLL},
        .video = video, .launch = cell % PBV_PHASES,
    };
    return pbv_observe(&p->header, r, age);
}

static struct band pvp_irq(const struct pbv_row *r)
{
    const struct pbd_clock *const clock = &r->base.time;
    return (struct band){clock->raw.lo - clock->issue_hi, clock->raw.hi - clock->phase[2]};
}

static struct band pvp_tap(const struct pbv_row *r)
{
    const struct pbd_clock *const clock = &r->base.time;
    return (struct band){clock->tap_lo - clock->issue_hi, clock->tap_hi - clock->phase[2]};
}

/* How much of the destination was visible at the sampling point? A correct final
 * image can conceal an entire buffer appearing at once instead of a prefix
 * becoming visible earlier. */
static void pvp_grade(struct pbv_packet *p, unsigned cells)
{
    /* The same WR_LEN and held Cause loop are used for each length.
       RCP PI register definitions and VR4300 §§6.3.3, 6.3.6 specify
       the interrupt and Count witnesses. Measure VI service in pairs. */
    static const int32_t quiet[LEN(pvp_lengths)] = {
        1188, 4560, 9116, 10444, 13668, 18224, 22780, 27340, 36448,
    };
    /* After the PBV1 holdout, an early 3072-byte visible transfer
       also reaches the closed-H bracket. Both the equal and delayed
       results occur with the visible arm starting on RI BANK high. */
    static const struct band contrast[PBV_PHASES][LEN(pvp_lengths)] = {
        {{-8, 8}, {-8, 30}, {-16, 40}, {-8, 38}, {-16, 88}, {-16, 32}, {-16, 156}, {-16, 162}, {12, 150}},
        {{-8, 8}, {-8, 8}, {-12, 46}, {-20, 12}, {-8, 80}, {-8, 88}, {-16, 156}, {-12, 118}, {72, 110}},
    };
    for (unsigned i = 0; i < p->header.complete; i += PVP_MODES * cells) {
        for (unsigned j = 0; j < cells; ++j) {
            const struct pbv_row *const first = &p->rows[i + j];
            const struct pbv_row *const second = &p->rows[i + 2 * cells - j - 1];
            const struct pbv_row *const visible = first->video == PBV_VISIBLE ? first : second;
            const struct pbv_row *const closed = first->video == PBV_VISIBLE ? second : first;
            const struct band a = pbv_opening(closed), b = pbv_opening(visible);
            if (a.lo > b.hi || b.lo > a.hi || closed->beam[1] != visible->beam[1]) {
                p->header.flags |= BAD_PHASE;
                continue;
            }
            if (closed->base.probe == PBD_CART_SAMPLE) {
                const struct band x = pvp_tap(closed), y = pvp_tap(visible);
                if (x.lo > y.hi || y.lo > x.hi) {
                    p->header.flags |= BAD_PHASE;
                    continue;
                }
                unsigned tap = 0;
                while (pvp_tap_ages[tap] != closed->base.time.tap_age)
                    ++tap;
                const uint32_t before = pvp_tap_centers[tap] - 64;
                const uint32_t after = before + 128;
                const uint32_t base = p->header.source;
                if (closed->base.time.tapped - base - before > after - before ||
                    visible->base.time.tapped - base - before > after - before)
                    p->header.flags |= PBV_BAD_CURSOR;
                continue;
            }
            unsigned length = 0;
            while (pvp_lengths[length] != closed->base.bytes)
                ++length;
            const struct band closed_irq = pvp_irq(closed), visible_irq = pvp_irq(visible);
            const struct band signed_irq = difference(visible_irq, closed_irq);
            const struct band limit = contrast[closed->launch][length];
            const bool early_3072 = !closed->launch && closed->base.bytes == 3072;
            accu_timing_overlaps(closed_irq.lo, closed_irq.hi, quiet[length] - 20,
                                quiet[length] + (early_3072 ? 40 : 128));
            if (closed->base.bytes == 4096)
                accu_timing_overlaps(visible_irq.lo, visible_irq.hi, quiet[length] + (closed->launch ? 116 : 12),
                                    quiet[length] + 148);
            accu_timing_overlaps(signed_irq.lo, signed_irq.hi, limit.lo, limit.hi);
        }
    }
}

static void pvp_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t started = TICKS_READ();
    const unsigned profile = accu_test_argument();
    const unsigned visits = profile ? PBD_VISITS : 1;

    const unsigned cells = profile ? PVP_CELLS : LEN(pvp_default);
    struct pbv_packet *const p = &PBV_PACKET;
    accu_after_cleanup(pvp_capture);
    const bool ready = pbv_prepare(p, started, profile, PVP_MAGIC, visits * PVP_MODES * cells);
    p->header.version = 2;
    if (!ready)
        goto finish;

    for (unsigned visit = 0; visit < visits; ++visit) {
        const bool reverse = (visit != 0) ^ (profile == 2);
        for (unsigned mode = 0; mode < PVP_MODES; ++mode) {
            const unsigned video = (mode != 0) ^ reverse ? PBV_VISIBLE : PBV_CLOSED_H;
            if (!pbv_video(video, p->mode[video])) {
                p->header.flags |= BAD_SETUP;
                goto finish;
            }
            for (unsigned j = 0; j < cells; ++j) {
                const bool reverse_cells = (video == PBV_VISIBLE) ^ reverse;
                const unsigned slot = reverse_cells ? cells - j - 1 : j;
                if (!pvp_visit(p, visit, video, profile ? slot : pvp_default[slot]))
                    goto finish;
            }
            if (!pbv_mode_matches(p->mode[video])) {
                p->header.flags |= BAD_SETUP;
                goto finish;
            }
        }
    }
    pbv_finish(p);
finish:
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;

    if (!p->header.flags)
        pvp_grade(p, cells);
    accu_exact(result, p->header.flags, 0);
}

static const struct accu_parameter_range pvp_ranges[] = {{1, 2, 1, "Reciprocal PI prefixes and 4096-byte CART_ADDR taps"}};
static const struct accu_parameters pvp_parameters = {.ranges = pvp_ranges, .range_count = LEN(pvp_ranges)};
const struct accu_test_meta accu_meta_2506 = {.parameters = &pvp_parameters};
