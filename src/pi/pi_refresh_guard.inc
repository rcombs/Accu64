enum {
    PRG_ID = 2865, PRG_FORWARD = 13, PRG_REVERSE = 14,
    PRG_LEAD = 1664, PRG_ARMS = 4,
    PRG_EARLY = 2 * 2928, PRG_FIRST = 2 * 2944, PRG_LAST = 2 * 2974,
    PRG_STALL = 2 * 2984, PRG_LATE = 2 * 3040,
    PRG_AGES = PRG_LAST - PRG_FIRST + 4,
};
static const uint16_t prg_compact[] = {PRG_EARLY, PRG_STALL, PRG_LATE};
static const uint8_t prg_lengths[] = {BOUNDARY, 0, LAST_BYTES, 0};

struct prg_stamps {
    struct prd_read extra[2];
    uint32_t open0, open1, close1, cause;
};
struct prg_clock {
    struct prd_clock sample;
    struct prg_stamps stamps;
};
struct prg_row {
    struct prd_row sample;
    struct prg_stamps stamps;
};
struct prg_packet {
    struct prd_header header;
    uint32_t origin;
    struct prg_row rows[PRD_VISITS * PRD_BANKS * PRG_AGES * PRG_ARMS];
};
#define PRG_CLOCK (*(struct prg_clock *)(ACCU_SCRATCH(isolated_fill_live) + PRD_CLOCK_OFFSET))
#define PRG_PC(label) ((uintptr_t)CODE + sizeof(uint32_t) * ((label) - prg_image))
extern const uint32_t prg_image[], prg_offer[], prg_read[], prg_poll[], prg_sham[];

_Static_assert(offsetof(struct prg_clock, stamps.extra) == PRG_EXTRA &&
               offsetof(struct prg_clock, stamps.open0) == PRG_OPEN0 &&
               offsetof(struct prg_clock, stamps.open1) == PRG_OPEN1 &&
               offsetof(struct prg_clock, stamps.close1) == PRG_CLOSE1 &&
               offsetof(struct prg_clock, stamps.cause) == PRG_CAUSE && sizeof PRG_CLOCK == PRG_CLOCK_BYTES &&
               PRD_CLOCK_OFFSET + sizeof PRG_CLOCK <= ACCU_isolated_fill_live_BYTES &&
               PRG_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PRG_CODE_BYTES & 31) &&
               offsetof(struct prg_packet, rows) == 120 && sizeof(struct prg_row) == 240 &&
               sizeof(struct prg_packet) <= ACCU_probe_packet_BYTES, "PRA1 sampler and packet placement");

static bool prg_project(struct prg_row *row)
{
    struct prd_row *const r = &row->sample;
    const struct prd_clock *const c = &r->clock;
    if (!prd_project(r))
        return false;

    /* Fit two intervening BANK transitions with different poll cadence.
       Each projection keeps the same ordinal uncertainty as PRD1. */
    int previous = prd_ordinal(c->prior.hi, c->anchor.hi);
    uint32_t bank = c->prior.word;
    for (unsigned i = 0; i < LEN(row->stamps.extra); ++i) {
        const struct prd_read edge = row->stamps.extra[i];
        const int ordinal = prd_ordinal(edge.hi, c->anchor.hi);
        if (!prd_edge_valid(edge) || !((bank ^ edge.word) & PRD_BANK_BIT) ||
            ordinal <= previous || ordinal >= 0)
            return false;
        prd_project_sample(&r->edge, edge, c->phase[2], 1 - ordinal);
        previous = ordinal;
        bank = edge.word;
    }
    return ((bank ^ c->anchor.word) & PRD_BANK_BIT) && r->edge.lo <= r->edge.hi;
}

static bool prg_sample(const struct prd_header *p, uint32_t origin, struct prg_row *row,
                       unsigned offset, unsigned span, bool load, bool phase_locked, uint32_t tap_address)
{
    struct prd_row *const r = &row->sample;
    if (!prd_prepare_span(p, r, offset, span))
        return false;
    if (cause_read() & IP2) {
        r->flags |= BAD_SETUP;
        return false;
    }

    /* Occupy the same offer slot in every arm. The parked control uses
       the NOP and retains the exact dependent LW and RAM address. */
    const uint32_t *const offer = r->bytes ? prg_offer : prg_sham;
    accu_install_code((void *)(uintptr_t)p->offer_pc, offer, sizeof *offer);
    PRG_CLOCK = (struct prg_clock){.sample = {.lead = r->lead, .length = r->bytes - 1,
        .bank = r->bank * PRD_BANK_BIT, .tap_address = load ? tap_address | 0xa0000000u : SENTINEL_WORD,
        .tap_age = r->tap_age}};
    ((void (*)(struct prg_clock *, void *, uint32_t))CODE)(&PRG_CLOCK, CODE, origin);
    r->clock = PRG_CLOCK.sample;
    row->stamps = PRG_CLOCK.stamps;

    const struct prd_clock *const c = &r->clock;
    const struct prg_stamps *const stamps = &row->stamps;
    const uint32_t launch_half = c->phase[1] - c->phase[0];
    const uint32_t open_half = stamps->open1 - stamps->open0;
    const uint32_t close_half = stamps->close1 - c->tap.hi;
    const int32_t launch_age = c->phase[2] - c->anchor.hi;
    const uint32_t opening = 2 * (c->tap.lo - c->anchor.hi) + open_half - 1;
    const bool wrong_open = phase_locked ?
        opening - r->tap_age > 4 || ((opening ^ r->tap_age) & 1) || (c->tap.lo - origin) % 3 :
        opening != r->tap_age;
    if (!prg_project(row))
        r->flags |= BAD_PHASE;
    if (launch_half != 0 || c->phase[2] - c->phase[0] != 1 || (c->phase[2] - origin) % 3 ||
        (open_half != 1 && open_half != 2) || (close_half != 1 && close_half != 2) ||
        c->tap.lo - stamps->open0 != 3 || c->tap.hi - c->tap.lo > (phase_locked ? 192 : 96) || wrong_open ||
        launch_age - (int32_t)r->lead < -8 || launch_age - (int32_t)r->lead > 8 ||
        c->offered - c->phase[2] > 32)
        r->flags |= BAD_ISSUE;
    if (c->tap.word != SENTINEL_WORD)
        r->flags |= BAD_DATA;
    if (!r->bytes && (stamps->cause & IP2))
        r->flags |= BAD_IRQ;
    return true;
}

static void prg_finish(const struct prd_header *p, struct prd_row *r, unsigned span)
{
    if (r->bytes) {
        prd_complete_span(p, r, span);
        if (cause_read() & IP2)
            r->flags |= BAD_ACK;
    } else {
        r->status_after = pi[REG_STATUS];
        r->mi_after = *mi;
        r->mi_acked = r->mi_after;
        r->dram_after = pi[REG_DRAM];
        r->cart_after = pi[REG_CART];
        if ((r->status_after & 15) || (r->mi_after & MI_PI) || (cause_read() & IP2) ||
            r->dram_after != r->dram || r->cart_after != r->cart)
            r->flags |= BAD_IRQ;
        prd_payload_span(p, r, span);
    }
}

static void prg_visit(const struct prg_packet *p, struct prg_row *row, unsigned offset)
{
    if (!prg_sample(&p->header, p->origin, row, offset, BUFFER_BYTES, true, false,
                    p->header.destination + offset))
        return;
    /* The short PRA1 transfer already completes before the guard opens. */
    if (row->sample.bytes == BOUNDARY && !(row->stamps.cause & IP2))
        row->sample.flags |= BAD_IRQ;
    prg_finish(&p->header, &row->sample, BUFFER_BYTES);
}

static void prg_grade(struct prg_packet *p)
{
    for (unsigned i = 0; i < p->header.complete; ++i) {
        struct prg_row *const row = &p->rows[i];
        struct prd_row *const r = &row->sample;
        const struct prd_read *const tap = &r->clock.tap;
        const int32_t duration = 2 * (tap->hi - tap->lo) +
                                 (row->stamps.close1 - tap->hi) - (row->stamps.open1 - row->stamps.open0);
        bool match = true;
        /* After the quiet lead, the parked load still opens its RDRAM
           row. The two DMA controls have already accessed that row.
           The dense onset window is retained as an observation. */
        if (r->tap_age == PRG_EARLY || r->tap_age == PRG_LATE)
            match = r->bytes ? accu_timing_in_range(duration, 35, 36) : accu_timing_in_range(duration, 43, 44);
        if (r->tap_age == PRG_STALL)
            match = accu_timing_in_range(duration, 50, 135);
        if (!match)
            r->flags |= PRD_BAD_TIMING;
        p->header.flags |= r->flags;
    }
}

static bool pgw_compact(struct accu_result *result, const struct prd_header *parent, uint32_t origin);

static void prg_run(struct accu_result *result, unsigned profile)
{
    const unsigned ages = profile ? PRG_AGES : LEN(prg_compact);
    const unsigned cells = ages * PRG_ARMS;
    const unsigned per_visit = PRD_BANKS * cells;
    const unsigned total = per_visit * (profile ? PRD_VISITS : 1);
    struct prg_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const uint32_t start = TICKS_READ();
    p->header = prd_configure(total, profile);
    p->header.magic = 0x50524131; /* PRA1 */
    p->header.stride = sizeof(struct prg_row);
    p->header.code_bytes = PRG_CODE_BYTES;
    p->header.offer_pc = PRG_PC(prg_offer);
    p->header.poll_pc = PRG_PC(prg_poll);
    p->header.tap_pc = PRG_PC(prg_read);
    p->origin = 0;

    if (!p->header.flags && accu_rdp_entry_phase(&p->origin)) {
        accu_install_code(CODE, prg_image, PRG_CODE_BYTES);
        for (unsigned i = 0; i < total; ++i) {
            const unsigned visit = i / per_visit, step = i % per_visit;
            const bool reverse = (visit != 0) ^ (profile == PRG_REVERSE);
            const unsigned slot = reverse ? per_visit - 1 - step : step;
            const unsigned arm = slot % PRG_ARMS, age = slot % cells / PRG_ARMS;
            struct prg_row *const row = &p->rows[p->header.complete++];
            unsigned tap_age = PRG_FIRST + age - 1;
            if (!profile)
                tap_age = prg_compact[age];
            else if (!age)
                tap_age = PRG_EARLY;
            else if (age >= PRG_AGES - 2)
                tap_age = age == PRG_AGES - 2 ? PRG_STALL : PRG_LATE;
            *row = (struct prg_row){.sample = {.visit = visit, .bank = slot / cells, .page = 1,
                .bytes = prg_lengths[arm], .lead = PRG_LEAD, .tap_age = tap_age}};
            prg_visit(p, row, arm < 2 ? PRD_FINAL_WORD : PRD_CLEAN_WORD);
            p->header.flags |= row->sample.flags;
            if (row->sample.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
                break;
        }
        p->header.ri_after = *ri;
        if (!(p->header.ri_after & PRD_REFRESH))
            p->header.flags |= BAD_PHASE;
    } else {
        p->header.flags |= BAD_SETUP;
    }
    if (p->header.complete != total && !p->header.flags)
        p->header.flags = BAD_SETUP;
    if (!p->header.flags)
        prg_grade(p);
    accu_exact_scored(result, p->header.flags, PRD_BAD_TIMING);
    const bool captured = !profile && !p->header.flags && pgw_compact(result, &p->header, p->origin);
    p->header.elapsed = TICKS_READ() - start;
    if (!captured)
        accu_probe_capture(profile ? PRD_ID : PRG_ID, p,
                           offsetof(struct prg_packet, rows) + p->header.complete * sizeof p->rows[0]);
}

static void prg_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    prg_run(result, 0);
}
