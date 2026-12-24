#include "pi_refresh_drain_layout.h"

enum {
    PRD_ID = 2513, PRD_MAGIC = 0x50524431, /* PRD1 */
    PRD_BANK_BIT = 0x10000, PRD_REFRESH = 0x20000,
    PRD_PERIOD_MARGIN = 4, PRD_VISITS = 2, PRD_BANKS = 2,
    PRD_RELEASE = 5, PRD_RELEASE_REVERSE = 6,
    PRD_FINAL_WORD = LAST_BYTES - 4, PRD_CLEAN_WORD = LAST_BYTES + 4,
    PRD_EARLY_AGE = 1268, PRD_FIRST_AGE = 1280, PRD_LAST_AGE = 1352, PRD_AGE_STEP = 4, PRD_LATE_AGE = 1392,
    PRD_FINE_AGES = (PRD_LAST_AGE - PRD_FIRST_AGE) / PRD_AGE_STEP + 1,
    PRD_RELEASE_AGES = PRD_FINE_AGES + 2, PRD_RELEASE_CELLS = 2 + 3 * PRD_RELEASE_AGES,
    PRD_BAD_TIMING = 64,
};
static const uint16_t prd_leads[] = {560, 1520, 1584, 1616, 1640, 1664, 1688, 1720, 1800};
static const uint16_t prd_compact[] = {560, 1616, 1664, 1720};
static const uint16_t prd_taps[] = {1296, 1312, 1328, 1344, 1360, 1392};
static const uint16_t prd_release_leads[] = {1616, 1640, 1664};

struct prd_read { uint32_t lo, hi, word; };
struct prd_clock {
    uint32_t lead, length, bank, tap_address, tap_age;
    struct prd_read prior, anchor;
    uint32_t phase[3], offered;
    struct prd_read irq, post, follow, tap;
    uint32_t done;
};
struct prd_row {
    uint32_t visit, bank, page, bytes, lead, tap_age, flags;
    uint32_t cart, dram, status_before, mi_before;
    struct prd_clock clock;
    struct band edge; /* next BANK transition relative to phase[2] */
    uint32_t expected_word, cart_after, dram_after, status_after, mi_after;
    uint32_t mi_acked, mismatches, guards, hash;
};
struct prd_header {
    uint32_t magic, version, stride, expected, complete, flags, profile, elapsed;
    uint32_t asset, page_base, destination, page_bytes, break_at, domain[4];
    uint32_t code, code_bytes, offer_pc, poll_pc, tap_pc;
    uint32_t vi_control, h_start, current, ri_before, ri_after, entry_status, entry_mi;
};
struct prd_packet {
    struct prd_header header;
    struct prd_row rows[PRD_VISITS * PRD_BANKS * PRD_RELEASE_CELLS * LEN(prd_release_leads)];
};
#define PRD_PACKET (*(struct prd_packet *)ACCU_SCRATCH(probe_packet))
/* configure() keeps the caller's restore state in WORKSPACE. */
#define PRD_CLOCK_OFFSET ((sizeof(struct workspace) + 31) & ~31u)
#define PRD_CLOCK (*(struct prd_clock *)(ACCU_SCRATCH(isolated_fill_live) + PRD_CLOCK_OFFSET))
#define PRD_PC(symbol) ((uintptr_t)CODE + sizeof(uint32_t) * ((symbol) - prd_image))
extern const uint32_t prd_image[], prd_image_end[], prd_offer[], prd_poll[], prd_read[];

_Static_assert(PRD_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PRD_CODE_BYTES & 31) &&
               sizeof PRD_CLOCK == PRD_CLOCK_BYTES &&
               offsetof(struct prd_clock, prior) == PRD_PRIOR &&
               offsetof(struct prd_clock, anchor) == PRD_ANCHOR &&
               offsetof(struct prd_clock, phase) == PRD_PHASE &&
               offsetof(struct prd_clock, irq) == PRD_IRQ &&
               offsetof(struct prd_clock, follow) == PRD_FOLLOW &&
               offsetof(struct prd_clock, done) == PRD_DONE &&
               PRD_CLOCK_OFFSET + PRD_CLOCK_BYTES <= ACCU_isolated_fill_live_BYTES &&
               sizeof(struct prd_row) == 200 && offsetof(struct prd_packet, rows) == 116 &&
               sizeof PRD_PACKET <= ACCU_probe_packet_BYTES, "PRD1 clock and packet placement");
_Static_assert(PRD_RELEASE_CELLS * LEN(prd_release_leads) >= 4 * LEN(prd_leads) &&
               (PRD_FINAL_WORD >> 4) == (PRD_CLEAN_WORD >> 4) &&
               PRD_CLEAN_WORD + 4 <= LAST_BYTES + GUARD_BYTES,
               "PRD1 clean witness stays on the final word's line and within the guard");

static bool prd_edge_valid(struct prd_read edge)
{
    return edge.hi - edge.lo > 0 && edge.hi - edge.lo <= 96 && (edge.word & PRD_REFRESH);
}

static int prd_ordinal(uint32_t edge, uint32_t anchor)
{
    const int32_t difference = edge - anchor;
    return (difference + (difference < 0 ? -PRD_BANK_COUNT / 2 : PRD_BANK_COUNT / 2)) / PRD_BANK_COUNT;
}

static void prd_project_sample(struct band *bound, struct prd_read edge, uint32_t launch, int steps)
{
    const int pad = abs(steps) * PRD_PERIOD_MARGIN;
    const int lo = (int32_t)(edge.lo - launch) + steps * PRD_BANK_COUNT - pad;
    const int hi = (int32_t)(edge.hi - launch) + steps * PRD_BANK_COUNT + pad;
    if (lo > bound->lo)
        bound->lo = lo;
    if (hi < bound->hi)
        bound->hi = hi;
}

static bool prd_project_edge(const struct prd_clock *c, struct band *edge)
{
    if (!c->done || !prd_edge_valid(c->prior) || !prd_edge_valid(c->anchor) ||
        !prd_edge_valid(c->follow) || !(c->post.word & PRD_REFRESH) ||
        ((c->prior.word ^ c->anchor.word) & PRD_BANK_BIT) == 0 ||
        ((c->post.word ^ c->follow.word) & PRD_BANK_BIT) == 0 ||
        (c->anchor.word & PRD_BANK_BIT) != c->bank)
        return false;

    /* RFH1 and RCS1 observed nominal refresh opportunities where BANK
       retained its old value. Derive the ordinal from Count. Do not
       assume that every physical opportunity produced an observed toggle. */
    const int prior = prd_ordinal(c->prior.hi, c->anchor.hi);
    const int follow = prd_ordinal(c->follow.hi, c->anchor.hi);
    if (prior >= 0 || follow <= 0)
        return false;
    const struct prd_read edges[] = {c->prior, c->anchor, c->follow};
    const int steps[] = {1 - prior, 1, 1 - follow};
    struct band bound = {INT32_MIN, INT32_MAX};
    for (unsigned i = 0; i < LEN(edges); ++i)
        prd_project_sample(&bound, edges[i], c->phase[2], steps[i]);
    *edge = bound;
    return bound.lo <= bound.hi;
}

static bool prd_project(struct prd_row *r)
{
    return prd_project_edge(&r->clock, &r->edge);
}

static bool prd_prepare_span(const struct prd_header *p, struct prd_row *r, unsigned tap_offset,
                             unsigned bytes)
{
    uint32_t *const buffer = (uint32_t *)(DEST - GUARD_BYTES);
    for (unsigned i = 0; i < bytes / 4; ++i)
        buffer[i] = SENTINEL_WORD;
    data_cache_hit_writeback_invalidate(buffer, bytes);

    r->cart = p->page_base + (r->page ? PAGE_BYTES - CROSS_AT : 0);
    r->dram = p->destination;
    r->status_before = pi[REG_STATUS];
    r->mi_before = *mi;
    if ((r->status_before & 15) || (r->mi_before & MI_PI)) {
        r->flags |= BAD_SETUP;
        return false;
    }
    pi[REG_DRAM] = r->dram;
    pi[REG_CART] = r->cart;

    const unsigned index = (r->cart - p->asset) / 2;
    const unsigned word = index + tap_offset / 2;
    r->expected_word = tap_offset < r->bytes ? (uint32_t)payload(word) << 16 | payload(word + 1) : SENTINEL_WORD;
    return true;
}

static bool prd_prepare(const struct prd_header *p, struct prd_row *r, unsigned tap_offset)
{
    return prd_prepare_span(p, r, tap_offset, BUFFER_BYTES);
}

static void prd_payload_span(const struct prd_header *p, struct prd_row *r, unsigned bytes)
{
    struct row guard = {.bytes = r->bytes, .expected = r->expected_word,
        .clock = {.tap_age = r->tap_age, .tap = {.data = r->clock.tap.word}}};
    check_payload_span(&guard, (r->cart - p->asset) / 2, bytes);
    r->mismatches = guard.mismatches;
    r->guards = guard.guards;
    r->hash = guard.hash;
    r->flags |= guard.failed;
}

static void prd_complete_span(const struct prd_header *p, struct prd_row *r, unsigned bytes)
{
    const struct prd_clock *const c = &r->clock;
    if (!idle() || !(c->irq.word & MI_PI) || c->irq.hi - c->phase[2] > PIB_LIMIT) {
        r->flags |= BAD_IRQ;
        return;
    }
    r->status_after = pi[REG_STATUS];
    r->mi_after = *mi;
    r->dram_after = pi[REG_DRAM];
    r->cart_after = pi[REG_CART];

    if ((r->status_after & 15) != PI_IRQ || !(r->mi_after & MI_PI) ||
        r->dram_after != r->dram + r->bytes || r->cart_after != r->cart + r->bytes)
        r->flags |= BAD_IRQ;
    pi[REG_STATUS] = 2;
    r->mi_acked = *mi;
    if ((r->mi_acked & MI_PI) || (pi[REG_STATUS] & 15))
        r->flags |= BAD_ACK;
    prd_payload_span(p, r, bytes);
}

static void prd_complete(const struct prd_header *p, struct prd_row *r)
{
    prd_complete_span(p, r, BUFFER_BYTES);
}

static void prd_visit(const struct prd_packet *p, struct prd_row *r, unsigned tap_offset)
{
    if (!prd_prepare(&p->header, r, tap_offset))
        return;

    PRD_CLOCK = (struct prd_clock){.lead = r->lead, .length = r->bytes - 1,
        .bank = r->bank * PRD_BANK_BIT, .tap_age = r->tap_age,
        .tap_address = r->tap_age ? (r->dram + tap_offset) | 0xa0000000u : 0};
    ((void (*)(struct prd_clock *, void *))CODE)(&PRD_CLOCK, CODE);
    r->clock = PRD_CLOCK;
    const struct prd_clock *const c = &r->clock;

    if (!prd_project(r))
        r->flags |= BAD_PHASE;
    if (c->phase[1] - c->phase[0] > 1 || c->phase[2] - c->phase[1] > 1 ||
        c->phase[2] - c->anchor.hi - r->lead > 8 || c->offered - c->phase[2] > 32 ||
        (r->tap_age && (c->tap.lo - c->offered - r->tap_age > 8 || c->tap.hi - c->tap.lo > 128 ||
                        c->irq.hi - c->tap.hi > PIB_LIMIT)))
        r->flags |= BAD_ISSUE;
    prd_complete(&p->header, r);
}

static unsigned prd_release_arm(struct prd_row *r, unsigned cell)
{
    const unsigned arm = cell % PRD_RELEASE_CELLS;
    r->page = 1;
    r->lead = prd_release_leads[cell / PRD_RELEASE_CELLS];
    if (arm < 2) {
        r->bytes = arm ? LAST_BYTES : BOUNDARY;
        return r->bytes - 4;
    }

    const unsigned treatment = (arm - 2) % 3;
    const unsigned age = (arm - 2) / 3;
    r->bytes = treatment ? LAST_BYTES : BOUNDARY;
    r->tap_age = !age ? PRD_EARLY_AGE : age <= PRD_FINE_AGES ? PRD_FIRST_AGE + (age - 1) * PRD_AGE_STEP : PRD_LATE_AGE;
    return treatment == 2 ? PRD_CLEAN_WORD : PRD_FINAL_WORD;
}

/* Relate interrupt visibility to the refresh event. The programmed delay alone
 * leaves the time spent issuing the command unaccounted for. */
static struct band prd_irq_age(const struct prd_row *r)
{
    const struct prd_clock *const c = &r->clock;
    return (struct band){c->irq.lo - c->offered, c->irq.hi - c->phase[2]};
}

static bool prd_reverse(unsigned profile, unsigned visit)
{
    return (visit != 0) ^ (profile == 2 || profile == 4 || profile == PRD_RELEASE_REVERSE);
}

static bool prd_release_match(const struct prd_row *shorter, int step, unsigned count)
{
    struct band edge = {INT32_MIN, INT32_MAX};
    struct band opening = edge;
    for (unsigned i = 0; i < count; ++i) {
        const struct prd_row *const r = shorter + step * (int)i;
        const struct prd_clock *const c = &r->clock;
        const int32_t offer_width = c->offered - c->phase[2];
        const int32_t lo = r->edge.lo - offer_width;

        if (lo > edge.lo)
            edge.lo = lo;
        if (r->edge.hi < edge.hi)
            edge.hi = r->edge.hi;
        if (r->tap_age) {
            const int32_t first = c->tap.lo - c->anchor.hi, last = c->tap.lo - c->anchor.lo;
            if (first > opening.lo)
                opening.lo = first;
            if (last < opening.hi)
                opening.hi = last;
        }
    }
    return edge.lo <= edge.hi && opening.lo <= opening.hi;
}

static void prd_grade_release(struct prd_packet *p)
{
    /* Keep both sides of the onset in the sweep. Grade durations at
       gates separated from that boundary, where the short and guard
       loads themselves provide the competing-traffic control. */
    static const struct { uint16_t lead, short_age, long_age; uint8_t lo, hi; } stalled[] = {
        {1616, 1352, 1352, 34, 56}, {1640, 1324, 1328, 36, 58},
        {1664, 1296, 1296, 45, 67}, {1664, 1312, 1312, 28, 54},
    };
    for (unsigned i = 0; i < p->header.complete; ++i) {
        struct prd_row *const r = &p->rows[i];
        const int step = prd_reverse(p->header.profile, r->visit) ? -1 : 1;
        bool timing = true;
        if (r->bytes == BOUNDARY && !prd_release_match(r, step, r->tap_age ? 3 : 2))
            r->flags |= BAD_PHASE;

        if (!r->tap_age) {
            const struct band irq = prd_irq_age(r);
            if (r->bytes == BOUNDARY) {
                const struct band extra = difference(prd_irq_age(r + step), irq);
                timing &= accu_timing_overlaps(irq.lo, irq.hi, 1234, 1272);
                timing &= accu_timing_overlaps(extra.lo, extra.hi, 50, 145);
                if (irq.hi >= r->edge.lo || irq.hi >= PRD_EARLY_AGE)
                    r->flags |= BAD_PHASE;
            } else {
                timing &= accu_timing_overlaps(irq.lo, irq.hi, 1312, 1393);
            }
        } else {
            const struct prd_clock *const c = &r->clock;
            const unsigned duration = c->tap.hi - c->tap.lo;
            const bool before = r->tap_age == PRD_EARLY_AGE || (r->lead == 1616 && r->tap_age == 1312);
            const bool after = r->tap_age == PRD_LATE_AGE || (r->lead == 1616 && r->tap_age == 1328);
            if (before || after) {
                timing &= accu_timing_in_range(duration, 17, 18);
                if (c->tap.word != (before ? SENTINEL_WORD : r->expected_word))
                    r->flags |= BAD_DATA;
            }
            for (unsigned j = 0; j < LEN(stalled); ++j) {
                /* At lead 1640 the short guard returns earlier than
                   the long arms. Sample it earlier in the same stall. */
                const unsigned age = r->bytes == BOUNDARY ? stalled[j].short_age : stalled[j].long_age;
                if (r->lead == stalled[j].lead && r->tap_age == age) {
                    timing &= accu_timing_in_range(duration, stalled[j].lo, stalled[j].hi);
                    if (c->tap.word != r->expected_word)
                        r->flags |= BAD_DATA;
                }
            }
        }

        if (!timing)
            r->flags |= PRD_BAD_TIMING;
        p->header.flags |= r->flags;
    }
}

static void prd_grade(const struct prd_packet *p)
{
    /* PIB1's ordinary aligned brackets apply to the distant control.
       At the near gates a refresh opportunity can hold PI service.
       The original console resolves up to +39 Count at these gates. */
    static const struct band quiet[2][2] = {
        {{1175, 1212}, {1254, 1290}},
        {{1234, 1272}, {1312, 1348}},
    };
    struct band far[PRD_VISITS][PRD_BANKS][2][2];
    for (unsigned i = 0; i < p->header.complete; ++i) {
        const struct prd_row *const r = &p->rows[i];
        if (r->lead == prd_leads[0])
            far[r->visit][r->bank][r->page][r->bytes == LAST_BYTES] = prd_irq_age(r);
    }

    for (unsigned i = 0; i < p->header.complete; ++i) {
        const struct prd_row *const r = &p->rows[i];
        const unsigned extra = r->bytes == LAST_BYTES;
        const struct band value = prd_irq_age(r), base = quiet[r->page][extra];
        const bool distant = r->lead == prd_leads[0];
        accu_timing_overlaps(value.lo, value.hi, base.lo, base.hi + (distant ? 0 : 45));
        const struct band (*const control)[2] = far[r->visit][r->bank];
        if (!distant) {
            const struct band contrast = difference(value, control[r->page][extra]);
            accu_timing_overlaps(contrast.lo, contrast.hi, -12, 52);
        } else {
            if (extra) {
                const struct band length = difference(value, control[r->page][0]);
                accu_timing_overlaps(length.lo, length.hi, 54, 103);
            }
            if (r->page) {
                const struct band crossing = difference(value, control[0][extra]);
                accu_timing_overlaps(crossing.lo, crossing.hi, 34, 85);
            }
        }
    }
}

static struct prd_header prd_configure(unsigned total, unsigned profile)
{
    struct packet *const setup = &PACKET;
    const uint32_t entry_status = pi[REG_STATUS], entry_mi = *mi;
    /* A completed transport from the launcher may leave only its ACK
       pending. Never reset an active PI transaction to start the test. */
    if ((entry_status & 15) == PI_IRQ && (entry_mi & MI_PI))
        pi[REG_STATUS] = 2;
    WORKSPACE.active = NULL;
    WORKSPACE.unexpected = 0;
    setup->asset = setup->page_base = setup->vi_control = setup->h_start = setup->current = setup->ri_before = 0;
    memset(setup->domain, 0, sizeof setup->domain);
    const bool configured = configure(setup);
    return (struct prd_header){.magic = PRD_MAGIC, .version = 1, .stride = sizeof(struct prd_row),
        .expected = total, .flags = configured ? 0 : BAD_SETUP, .profile = profile,
        .asset = setup->asset, .page_base = setup->page_base, .destination = PhysicalAddr(DEST),
        .page_bytes = PAGE_BYTES, .break_at = CROSS_AT,
        .domain = {setup->domain[0], setup->domain[1], setup->domain[2], setup->domain[3]},
        .code = (uintptr_t)CODE, .code_bytes = PRD_PC(prd_image_end) - (uintptr_t)CODE,
        .offer_pc = PRD_PC(prd_offer), .poll_pc = PRD_PC(prd_poll), .tap_pc = PRD_PC(prd_read),
        .vi_control = setup->vi_control, .h_start = setup->h_start, .current = setup->current,
        .ri_before = setup->ri_before, .entry_status = entry_status, .entry_mi = entry_mi};
}

#include "pi_terminal_sample.inc"
#include "pi_terminal_bank_prime.inc"
#include "pi_refresh_guard.inc"
#include "pi_writer_guard.inc"
#include "pi_guard_knee.inc"

static void prd_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile == PGK_FORWARD || profile == PGK_REVERSE) {
        pgk_run(result, profile);
        return;
    }
    if (profile >= PGW_FORWARD) {
        pgw_run(result, profile);
        return;
    }
    if (profile >= PRG_FORWARD) {
        prg_run(result, profile);
        return;
    }
    if (profile >= PTM_FORWARD) {
        ptm_run(result, profile);
        return;
    }
    const bool release = profile >= PRD_RELEASE;
    const bool taps = profile >= 3;

    const uint16_t *const leads = profile ? prd_leads : prd_compact;
    const unsigned lead_count = profile ? LEN(prd_leads) : LEN(prd_compact);
    const unsigned cells = release ? PRD_RELEASE_CELLS * LEN(prd_release_leads)
                                  : taps ? LEN(prd_taps) * 3 : lead_count * 4;
    const unsigned total = cells * PRD_BANKS * PRD_VISITS;
    const uint32_t start = TICKS_READ();
    struct prd_packet *const p = &PRD_PACKET;
    p->header = prd_configure(total, profile);

    if (!p->header.flags && p->header.code_bytes == PRD_CODE_BYTES) {
        accu_install_code(CODE, prd_image, PRD_CODE_BYTES);
        for (unsigned i = 0; i < total; ++i) {
            const unsigned visit = i / (total / PRD_VISITS);
            const bool reverse = prd_reverse(profile, visit);
            const unsigned step = i % (total / PRD_VISITS);
            const unsigned slot = reverse ? (total / PRD_VISITS) - step - 1 : step;
            const unsigned cell = slot % cells;
            struct prd_row *const r = &p->rows[p->header.complete++];
            *r = (struct prd_row){.visit = visit, .bank = slot / cells};
            unsigned tap_offset;
            if (release) {
                tap_offset = prd_release_arm(r, cell);
            } else {
                r->page = taps ? 1 : (cell / lead_count) / 2;
                r->bytes = taps || ((cell / lead_count) & 1) ? LAST_BYTES : BOUNDARY;
                r->lead = taps ? prd_leads[3 + cell / LEN(prd_taps)] : leads[cell % lead_count];
                r->tap_age = taps ? prd_taps[cell % LEN(prd_taps)] : 0;
                tap_offset = r->bytes - 4;
            }
            prd_visit(p, r, tap_offset);
            p->header.flags |= r->flags;
            if (r->flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
                break;
        }
        p->header.ri_after = *ri;
    } else {
        p->header.flags |= BAD_SETUP;
    }
    p->header.elapsed = TICKS_READ() - start;

    if (release && !p->header.flags && p->header.complete == p->header.expected)
        prd_grade_release(p);
    if (p->header.flags)
        accu_exact_scored(result, p->header.flags, PRD_BAD_TIMING);
    else
        accu_exact(result, p->header.complete, p->header.expected);
    if (!p->header.flags && p->header.complete == p->header.expected && !taps)
        prd_grade(p);
    accu_probe_capture(PRD_ID, p, offsetof(struct prd_packet, rows) + p->header.complete * sizeof(struct prd_row));
}

static const struct accu_parameter_range prd_ranges[] = {
    {1, 4, 1, "Raw reciprocal sweep (1/2), final-word sweep (3/4)"},
    {PRD_RELEASE, PRD_RELEASE_REVERSE, 1, "Paired refresh-release sweep (5/6)"},
    {PTM_FORWARD, PTM_REVERSE, 1, "Isolated MI_INTR, PI_STATUS and Cause completion cuts"},
    {PTM_PHASE_LOW, PTM_PHASE_HIGH, 1, "Six PI launch phases with crossed and single-page sources"},
    {PTM_BUFFER_LOW, PTM_BUFFER_HIGH, 1, "256-byte Cause samples across cartridge page placements"},
    {PRG_FORWARD, PGW_COMPACT, 1, "Dependent guard loads (d/e), compensated PI tails (f-13)"},
    {PGK_FORWARD, PGK_REVERSE, 1, "Compensated PI short-write knee and different-device guard"},
};
static const struct accu_parameters prd_parameters = {.ranges = prd_ranges, .range_count = LEN(prd_ranges)};
const struct accu_test_meta accu_meta_2513 = {.parameters = &prd_parameters};
