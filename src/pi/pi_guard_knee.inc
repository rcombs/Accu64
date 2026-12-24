/* Compare the return of the parked CPU load against a same-launch
   128-byte control while refresh holds the PI's final write. */
enum {
    PGK_FORWARD = 20, PGK_REVERSE, PGK_MAGIC = 0x50474b31, /* PGK1 */
    PGK_SHORT_CAUSE = 4, PGK_SHORT_CAUSE_AGE = 3500, PGK_CHIP_OFFSET = 0x400000,
};
#define PGK_PRIME_WORD UINT32_C(0x3d94c261)
static const uint8_t pgk_near_tails[] = {8, 24, 32, 40, 48, 56, 64, 128};
static const uint8_t pgk_far_tails[] = {8, 40, 128};
static const uint16_t pgk_ages[] = {5956, PGW_HELD, 5984, PGW_SETTLED};
enum {
    PGK_PER_TAIL = 2 + 2 * LEN(pgk_ages),
    PGK_NEAR = LEN(pgk_ages) + LEN(pgk_near_tails) * PGK_PER_TAIL,
    PGK_FAR = LEN(pgk_ages) + LEN(pgk_far_tails) * PGK_PER_TAIL,
    PGK_PER_BANK = PGK_NEAR + PGK_FAR, PGK_PER_VISIT = PGK_PER_BANK * PRD_BANKS,
    PGK_ROWS = PGK_PER_VISIT * PRD_VISITS,
    PGK_SCALE = 4096, PGK_HELD_TAPS = 2,
};

struct pgk_live {
    struct prg_clock pgw;
    uint32_t port;
    struct prd_read prime;
};
struct pgk_row {
    struct pgw_row writer;
    struct prd_read prime;
    uint32_t device;
};
struct pgk_packet {
    struct prd_header header;
    uint32_t origin, guard[2], vertical, prime_port;
    struct band period;
    struct pgk_row rows[PGK_ROWS];
};
extern const uint32_t pgk_anchor_return[], pgk_prime[];
#define PGK_LIVE (*(struct pgk_live *)(ACCU_SCRATCH(isolated_fill_live) + PRD_CLOCK_OFFSET))

_Static_assert(PGK_PER_TAIL == 2 + 2 * LEN(pgk_ages) && sizeof(struct pgk_row) == 268 &&
               offsetof(struct pgk_packet, rows) == 144 && sizeof(struct pgk_packet) + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct pgk_live, port) == PGK_PRIME_PORT && offsetof(struct pgk_live, prime) == PGK_PRIME &&
               PRD_CLOCK_OFFSET + sizeof PGK_LIVE <= ACCU_isolated_fill_live_BYTES,
               "PGK1 same-slot guard and prime trace placement");

static void pgk_select(const struct prd_header *p, struct pgk_row *row, unsigned visit, unsigned slot)
{
    struct pgw_row *const w = &row->writer;
    struct prd_row *const r = &w->guard.sample;
    r->visit = visit;
    r->bank = slot / PGK_PER_BANK;
    slot %= PGK_PER_BANK;
    row->device = slot >= PGK_NEAR;
    const uint8_t *tails = row->device ? pgk_far_tails : pgk_near_tails;
    if (row->device)
        slot -= PGK_NEAR;
    r->page = 1;
    if (slot < LEN(pgk_ages)) {
        w->arm = PGW_PARKED;
        w->tail = BOUNDARY;
        r->tap_age = pgk_ages[slot];
    } else {
        slot -= LEN(pgk_ages);
        w->tail = tails[slot / PGK_PER_TAIL];
        const unsigned cut = slot % PGK_PER_TAIL;
        if (cut < 2) {
            w->arm = cut ? PGW_CAUSE : PGK_SHORT_CAUSE;
            r->tap_age = cut ? PGW_CAUSE_AGE : PGK_SHORT_CAUSE_AGE;
        } else {
            w->arm = cut & 1 ? PGW_TAIL : PGW_SHORT;
            r->tap_age = pgk_ages[(cut - 2) / 2];
        }
        r->bytes = BOUNDARY + ((w->arm == PGW_TAIL || w->arm == PGW_CAUSE) ? w->tail : 0);
    }
    r->lead = PGW_FULL_LEAD + pgw_compensation(p, w->tail);
}

static void pgk_visit(const struct pgk_packet *p, struct pgk_row *row)
{
    struct pgw_row *const w = &row->writer;
    struct prd_row *const r = &w->guard.sample;
    const bool load = w->arm != PGW_CAUSE && w->arm != PGK_SHORT_CAUSE;
    accu_install_code((void *)PRG_PC(prg_read), load ? prg_read : prg_sham, sizeof *prg_read);
    if (!prg_sample(&p->header, p->origin, &w->guard, PGW_GUARD_OFFSET, PGW_SPAN, load, true,
                    p->guard[row->device]))
        return;
    if (row->device) {
        row->prime = PGK_LIVE.prime;
        const struct prd_clock *const c = &r->clock;
        if (row->prime.word != PGK_PRIME_WORD || row->prime.hi - row->prime.lo > 48 ||
            row->prime.lo - c->anchor.hi - PGK_PRIME_AGE > 12 || c->phase[2] - row->prime.hi < 400)
            r->flags |= BAD_DATA;
    }
    if (!load && ((w->guard.stamps.cause & IP2) || r->clock.irq.hi - r->clock.irq.lo > 8))
        r->flags |= BAD_IRQ;
    prg_finish(&p->header, r, PGW_SPAN);
}

static const struct pgw_row *pgk_at(const struct pgk_packet *p, unsigned visit, unsigned slot)
{
    const bool reverse = (visit != 0) ^ (p->header.profile == PGK_REVERSE);
    return &p->rows[visit * PGK_PER_VISIT + (reverse ? PGK_PER_VISIT - 1 - slot : slot)].writer;
}

static bool pgk_fit_period(struct pgk_packet *p)
{
    const struct prd_read first = p->rows[0].writer.guard.sample.clock.prior;
    const struct prd_read last = p->rows[PGK_ROWS - 1].writer.guard.sample.clock.follow;
    const uint32_t base = first.lo;
    const int32_t lines = prd_ordinal(last.hi, base);
    if (lines < 32 || lines > 15000)
        return false;
    const int32_t start = ((int32_t)(last.lo - first.hi) - lines * PRD_BANK_COUNT - 4) * PGK_SCALE / lines - 1;
    const int32_t end = ((int32_t)(last.hi - base) - lines * PRD_BANK_COUNT + 4) * PGK_SCALE / lines + 1;
    if (end - start > 512 || start < -PGK_SCALE || end > PGK_SCALE)
        return false;

    p->period = (struct band){INT32_MAX, INT32_MIN};
    for (int32_t fraction = start; fraction <= end; ++fraction) {
        struct band epoch = {INT32_MIN, INT32_MAX};
        for (unsigned i = 0; i < PGK_ROWS && epoch.lo <= epoch.hi; ++i) {
            const struct prg_row *const g = &p->rows[i].writer.guard;
            const struct prd_clock *const c = &g->sample.clock;
            const struct prd_read edges[] = {c->prior, g->stamps.extra[0], g->stamps.extra[1],
                                             c->anchor, c->follow};
            for (unsigned e = 0; e < LEN(edges); ++e) {
                /* Number the opportunities by Count. BANK direction is
                   observed separately and can skip invisible toggles. */
                const int32_t line = prd_ordinal(edges[e].hi, base);
                const int32_t whole = line * PRD_BANK_COUNT;
                const int32_t lo = ((int32_t)(edges[e].lo - base) - whole - 1) * PGK_SCALE - line * fraction;
                const int32_t hi = ((int32_t)(edges[e].hi - base) - whole + 1) * PGK_SCALE - line * fraction;
                epoch = pgw_intersect(epoch, (struct band){lo, hi});
            }
        }
        if (epoch.lo <= epoch.hi) {
            if (p->period.lo > fraction)
                p->period.lo = fraction;
            p->period.hi = fraction;
        }
    }
    return p->period.lo <= p->period.hi;
}

struct pgk_stamp { uint32_t count, anchor; int32_t half; };

static struct pgk_stamp pgk_return(const struct pgw_row *r)
{
    const struct prd_clock *const c = &r->guard.sample.clock;
    return (struct pgk_stamp){c->tap.hi, c->anchor.hi, r->guard.stamps.close1 - c->tap.hi - 1};
}

static struct pgk_stamp pgk_open(const struct pgw_row *r)
{
    const struct prd_clock *const c = &r->guard.sample.clock;
    const struct prg_stamps *const s = &r->guard.stamps;
    return (struct pgk_stamp){c->tap.lo, c->anchor.hi, s->open1 - s->open0 - 1};
}

static struct pgk_stamp pgk_irq(const struct pgw_row *r, bool latest)
{
    const struct prd_clock *const c = &r->guard.sample.clock;
    return (struct pgk_stamp){latest ? c->irq.hi : c->irq.lo, c->anchor.hi, latest};
}

/* Both observations share an epoch, so only the period uncertainty
   over their intervening opportunities contributes to this contrast. */
static struct band pgk_delta(const struct pgk_packet *p, struct pgk_stamp a, struct pgk_stamp b)
{
    const int32_t lines = prd_ordinal(a.anchor, b.anchor);
    const int32_t clocks = 2 * ((int32_t)(a.count - b.count) - lines * PRD_BANK_COUNT) + a.half - b.half;
    const int32_t x = clocks * PGK_SCALE - 2 * lines * p->period.lo;
    const int32_t y = clocks * PGK_SCALE - 2 * lines * p->period.hi;
    return x < y ? (struct band){x, y} : (struct band){y, x};
}

static int32_t pgk_floor(int32_t clocks)
{
    return clocks < 0 ? (clocks - PGK_SCALE + 1) / PGK_SCALE : clocks / PGK_SCALE;
}

static void pgk_check(struct band measured, int32_t min, int32_t max)
{
    accu_timing_overlaps(pgk_floor(measured.lo), -pgk_floor(-measured.hi), min, max);
}

static void pgk_check_knee(const struct band charges[2][LEN(pgk_near_tails)][PGK_HELD_TAPS])
{
    for (unsigned age = 0; age < PGK_HELD_TAPS; ++age) {
        const struct band forty = charges[0][3][age];
        for (unsigned tail = 0; tail < 3; ++tail)
            pgk_check(difference(forty, charges[0][tail][age]), -3, 3);
        pgk_check(difference(charges[0][4][age], forty), -2, 4);
        pgk_check(difference(charges[0][5][age], forty), 0, 6);
        pgk_check(difference(charges[0][6][age], forty), 2, 8);
        pgk_check(difference(charges[0][7][age], forty), 13, 20);
        pgk_check(difference(charges[1][0][age], charges[0][0][age]), -5, 5);
        pgk_check(difference(charges[1][1][age], forty), -5, 5);
        pgk_check(difference(charges[1][2][age], charges[0][7][age]), -5, 5);
    }
}

static void pgk_grade(struct accu_result *result, struct pgk_packet *p)
{
    static const uint8_t near[][2] = {{9, 12}, {9, 12}, {9, 12}, {9, 12}, {10, 15}, {12, 16}, {13, 17}, {25, 29}};
    static const uint8_t far[][2] = {{7, 13}, {7, 13}, {25, 30}};
    if (!pgk_fit_period(p)) {
        p->header.flags |= BAD_PHASE;
        accu_exact(result, p->header.flags, 0);
        return;
    }
    for (unsigned visit = 0; visit < PRD_VISITS; ++visit)
        for (unsigned bank = 0; bank < PRD_BANKS; ++bank) {
            struct band charges[2][LEN(pgk_near_tails)][PGK_HELD_TAPS];
            for (unsigned device = 0; device < 2; ++device) {
                const unsigned start = bank * PGK_PER_BANK + (device ? PGK_NEAR : 0);
                const unsigned tails = device ? LEN(pgk_far_tails) : LEN(pgk_near_tails);
                for (unsigned k = 0; k < tails; ++k) {
                    const unsigned base = start + LEN(pgk_ages) + k * PGK_PER_TAIL;
                    const struct pgw_row *const short_cause = pgk_at(p, visit, base);
                    const struct pgw_row *const tail_cause = pgk_at(p, visit, base + 1);
                    for (unsigned age = 0; age < LEN(pgk_ages); ++age) {
                        const struct pgw_row *const parked = pgk_at(p, visit, start + age);
                        const struct pgw_row *const short_read = pgk_at(p, visit, base + 2 + 2 * age);
                        const struct pgw_row *const tail_read = pgk_at(p, visit, base + 3 + 2 * age);
                        struct band launch = pgw_intersect(pgw_launch(short_cause), pgw_launch(tail_cause));
                        launch = pgw_intersect(launch, pgw_intersect(pgw_launch(short_read), pgw_launch(tail_read)));
                        const struct band opening = pgw_intersect(pgw_opening(parked),
                            pgw_intersect(pgw_opening(short_read), pgw_opening(tail_read)));
                        if (launch.lo > launch.hi || opening.lo > opening.hi)
                            p->header.flags |= BAD_PHASE;
                        if (pgk_ages[age] == PGW_SETTLED) {
                            accu_timing_in_range(pgw_duration(short_read), 36, 36);
                            accu_timing_in_range(pgw_duration(tail_read), 36, 36);
                            accu_timing_in_range(pgw_duration(parked), device ? 36 : 44, device ? 36 : 44);
                        } else if (age < PGK_HELD_TAPS) {
                            /* The comparator is held by refresh after its
                               first buffer finishes. The tail remains
                               pending at the independent load opening. */
                            if (!(short_read->guard.stamps.cause & IP2) || (tail_read->guard.stamps.cause & IP2))
                                p->header.flags |= BAD_IRQ;
                            const struct band before = pgk_delta(p, pgk_irq(short_cause, true), pgk_open(short_read));
                            const struct band after = pgk_delta(p, pgk_irq(tail_cause, false), pgk_open(tail_read));
                            accu_timing_at_most(-pgk_floor(-before.hi), -8);
                            accu_timing_at_least(pgk_floor(after.lo), 12);
                            accu_timing_in_range(pgw_duration(short_read), 50, 112);
                            accu_timing_in_range(pgw_duration(tail_read), 58, 132);
                            accu_timing_in_range(pgw_duration(parked), 50, 112);
                            const uint8_t *const limit = device ? far[k] : near[k];
                            charges[device][k][age] = pgk_delta(p, pgk_return(tail_read), pgk_return(short_read));
                            pgk_check(charges[device][k][age], limit[0], limit[1]);
                        }
                    }
                }
            }
            pgk_check_knee(charges);
        }
    accu_exact(result, p->header.flags, 0);
}

static void pgk_run(struct accu_result *result, unsigned profile)
{
    if (get_memory_size() < 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    struct pgk_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const uint32_t start = TICKS_READ();
    p->header = prd_configure(PGK_ROWS, profile);
    p->header.magic = PGK_MAGIC;
    p->header.version = 3;
    p->header.stride = sizeof(struct pgk_row);
    p->header.code_bytes = PRG_CODE_BYTES;
    p->header.offer_pc = PRG_PC(prg_offer);
    p->header.poll_pc = PRG_PC(pgw_poll);
    p->header.tap_pc = PRG_PC(prg_read);
    p->vertical = vi[10];
    p->guard[0] = p->header.destination + PGW_GUARD_OFFSET;
    p->guard[1] = p->guard[0] + PGK_CHIP_OFFSET;
    p->prime_port = (p->guard[1] - 8) | 0xa0000000u;
    p->period = (struct band){0, 0};
    void *const reserved = accu_expansion_workspace(p->guard[1] - 8, 16);
    if (!reserved || p->header.vi_control || p->header.h_start || p->vertical != 0x03ff0000 ||
        (!p->header.flags && !accu_rdp_entry_phase(&p->origin)))
        p->header.flags |= BAD_SETUP;
    if (!p->header.flags) {
        data_cache_hit_writeback_invalidate(reserved, 16);
        *(volatile uint32_t *)(uintptr_t)p->prime_port = PGK_PRIME_WORD;
        *(volatile uint32_t *)(uintptr_t)(p->guard[1] | 0xa0000000u) = SENTINEL_WORD;
        PGK_LIVE.port = p->prime_port;
        pgw_install();
        unsigned last_device = 0;
        for (unsigned i = 0; i < PGK_ROWS; ++i) {
            const unsigned visit = i / PGK_PER_VISIT, step = i % PGK_PER_VISIT;
            const bool reverse = (visit != 0) ^ (profile == PGK_REVERSE);
            struct pgk_row *const row = &p->rows[p->header.complete++];
            *row = (struct pgk_row){0};
            pgk_select(&p->header, row, visit, reverse ? PGK_PER_VISIT - 1 - step : step);
            if (row->device != last_device) {
                if (row->device)
                    pgw_redirect(pgk_anchor_return, pgk_prime);
                else
                    accu_install_code((void *)PRG_PC(pgk_anchor_return), pgk_anchor_return, 8);
                last_device = row->device;
            }
            pgk_visit(p, row);
            p->header.flags |= row->writer.guard.sample.flags;
            if (row->writer.guard.sample.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
                break;
        }
        if (*(volatile const uint32_t *)(uintptr_t)(p->guard[1] | 0xa0000000u) != SENTINEL_WORD)
            p->header.flags |= BAD_DATA;
    }
    p->header.ri_after = *ri;
    if (!(p->header.ri_after & PRD_REFRESH) || p->header.complete != PGK_ROWS)
        p->header.flags |= BAD_SETUP;
    if (!p->header.flags)
        pgk_grade(result, p);
    else
        accu_exact(result, p->header.flags, 0);
    p->header.elapsed = TICKS_READ() - start;
    accu_probe_capture(PRD_ID, p, offsetof(struct pgk_packet, rows) + p->header.complete * sizeof p->rows[0]);
}
