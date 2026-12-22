enum {
    PBV_ID = 2478, PBV_MAGIC = 0x50425631, /* PBV1 */
    PBV_FULL = 1, PBV_PHASES = 2, PBV_COMPACT_PHASE = 1,
    PBV_ASSET = 0x1006c6d0, PBV_SOURCE = 0x1006c800, PBV_ORIGIN = 0x4a4400,
    PBV_WIDTH = 320, PBV_HEIGHT = 240, PBV_LINE = 192,
    PBV_CONTROL = 0x13016, PBV_HORIZONTAL = 0x006c02ec, PBV_VERTICAL = 0x002501ff,
    PBV_EMPTY = 0x03ff0000, PBV_BAD_BEAM = 64, PBV_BAD_CURSOR = 128,
};
enum { PBV_STOPPED, PBV_EMPTY_V, PBV_CLOSED_H, PBV_VISIBLE, PBV_MODES };
static const uint16_t pbv_lengths[] = {128, 512, 1168, 4096};
/* Compare separately in the two clock domains. A stopped RI age is
   never assumed to be a VI-line age. */
static const uint16_t pbv_ages[2][PBV_PHASES] = {{512, 2880}, {224, 1408}};
static const uint16_t pbv_tap_ages[] = {1136, 1168, 1200, 1232};
enum {
    PBV_LENGTHS = LEN(pbv_lengths), PBV_POLL_CELLS = PBV_LENGTHS * PBV_PHASES,
    PBV_CELLS = PBV_POLL_CELLS + 2 * LEN(pbv_tap_ages),
    PBV_ROWS = PBD_VISITS * PBV_MODES * PBV_CELLS,
    PBV_SCREEN_BYTES = PBV_WIDTH * PBV_HEIGHT * 2,
};

struct pbv_live {
    struct pcs_live base;
    uint32_t target, beam[2];
};
struct pbv_row {
    struct pbd_row base;
    uint32_t video, launch, edge[2], beam[2], beam_after[3];
};
struct pbv_packet {
    struct pbd_header header;
    uint32_t origin, line, screen_hash, mode[PBV_MODES][3];
    struct pbv_row rows[PBV_ROWS];
};
#define PBV_LIVE (*(struct pbv_live *)&PCS_LIVE)
#define PBV_PACKET (*(struct pbv_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct pbv_live, target) == PBV_TARGET_LINE &&
               offsetof(struct pbv_live, beam) == PBV_BEAM_BEFORE &&
               sizeof(struct pbv_live) <= PBD_STACK_TOP - 80 &&
               sizeof(struct pbv_row) == 224 && offsetof(struct pbv_packet, rows) == 184 &&
               sizeof PBV_PACKET <= ACCU_probe_packet_BYTES, "PBV1 sampler and packet layout");
_Static_assert(PBV_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PBV_CODE_BYTES & 31) &&
               PBV_ORIGIN >= 0x400000 && PBV_ORIGIN >= ACCU_EXPANSION_FIXTURE_BASE &&
               PBV_ORIGIN + PBV_SCREEN_BYTES <= ACCU_EXPANSION_FIXTURE_END &&
               (PBV_ORIGIN & 63) == 0, "PBV1 copied image and disjoint Expansion Pak scanout");

extern const uint32_t pbv_anchor[];

static uint32_t *const pbv_screen = (void *)(uintptr_t)(0x80000000u | PBV_ORIGIN);

static void pbv_seed(void)
{
    for (unsigned i = 0; i < PBV_SCREEN_BYTES / 4; ++i)
        pbv_screen[i] = i & 0x800 ? 0x21512151u : 0x39ad39adu;
    data_cache_hit_writeback_invalidate(pbv_screen, PBV_SCREEN_BYTES);
}

static bool pbv_screen_guard(uint32_t *hash)
{
    data_cache_hit_invalidate(pbv_screen, PBV_SCREEN_BYTES);
    *hash = 2166136261u;
    bool intact = true;
    for (unsigned i = 0; i < PBV_SCREEN_BYTES / 4; ++i) {
        const uint32_t word = pbv_screen[i];
        intact &= word == (i & 0x800 ? 0x21512151u : 0x39ad39adu);
        *hash = (*hash ^ word) * 16777619u;
    }
    return intact;
}

static bool pbv_mode_matches(const uint32_t mode[3])
{
    return vi[0] == mode[0] && vi[9] == mode[1] && vi[10] == mode[2] &&
           vi[1] == PBV_ORIGIN && vi[2] == PBV_WIDTH && vi[3] == 1023;
}

static bool pbv_video(unsigned video, const uint32_t mode[3])
{
    /* Start from an empty vertical field before setting the window. The
       scanout fixture uses the PIS1 NTSC RGBA16 geometry. */
    accu_vi_stop_scanout();
    if (!video) {
        vi[9] = 0;
        vi[10] = PBV_EMPTY;
    } else if (!accu_vi_start_scanout(mode[0], mode[1], mode[2])) {
        return false;
    }
    return pbv_mode_matches(mode);
}

static void pbv_capture(struct accu_result *result)
{
    (void)result;
    struct pbv_packet *const p = &PBV_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PBV_ID, p, offsetof(struct pbv_packet, rows) + p->header.complete * sizeof(struct pbv_row));
}

static bool pbv_observe(struct pbd_header *header, struct pbv_row *r, unsigned tap_age)
{
    const unsigned video = r->video, launch = r->launch;
    const unsigned age = pbv_ages[!!video][launch];
    PBV_LIVE.base.age = age;
    PBV_LIVE.base.edge[0] = PBV_LIVE.base.edge[1] = 0;
    PBV_LIVE.target = video ? PBV_LINE : 0;
    PBV_LIVE.beam[0] = PBV_LIVE.beam[1] = 0;
    const bool ran = pbd_transfer_observe(header, &r->base, header->source, tap_age, r->beam_after);

    memcpy(r->edge, PBV_LIVE.base.edge, sizeof r->edge);
    memcpy(r->beam, PBV_LIVE.beam, sizeof r->beam);
    if (!ran)
        return false;

    const struct pbd_clock *const c = &r->base.time;
    const uint32_t opening = c->phase[2] - r->edge[1];
    if ((!r->edge[0] && !r->edge[1]) || r->edge[1] - r->edge[0] > 128 ||
        opening < age || opening > age + 128 || r->beam_after[2] - c->raw.hi > 256)
        r->base.flags |= PBV_BAD_BEAM;
    if (video && ((r->beam[0] & 0x3fe) != PBV_LINE - 2 || (r->beam[1] & 0x3fe) != PBV_LINE ||
                  (r->beam_after[1] & 0x3fe) < PBV_LINE || (r->beam_after[1] & 0x3fe) > PBV_LINE + 40))
        r->base.flags |= PBV_BAD_BEAM;
    if (!video && !(c->ri_before & 0x10000))
        r->base.flags |= PCS_BAD_RI;

    if (tap_age) {
        const uint32_t base = r->base.probe == PBD_CART_SAMPLE ? header->source : header->dest;
        if (c->tapped - base > r->base.bytes || (c->tapped & (r->base.probe == PBD_CART_SAMPLE ? 1 : 7)))
            r->base.flags |= PBV_BAD_CURSOR;
    }
    header->flags |= r->base.flags;
    return true;
}

static bool pbv_visit(struct pbv_packet *p, unsigned visit, unsigned video, unsigned cell)
{
    const bool tap = cell >= PBV_POLL_CELLS;
    const unsigned cut = tap ? cell - PBV_POLL_CELLS : 0;
    const unsigned length = tap || !p->header.full ? PBV_LENGTHS - 1 : cell / PBV_PHASES;
    const unsigned launch = tap ? 0 : p->header.full ? cell % PBV_PHASES : PBV_COMPACT_PHASE;
    const unsigned tap_age = tap ? pbv_tap_ages[cut % LEN(pbv_tap_ages)] : 0;
    struct pbv_row *const r = &p->rows[p->header.complete++];
    *r = (struct pbv_row){
        .base = {.visit = visit, .bytes = pbv_lengths[length],
                 .probe = tap ? PBD_CART_SAMPLE + cut / LEN(pbv_tap_ages) : PBD_POLL},
        .video = video, .launch = launch,
    };
    return pbv_observe(&p->header, r, tap_age);
}

/* A change in scanout phase changes the traffic competing for RAM. Establish when
 * the transfer started relative to the display before comparing drain times. */
static struct band pbv_opening(const struct pbv_row *r)
{
    return (struct band){r->base.time.phase[2] - r->edge[1], r->base.time.issue_hi - r->edge[0]};
}

static void pbv_score(struct pbv_packet *p, struct accu_result *result, unsigned visits)
{
    /* Two cold console boots bracket the held PI indication. The manual
       specifies the independent domain fields (N64 Programming Manual
       §27.1) and the CPU Count and Cause registers (VR4300 §§6.3.3,
       6.3.6), but does not specify VI-dependent PI service. Offsets are
       from the stopped lower edge in each length, in Count. */
    static const int32_t stopped[PBV_LENGTHS] = {1188, 4560, 10444, 36448};
    /* The original 512-byte early visible visit also completes at
       4584–4590 Count at the same VI aperture. Both outcomes occur
       with the initial RI bank high, regardless of endpoint parity. */
    static const struct band added[PBV_PHASES][PBV_LENGTHS][PBV_MODES - 1] = {
        {
            {{0, 6}, {0, 6}, {0, 6}},
            {{0, 6}, {0, 6}, {0, 30}},
            {{0, 6}, {0, 6}, {-2, 36}},
            {{0, 6}, {0, 6}, {12, 148}},
        }, {
            {{0, 6}, {0, 6}, {0, 6}},
            {{0, 6}, {0, 6}, {0, 6}},
            {{24, 46}, {46, 64}, {42, 62}},
            {{4, 32}, {30, 52}, {116, 148}},
        },
    };
    /* Signed comparisons at intersecting VI openings. Initial/end RI
       BANK bits are retained without treating parity as a refresh count. */
    static const struct band closed_minus_empty[PBV_PHASES][PBV_LENGTHS] = {
        {{-8, 8}, {-8, 8}, {-8, 8}, {-8, 8}},
        {{-8, 8}, {-8, 8}, {8, 40}, {4, 46}},
    };
    static const struct band visible_minus_closed[PBV_PHASES][PBV_LENGTHS] = {
        {{-8, 8}, {-8, 30}, {-8, 38}, {12, 150}},
        {{-8, 8}, {-8, 8}, {-20, 12}, {72, 110}},
    };
    struct band openings[PBD_VISITS][PBV_LENGTHS][PBV_PHASES][PBV_MODES] = {0};

    struct band irq[PBD_VISITS][PBV_LENGTHS][PBV_PHASES][PBV_MODES] = {0};

    for (unsigned i = 0; i < p->header.complete; ++i) {
        const struct pbv_row *const r = &p->rows[i];
        const struct pbd_clock *const c = &r->base.time;
        if (r->base.probe != PBD_POLL) {
            const bool cart = r->base.probe == PBD_CART_SAMPLE;
            const uint32_t base = cart ? p->header.source : p->header.dest;
            const uint32_t progress = c->tapped - base;
            const int32_t lo = c->tap_lo - c->issue_hi, hi = c->tap_hi - c->phase[2];
            /* Separate first destination publication from completing the
               first 128 bytes. Each visit reads one public cursor. */
            const uint32_t thresholds[2] = {cart ? 128 : 8, 128};
            const struct band edge[2] = {{1141, 1187}, {1173, 1219}};
            for (unsigned cut = 0; cut < (cart ? 1u : 2u); ++cut) {
                if (progress >= thresholds[cut])
                    accu_timing_at_least(hi, edge[cut].lo);
                else
                    accu_timing_at_most(lo, edge[cut].hi);
            }
            continue;
        }

        unsigned length = 0;
        while (r->base.bytes != pbv_lengths[length])
            ++length;
        const unsigned video = r->video, launch = r->launch, visit = r->base.visit;
        const struct band reference = video ? added[launch][length][video - 1] : (struct band){0, 6};
        const struct band bound = {c->raw.lo - c->issue_hi, c->raw.hi - c->phase[2]};
        accu_timing_overlaps(bound.lo, bound.hi, stopped[length] + reference.lo, stopped[length] + reference.hi);
        irq[visit][length][launch][video] = bound;
        openings[visit][length][launch][video] = pbv_opening(r);
    }

    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned length = p->header.full ? 0 : PBV_LENGTHS - 1; length < PBV_LENGTHS; ++length)
            for (unsigned launch = p->header.full ? 0 : PBV_COMPACT_PHASE; launch < PBV_PHASES; ++launch) {
                const struct band *const open = openings[visit][length][launch];
                const struct band *const raw = irq[visit][length][launch];
                for (unsigned mode = PBV_CLOSED_H; mode < PBV_MODES; ++mode) {
                    const struct band a = open[mode - 1], b = open[mode];
                    if (!a.hi || !b.hi || a.lo > b.hi || b.lo > a.hi) {
                        p->header.flags |= BAD_PHASE;
                        continue;
                    }
                    const struct band measured = difference(raw[mode], raw[mode - 1]);
                    const struct band reference = mode == PBV_CLOSED_H ? closed_minus_empty[launch][length] :
                                                                      visible_minus_closed[launch][length];
                    accu_timing_overlaps(measured.lo, measured.hi, reference.lo, reference.hi);
                }
            }

    if (p->header.flags)
        accu_exact(result, p->header.flags, 0);
}

static bool pbv_prepare(struct pbv_packet *p, uint32_t started, unsigned profile,
                        uint32_t magic, unsigned count)
{
    const bool ready = pbd_setup(&p->header, started, profile, magic, 1, sizeof(struct pbv_row), count, 0);
    p->header.full = profile;
    p->origin = PBV_ORIGIN;
    p->line = PBV_LINE;
    p->screen_hash = 0;
    const uint32_t modes[PBV_MODES][3] = {
        {0, 0, PBV_EMPTY}, {PBV_CONTROL, 0, PBV_EMPTY}, {PBV_CONTROL, 0, PBV_VERTICAL},
        {PBV_CONTROL, PBV_HORIZONTAL, PBV_VERTICAL},
    };

    memcpy(p->mode, modes, sizeof modes);
    if (!ready || p->header.asset != PBV_ASSET || p->header.source != PBV_SOURCE) {
        p->header.flags |= BAD_SETUP;
        return false;
    }

    pbv_seed();
    vi[1] = PBV_ORIGIN;
    vi[2] = PBV_WIDTH;
    vi[3] = 1023;
    vi[11] = 0x000e0204;
    vi[12] = 512;
    vi[13] = 1024;
    pcs_install_image(PBV_CODE_BYTES, pbv_anchor);
    return true;
}

static void pbv_finish(struct pbv_packet *p)
{
    accu_vi_stop_scanout();
    vi[9] = 0;
    vi[10] = PBV_EMPTY;
    pbd_final_checks(&p->header);
    if (!pbv_screen_guard(&p->screen_hash))
        p->header.flags |= BAD_DATA;
}

static void pbv_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t started = TICKS_READ();
    const bool full = accu_test_argument() == PBV_FULL;
    const unsigned visits = full ? PBD_VISITS : 1;

    const unsigned cells = full ? PBV_CELLS : 1;
    struct pbv_packet *const p = &PBV_PACKET;
    accu_after_cleanup(pbv_capture);
    if (!pbv_prepare(p, started, full, PBV_MAGIC, visits * PBV_MODES * cells))
        goto finish;
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned i = 0; i < PBV_MODES; ++i) {
            const unsigned video = visit ? PBV_MODES - 1 - i : i;
            if (!pbv_video(video, p->mode[video])) {
                p->header.flags |= BAD_SETUP;
                goto finish;
            }
            for (unsigned j = 0; j < cells; ++j)
                if (!pbv_visit(p, visit, video, visit ? cells - 1 - j : j))
                    goto finish;
            if (!pbv_mode_matches(p->mode[video])) {
                p->header.flags |= BAD_SETUP;
                goto finish;
            }
        }

    pbv_finish(p);
finish:
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;
    accu_exact(result, p->header.flags, 0);
    if (!p->header.flags)
        pbv_score(p, result, visits);
}

static const struct accu_parameter_range pbv_ranges[] = {
    {PBV_FULL, PBV_FULL, 1, "Reciprocal PI length, video, phase and one-shot cursors"},
};
static const struct accu_parameters pbv_parameters = {
    .ranges = pbv_ranges, .range_count = LEN(pbv_ranges),
};
const struct accu_test_meta accu_meta_2478 = {.parameters = &pbv_parameters};
