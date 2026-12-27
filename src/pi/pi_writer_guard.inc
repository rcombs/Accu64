enum {
    PGW_FORWARD = 15, PGW_REVERSE, PGW_VI_FORWARD, PGW_VI_REVERSE, PGW_COMPACT,
    PGW_MAGIC = 0x50475731, /* PGW1 */
    PGW_CAUSE = 0, PGW_PARKED, PGW_SHORT, PGW_TAIL,
    PGW_GUARD_OFFSET = 2 * BOUNDARY + 8,
    PGW_SPAN = 2 * BOUNDARY + 2 * GUARD_BYTES,
    PGW_FULL_LEAD = PRG_LEAD - 1035, PGW_CAUSE_AGE = 5360,
    PGW_HELD = 5968, PGW_SETTLED = 6080, PGW_PERIOD_SCALE = 4096,
};
static const struct {
    uint8_t tails[5];
    int16_t skews[4];
    uint16_t ages[5];
} pgw_plan = {
    .tails = {8, 16, 32, 64, 128},
    .skews = {-64, 0, 24, 64},
    .ages = {5920, 5956, PGW_HELD, 5984, PGW_SETTLED},
};
enum {
    PGW_CONTROLS = 1 + 2 * LEN(pgw_plan.tails),
    PGW_PER_SKEW = LEN(pgw_plan.tails) + LEN(pgw_plan.ages) * PGW_CONTROLS,
    PGW_PER_VISIT = PGW_PER_SKEW * LEN(pgw_plan.skews) * PRD_BANKS,
    PGW_ROWS = PGW_PER_VISIT * PRD_VISITS,
    PGW_SHORT_TAILS = 2, PGW_SHORT_SKEWS = 3, PGW_SHORT_AGES = 2,
    PGW_SHORT_PER_SKEW = PGW_SHORT_TAILS + PGW_SHORT_AGES * (1 + 2 * PGW_SHORT_TAILS),
    PGW_SHORT_ROWS = PGW_SHORT_PER_SKEW * PGW_SHORT_SKEWS * PRD_BANKS,
    PGW_COMPACT_OFFSET = (offsetof(struct prg_packet, rows) +
        LEN(prg_compact) * PRG_ARMS * PRD_BANKS * sizeof(struct prg_row) + 63) & ~63u,
};

struct pgw_row {
    struct prg_row guard;
    int32_t skew;
    uint32_t tail, arm;
};
struct pgw_packet {
    struct prd_header header;
    uint32_t origin, guard_address, vertical, vi_origin;
    struct pgw_row rows[PGW_ROWS];
};
extern const uint32_t pgw_poll[], prg_schedule[], pgw_schedule[];

_Static_assert(sizeof(struct pgw_row) == 252 && offsetof(struct pgw_packet, rows) == 132 &&
               PGW_COMPACT_OFFSET + sizeof(struct pgw_packet) + 64 <= ACCU_probe_packet_BYTES &&
               BUFFER_OFFSET - GUARD_BYTES + PGW_SPAN <= ACCU_semantic_data_BYTES &&
               PGW_GUARD_OFFSET + 4 <= PGW_SPAN - GUARD_BYTES &&
               (BUFFER_OFFSET >> 11) == ((BUFFER_OFFSET + PGW_GUARD_OFFSET) >> 11),
               "PI tail and untouched guard fit on the same RDRAM page");

static unsigned pgw_compensation(const struct prd_header *h, unsigned tail)
{
    /* PBI1's nominal halfword-cycle difference in the same PI domain.
       Four RCP clocks are three Count ticks. The actual WR_LEN stamps
       and the independent Cause cut remain the timing references.
       N64 Programming Manual §27.1 and VR4300 UM §6.3.3. */
    return (BOUNDARY - tail) / 2 * (2 + h->domain[1] + h->domain[3]) * 3 / 4;
}

static void pgw_select(const struct prd_header *h, struct pgw_row *row, unsigned visit, unsigned slot,
                       unsigned skews, unsigned per_skew, bool compact)
{
    const unsigned tails = compact ? PGW_SHORT_TAILS : LEN(pgw_plan.tails);
    const unsigned controls = 1 + 2 * tails;
    const unsigned at = slot % per_skew;
    const bool cause = at < tails;
    const unsigned control = cause ? 0 : (at - tails) % controls;
    row->arm = cause ? PGW_CAUSE : !control ? PGW_PARKED : (control & 1) ? PGW_SHORT : PGW_TAIL;
    const unsigned tail = cause ? at : control ? (control - 1) / 2 : tails - 1;
    row->tail = pgw_plan.tails[compact && tail ? LEN(pgw_plan.tails) - 1 : tail];
    row->skew = pgw_plan.skews[slot / per_skew % skews];
    struct prd_row *const r = &row->guard.sample;
    r->visit = visit;
    r->bank = slot / (per_skew * skews);
    r->page = 1;
    r->bytes = row->arm == PGW_PARKED ? 0 : BOUNDARY + (row->arm == PGW_SHORT ? 0 : row->tail);
    r->lead = PGW_FULL_LEAD + row->skew + pgw_compensation(h, row->tail);
    if (cause)
        r->tap_age = PGW_CAUSE_AGE;
    else {
        const unsigned age = (at - tails) / controls;
        r->tap_age = pgw_plan.ages[compact ? 2 + 2 * age : age];
    }
}

static void pgw_redirect(const uint32_t *from, const uint32_t *to)
{
    const uint32_t branch[] = {0x10000000u | ((to - from - 1) & 0xffffu), 0};
    accu_install_code((void *)PRG_PC(from), branch, sizeof branch);
}

static void pgw_install(void)
{
    accu_install_code(CODE, prg_image, PRG_CODE_BYTES);
    pgw_redirect(prg_poll, pgw_poll);
    pgw_redirect(prg_schedule, pgw_schedule);
}

static void pgw_visit(const struct pgw_packet *p, struct pgw_row *row)
{
    const bool load = row->arm != PGW_CAUSE;
    /* Change only the fixed LW slot. The XOR and Count stamps remain
       in place, and the following Cause poll has no external reads. */
    accu_install_code((void *)PRG_PC(prg_read), load ? prg_read : prg_sham, sizeof *prg_read);
    if (!prg_sample(&p->header, p->origin, &row->guard, PGW_GUARD_OFFSET, PGW_SPAN, load, true,
                    p->guard_address))
        return;
    struct prd_row *const r = &row->guard.sample;
    if (!load && ((row->guard.stamps.cause & IP2) || r->clock.irq.hi - r->clock.irq.lo > 8))
        r->flags |= BAD_IRQ;
    prg_finish(&p->header, r, PGW_SPAN);
}

static const struct pgw_row *pgw_at(const struct pgw_packet *p, unsigned visit,
                                   unsigned per_visit, unsigned slot)
{
    const bool reverse = (visit != 0) ^
        (p->header.profile == PGW_REVERSE || p->header.profile == PGW_VI_REVERSE);
    return &p->rows[visit * per_visit + (reverse ? per_visit - 1 - slot : slot)];
}

static int32_t pgw_duration(const struct pgw_row *row)
{
    const struct prd_read *const t = &row->guard.sample.clock.tap;
    const struct prg_stamps *const s = &row->guard.stamps;
    return 2 * (t->hi - t->lo) + (s->close1 - t->hi) - (s->open1 - s->open0);
}

static struct band pgw_opening(const struct pgw_row *row)
{
    const struct prd_row *const r = &row->guard.sample;
    const struct prg_stamps *const s = &row->guard.stamps;
    const int32_t from_issue = 2 * (r->clock.tap.lo - r->clock.phase[2]) + (s->open1 - s->open0) - 1;
    return (struct band){from_issue - 2 * r->edge.hi - 1, from_issue - 2 * r->edge.lo};
}

static struct band pgw_launch(const struct pgw_row *row)
{
    const struct prd_row *const r = &row->guard.sample;
    return (struct band){-r->edge.hi, (int32_t)(r->clock.offered - r->clock.phase[2]) - r->edge.lo};
}

static struct band pgw_intersect(struct band a, struct band b)
{
    return (struct band){a.lo > b.lo ? a.lo : b.lo, a.hi < b.hi ? a.hi : b.hi};
}

static int pgw_period_direction(const uint8_t *rows, unsigned count, size_t stride,
                                uint32_t base, int32_t fraction)
{
    struct band epoch = {INT32_MIN, INT32_MAX};
    int32_t lower_line = 0, upper_line = 0;
    for (unsigned i = 0; i < count; ++i) {
        const struct pgw_row *const row = (const void *)(rows + i * stride);
        const struct prg_row *const g = &row->guard;
        const struct prd_clock *const c = &g->sample.clock;
        const struct prd_read edges[] = {c->prior, g->stamps.extra[0], g->stamps.extra[1],
                                         c->anchor, c->follow};
        for (unsigned e = 0; e < LEN(edges); ++e) {
            /* Number the opportunities by Count. BANK direction is
               observed separately and can skip invisible toggles. */
            const int32_t line = prd_ordinal(edges[e].hi, base);
            const int32_t whole = line * PRD_BANK_COUNT;
            const int32_t lo = ((int32_t)(edges[e].lo - base) - whole - 1) * PGW_PERIOD_SCALE - line * fraction;
            const int32_t hi = ((int32_t)(edges[e].hi - base) - whole + 1) * PGW_PERIOD_SCALE - line * fraction;
            if (lo > epoch.lo) {
                epoch.lo = lo;
                lower_line = line;
            }
            if (hi < epoch.hi) {
                epoch.hi = hi;
                upper_line = line;
            }
            /* These two constraints can only meet in the direction
               where the lower bound moves toward the upper bound. */
            if (epoch.lo > epoch.hi)
                return lower_line >= upper_line ? 1 : -1;
        }
    }
    return 0;
}

static bool pgw_fit_period(const void *records, unsigned count, size_t stride, struct band *period)
{
    const uint8_t *const rows = records;
    const struct pgw_row *const first_row = records;
    const struct pgw_row *const last_row = (const void *)(rows + (count - 1) * stride);
    const struct prd_read first = first_row->guard.sample.clock.prior;
    const struct prd_read last = last_row->guard.sample.clock.follow;
    const uint32_t base = first.lo;
    const int32_t lines = prd_ordinal(last.hi, base);
    if (lines < 32 || lines > 15000)
        return false;
    const int32_t start = ((int32_t)(last.lo - first.hi) - lines * PRD_BANK_COUNT - 4) * PGW_PERIOD_SCALE / lines - 1;
    const int32_t end = ((int32_t)(last.hi - base) - lines * PRD_BANK_COUNT + 4) * PGW_PERIOD_SCALE / lines + 1;
    if (end - start > 512 || start < -PGW_PERIOD_SCALE || end > PGW_PERIOD_SCALE)
        return false;

    /* The feasible fractions form an interval because every pair of
       epoch constraints gives a linear inequality in the period. */
    int32_t lo = start, hi = end;
    while (lo < hi) {
        const int32_t mid = lo + (hi - lo) / 2;
        if (pgw_period_direction(rows, count, stride, base, mid) > 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (pgw_period_direction(rows, count, stride, base, lo))
        return false;
    period->lo = lo;
    hi = end;
    while (lo < hi) {
        const int32_t mid = lo + (hi - lo + 1) / 2;
        if (pgw_period_direction(rows, count, stride, base, mid) < 0)
            hi = mid - 1;
        else
            lo = mid;
    }
    period->hi = lo;
    return true;
}

struct pgw_stamp { uint32_t count, anchor; int32_t half; };

static struct pgw_stamp pgw_return(const struct pgw_row *r)
{
    const struct prd_clock *const c = &r->guard.sample.clock;
    return (struct pgw_stamp){c->tap.hi, c->anchor.hi, r->guard.stamps.close1 - c->tap.hi - 1};
}

static struct pgw_stamp pgw_open_stamp(const struct pgw_row *r)
{
    const struct prd_clock *const c = &r->guard.sample.clock;
    const struct prg_stamps *const s = &r->guard.stamps;
    return (struct pgw_stamp){c->tap.lo, c->anchor.hi, s->open1 - s->open0 - 1};
}

/* Both observations share an epoch, so only the period uncertainty
   over their intervening opportunities contributes to this contrast. */
static struct band pgw_delta(struct band period, struct pgw_stamp a, struct pgw_stamp b)
{
    const int32_t lines = prd_ordinal(a.anchor, b.anchor);
    const int32_t clocks = 2 * ((int32_t)(a.count - b.count) - lines * PRD_BANK_COUNT) + a.half - b.half;
    const int32_t x = clocks * PGW_PERIOD_SCALE - 2 * lines * period.lo;
    const int32_t y = clocks * PGW_PERIOD_SCALE - 2 * lines * period.hi;
    return x < y ? (struct band){x, y} : (struct band){y, x};
}

static int32_t pgw_floor(int32_t clocks)
{
    return clocks < 0 ? (clocks - PGW_PERIOD_SCALE + 1) / PGW_PERIOD_SCALE : clocks / PGW_PERIOD_SCALE;
}

static struct band pgw_cause_age(const struct pgw_row *row)
{
    /* Count's first stamp before WR_LEN has a fixed CPU half. Use
       that same instruction slot as the origin in both visits. */
    const struct prd_clock *const c = &row->guard.sample.clock;
    return (struct band){c->irq.lo - c->phase[2], c->irq.hi - c->phase[2]};
}

static void pgw_grade_group(struct pgw_packet *p, const struct pgw_row *tail,
                             const struct pgw_row *shorter, const struct pgw_row *parked,
                             const struct pgw_row *cause, struct band period)
{
    const struct band opening = pgw_intersect(pgw_opening(tail),
                                               pgw_intersect(pgw_opening(shorter), pgw_opening(parked)));
    const struct band launch = pgw_intersect(pgw_launch(tail),
                                              pgw_intersect(pgw_launch(shorter), pgw_launch(cause)));
    if (opening.lo > opening.hi || launch.lo > launch.hi) {
        p->header.flags |= BAD_PHASE;
        return;
    }
    const int32_t read = pgw_duration(tail), control = pgw_duration(shorter);
    const int32_t park = pgw_duration(parked);
    const unsigned age = tail->guard.sample.tap_age;
    if (age == PGW_SETTLED) {
        /* At the fixed physical phase, a row opened by the earlier
           full buffer saves eight clocks over the parked control. */
        accu_timing_in_range(read, 36, 36);
        accu_timing_in_range(control, 36, 36);
        accu_timing_in_range(park, 44, 44);
    } else if (age == PGW_HELD && tail->tail == BOUNDARY) {
        /* All three parked visits straddle refresh. The early writer
           has already signaled Cause; the held and late writers have
           not. Keep the smaller tails and edge targets observational. */
        const bool pending = !(tail->guard.stamps.cause & IP2);
        if (tail->skew <= 24 && pending != (tail->skew >= 0))
            p->header.flags |= BAD_IRQ;
        const bool held_launch = tail->skew == 0;
        if (held_launch || tail->skew == 24) {
            if (held_launch)
                accu_timing_in_range(read, 78, 120);
            accu_timing_in_range(park, held_launch ? 60 : 56, 95);
            /* The actual openings can differ within the BANK brackets.
               Compare completed load stamps on their shared clock for
               both the held launch and the later launch. */
            const struct band delay = pgw_delta(period, pgw_return(tail), pgw_return(shorter));
            const struct band bounds = held_launch ? (struct band){10, 50} : (struct band){-24, 22};
            accu_timing_in_range(pgw_floor(delay.lo), bounds.lo, bounds.hi);
            accu_timing_in_range(-pgw_floor(-delay.hi), bounds.lo, bounds.hi);
        }
    }
}

static void pgw_grade(struct pgw_packet *p, unsigned skews, unsigned per_skew,
                      unsigned per_visit, bool compact)
{
    const unsigned tails = compact ? PGW_SHORT_TAILS : LEN(pgw_plan.tails);
    const unsigned ages = compact ? PGW_SHORT_AGES : LEN(pgw_plan.ages);
    struct band compact_period = {0, 0};
    if (compact && !pgw_fit_period(&p->rows, p->header.complete, sizeof p->rows[0], &compact_period)) {
        p->header.flags |= BAD_PHASE;
        return;
    }
    for (unsigned visit = 0; visit < (compact ? 1 : PRD_VISITS); ++visit)
        for (unsigned bank = 0; bank < PRD_BANKS; ++bank) {
            const unsigned bank_rows = skews * per_skew;
            const unsigned first = bank * bank_rows;
            struct band period = compact_period;
            if (!compact) {
                const struct pgw_row *const a = pgw_at(p, visit, per_visit, first);
                const struct pgw_row *const b = pgw_at(p, visit, per_visit, first + bank_rows - 1);
                /* Keep ordinal inference local to one contiguous BANK sweep. */
                if (!pgw_fit_period(a < b ? a : b, bank_rows, sizeof p->rows[0], &period)) {
                    p->header.flags |= BAD_PHASE;
                    return;
                }
            }
            for (unsigned skew = 0; skew < skews; ++skew) {
                const unsigned base = first + skew * per_skew;
                for (unsigned n = 0; n < tails; ++n) {
                    const struct pgw_row *const cause = pgw_at(p, visit, per_visit, base + n);
                    if (skew == 1 || skew == 2) {
                        const struct pgw_row *const quiet = pgw_at(p, visit, per_visit, first + n);
                        const struct band delay = difference(pgw_cause_age(cause), pgw_cause_age(quiet));
                        /* Keep all in-ROM timing results in CPU clocks. */
                        accu_timing_overlaps(2 * delay.lo, 2 * delay.hi,
                                             skew == 1 ? 6 : -24, skew == 1 ? 64 : 24);
                    }
                    for (unsigned age = 0; age < ages; ++age) {
                        const unsigned slot = base + tails + age * (1 + 2 * tails);
                        const struct pgw_row *const parked = pgw_at(p, visit, per_visit, slot);
                        const struct pgw_row *const shorter = pgw_at(p, visit, per_visit, slot + 1 + 2 * n);
                        const struct pgw_row *const tail = pgw_at(p, visit, per_visit, slot + 2 + 2 * n);
                        pgw_grade_group(p, tail, shorter, parked, cause, period);
                    }
                }
            }
        }
}

static void pgw_header(struct pgw_packet *p, unsigned profile)
{
    p->header.magic = PGW_MAGIC;
    p->header.version = 2;
    p->header.profile = profile;
    p->header.expected = profile == PGW_COMPACT ? PGW_SHORT_ROWS : PGW_ROWS;
    p->header.complete = 0;
    p->header.stride = sizeof(struct pgw_row);
    p->header.code_bytes = PRG_CODE_BYTES;
    p->header.offer_pc = PRG_PC(prg_offer);
    p->header.poll_pc = PRG_PC(pgw_poll);
    p->header.tap_pc = PRG_PC(prg_read);
    p->origin = 0;
    p->guard_address = p->header.destination + PGW_GUARD_OFFSET;
}

static void pgw_collect(struct pgw_packet *p, struct accu_result *result, uint32_t start)
{
    const unsigned profile = p->header.profile;
    const bool compact = profile == PGW_COMPACT;
    const unsigned skews = compact ? PGW_SHORT_SKEWS : LEN(pgw_plan.skews);
    const unsigned per_skew = compact ? PGW_SHORT_PER_SKEW : PGW_PER_SKEW;
    const unsigned per_visit = compact ? PGW_SHORT_ROWS : PGW_PER_VISIT;
    p->header.vi_control = vi[0];
    p->header.h_start = vi[9];
    p->header.current = vi[4];
    p->vertical = vi[10];
    p->vi_origin = vi[1];
    if (p->header.h_start || p->vertical != 0x03ff0000)
        p->header.flags |= BAD_SETUP;
    if (!p->header.flags) {
        pgw_install();
        for (unsigned i = 0; i < p->header.expected; ++i) {
            const unsigned visit = i / per_visit, step = i % per_visit;
            const bool reverse = (visit != 0) ^ (profile == PGW_REVERSE || profile == PGW_VI_REVERSE);
            struct pgw_row *const row = &p->rows[p->header.complete++];
            *row = (struct pgw_row){0};
            pgw_select(&p->header, row, visit, reverse ? per_visit - 1 - step : step,
                       skews, per_skew, compact);
            pgw_visit(p, row);
            p->header.flags |= row->guard.sample.flags;
            if (row->guard.sample.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
                break;
        }
    }
    p->header.ri_after = *ri;
    if (!(p->header.ri_after & PRD_REFRESH) || p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;
    if (!p->header.flags)
        pgw_grade(p, skews, per_skew, per_visit, compact);
    p->header.elapsed = TICKS_READ() - start;
    accu_exact(result, p->header.flags, 0);
}

static void pgw_run(struct accu_result *result, unsigned profile)
{
    struct pgw_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const uint32_t start = TICKS_READ();
    p->header = prd_configure(PGW_ROWS, profile);
    pgw_header(p, profile);
    if (!p->header.flags && !accu_rdp_entry_phase(&p->origin))
        p->header.flags = BAD_SETUP;
    if (!p->header.flags && (profile == PGW_VI_FORWARD || profile == PGW_VI_REVERSE)) {
        vi[1] = PhysicalAddr(ACCU_SCRATCH(semantic_data) + 0x1000);
        vi[2] = 320;
        vi[12] = 0x200;
        vi[13] = 0x400;
        if (!accu_vi_start_scanout(0x13016, 0, 0x03ff0000))
            p->header.flags = BAD_SETUP;
    }
    pgw_collect(p, result, start);
    accu_probe_capture(PRD_ID, p, offsetof(struct pgw_packet, rows) + p->header.complete * sizeof p->rows[0]);
}

static bool pgw_compact(struct accu_result *result, const struct prd_header *parent, uint32_t origin)
{
    struct pgw_packet *const p = (void *)(ACCU_SCRATCH(probe_packet) + PGW_COMPACT_OFFSET);
    p->header = *parent;
    pgw_header(p, PGW_COMPACT);
    p->origin = origin;
    pgw_collect(p, result, TICKS_READ());
    /* The runner publishes the collected timing after this capture. */
    const struct accu_result timing = accu_timing_checkpoint();
    if (!p->header.flags && !accu_outside(&timing))
        return false;
    accu_probe_capture(PRG_ID, p, offsetof(struct pgw_packet, rows) + p->header.complete * sizeof p->rows[0]);
    return true;
}
