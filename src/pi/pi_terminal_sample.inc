enum { PTM_MI, PTM_STATUS, PTM_CAUSE, PTM_PORTS };
enum {
    PTM_ID = 2862, PTM_FORWARD = 7, PTM_REVERSE = 8,
    PTM_EARLY = 2416, PTM_FIRST = 2480, PTM_LAST = 2516, PTM_LATE = 2592,
    PTM_AGES = PTM_LAST - PTM_FIRST + 3,
    PTM_HOLD_CLEAR = 2560, PTM_HOLD_SET = 2896,
    PTM_CELLS = (LEN(prd_release_leads) * PTM_AGES + 2) * PTM_PORTS,
};
static const uint16_t ptm_first_set[PTM_PORTS] = {2499, 2492, 2511};
static const uint16_t ptm_compact[] = {PTM_EARLY, 2492, 2499, 2511, PTM_LATE};

struct ptm_row {
    uint32_t visit, bank, bytes, lead, port, clocks, flags;
    /* No completion poll. irq carries the two pre-opening stamps and
       the second closing stamp. tap carries opening, closing and value. */
    struct prd_clock clock;
    struct band edge;
    uint32_t cart, dram, status, mi, cause, mismatches, guards, hash;
};
struct ptm_header {
    uint32_t magic, version, stride, expected, complete, flags, profile, elapsed;
    uint32_t page_base, destination, domain[4], origin, offer_pc, sample_pc;
    uint32_t vi_control, h_start, current, ri_before, ri_after;
};
struct ptm_packet {
    struct ptm_header header;
    struct ptm_row rows[PRD_VISITS * PRD_BANKS * PTM_CELLS];
};

extern const uint32_t ptm_image[], ptm_end[], ptm_offer[], ptm_sample[], ptm_status[], ptm_cause[];
_Static_assert(PTM_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PTM_CODE_BYTES & 31) &&
               sizeof(struct ptm_row) == 180 && offsetof(struct ptm_packet, rows) == 88 &&
               sizeof(struct ptm_packet) <= ACCU_probe_packet_BYTES, "PTM1 sampler and packet placement");

static inline uint32_t ptm_pc(const uint32_t *label)
{
    return (uintptr_t)CODE + sizeof(uint32_t) * (label - ptm_image);
}

/* Keep the length, crossed page, destination and launch leads from
 * PRD1. Only the single observation opcode and the late NOP runway
 * change between otherwise matched transfers. */
static void ptm_visit(const struct ptm_header *p, struct ptm_row *r, unsigned asset,
                      uint32_t prime_address)
{
    uint32_t *const buffer = (uint32_t *)(DEST - GUARD_BYTES);
    for (unsigned i = 0; i < BUFFER_BYTES / 4; ++i)
        buffer[i] = SENTINEL_WORD;
    data_cache_hit_writeback_invalidate(buffer, BUFFER_BYTES);
    const uint32_t cart = p->page_base + PAGE_BYTES - CROSS_AT;
    if ((pi[REG_STATUS] & 15) || (*mi & MI_PI) || (cause_read() & IP2)) {
        r->flags |= BAD_SETUP;
        return;
    }
    pi[REG_DRAM] = p->destination;
    pi[REG_CART] = cart;
    const uint32_t *const instruction = r->port == PTM_STATUS ? ptm_status :
                                       r->port == PTM_CAUSE ? ptm_cause : ptm_sample;
    accu_install_code((void *)(uintptr_t)p->sample_pc, instruction, sizeof *instruction);
    PRD_CLOCK = (struct prd_clock){.lead = r->lead, .length = r->bytes - 1,
        .bank = r->bank * PRD_BANK_BIT, .tap_age = r->clocks, .tap_address = prime_address};
    ((void (*)(struct prd_clock *, void *, uint32_t))CODE)(&PRD_CLOCK, CODE, p->origin);
    r->clock = PRD_CLOCK;
    const struct prd_clock *const c = &r->clock;
    if (!prd_project_edge(c, &r->edge))
        r->flags |= BAD_PHASE;
    const uint32_t launch_half = c->phase[1] - c->phase[0];
    const uint32_t sample_half = c->irq.hi - c->irq.lo;
    const uint32_t return_half = c->irq.word - c->tap.hi;
    const uint32_t measured = 2 * (c->tap.lo - c->phase[2]) + sample_half - launch_half;
    if ((launch_half != 1 && launch_half != 2) || (sample_half != 1 && sample_half != 2) ||
        (return_half != 1 && return_half != 2) ||
        c->phase[2] - c->phase[0] != 4 || c->tap.lo - c->irq.lo != 4 ||
        2 * ((c->phase[2] - p->origin) % 3u) + launch_half - 1 != 0 ||
        measured != r->clocks || c->offered - c->phase[2] > 32 ||
        (int32_t)(c->phase[2] - c->anchor.hi - r->lead) < -8 ||
        (int32_t)(c->phase[2] - c->anchor.hi - r->lead) > 8 ||
        c->tap.hi - c->tap.lo > 64)
        r->flags |= BAD_ISSUE;

    if (!idle()) {
        r->flags |= BAD_IRQ;
        return;
    }
    r->status = pi[REG_STATUS];
    r->mi = *mi;
    r->cause = cause_read();
    r->dram = pi[REG_DRAM];
    r->cart = pi[REG_CART];
    if ((r->status & 15) != PI_IRQ || !(r->mi & MI_PI) || !(r->cause & IP2) ||
        r->dram != p->destination + r->bytes || r->cart != cart + r->bytes)
        r->flags |= BAD_IRQ;
    pi[REG_STATUS] = 2;
    if ((*mi & MI_PI) || (cause_read() & IP2) || (pi[REG_STATUS] & 15))
        r->flags |= BAD_ACK;
    struct row guard = {.bytes = r->bytes};
    check_payload(&guard, (cart - asset) / 2);
    r->mismatches = guard.mismatches;
    r->guards = guard.guards;
    r->hash = guard.hash;
    r->flags |= guard.failed;
}

static void ptm_cell(struct ptm_row *r, unsigned cell, bool compact)
{
    r->port = cell % PTM_PORTS;
    const unsigned slot = cell / PTM_PORTS;
    if (compact) {
        r->bytes = BOUNDARY;
        r->lead = prd_release_leads[2];
        r->clocks = ptm_compact[slot];
    } else if (slot >= LEN(prd_release_leads) * PTM_AGES) {
        r->bytes = LAST_BYTES;
        r->lead = prd_release_leads[0];
        r->clocks = slot % PTM_AGES ? PTM_HOLD_SET : PTM_HOLD_CLEAR;
    } else {
        const unsigned age = slot % PTM_AGES;
        r->bytes = BOUNDARY;
        r->lead = prd_release_leads[slot / PTM_AGES];
        r->clocks = !age ? PTM_EARLY : age == PTM_AGES - 1 ? PTM_LATE : PTM_FIRST + age - 1;
    }
}

static void ptm_intersect(const struct ptm_row *r, struct band *launch, struct band *bank)
{
    const struct prd_clock *const c = &r->clock;
    const int32_t lo = c->phase[2] - c->anchor.hi;
    const int32_t hi = c->offered - c->anchor.lo;
    const int32_t edge = r->edge.lo - (int32_t)(c->offered - c->phase[2]);
    if (lo > launch->lo)
        launch->lo = lo;
    if (hi < launch->hi)
        launch->hi = hi;
    if (edge > bank->lo)
        bank->lo = edge;
    if (r->edge.hi < bank->hi)
        bank->hi = r->edge.hi;
}

static bool ptm_sample_set(const struct ptm_row *r)
{
    const uint32_t raw = r->clock.tap.word;
    return r->port == PTM_CAUSE ? raw & IP2 : r->port == PTM_STATUS ? raw & PI_IRQ : raw & MI_PI;
}

static void ptm_grade(struct accu_result *result, struct ptm_packet *p)
{
    for (unsigned i = 0; i < p->header.complete; i += PTM_PORTS) {
        struct band launch = {INT32_MIN, INT32_MAX}, bank = launch;
        for (unsigned j = 0; j < PTM_PORTS; ++j)
            ptm_intersect(&p->rows[i + j], &launch, &bank);
        if (launch.lo > launch.hi || bank.lo > bank.hi) {
            p->rows[i].flags |= BAD_PHASE;
            p->header.flags |= BAD_PHASE;
        }
    }

    /* This age labels the opening Count stamp, one CPU clock before
       the observer. Each first-set clock is calibrated at the common
       launch residue, with both BANK polarities and all three leads.
       The 136-byte controls only qualify their two settled ages. */
    for (unsigned i = 0; i < p->header.complete; ++i) {
        struct ptm_row *const r = &p->rows[i];
        const uint32_t raw = r->clock.tap.word;
        const bool set = ptm_sample_set(r);
        const unsigned last_clear = r->bytes == BOUNDARY ? ptm_first_set[r->port] - 1 : PTM_HOLD_CLEAR;
        const unsigned first_set = r->bytes == BOUNDARY ? ptm_first_set[r->port] : PTM_HOLD_SET;
        if (r->port == PTM_STATUS && (raw & 15) != (set ? PI_IRQ : PI_DMA_BUSY))
            r->flags |= BAD_IRQ;
        const bool timing = set ? accu_timing_at_least(r->clocks, first_set) :
                                 accu_timing_at_most(r->clocks, last_clear);
        if (!timing)
            r->flags |= PRD_BAD_TIMING;
        p->header.flags |= r->flags;
    }
    accu_exact_scored(result, p->header.flags, PRD_BAD_TIMING);
}

static bool ptm_configure(struct ptm_header *header, unsigned total, unsigned profile, uint32_t *asset)
{
    const uint32_t entry_status = pi[REG_STATUS];
    if ((entry_status & 15) == PI_IRQ && (*mi & MI_PI))
        pi[REG_STATUS] = 2;
    WORKSPACE.active = NULL;
    WORKSPACE.unexpected = 0;
    memset(&PACKET, 0, offsetof(struct packet, rows));
    const bool configured = configure(&PACKET);
    *asset = PACKET.asset;
    uint32_t origin = 0;
    const bool phase_ready = configured && accu_rdp_entry_phase(&origin);
    /* The PIB setup header and this report share the scratch base. Save
       the inputs for the new header before writing any overlapping field. */
    const struct ptm_header initial = {.magic = 0x50544d31, /* PTM1 */
        .version = 2, .stride = sizeof(struct ptm_row), .expected = total, .profile = profile,
        .destination = PhysicalAddr(DEST), .offer_pc = ptm_pc(ptm_offer), .sample_pc = ptm_pc(ptm_sample),
        .page_base = PACKET.page_base, .origin = origin,
        .domain = {PACKET.domain[0], PACKET.domain[1], PACKET.domain[2], PACKET.domain[3]},
        .vi_control = PACKET.vi_control, .h_start = PACKET.h_start, .current = PACKET.current,
        .ri_before = PACKET.ri_before};
    *header = initial;
    return phase_ready;
}

static void ptm_run(struct accu_result *result, unsigned profile)
{
    const bool compact = !profile;
    const unsigned cells = compact ? LEN(ptm_compact) * PTM_PORTS : PTM_CELLS;
    const unsigned total = cells * PRD_BANKS * (compact ? 1 : PRD_VISITS);
    struct ptm_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const uint32_t start = TICKS_READ();
    uint32_t asset;
    const bool phase_ready = ptm_configure(&p->header, total, profile, &asset);
    if (!phase_ready) {
        p->header.flags = BAD_SETUP;
    } else {
        accu_install_code(CODE, ptm_image, PTM_CODE_BYTES);
        const unsigned per_visit = cells * PRD_BANKS;
        for (unsigned i = 0; i < total; ++i) {
            const unsigned visit = i / per_visit, step = i % per_visit;
            const bool reverse = (visit != 0) ^ (profile == PTM_REVERSE);
            const unsigned slot = reverse ? per_visit - 1 - step : step;
            struct ptm_row *const r = &p->rows[p->header.complete++];
            *r = (struct ptm_row){.visit = visit, .bank = slot / cells};
            ptm_cell(r, slot % cells, compact);
            ptm_visit(&p->header, r, asset, 0);
            p->header.flags |= r->flags;
            if (r->flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
                break;
        }
        p->header.ri_after = *ri;
        if (!(p->header.ri_after & PRD_REFRESH))
            p->header.flags |= BAD_PHASE;
    }
    p->header.elapsed = TICKS_READ() - start;
    if (!p->header.flags && p->header.complete == total)
        ptm_grade(result, p);
    else
        accu_exact(result, p->header.flags ? p->header.flags : BAD_SETUP, 0);
    accu_probe_capture(compact ? PTM_ID : PRD_ID, p,
                       offsetof(struct ptm_packet, rows) + p->header.complete * sizeof p->rows[0]);
}

static void ptm_default(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    ptm_run(result, 0);
}
