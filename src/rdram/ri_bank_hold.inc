/* A single RI read and a dependent KSEG1 load independently bracket the
   visible BANK cutoff and the RAM hold. Only VI_CONTROL differs between
   the stopped and empty-window treatments. */
enum {
    RBH_FORWARD = 8, RBH_REVERSE, RBH_MAGIC = 0x52424831, /* RBH1 */
    RBH_CONTROL = 0x13016, RBH_EMPTY = 0x03ff0000, RBH_ORIGIN = 0x1a7000,
};
enum { RBH_BANK, RBH_PARKED, RBH_RESIDENT, RBH_ARMS };
static const int16_t rbh_offsets[] = {
    -144, -56, -44, -36, -28, -24, -20, -18, -16, -14, -12, -10, -8, -6, -4, -2,
    0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 34, 36, 38,
    40, 42, 44, 48, 56, 64, 144,
};
static const int16_t rbh_markers[] = {-12, -8, -6, -4, -2, 0, 4};
enum {
    RBH_SWEEP = ARRAY_COUNT(rbh_offsets) * 2 * 2 * RBH_ARMS,
    RBH_MARKERS = ARRAY_COUNT(rbh_markers) * 2 * 2,
    RBH_PER_MODE = RBH_SWEEP + RBH_MARKERS, RBH_VISITS = 2 * RBH_PER_MODE,
    RBH_MARKER_WAIT = 32768u * RCS_PERIOD,
};

struct rbh_packet {
    uint32_t magic, version, profile, expected, count, errors, duration, ri, ri_after, select;
    uint32_t code, load_pc, origin, data, prime, h_start, v_start, h_sync, v_sync, leap;
    uint32_t control[2], pi_before, pi_after;
    struct demand_visit rows[RBH_VISITS];
};

extern const uint32_t rbh_sampler[], rbh_load[];
static volatile uint32_t *const rbh_vi = (void *)0xa4400000u;
static volatile const uint32_t *const rbh_pi = (void *)0xa4600010u;

_Static_assert(offsetof(struct rbh_packet, rows) == 96 && sizeof(struct rbh_packet) <= ACCU_probe_packet_BYTES,
               "RBH1 packet placement");
_Static_assert((RBH_DATA & 0x1ffff800) == (RBH_PRIME & 0x1ffff800) &&
               RBH_DATA >= ACCU_SCRATCH_BASE + ACCU_semantic_data_OFFSET &&
               RBH_DATA < (RBH_ORIGIN | 0x80000000u) && (RBH_ORIGIN | 0x80000000u) + 16 <=
                   ACCU_SCRATCH_BASE + ACCU_semantic_data_OFFSET + ACCU_semantic_data_BYTES,
               "RBH1 same-page probe and separate VI origin");

static bool rbh_video(volatile struct rbh_packet *p, unsigned mode)
{
    /* Cross a field with no pixels before the timed state. The running
       arm uses PGW1's origin and scales; both use the same NTSC timing. */
    accu_probe_park_ntsc_video();
    rbh_vi[1] = RBH_ORIGIN;
    rbh_vi[2] = 320;
    rbh_vi[12] = 512;
    rbh_vi[13] = 1024;
    if (!accu_vi_start_scanout(RBH_CONTROL, 0, RBH_EMPTY))
        return false;
    if (!mode)
        accu_vi_stop_scanout();
    p->control[mode] = rbh_vi[0];
    p->h_start = rbh_vi[9];
    p->v_start = rbh_vi[10];
    p->h_sync = rbh_vi[7];
    p->v_sync = rbh_vi[6];
    p->leap = rbh_vi[8];
    return p->control[mode] == (mode ? RBH_CONTROL : 0) &&
           !p->h_start && p->v_start == RBH_EMPTY && rbh_vi[1] == RBH_ORIGIN &&
           p->h_sync == 3093 && p->v_sync == 525 && p->leap == 0x0c150c15;
}

static void rbh_visit(volatile struct rbh_packet *p, unsigned arm, unsigned group, int offset)
{
    volatile struct demand_visit *const v = &p->rows[p->count++];
    volatile struct demand_trace *const s = &v->trace;
    prepare_demand(s, p->origin, arm == RBH_RESIDENT ? RCD_HIT : RCD_WORD,
                   group % 2, offset, 3 * (group / 2 % 2), RBH_PRIME);
    s->port = arm == RBH_BANK ? RI_REFRESH : arm == RBH_PARKED ? RBH_DATA | 0x20000000 : RBH_DATA;
    ((void (*)(volatile struct demand_trace *, void *))CODE)(s, CODE);
    v->errors = grade_demand(v, p->ri, RBH_DATA);
    p->errors |= v->errors;
}

enum { RBH_QUIET = 37, RBH_SCALE = 16384, RBH_PERIOD16 = 16 * RCS_PERIOD + 3 };
enum { RBH_BIT, RBH_ONSET, RBH_SETTLED, RBH_RETURN, RBH_CUTS };
struct rbh_band { int32_t lo, hi; };
struct rbh_fit { struct rbh_band edge[RBH_CUTS]; };

static int32_t rbh_line(int32_t count)
{
    /* The measured 525/3093 cadence is near 2979 + 3/16 Count.
       Use it only to label edges. Fit the period from the raw timestamps. */
    return (16ll * count + RBH_PERIOD16 / 2) / RBH_PERIOD16;
}

static int32_t rbh_floor(int32_t value)
{
    return value < 0 ? (value - RBH_SCALE + 1) / RBH_SCALE : value / RBH_SCALE;
}

static void rbh_score_band(struct rbh_band sample, struct rbh_band expected)
{
    accu_timing_overlaps(rbh_floor(sample.lo), -rbh_floor(-sample.hi), expected.lo, expected.hi);
}

static int32_t rbh_time(int32_t count, int32_t line, int32_t half, int32_t fraction)
{
    return (2 * (count - line * RCS_PERIOD) + half) * RBH_SCALE - line * fraction;
}

static struct rbh_band rbh_subtract(struct rbh_band a, struct rbh_band b)
{
    return (struct rbh_band){a.lo - b.hi, a.hi - b.lo};
}

static void rbh_include(struct rbh_band *band, int32_t lo, int32_t hi)
{
    if (lo < band->lo)
        band->lo = lo;
    if (hi > band->hi)
        band->hi = hi;
}

static void rbh_constrain(struct rbh_band *band, int32_t sample, bool next)
{
    if (next && sample + RBH_SCALE < band->hi)
        band->hi = sample + RBH_SCALE;
    if (!next && sample - RBH_SCALE > band->lo)
        band->lo = sample - RBH_SCALE;
}

static bool rbh_observe_edges(const volatile struct read *edges, unsigned count, uint32_t base,
                              int32_t fraction, struct rbh_band *epoch)
{
    for (unsigned i = 0; i < count; ++i) {
        const volatile struct read *const e = &edges[i];
        const int32_t line = rbh_line(e->hi - base);
        const int32_t lo = rbh_time(e->lo - base, line, -2, fraction);
        const int32_t hi = rbh_time(e->hi - base, line, 3, fraction);
        if (lo > epoch->lo)
            epoch->lo = lo;
        if (hi < epoch->hi)
            epoch->hi = hi;
        if (epoch->lo > epoch->hi)
            return false;
    }
    return true;
}

static void rbh_observe_cut(struct rbh_fit *fit, const volatile struct demand_visit *v,
                            uint32_t base, int32_t fraction)
{
    const volatile struct demand_trace *const s = &v->trace;
    const int32_t line = rbh_line(s->edge - base);
    const int32_t half = s->stamp[1] - s->stamp[0]; /* Final stamp's half plus the LW slot. */
    const int32_t issue = rbh_time(s->stamp[2] - base, line, half, fraction);
    if (s->port == RI_REFRESH) {
        rbh_constrain(&fit->edge[RBH_BIT], issue, (s->value ^ s->pre[3].value) & BANK);
    } else if (s->kind == RCD_WORD) {
        const bool delayed = v->clocks > RBH_QUIET;
        if (delayed || s->offset <= 20)
            rbh_constrain(&fit->edge[RBH_ONSET], issue, delayed);
        if (delayed || s->offset > 20)
            rbh_constrain(&fit->edge[RBH_SETTLED], issue, !delayed);
        if (delayed && s->offset >= 12 && s->offset <= 30) {
            const int32_t returned = issue + (int32_t)(v->clocks - RBH_QUIET) * RBH_SCALE;
            rbh_include(&fit->edge[RBH_RETURN], returned, returned);
        }
    }
}

static bool rbh_fit_mode(const volatile struct demand_visit *rows, struct rbh_fit result[4])
{
    const volatile struct read *const first = &rows[0].trace.pre[0];
    const volatile struct read *const last = &rows[RBH_PER_MODE - 1].trace.post[RCS_POST_COUNT - 1];
    const uint32_t base = first->lo;
    const int32_t age = last->hi - base;
    if (age < RBH_MARKER_WAIT || age > RBH_MARKER_WAIT + 30000000)
        return false;
    const int32_t ordinal = rbh_line(age);
    const int32_t start = (rbh_time(last->lo - base, ordinal, -6, 0) -
                           rbh_time(first->hi - base, 0, 0, 0)) / ordinal - 1;
    const int32_t end = rbh_time(age, ordinal, 6, 0) / ordinal + 1;
    if (start > end || end - start > 512 || start < -RBH_SCALE || end > RBH_SCALE)
        return false;

    for (unsigned group = 0; group < 4; ++group)
        for (unsigned cut = RBH_ONSET; cut < RBH_CUTS; ++cut)
            result[group].edge[cut] = (struct rbh_band){INT32_MAX, INT32_MIN};
    bool found = false;
    for (int32_t fraction = start; fraction <= end; ++fraction) {
        struct rbh_fit fits[4];
        for (unsigned group = 0; group < 4; ++group) {
            for (unsigned cut = RBH_BIT; cut < RBH_RETURN; ++cut)
                fits[group].edge[cut] = (struct rbh_band){INT32_MIN, INT32_MAX};
            fits[group].edge[RBH_RETURN] = (struct rbh_band){INT32_MAX, INT32_MIN};
        }
        struct rbh_band epoch = {INT32_MIN, INT32_MAX};
        unsigned i;
        for (i = 0; i < RBH_PER_MODE; ++i) {
            const volatile struct demand_visit *const v = &rows[i];
            const volatile struct demand_trace *const s = &v->trace;
            /* Brackets fit a clock of opportunities. Gaps between visits
               leave BANK parity unobserved; direction comes from each shot. */
            if (!rbh_observe_edges(s->pre, RCS_PRE_COUNT, base, fraction, &epoch) ||
                !rbh_observe_edges(s->post, RCS_POST_COUNT, base, fraction, &epoch))
                break;
            const unsigned group = 2 * (s->phase != 0) + (s->bank != 0);
            rbh_observe_cut(&fits[group], v, base, fraction);
        }
        if (i != RBH_PER_MODE)
            continue;
        bool complete = true;
        for (unsigned group = 0; group < 4; ++group)
            for (unsigned cut = 0; cut < RBH_CUTS; ++cut) {
                const struct rbh_band b = fits[group].edge[cut];
                complete &= b.lo != INT32_MIN && b.hi != INT32_MAX && b.lo <= b.hi;
            }
        if (!complete)
            continue;

        /* The arbitrary epoch and its bracket cancel in the difference
           between two cuts on this same fitted clock. Union every fit. */
        found = true;
        for (unsigned group = 0; group < 4; ++group)
            for (unsigned cut = RBH_ONSET; cut < RBH_CUTS; ++cut) {
                const struct rbh_band b = rbh_subtract(fits[group].edge[cut], fits[group].edge[RBH_BIT]);
                rbh_include(&result[group].edge[cut], b.lo, b.hi);
            }
    }
    return found;
}

static void rbh_grade(struct accu_result *result, volatile struct rbh_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct demand_visit *const v = &p->rows[i];
        if (v->trace.kind == RCD_HIT)
            accu_timing_check(result, v->clocks, 5, 5);
        else if (v->trace.port != RI_REFRESH && (v->trace.offset == -144 || v->trace.offset == 144))
            accu_timing_check(result, v->clocks, RBH_QUIET, RBH_QUIET);
    }
    struct rbh_fit off[4], empty[4];
    const bool reverse = p->profile == RBH_REVERSE;
    if (!rbh_fit_mode(&p->rows[reverse ? RBH_PER_MODE : 0], off) ||
        !rbh_fit_mode(&p->rows[reverse ? 0 : RBH_PER_MODE], empty)) {
        p->errors |= BAD_TRACE;
        accu_exact(result, p->errors, 0);
        return;
    }
    static const struct rbh_band admitted[RBH_CUTS] = {
        [RBH_ONSET] = {-8, 14}, [RBH_SETTLED] = {68, 103}, [RBH_RETURN] = {72, 99},
    };
    static const uint8_t max_width[RBH_CUTS] = {
        [RBH_ONSET] = 24, [RBH_SETTLED] = 26, [RBH_RETURN] = 20,
    };
    for (unsigned group = 0; group < 4; ++group)
        for (unsigned cut = RBH_ONSET; cut < RBH_CUTS; ++cut) {
            const struct rbh_band a = off[group].edge[cut], b = empty[group].edge[cut];
            const struct rbh_band shift = rbh_subtract(b, a);
            rbh_score_band(a, admitted[cut]);
            rbh_score_band(b, admitted[cut]);
            accu_timing_at_most(-rbh_floor(a.lo - a.hi), max_width[cut]);
            accu_timing_at_most(-rbh_floor(b.lo - b.hi), max_width[cut]);
            rbh_score_band(shift, (struct rbh_band){-4, 4});
        }
}

static void ri_bank_hold(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    const bool reverse = profile == RBH_REVERSE;
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_clear_buffers(PACKET, sizeof(struct rbh_packet));
    volatile struct rbh_packet *const p = UncachedAddr(PACKET);
    p->magic = RBH_MAGIC;
    p->version = 3;
    p->profile = profile;
    p->expected = RBH_VISITS;
    p->code = (uintptr_t)CODE;
    p->load_pc = p->code + 4 * (rbh_load - rbh_sampler);
    p->data = RBH_DATA;
    p->prime = RBH_PRIME;
    p->ri = refresh_read(RI_REFRESH);
    p->select = refresh_read(RI_SELECT);
    p->pi_before = *rbh_pi;
    uint32_t origin;
    if (!(p->ri & ENABLE) || (p->pi_before & 15) || !accu_probe_quiet_ntsc_video() ||
            !accu_rdp_entry_phase(&origin)) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    p->origin = origin;
    data_cache_hit_writeback_invalidate((void *)(RBH_DATA & ~15u), 16);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)RBH_PRIME), 16);
    refresh_write(RBH_DATA | 0x20000000, DATA_WORD);
    refresh_write(RBH_PRIME, RCD_PRIME_WORD);
    accu_install_code(CODE, rbh_sampler, RCD_BYTES);
    for (unsigned pass = 0; pass < 2; ++pass) {
        if (!rbh_video(p, pass ^ reverse)) {
            p->errors |= BAD_SETUP;
            break;
        }
        for (unsigned i = 0; i < RBH_SWEEP; ++i) {
            const unsigned cell = reverse ? RBH_SWEEP - 1 - i : i;
            rbh_visit(p, cell % RBH_ARMS, cell / RBH_ARMS, rbh_offsets[cell / (4 * RBH_ARMS)]);
            if (!p->rows[p->count - 1].trace.stage)
                goto done;
        }
        /* Revisit the single-read cutoff far enough away to constrain
           the fractional line period without a faster RI poll. */
        const uint32_t wait = TICKS_READ();
        while (TICKS_READ() - wait < RBH_MARKER_WAIT) {}
        for (unsigned i = 0; i < RBH_MARKERS; ++i) {
            const unsigned cell = reverse ? RBH_MARKERS - 1 - i : i;
            rbh_visit(p, RBH_BANK, cell, rbh_markers[cell / 4]);
            if (!p->rows[p->count - 1].trace.stage)
                goto done;
        }
    }
    if (refresh_read(RBH_DATA | 0x20000000) != DATA_WORD || refresh_read(RBH_PRIME) != RCD_PRIME_WORD)
        p->errors |= BAD_VALUE;

done:
    p->ri_after = refresh_read(RI_REFRESH);
    p->pi_after = *rbh_pi;
    if (p->count != p->expected || !ri_metadata(p->ri_after, p->ri) ||
            p->select != refresh_read(RI_SELECT) || (p->pi_after & 15) || accu_refresh_devices_busy())
        p->errors |= BAD_SETUP;
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        rbh_grade(result, p);
    p->duration = TICKS_READ() - start;
    accu_probe_capture(ID, (const void *)p, offsetof(struct rbh_packet, rows) + p->count * sizeof p->rows[0]);
}
