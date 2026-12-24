#include "pi_drain_layout.h"
#include "test_policy.h"

enum {
    PBD_ID = 2453, PBD_MAGIC = 0x50424431, /* PBD1 */
    PBD_FULL = 1, PBD_PRIMES = 2, PBD_VISITS = 2, PBD_POLLS = 2, PBD_LIMIT = 0x10000,
    PBD_DEST = 0x801e8800, PBD_SAME = PBD_DEST + 0x7f0, PBD_OTHER = PBD_DEST - 0x810,
    PBD_MAX = 4096, PBD_GUARD = 32,
};
enum { PBD_POLL, PBD_CAUSE_SAMPLE, PBD_CART_SAMPLE, PBD_DRAM_SAMPLE };
static const uint32_t pbd_lengths[] = {128, 136, 160, 192, 224, 248, 256, 384, 512, 1024, 1168, 2048, 4096};
static const int32_t pbd_stagger[] = {-64, -28, -12, -4, 0, 4, 12, 28, 64};
static const int32_t pbd_cursors[] = {24, 48, 64, 80, 96, 1080, 1152, 1168, 1184, 1200, 1224, -32, 16};
enum {
    PBD_CELLS = LEN(pbd_lengths) * PBD_PRIMES,
    PBD_ROWS = PBD_VISITS * (PBD_CELLS * (PBD_POLLS + LEN(pbd_stagger)) + 2 * PBD_PRIMES * 2 * LEN(pbd_cursors)),
};

struct pbd_clock {
    uint32_t length, prime, tap_age, tap_address;
    uint32_t ri_before, prime_lo, prime_hi, prime_data, phase[3], issue_hi;
    uint32_t tap_lo, tapped, tap_hi;
    struct interval raw;
    uint32_t cause;
};
struct pbd_row {
    uint32_t visit, bytes, prime, probe, flags;
    struct pbd_clock time;
    uint32_t start_dram, start_cart, start_status, start_mi;
    uint32_t irq_dram, irq_cart, irq_status, irq_mi;
    struct receipt software;
    uint32_t end_dram, end_cart, end_status, end_mi, end_cause, ri_after;
    uint32_t mismatches, guards, hash;
};
struct pbd_header {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, full;
    uint32_t asset, source, dest, primes[PBD_PRIMES], code, offer, poll, cause_tap, cursor_tap;
    uint32_t domain[4], sp, dp, ai_len, ai_status, si, vi_control, h_start, start_current, unexpected;
};
struct pbd_packet {
    struct pbd_header header;
    struct pbd_row rows[PBD_ROWS];
};

extern const uint32_t pbd_runner[], pbd_offer[], pbd_poll[], pbd_cause_tap[], pbd_cursor_tap[];
#define PBD_PC(symbol) ((uintptr_t)CODE + ((uintptr_t)(symbol) - (uintptr_t)pbd_runner))
#define PBD_LIVE (*(struct pbd_clock *)(ACCU_SCRATCH(isolated_fill_live) + 0x100))
#define PBD_PACKET (*(struct pbd_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct pbd_clock) == PBD_CLOCK_BYTES && offsetof(struct pbd_clock, phase) == PBD_PHASE &&
               offsetof(struct pbd_clock, raw) == PBD_RAW && offsetof(struct pbd_clock, tap_lo) == PBD_TAP &&
               sizeof(struct pbd_row) == 188 && offsetof(struct pbd_packet, rows) == 124 &&
               sizeof(struct pbd_packet) <= ACCU_probe_packet_BYTES,
               "PI drain capture and assembler layout");
_Static_assert(sizeof WORKSPACE <= 0x100 && PBD_STACK_TOP <= ACCU_isolated_fill_live_BYTES - 0x100 &&
               sizeof(struct pbd_clock) <= PBD_STACK_TOP - 80 &&
               PBD_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PBD_CODE_BYTES & 31) &&
               PBD_OTHER + 16 <= PBD_DEST - PBD_GUARD &&
               PBD_DEST + PBD_MAX + PBD_GUARD <= ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               (PBD_DEST & 0x7ff) == 0 && (PBD_SAME >> 11) == (PBD_DEST >> 11) &&
               (PBD_OTHER >> 11) != (PBD_DEST >> 11),
               "PI drain scratch, priming addresses and guard ownership");

static void pbd_capture(struct accu_result *result)
{
    (void)result;
    struct pbd_packet *p = &PBD_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PBD_ID, p, offsetof(struct pbd_packet, rows) + p->header.complete * sizeof(struct pbd_row));
}

static void pbd_payload(const struct pbd_header *h, struct pbd_row *r)
{
    const uint16_t *const buffer = (void *)(uintptr_t)(PBD_DEST - PBD_GUARD);
    data_cache_hit_invalidate((void *)buffer, PBD_MAX + 2 * PBD_GUARD);
    const unsigned first = PBD_GUARD / 2, last = first + r->bytes / 2;
    const unsigned source_index = (r->start_cart - h->asset) / 2;
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < (PBD_MAX + 2 * PBD_GUARD) / 2; ++i) {
        const uint16_t word = buffer[i];

        if (i >= first && i < last) {
            r->mismatches += word != payload(source_index + i - first);
            hash = (hash ^ word) * 16777619u;
        } else {
            r->guards += word != SENTINEL;
        }
    }
    r->hash = hash;
    if (r->mismatches || r->guards)
        r->flags |= BAD_DATA;
}

static bool pbd_prepare(struct pbd_header *h, struct pbd_row *r, uint32_t source, uint32_t age)
{
    uint32_t *const buffer = (void *)(uintptr_t)(PBD_DEST - PBD_GUARD);
    for (unsigned i = 0; i < (PBD_MAX + 2 * PBD_GUARD) / 4; ++i)
        buffer[i] = SENTINEL_WORD;
    data_cache_hit_writeback_invalidate(buffer, PBD_MAX + 2 * PBD_GUARD);
    if (!idle()) {
        h->flags |= r->flags = BAD_SETUP;
        return false;
    }
    r->start_status = pi[REG_STATUS];
    r->start_mi = *mi;
    pi[REG_DRAM] = h->dest;
    pi[REG_CART] = source;
    r->start_dram = pi[REG_DRAM];
    r->start_cart = pi[REG_CART];

    if ((r->start_status & 15) || (r->start_mi & MI_PI) || r->start_dram != h->dest || r->start_cart != source) {
        h->flags |= r->flags = BAD_SETUP;
        return false;
    }
    const uint32_t tap_address = r->probe == PBD_CART_SAMPLE ? 0xa4600004u :
                                 r->probe == PBD_DRAM_SAMPLE ? 0xa4600000u : 0;
    PBD_LIVE = (struct pbd_clock){.length = r->bytes - 1, .prime = h->primes[r->prime] | 0xa0000000u,
                                 .tap_age = age, .tap_address = tap_address};
    return true;
}

static bool pbd_finish(struct pbd_header *h, struct pbd_row *r, uint32_t source, uint32_t age,
                       uint32_t origin, bool paused)
{
    struct pbd_clock *const c = &r->time;
    *c = PBD_LIVE;
    const uint32_t half = c->phase[1] - c->phase[0] - 1;
    if (half > 1 || c->phase[2] - c->phase[0] != 4 ||
        (2 * ((c->phase[2] - origin) % 3) + half) % 6 ||
        c->issue_hi - c->phase[2] > 32 || c->prime_hi - c->prime_lo > 128 ||
        c->phase[2] - c->prime_hi > 64)
        r->flags |= BAD_PHASE;

    if (c->prime_data != SENTINEL_WORD)
        r->flags |= BAD_DATA;
    if (age && (c->tap_lo - c->issue_hi - age > 16 || c->tap_hi - c->tap_lo > 128))
        r->flags |= BAD_ISSUE;

    r->irq_status = pi[REG_STATUS];
    r->irq_mi = *mi;
    r->irq_dram = pi[REG_DRAM];
    r->irq_cart = pi[REG_CART];
    if (!(c->cause & IP2) || c->raw.hi - c->phase[2] > PBD_LIMIT ||
        (r->irq_status & 15) != PI_IRQ || !(r->irq_mi & MI_PI) ||
        r->irq_dram != h->dest + r->bytes || r->irq_cart != source + r->bytes) {
        h->flags |= r->flags |= BAD_IRQ;
        return false;
    }

    WORKSPACE.active = &r->software;
    r->software.enable = TICKS_READ();
    status_write(WORKSPACE.saved.masked | 1);
    volatile struct receipt *const token = &r->software;
    while (!token->posted && TICKS_READ() - token->enable < PBD_LIMIT) {}
    r->software.taken = TICKS_READ();
    status_write(WORKSPACE.saved.masked);
    WORKSPACE.active = NULL;
    r->end_status = pi[REG_STATUS];
    r->end_mi = *mi;
    r->end_cause = cause_read();
    r->end_dram = pi[REG_DRAM];
    r->end_cart = pi[REG_CART];
    r->ri_after = *ri;

    if (!r->software.posted || r->software.callbacks != 1 || (r->software.status & 15) ||
        (r->software.mi & MI_PI) || (r->end_status & 15) || (r->end_mi & MI_PI) || (r->end_cause & IP2) ||
        r->end_dram != r->irq_dram || r->end_cart != r->irq_cart)
        r->flags |= BAD_ACK;
    const uint32_t expected_ri = c->ri_before | RI_ENABLE;
    if (!!(c->ri_before & RI_ENABLE) == paused || ((expected_ri ^ r->ri_after) & ~RI_BANK))
        r->flags |= BAD_SETUP;
    pbd_payload(h, r);
    h->flags |= r->flags;
    return !(r->flags & (BAD_SETUP | BAD_ACK));
}

static bool pbd_transfer_observe(struct pbd_header *h, struct pbd_row *r, uint32_t source, uint32_t age,
                                 uint32_t beam[3])
{
    if (!pbd_prepare(h, r, source, age))
        return false;
    ((void (*)(struct pbd_clock *, void *))CODE)(&PBD_LIVE, CODE);
    if (beam) {
        const uint32_t lo = TICKS_READ(), line = vi[4], hi = TICKS_READ();
        beam[0] = lo;
        beam[1] = line;
        beam[2] = hi;
    }
    return pbd_finish(h, r, source, age, 0, false);
}

static bool pbd_transfer(struct pbd_header *h, struct pbd_row *r, uint32_t source, uint32_t age)
{
    return pbd_transfer_observe(h, r, source, age, NULL);
}

static bool pbd_sample(struct pbd_packet *p, unsigned visit, unsigned length, unsigned prime,
                       unsigned probe, uint32_t age)
{
    struct pbd_row *r = &p->rows[p->header.complete++];
    *r = (struct pbd_row){.visit = visit, .bytes = length, .prime = prime, .probe = probe};
    return pbd_transfer(&p->header, r, p->header.source, age);
}

static bool pbd_cell(struct pbd_packet *p, unsigned v, unsigned bytes, unsigned prime)
{
    int center = INT32_MAX;
    for (unsigned i = 0; i < PBD_POLLS; ++i) {
        if (!pbd_sample(p, v, bytes, prime, PBD_POLL, 0))
            return false;
        const struct pbd_clock *c = &p->rows[p->header.complete - 1].time;
        const int mid = ((int32_t)(c->raw.lo - c->issue_hi) + (int32_t)(c->raw.hi - c->issue_hi)) / 2;
        if (mid < center)
            center = mid;
    }

    if (!p->header.full)
        return true;
    for (unsigned i = 0; i < LEN(pbd_stagger); ++i) {
        const unsigned pos = v ? LEN(pbd_stagger) - 1 - i : i;
        if (!pbd_sample(p, v, bytes, prime, PBD_CAUSE_SAMPLE, center + pbd_stagger[pos]))
            return false;
    }
    if (bytes != 160 && bytes != 1168)
        return true;

    for (unsigned i = 0; i < 2 * LEN(pbd_cursors); ++i) {
        const unsigned pos = v ? 2 * LEN(pbd_cursors) - 1 - i : i;
        const int offset = pbd_cursors[pos % LEN(pbd_cursors)];
        const int age = pos % LEN(pbd_cursors) >= LEN(pbd_cursors) - 2 ? center + offset : offset;
        if (!pbd_sample(p, v, bytes, prime, PBD_CART_SAMPLE + pos / LEN(pbd_cursors), age))
            return false;
    }
    return true;
}

/* Compare drain times across transfer lengths. The change in elapsed time
 * isolates the cost of additional data from the fixed cost of starting the
 * command. */
static void pbd_score(struct pbd_packet *p, struct accu_result *result)
{
    /* The cart header fields are independent in Programming Manual §27.1.
       Score the measured quiet service, not a schedule derived from those
       fields. RI endpoint bank parity alone cannot identify a refresh. */
    static const struct band service[] = {
        {1183, 1203}, {1264, 1283}, {1472, 1492}, {1752, 1774}, {2028, 2050}, {2241, 2261},
        {2308, 2330}, {3432, 3454}, {4556, 4578}, {9112, 9164}, {10440, 10485},
        {18220, 18276}, {36444, 36512},
    };
    static const int from_128[] = {0, 78, 288, 568, 844, 1056, 1124, 2248, 3372};
    _Static_assert(LEN(service) == LEN(pbd_lengths), "One service band per length");
    struct band fastest[PBD_PRIMES][LEN(pbd_lengths)] = {0};
    unsigned sides[PBD_PRIMES][LEN(pbd_lengths)] = {0};

    for (unsigned i = 0; i < p->header.complete; ++i) {
        const struct pbd_row *r = &p->rows[i];
        unsigned n = 0;
        while (r->bytes != pbd_lengths[n])
            ++n;
        const struct pbd_clock *c = &r->time;
        if (r->probe == PBD_POLL) {
            const struct band irq = {(int32_t)(c->raw.lo - c->issue_hi), (int32_t)(c->raw.hi - c->phase[2])};
            struct band *const best = &fastest[r->prime][n];
            if (!best->hi || irq.hi < best->hi)
                *best = irq;
        } else if (r->probe == PBD_CAUSE_SAMPLE) {
            sides[r->prime][n] |= c->tapped & IP2 ? 2 : 1;
        }
    }

    for (unsigned prime = 0; prime < PBD_PRIMES; ++prime)
        for (unsigned n = 0; n < LEN(pbd_lengths); ++n) {
            const struct band observed = fastest[prime][n];
            if (!observed.hi || (p->header.full && sides[prime][n] != 3)) {
                p->header.flags |= BAD_PHASE;
                continue;
            }
            accu_timing_overlaps(observed.lo, observed.hi, service[n].lo, service[n].hi);
            if (n && n < LEN(from_128)) {
                const struct band excess = difference(observed, fastest[prime][0]);
                accu_timing_overlaps(excess.lo, excess.hi, from_128[n] - 6, from_128[n] + 6);
            }
        }

    if (p->header.flags)
        accu_exact(result, p->header.flags, 0);
}

static bool pbd_setup(struct pbd_header *h, uint32_t started, bool full,
                      uint32_t magic, unsigned version, unsigned stride, unsigned expected, unsigned extra)
{
    WORKSPACE.active = NULL;
    WORKSPACE.unexpected = 0;
    /* Shared PIB1 setup and cleanup own the PI handler, timing registers,
       and VI. Its header is only used during setup. */
    struct packet *const setup = &PACKET;
    memset(setup, 0, offsetof(struct packet, rows));
    const bool ready = configure(setup);
    const struct pbd_header header = {
        .magic = magic, .version = version, .stride = stride,
        .expected = expected, .elapsed = started, .full = full,
        .asset = setup->asset, .source = setup->page_base, .dest = PhysicalAddr((void *)PBD_DEST),
        .primes = {PhysicalAddr((void *)PBD_SAME), PhysicalAddr((void *)PBD_OTHER)},
        .code = (uintptr_t)CODE, .offer = PBD_PC(pbd_offer), .poll = PBD_PC(pbd_poll),
        .cause_tap = PBD_PC(pbd_cause_tap), .cursor_tap = PBD_PC(pbd_cursor_tap),
        .domain = {setup->domain[0], setup->domain[1], setup->domain[2], setup->domain[3]},
        .sp = setup->sp, .dp = setup->dp, .ai_len = setup->ai_len, .ai_status = setup->ai_status,
        .si = setup->si, .vi_control = setup->vi_control, .h_start = setup->h_start, .start_current = setup->current,
    };
    *h = header;
    return ready && header.source + extra + PBD_MAX <= header.asset + ASSET_BYTES;
}

static void pbd_final_checks(struct pbd_header *h)
{
    if (vi[0] != h->vi_control || vi[9] != h->h_start ||
        (*sp & 0xdu) != 1 || (*dp & 0x742) || ai[1] || (ai[3] & 0xc0000000u) || (*si & 3))
        h->flags |= BAD_SETUP;
    status_write(WORKSPACE.saved.masked | 1);
    const uint32_t begin = TICKS_READ();
    while (TICKS_READ() - begin < 256) {}
    status_write(WORKSPACE.saved.masked);
    h->unexpected = WORKSPACE.unexpected;

    if (h->unexpected || (*mi & MI_PI))
        h->flags |= BAD_ACK;
}

static void pbd_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t started = TICKS_READ();
    const bool full = accu_test_argument() == PBD_FULL;
    struct pbd_packet *p = &PBD_PACKET;

    const unsigned expected = full ? PBD_ROWS : PBD_VISITS * PBD_CELLS * PBD_POLLS;
    const bool ready = pbd_setup(&p->header, started, full, PBD_MAGIC, 2, sizeof(struct pbd_row), expected, 0);
    accu_after_cleanup(pbd_capture);
    if (!ready) {
        p->header.flags |= BAD_SETUP;
        goto finish;
    }

    uint32_t *const alternate = (void *)(uintptr_t)PBD_OTHER;
    *alternate = SENTINEL_WORD;
    data_cache_hit_writeback_invalidate(alternate, 16);
    accu_install_code(CODE, pbd_runner, PBD_CODE_BYTES);
    for (unsigned v = 0; v < PBD_VISITS; ++v)
        for (unsigned i = 0; i < PBD_CELLS; ++i) {
            const unsigned cell = v ? PBD_CELLS - 1 - i : i;
            if (!pbd_cell(p, v, pbd_lengths[cell / PBD_PRIMES], cell % PBD_PRIMES))
                goto finish;
        }
    pbd_final_checks(&p->header);
finish:
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;

    accu_exact(result, p->header.flags, 0);
    if (!p->header.flags)
        pbd_score(p, result);
}

static const uint32_t pbd_values[] = {PBD_FULL};
static const struct accu_parameters pbd_parameters = {.values = pbd_values, .value_count = LEN(pbd_values)};
const struct accu_test_meta accu_meta_2453 = {.parameters = &pbd_parameters};
