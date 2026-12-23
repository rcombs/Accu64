#include "pi_posted_store_layout.h"
#include "test_policy.h"

enum {
    PAS_ID = 2460, PAS_MAGIC = 0x50415331, /* PAS1 */
    PAS_FULL = 1, PAS_PREDECESSORS = 5, PAS_PACKET_OFFSET = 0x100,
    PAS_PASSES = 2, PAS_COMPACT_PHASES = 2,
};

enum { PAS_DRY, PAS_LENGTH, PAS_KEEP_IRQ, PAS_ACK_IRQ, PAS_COMMANDS };
enum { PAS_QUIET, PAS_EARLY, PAS_LATE, PAS_PROBES };
enum { PAS_BAD_WITNESS = 64, PAS_BAD_MATCH = 128, PAS_NO_RI_EDGE = 256 };

static const unsigned pas_gaps[PAS_PREDECESSORS] = {0, 0, 1, 3, 12};

struct pas_work {
    uint32_t phase, port, command, probe;
    uint32_t stamp[4];
    struct bracket early, late;
    uint32_t value, ri_lo, ri_hi, ri_value;
};

struct pas_row {
    uint32_t pass, command, predecessor, probe, phase, flags;
    uint32_t beam[2], ri_after, status_before, mi_before, status_after, mi_after;
    uint32_t dram_after, cart_after, ram_value;
    struct bracket completion;
    struct pas_work work;
};

enum { PAS_ROWS = PAS_PASSES * PAS_COMMANDS * PAS_PREDECESSORS * PAS_PROBES * PHASES };

struct pas_packet {
    uint32_t magic, version, done, expected, flags, stride, full, elapsed;
    uint32_t runner, opener, offer, early, late, ram, source, dest, bytes;
    uint32_t video[4], domain[4];
    struct pas_row rows[PAS_ROWS];
};

#define PAS_REPORT (*(struct pas_packet *)(ACCU_SCRATCH(probe_packet) + PAS_PACKET_OFFSET))
#define PAS_WORK (*(struct pas_work *)PAR_LIVE)
#define PAS_PC(label) (PAR_CODE + 4 * ((label) - pas_image))

_Static_assert(offsetof(struct pas_work, stamp) == PAS_STAMPS &&
    offsetof(struct pas_work, early) == PAS_OBSERVER && offsetof(struct pas_work, ri_lo) == PAS_RI &&
    sizeof(struct pas_work) == PAS_WORK_BYTES && sizeof(struct pas_row) == 136 &&
    offsetof(struct pas_packet, rows) == 100 && PAS_PACKET_OFFSET >= offsetof(struct packet, rows) &&
    PAS_PACKET_OFFSET + sizeof PAS_REPORT <= ACCU_probe_packet_BYTES, "PAS1 wire and work layout");
_Static_assert((PAS_OPEN_PC & 31) == 4 && (PAS_RAM & 15) == 0 &&
    (PAS_RAM & 0x1fff) != (PAR_LIVE & 0x1fff) && (PAS_RAM & 0x1fff) != (PAR_DMA & 0x1fff),
    "The immediate sequence fits one I-cache line and the stored word has its own data line");

extern const uint32_t pas_image[], pas_open[], pas_offer[], pas_early[], pas_late[], pas_end[];

static void pas_install(unsigned command, unsigned predecessor, unsigned probe)
{
    uint32_t image[PAR_CODE_MAX / 4];
    const size_t bytes = 4 * (pas_end - pas_image);
    memcpy(image, pas_image, bytes);
    if (predecessor)
        image[pas_open - pas_image - 1 - pas_gaps[predecessor]] = 0xac000000u | (3u << 21) | (9u << 16); /* sw t1,0(v1) */
    if (command == PAS_DRY || command == PAS_KEEP_IRQ)
        image[pas_offer - pas_image] = 0;
    if (probe != PAS_QUIET) {
        const uint32_t *const tap = probe == PAS_EARLY ? pas_early : pas_late;
        image[tap - pas_image + 1] = load(4, 2, 0); /* lw v0,0(a0) */
    }
    accu_install_code((void *)PAR_CODE, image, bytes);
}

static bool pas_irq(struct bracket *stamp)
{
    const uint32_t start = TICKS_READ();
    uint32_t prior = start, after;
    do {
        const uint32_t before = TICKS_READ();
        const uint32_t irq = *mi;
        after = TICKS_READ();
        if (irq & MI_PI) {
            *stamp = (struct bracket){prior, after};
            return true;
        }
        prior = before;
    } while (after - start < PAR_LIMIT);
    return false;
}

static bool pas_seed(bool pending, struct bracket *completion)
{
    volatile uint32_t *const data = (void *)(PAR_DMA | 0xa0000000);
    volatile uint32_t *const ram = (void *)(PAS_RAM | 0x20000000);
    if (!wait_idle())
        return false;
    pi[REG_STATUS] = PI_ACK;
    data_cache_hit_writeback_invalidate((void *)((PAR_DMA | 0x80000000) - 16), PAR_BYTES + 32);
    data_cache_hit_writeback_invalidate((void *)PAS_RAM, 16);

    for (int i = -4; i < PAR_BYTES / 4 + 4; ++i)
        data[i] = GUARD;
    for (unsigned i = 0; i < 4; ++i)
        ram[i] = PAS_SEED;
    pi[0] = PAR_DMA;
    pi[1] = PAS_REPORT.source;
    dma_barrier();
    if (!pending)
        return true;
    pi[3] = PAR_BYTES - 1;
    return pas_irq(completion) && wait_idle();
}

static void pas_validate(struct pas_row *r, const uint32_t *expected)
{
    const bool pending = r->command >= PAS_KEEP_IRQ;
    const bool has_data = pending || r->command == PAS_LENGTH;
    const bool end_irq = r->command == PAS_KEEP_IRQ || r->command == PAS_LENGTH;
    const uint32_t *const stamp = r->work.stamp;
    const unsigned half = stamp[1] - stamp[0] - 1;
    const uint32_t age = stamp[2] - r->work.ri_hi;
    if (half > 1 || stamp[2] - stamp[0] != 4 ||
        (2 * (stamp[2] % 3) + half) % 6 != r->phase)
        r->flags |= BAD_STAMP;

    if (!r->work.ri_lo && !r->work.ri_hi)
        r->flags |= PAS_NO_RI_EDGE;
    else if (r->work.ri_hi - r->work.ri_lo > 128 || age < PAR_RI_AGE || age > PAR_RI_AGE + 128 ||
        (r->work.ri_value & 0x30000) != 0x30000 ||
        ((r->work.ri_value ^ r->ri_after) & ~0x10000u))
        r->flags |= BAD_STAMP;
    const unsigned bit = pending ? MI_PI : 1;
    const bool visible = r->command == PAS_KEEP_IRQ || r->command == PAS_LENGTH;
    if (r->probe != PAS_QUIET && !!(r->work.value & bit) != visible)
        r->flags |= PAS_BAD_WITNESS;

    if ((r->status_before & 7) || (r->status_after & 7) ||
        !!(r->mi_before & MI_PI) != pending || !!(r->mi_after & MI_PI) != end_irq)
        r->flags |= BAD_IRQ;
    const unsigned advance = has_data ? PAR_BYTES : 0;
    if (r->dram_after != PAR_DMA + advance || r->cart_after != PAS_REPORT.source + advance)
        r->flags |= BAD_VALUE;
    const volatile uint32_t *const data = (void *)(PAR_DMA | 0xa0000000);
    for (int i = -4; i < PAR_BYTES / 4 + 4; ++i)
        if (data[i] != (has_data && i >= 0 && i < PAR_BYTES / 4 ? expected[i] : GUARD))
            r->flags |= BAD_DATA;

    const volatile uint32_t *const ram = (void *)(PAS_RAM | 0x20000000);
    r->ram_value = ram[0];
    if (r->ram_value != (r->predecessor ? PAS_WRITTEN : PAS_SEED))
        r->flags |= BAD_DATA;
    for (unsigned i = 1; i < 4; ++i)
        if (ram[i] != PAS_SEED)
            r->flags |= BAD_DATA;
    if (vi[9] || (*sp & 0xd) != 1 || (*dp & 0x742) || (*si & 3) || ai[1] || (ai[3] & 0xc0000000))
        r->flags |= BAD_SETUP;
}

static void pas_sample(struct pas_row *r, const uint32_t *expected)
{
    const bool pending = r->command >= PAS_KEEP_IRQ;
    if (!pas_seed(pending, &r->completion)) {
        r->flags |= BAD_IRQ;
        return;
    }
    r->beam[0] = vi[4];
    r->status_before = pi[REG_STATUS];
    r->mi_before = *mi;
    PAS_WORK = (struct pas_work){
        .phase = r->phase, .port = (uintptr_t)&pi[pending ? REG_STATUS : 3],
        .command = pending ? PI_ACK : PAR_BYTES - 1,
        .probe = (uintptr_t)(pending ? mi : &pi[REG_STATUS]),
    };
    ((void (*)(struct pas_work *))PAR_CODE)(&PAS_WORK);
    r->work = PAS_WORK;

    if ((r->command == PAS_LENGTH && !pas_irq(&r->completion)) || !wait_idle()) {
        r->flags |= BAD_IRQ;
        return;
    }
    r->beam[1] = vi[4];
    r->ri_after = *ri;
    r->status_after = pi[REG_STATUS];
    r->mi_after = *mi;
    r->dram_after = pi[0];
    r->cart_after = pi[1];
    pas_validate(r, expected);
}

static void pas_measure(void)
{
    uint32_t expected[PAR_BYTES / 4];
    if (!pi_seed(expected)) {
        PAS_REPORT.flags |= BAD_SETUP;
        return;
    }
    const unsigned phases = PAS_REPORT.full ? PHASES : PAS_COMPACT_PHASES;
    enum { GROUPS = PAS_COMMANDS * PAS_PREDECESSORS * PAS_PROBES };

    for (unsigned pass = 0; pass < PAS_PASSES; ++pass)
        for (unsigned i = 0; i < GROUPS; ++i) {
            const unsigned group = pass ? GROUPS - 1 - i : i;
            const unsigned command = group / (PAS_PREDECESSORS * PAS_PROBES);
            const unsigned predecessor = group / PAS_PROBES % PAS_PREDECESSORS;
            const unsigned probe = group % PAS_PROBES;
            pas_install(command, predecessor, probe);
            for (unsigned j = 0; j < phases; ++j) {
                const unsigned phase = (pass ? phases - 1 - j : j) * (PHASES / phases);
                struct pas_row *r = &PAS_REPORT.rows[PAS_REPORT.done++];
                *r = (struct pas_row){.pass = pass, .command = command, .predecessor = predecessor,
                                      .probe = probe, .phase = phase};
                pas_sample(r, expected);
                PAS_REPORT.flags |= r->flags;
                if (r->flags & BAD_IRQ)
                    return;
            }
        }
}

static const struct pas_row *pas_at(unsigned pass, unsigned command, unsigned predecessor,
                                    unsigned probe, unsigned phase)
{
    const unsigned n = PAS_REPORT.full ? PHASES : PAS_COMPACT_PHASES;
    const unsigned group = ((command * PAS_PREDECESSORS + predecessor) * PAS_PROBES + probe);
    const unsigned span = n * PAS_COMMANDS * PAS_PREDECESSORS * PAS_PROBES;
    const unsigned index = group * n + phase;
    return &PAS_REPORT.rows[pass * span + (pass ? span - 1 - index : index)];
}

static bool pas_match(const struct pas_row *a, const struct pas_row *b)
{
    const struct pas_work *x = &a->work, *y = &b->work;
    return a->phase == b->phase && x->ri_value == y->ri_value &&
           x->stamp[2] - x->ri_hi <= y->stamp[2] - y->ri_lo &&
           y->stamp[2] - y->ri_hi <= x->stamp[2] - x->ri_lo;
}

/* A CPU store can still be draining when the PI command issues. Use the launch
 * timing to separate waiting to issue the command from waiting for the DMA
 * itself. */
static uint32_t pas_admission(const struct pas_row *r)
{
    return r->work.stamp[3] - r->work.stamp[2];
}

struct pas_band { int32_t lo, hi; };

static void pas_score(struct accu_result *result)
{
    /* Phase-matched SC64 observer spans, in Count, from the read's
       own brackets. The scheduled late read is past the early hold. */
    static const struct pas_band early[PAS_COMMANDS][PAS_PREDECESSORS] = {
        {{11,12}, {15,16}, {14,15}, {13,14}, {11,12}},
        {{13,14}, {20,21}, {20,21}, {19,20}, {14,15}},
        {{6,7}, {11,12}, {11,12}, {10,11}, {6,7}},
        {{9,10}, {16,17}, {16,17}, {15,16}, {10,11}},
    };
    static const struct pas_band early_delta[PAS_COMMANDS][PAS_PREDECESSORS - 1] = {
        {{3,4}, {3,4}, {2,3}, {0,0}},
        {{7,8}, {6,7}, {5,6}, {1,2}},
        {{5,6}, {4,6}, {3,4}, {0,0}},
        {{6,8}, {6,7}, {5,6}, {0,2}},
    };
    /* VR4300 User's Manual §4.9 predicts overlap while space remains
       in the write buffer. The SC64 measurements supply the one-Count
       command slot and zero additional Count after the posted RAM SW. */
    const unsigned n = PAS_REPORT.full ? PHASES : PAS_COMPACT_PHASES;
    bool covered = true;
    for (unsigned i = 0; i < PAS_REPORT.done; ++i)
        accu_timing_check(result, pas_admission(&PAS_REPORT.rows[i]), 1, 1);
    for (unsigned i = 0; i < PAS_REPORT.done; ++i) {
        const struct pas_row *r = &PAS_REPORT.rows[i];
        if (r->probe == PAS_EARLY) {
            const struct pas_band band = early[r->command][r->predecessor];
            accu_timing_check(result, r->work.early.hi - r->work.early.lo, band.lo, band.hi);
        } else if (r->probe == PAS_LATE) {
            const bool mi_probe = r->command >= PAS_KEEP_IRQ;
            accu_timing_check(result, r->work.late.hi - r->work.late.lo,
                              mi_probe ? 6 : 12, mi_probe ? 7 : 12);
        }
    }

    for (unsigned command = 0; command < PAS_COMMANDS; ++command)
        for (unsigned predecessor = 1; predecessor < PAS_PREDECESSORS; ++predecessor)
            for (unsigned probe = 0; probe < PAS_PROBES; ++probe)
                for (unsigned phase = 0; phase < n; ++phase) {
                    bool matched = false;
                    for (unsigned pass = 0; pass < PAS_PASSES; ++pass) {
                        const struct pas_row *r = pas_at(pass, command, predecessor, probe, phase);
                        const struct pas_row *control = pas_at(pass, command, 0, probe, phase);
                        if (pas_match(r, control)) {
                            const int32_t contrast = pas_admission(r) - pas_admission(control);
                            accu_timing_check(result, contrast, 0, 0);
                            if (probe == PAS_EARLY &&
                                r->work.early.lo - r->work.stamp[2] ==
                                control->work.early.lo - control->work.stamp[2]) {
                                const int32_t span = r->work.early.hi - r->work.early.lo;
                                const int32_t reference = control->work.early.hi - control->work.early.lo;
                                const struct pas_band band = early_delta[command][predecessor - 1];
                                accu_timing_check(result, span - reference, band.lo, band.hi);
                            }
                            matched = true;
                        }
                    }
                    covered &= matched;
                }

    if (!covered) {
        PAS_REPORT.flags |= PAS_BAD_MATCH;
        accu_exact(result, PAS_REPORT.flags, 0);
    }
}

static void pas_capture(struct accu_result *result)
{
    struct pas_packet *const p = &PAS_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->source) {
        if ((pi[REG_STATUS] & 15) || (*mi & MI_PI) || pi[0] != saved.dram ||
            pi[1] != saved.cart || status() != saved.sr)
            p->flags |= BAD_RESTORE;
        for (unsigned i = 0; i < 4; ++i)
            if (pi[DOM1_LAT + i] != saved.domain[i])
                p->flags |= BAD_RESTORE;
    }

    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->done, p->expected);
        if (p->flags)
            accu_exact(result, p->flags, 0);
        else if (p->done == p->expected)
            pas_score(result);
    }
    accu_probe_capture(PAS_ID, p, offsetof(struct pas_packet, rows) + p->done * sizeof(struct pas_row));
}

#include "pi_posted_read.inc"

static void pi_posted_store(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&PAS_REPORT, 0, offsetof(struct pas_packet, rows));
    struct pas_packet *const p = &PAS_REPORT;
    p->magic = PAS_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct pas_row);
    const unsigned profile = accu_test_argument();
    const bool read_scope = profile == MAR_FORWARD || profile == MAR_RECIPROCAL;
    p->full = profile == PAS_FULL;
    p->expected = PAS_ROWS / (p->full ? 1 : PHASES / PAS_COMPACT_PHASES);
    p->elapsed = start;
    p->runner = PAR_CODE;
    p->opener = PAS_PC(pas_open);
    p->offer = PAS_PC(pas_offer);
    p->early = PAS_PC(pas_early);
    p->late = PAS_PC(pas_late);
    p->ram = PAS_RAM;
    p->dest = PAR_DMA;
    p->bytes = PAR_BYTES;
    accu_after_cleanup(pas_capture);

    if (pas_end - pas_image > PAR_CODE_MAX / 4 || !prepare()) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->source = REPORT.source;
    p->video[0] = REPORT.control;
    p->video[1] = REPORT.h_start;
    p->video[2] = REPORT.v_start;
    p->video[3] = REPORT.width;

    memcpy(p->domain, REPORT.domain, sizeof p->domain);
    if (!read_scope)
        pas_measure();
    if ((profile == 0 && !p->flags) || read_scope) {
        accu_after_cleanup(mar_capture);
        mar_measure(profile, start);
    }
}

static const struct accu_parameter_range pas_ranges[] = {
    {PAS_FULL, PAS_FULL, 1, "All six PAS1 command issue phases"},
    {MAR_FORWARD, MAR_RECIPROCAL, 1, "Read after posted store, reciprocal order"},
    {MAR_PAS_COMPACT, MAR_PAS_COMPACT, 1, "Compact legacy PAS1 command controls"},
};
static const struct accu_parameters pas_parameters = {
    .ranges = pas_ranges, .range_count = sizeof pas_ranges / sizeof *pas_ranges,
};
const struct accu_test_meta accu_meta_2460 = {.parameters = &pas_parameters};
