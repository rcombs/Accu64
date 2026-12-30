#include "si_pif_write_crossover_layout.h"

#define PXR_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.4.si_pif_write_crossover")))

enum {
    PXS_MAGIC = 0x50585331, /* PXS1 */
    PXS_NEAR = 3 * 3 * 2, PXS_CELLS = PXS_NEAR + 4 * 2,
    PXV_MAGIC = 0x50585631, /* PXV1 */
    PXV_CELLS = 3 * 2 * 2, PXV_FIRST = 82, PXV_GUARD = 76,
    PXV_BLOCK = 79 + 70 + 1 + 5,
    PXR_MAGIC = 0x50585231, /* PXR1 */
    PXR_DIRECT = 0, PXR_DMA, PXR_WIDTHS,
    PXR_PHASES = 2, PXR_VISITS = 2,
    PXR_FIRST = 144, PXR_LAST = 624, PXR_SETTLED = 8400,
    PXR_GUARD_MIN = 20 * SIR_PERIOD_COUNT,
    PXR_NEAR_AGES = (PXR_LAST - PXR_FIRST) / SIR_PERIOD_COUNT + 1,
    PXR_AGES = PXR_NEAR_AGES + 1,
    PXR_ROWS = PXR_VISITS * PXR_PHASES * PXR_WIDTHS * PXR_AGES,
};

/* Select qualified nominal ages. The half-period phase makes the 480
   and 528 Count settings observe the 504 and 552 Count offers. */
static const uint16_t pxr_compact_ages[] = {PXR_FIRST, 480, 528, 576, PXR_SETTLED};

struct pxr_trace {
    uint32_t reference[3], offer[3], close[3];
    uint32_t guard, first_status, first_count, idle[2], irq[2], done_status, done_mi;
    uint32_t bank[3], target, other, start, steps, mask, recovery[17];
};
struct pxr_row {
    uint32_t visit, age, phase, width, flags;
    uint32_t before_status, before_mi, ack_status, ack_mi, bad_words, tail_status, tail_mi;
    struct pxr_trace trace;
};
struct pxr_packet {
    uint32_t magic, version, stride, count, expected, flags, full, elapsed;
    uint32_t code, offer_pc, poll_pc, ri_before, ri_after, video;
    struct pxr_row row[PXR_ROWS];
};
extern const uint32_t pxr_lead[], pxr_image[], pxr_store[], pxr_poll[], pxr_end[];
typedef unsigned pxr_runner(volatile struct pxr_trace *, unsigned, unsigned, unsigned);

_Static_assert(offsetof(struct pxr_trace, reference) == PXR_REFERENCE &&
               offsetof(struct pxr_trace, offer) == PXR_OFFER &&
               offsetof(struct pxr_trace, close) == PXR_CLOSE &&
               offsetof(struct pxr_trace, guard) == PXR_GUARD &&
               offsetof(struct pxr_trace, first_status) == PXR_FIRST_STATUS &&
               offsetof(struct pxr_trace, first_count) == PXR_FIRST_LO &&
               offsetof(struct pxr_trace, idle) == PXR_IDLE &&
               offsetof(struct pxr_trace, irq) == PXR_IRQ &&
               offsetof(struct pxr_trace, done_status) == PXR_DONE_STATUS &&
               offsetof(struct pxr_trace, done_mi) == PXR_DONE_MI &&
               offsetof(struct pxr_trace, bank) == PXR_BANK &&
               offsetof(struct pxr_trace, target) == PXR_TARGET &&
               offsetof(struct pxr_trace, other) == PXR_OTHER &&
               offsetof(struct pxr_trace, start) == PXR_START &&
               offsetof(struct pxr_trace, steps) == PXR_STEPS &&
               offsetof(struct pxr_trace, mask) == PXR_MASK &&
               offsetof(struct pxr_trace, recovery) == PXR_RECOVERY &&
               sizeof(struct pxr_trace) == PXR_TRACE_BYTES && sizeof(struct pxr_packet) <= ACCU_probe_packet_BYTES,
               "PXR1 sampler and packet layout");

_Static_assert(ACCU_si_scratch_OFFSET + ACCU_si_scratch_BYTES <= ACCU_SI_STREAM_CODE_OFFSET - PXR_PREFIX,
               "PIF guard train overlaps the SI packet");
_Static_assert(ACCU_SI_STREAM_CODE_OFFSET - PXR_PREFIX + PXR_IMAGE_BYTES <= ACCU_probe_packet_OFFSET,
               "PXR1 and PXS1 copied worker do not overlap readout");

static bool pxr_taps(const volatile uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1 <= 1 && stamp[2] - stamp[0] == 3;
}

static PXR_TEXT unsigned pxr_observe(volatile struct pxr_row *r, volatile struct si_scratch *work)
{
    if (!upload_packet())
        return OWNER_SETUP;
    /* Both actors start from the same staged packet and SI_DRAM.
       The direct word and WR64B publish identical final RAM bytes. */
    si[SI_DRAM] = physical(work->left);
    fence();
    r->before_status = si[SI_STATUS];
    r->before_mi = *mi_irq;
    if ((r->before_status & (SI_BUSY | SI_INTERRUPT)) || (r->before_mi & MI_SI))
        return OWNER_SETUP;
    const unsigned clocks = 2 * r->age + r->phase;
    const uint32_t primary = r->trace.target;
    const unsigned alternate_clocks = r->trace.recovery[3];
    const unsigned error = ((pxr_runner *)PWC_CODE)(&r->trace, clocks, r->width == PXR_DMA, r->visit);
    const volatile struct pxr_trace *const t = &r->trace;
    if (error == PXR_OFF_GRID) {
        /* No offer yet. Retain the bad interval and its three close
           taps, including a numeric miss for a bypassed guard. */
        const uint32_t dt = t->reference[0] - t->recovery[0];
        const int at = (dt < 31 * 48 + 24 ? 31 : dt < 32 * 48 + 24 ? 32 : 33) * 48;
        accu_timing_in_range(dt, at - 2, at + 2);
        return OWNER_TIMING;
    }
    if (error)
        return OWNER_SETUP;
    if (!t->idle[0] || !t->idle[1] || !t->irq[0] || !t->irq[1] ||
        !(t->first_status & (r->width == PXR_DMA ? 1u : 2u)) ||
        (t->done_status & SI_BUSY) || !(t->done_mi & MI_SI))
        return OWNER_DIRECT;

    acknowledge();
    r->ack_status = si[SI_STATUS];
    r->ack_mi = *mi_irq;
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif_ram[i] != work->left[i])
            r->bad_words |= 1u << i;
    r->tail_status = si[SI_STATUS];
    r->tail_mi = *mi_irq;

    unsigned failed = r->bad_words || t->guard != SI_POSTED_GUARD ? OWNER_WORDS : 0;
    if (((r->ack_status | r->tail_status) & (SI_BUSY | SI_INTERRUPT)) ||
        ((r->ack_mi | r->tail_mi) & MI_SI))
        failed |= OWNER_TAIL;
    const uint32_t guard_age = t->start - t->bank[1];
    if (t->bank[2] != !r->visit || t->bank[1] - t->bank[0] > 128 || guard_age > 4096)
        failed |= OWNER_SETUP;
    if (r->width == PXR_DMA) {
        const uint32_t bank_center = t->bank[0] + (t->bank[1] - t->bank[0]) / 2;
        const uint32_t store = t->offer[0] + (t->offer[1] - t->offer[0] + 6) / 2;
        const unsigned phase = ((store - bank_center) * PXR_BANK_SCALE) % PXR_BANK_PERIOD;
        const unsigned margin = (PXR_BANK_MARGIN - 32) * PXR_BANK_SCALE;
        if (phase < margin || phase > PXR_BANK_PERIOD - margin)
            failed |= OWNER_SETUP;
    }
    const uint32_t opening = 2 * (t->offer[0] - t->reference[0]) +
                             (t->offer[1] - t->offer[0]) - (t->reference[1] - t->reference[0]);
    /* Time from the closing BANK tap through the posted stamps and
       dependent guard LW. The measured minimum exceeds the floor by
       more than one serial period across both BANK polarities. */
    const unsigned expected_clocks = t->target == primary ? clocks : alternate_clocks;
    if (guard_age < PXR_GUARD_MIN ||
        !pxr_taps(t->reference) || !pxr_taps(t->offer) || !pxr_taps(t->close) || opening != expected_clocks ||
        t->close[0] - t->offer[2] > 64 || t->first_count - t->close[0] > 64 ||
        t->idle[1] - t->idle[0] > 48 || t->irq[1] - t->irq[0] > 48)
        failed |= OWNER_TIMING;
    return failed;
}

static PXR_TEXT bool pxr_edge(const volatile uint32_t bracket[2], unsigned center, unsigned late)
{
    /* Keep the service uncertainty separate from the polling
       aperture, which must intersect the service window. */
    return accu_timing_at_least(bracket[1], center - SIR_PERIOD_COUNT) &
           accu_timing_at_most(bracket[0], center + late);
}

/* The PIF continues its background program between SI interrupts.
   See GenericHeroGuy/pif-sm5-rom pif.sm5.asm lines 356-548 and
   docs/si.md for the interrupt eligibility model and phase proof. */
static unsigned pxr_distance(const volatile struct pxr_row *r)
{
    const unsigned periods = r->age / SIR_PERIOD_COUNT +
                             (r->width == PXR_DMA && r->phase >= SIR_PERIOD_COUNT);
    return periods > 10 ? periods - 9 : 1;
}

/* Both witnesses must cover the same slot. At most two Count of
   endpoint displacement includes the short VI line-edge shift. */
static PXR_TEXT bool pxr_slot(const volatile struct pxr_trace *t, unsigned slot)
{
    const int at = slot * SIR_PERIOD_COUNT + SIR_PERIOD_COUNT / 2;
    return accu_timing_overlaps(t->idle[0], t->idle[1], at - 2, at + 2) &
           accu_timing_overlaps(t->irq[0], t->irq[1], at - 2, at + 2);
}

/* A 28-word suffix just before the main loop. Each row accepts
   both I/O paths. Bit zero is the last word before the guard. */
#include "si_pxs_history.h"

static const uint32_t pxs_history[][2] = {
    SI_PXS_HISTORY_75, SI_PXS_HISTORY_76,
    SI_PXS_HISTORY_77, SI_PXS_HISTORY_78,
    {0x2500850, 0x2500950}, {0x4a010a0, 0x4a012a0},
};

/* At +8424 Count the first possible request is 167 background
   words ahead. From I/O word 63 this is always open. From 64 it
   lands on the next TM after three more 77-word exchanges if
   those exchanges exist. Otherwise it reaches the return to the
   main loop or the first repeated block. Keep the possibilities
   coupled across the entire observation. Each string starts at
   63+167. 'x' accepts, '-' blocks, '.' is data dependent. */
static const char pxs_paths[][28] = {
    "x-x-xx-xxx-xxxxxxxx-xx-x-xx", /* three or more */
    "x--xxx-xxx-xxxxxxxx-xx-x-xx",
    "xxx--xxx-xx-xxx-xxxxxxxx-xx", /* two */
    "xxxxxx.xxxx.xxx.xxxxxxx.xx.", /* one */
    "xxxxx.xxxx-xx-xxxxx.xxxx.xx", /* none */
    "xxxxx.xxxx-xxxxx-xxxxxx.xxx",
    "xxxxx.xxxxxx.xxxx-xx-xxxxx.",
    "xxxxx.xxxxxx.xxxx-xxxxx-xxx",
};

static PXR_TEXT bool pxs_settled(const volatile struct pxr_trace *t, unsigned entry,
                                 unsigned actual_entry, unsigned slot)
{
    enum { PATHS = sizeof pxs_paths / sizeof *pxs_paths };
    unsigned paths = (1u << PATHS) - 1;
    const unsigned offset = entry - 4; /* 0 or 1 */
    const unsigned guard_offset = actual_entry - 4;
    unsigned first = offset;
    for (unsigned i = 0; i <= 17; ++i) {
        const unsigned base = 57 + 167 - guard_offset + (i ? 37 + 30 * (i - 1) : 0);
        const uint32_t dt = i ? t->recovery[i - 1] - t->reference[0] : 0;
        const int observed = (int)(i ? (dt + 24) / 48 : slot) - (int)base;
        /* Find the nearest permitted return. Only paths admitting
           that same return can predict the following one. */
        unsigned remaining = 0, best = first;
        for (unsigned j = first; paths && j < sizeof pxs_paths[0] - 1; ++j) {
            unsigned accept = paths;
            for (unsigned n = 0; n < PATHS; ++n) {
                if (pxs_paths[n][j] == '-')
                    accept &= ~(1u << n);
                if (pxs_paths[n][j] == 'x')
                    paths &= ~(1u << n);
            }
            if (accept && (!remaining || 2 * observed > (int)(best + j))) {
                best = j;
                remaining = accept;
            }
        }
        if (!remaining)
            return false;
        const int at = (base + best) * SIR_PERIOD_COUNT;
        if (i ? !accu_timing_in_range(dt, at - 2, at + 2) : !pxr_slot(t, base + best))
            return false;
        paths = remaining;
        first = best + 1;
    }
    return true;
}

static unsigned pxr_observed_slot(const volatile struct pxr_trace *t)
{
    /* Find the nearest half-period to the intersection and check
       both original intervals there, even if they disagree. */
    const unsigned lo = t->idle[0] > t->irq[0] ? t->idle[0] : t->irq[0];
    const unsigned hi = t->idle[1] < t->irq[1] ? t->idle[1] : t->irq[1];
    return (lo + hi) / (2 * SIR_PERIOD_COUNT);
}

static unsigned pxv_entry(unsigned cell)
{
    return 1 - cell / (3 * PXR_WIDTHS);
}

/* Absolute position 79 starts the 70-word header. Its one-word
   lead and five-word call put the first block at position 155.
   The k=2 and k=3 PXS1 cuts from guard 76 reach eligible 78 and
   blocked 79 respectively. PXV1 reaches block offsets 3, 4 and 5.
   With only five possible blocked words, 18 admissions fit in
   the 28-word prefix even when every optional word is blocked. */
static PXR_TEXT bool pxv_grade(const volatile struct pxr_row *r, unsigned cell)
{
    const volatile struct pxr_trace *const t = &r->trace;
    const unsigned entry = pxv_entry(cell);
    const unsigned actual = t->target == pxs_history[entry][0] ? entry : entry ^ 1;
    const unsigned base = (r->width == PXR_DMA ? 57 : 27) + PXV_BLOCK - (75 + actual);
    const unsigned first = PXV_GUARD + PXV_FIRST + cell / PXR_WIDTHS % 3 - PXV_BLOCK;
    const unsigned optional = (1u << 4) | (1u << 9) | (1u << 13) | (1u << 21) | (1u << 24);
    if ((t->mask & 0x0fffffffu) != t->target && (t->mask & 0x0fffffffu) != t->other)
        return false;

    /* An admission advances the background position by one word after
       service. Score the terminals and every close on the same path. */
    const struct accu_result checkpoint = accu_timing_checkpoint();
    for (unsigned blocked = optional; ; blocked = (blocked - 1) & optional) {
        unsigned position = first + ((blocked >> first) & 1);
        bool passed = pxr_slot(t, base + position);
        for (unsigned i = 0; passed && i < 17; ++i) {
            ++position;
            position += (blocked >> position) & 1;
            const unsigned at = (base + 37 + 30 * i + position) * SIR_PERIOD_COUNT;
            passed = accu_timing_in_range(t->recovery[i] - t->reference[0], at - 2, at + 2);
        }
        if (passed || !blocked)
            return passed;
        accu_timing_restore(checkpoint);
    }
}

static unsigned pxs_entry(unsigned cell)
{
    if (cell >= PXS_NEAR)
        return 4 + (cell & 1);
    return (cell / PXR_WIDTHS) % 3 + (cell >= 6);
}

static unsigned pxs_alternate(unsigned entry)
{
    return entry >= 4 ? entry ^ 1 : entry ? entry - 1 : 1;
}

static unsigned pxs_alternate_age(const volatile struct pxr_row *r, unsigned entry)
{
    /* At phase 48/49 DMA's first eligible displacement is
       max(1, age/48 - 8). Move the guard by one word and change
       the dwell to preserve the absolute candidate position. */
    const unsigned distance = pxr_distance(r);
    const bool earlier = pxs_alternate(entry) < entry;
    return (distance + 8 + (earlier ? 1 : -1)) * SIR_PERIOD_COUNT;
}

/* Signed positions relative to the first of two skipped jump
   words after the reset check. The next word eligible to take
   InterruptA can be zero, one or two periods later. */
static int pxs_next(int pos)
{
    return si_pxs_next(pos);
}

static PXR_TEXT bool pxs_grade(const volatile struct pxr_row *r, unsigned entry)
{
    const volatile struct pxr_trace *t = &r->trace;
    const unsigned actual_entry = t->target == pxs_history[entry][0] ? entry : pxs_alternate(entry);
    if (r->age == PXR_SETTLED)
        return pxs_settled(t, entry, actual_entry, pxr_observed_slot(t));
    const int guard = (int)actual_entry - 4;
    int pos = pxs_next((int)entry - 4 + (int)pxr_distance(r));
    const unsigned service = r->width == PXR_DMA ? 57 : 27;
    bool passed = pxr_slot(t, service + pos - guard);
    /* First recovery adds 36.5 periods plus the background advance
       to the half-period write edge. Later reads add 30 plus the advance.
       Check every close cumulatively against the original guard. */
    for (unsigned i = 0; i < 17; ++i) {
        pos = pxs_next(pos + 1);
        const int at = (service + 37 + 30 * i + pos - guard) * SIR_PERIOD_COUNT;
        passed &= accu_timing_in_range(t->recovery[i] - t->reference[0], at - 2, at + 2);
    }
    return passed;
}

static PXR_TEXT void pxr_grade(volatile struct pxr_packet *p)
{
    const unsigned per_age = PXR_PHASES * PXR_WIDTHS;
    const unsigned cells = p->expected / PXR_VISITS;
    for (unsigned i = 0; i < p->count; ++i) {
        volatile struct pxr_row *const r = &p->row[i];
        const volatile struct pxr_trace *const t = &r->trace;
        const bool dma = r->width == PXR_DMA;
        if (p->magic == PXV_MAGIC) {
            const unsigned cell = r->visit ? cells - 1 - i % cells : i % cells;
            if (!pxv_grade(r, cell)) {
                r->flags |= OWNER_TIMING;
                p->flags |= OWNER_TIMING;
            }
            continue;
        }
        if (p->magic == PXS_MAGIC) {
            const unsigned cell = r->visit ? p->count - 1 - i : i;
            if (!pxs_grade(r, pxs_entry(cell))) {
                r->flags |= OWNER_TIMING;
                p->flags |= OWNER_TIMING;
            }
            continue;
        }
        const bool mid = r->phase >= SIR_PERIOD_COUNT;
        const unsigned plateau = (dma ? 58 : 28) * SIR_PERIOD_COUNT + SIR_PERIOD_COUNT / 2;
        const unsigned settled = (dma ? 48 : 18) * SIR_PERIOD_COUNT +
                                 (mid ? (dma ? SIR_PERIOD_COUNT : 0) : SIR_PERIOD_COUNT / 2);
        const unsigned following = t->offer[0] - t->reference[0] + settled;
        const unsigned center = following > plateau ? following : plateau;
        /* Either WR64B history can move an additional period. The
           forward half-period direct cut at +552 Count also repeated
           a late retirement with the same opening and busy witness,
           both before and after introducing quiet retirement polling. */
        const bool word_crossover = !dma && r->age == 528 && r->phase == SIR_PERIOD_COUNT;
        const unsigned late = (dma || word_crossover ? 2 : 1) * SIR_PERIOD_COUNT;
        bool passed = pxr_edge(t->idle, center, late) & pxr_edge(t->irq, center, late);

        /* The short guard train excludes two blocked words.
           Check the nearer of the two remaining slot candidates. */
        const unsigned base = (dma ? 57 : 27) + pxr_distance(r);
        passed &= pxr_slot(t, base + (pxr_observed_slot(t) > base));

        if (r->age == PXR_FIRST) {
            /* Compare against the same phase and width in this
               traversal, including the settled DMA service allowance. */
            const unsigned step = cells - per_age;
            const volatile struct pxr_trace *const q = &p->row[r->visit ? i - step : i + step].trace;
            const int early = t->offer[0] - t->reference[0];
            const int quiet = q->offer[0] - q->reference[0];
            const int idle_excess = (int)t->idle[0] - early - ((int)q->idle[1] - quiet);
            const int irq_excess = (int)t->irq[0] - early - ((int)q->irq[1] - quiet);
            const unsigned contrast = (dma ? 3 : 4) * SIR_PERIOD_COUNT;
            passed &= accu_timing_at_least(idle_excess, contrast) &
                      accu_timing_at_least(irq_excess, contrast);
        }
        if (!passed) {
            r->flags |= OWNER_TIMING;
            p->flags |= OWNER_TIMING;
        }
    }
}

static PXR_TEXT unsigned pxr_sweep(uint32_t *compact_count)
{
    const bool compact = compact_count != NULL;
    const unsigned profile = compact ? 0 : accu_test_argument();
    const bool steered = profile == PXS_SCOPE;
    const bool variable = profile == PXV_FORWARD || profile == PXV_REVERSE;
    const unsigned ages = compact ? sizeof pxr_compact_ages / sizeof *pxr_compact_ages : PXR_AGES;
    const unsigned cells = variable ? PXV_CELLS : steered ? PXS_CELLS : PXR_PHASES * PXR_WIDTHS * ages;
    const uint32_t start = count_now();
    void *const buffer = ACCU_SCRATCH(probe_packet);
    volatile struct pxr_packet *const p = UncachedAddr(buffer);
    const size_t bytes = (const char *)pxr_end - (const char *)pxr_lead;
    const size_t packet_bytes = offsetof(struct pxr_packet, row) + PXR_VISITS * cells * sizeof p->row[0];
    data_cache_hit_writeback_invalidate(buffer, packet_bytes);
    memset((void *)p, 0, packet_bytes);
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    volatile const uint32_t *const vi = (void *)0xa4400000u;
    p->magic = variable ? PXV_MAGIC : steered ? PXS_MAGIC : PXR_MAGIC;
    p->version = 3;
    p->stride = sizeof p->row[0];
    p->expected = PXR_VISITS * cells;
    p->full = !compact;
    p->code = PWC_CODE;
    p->offer_pc = p->code + 4 * (pxr_store - pxr_image);
    p->poll_pc = p->code + 4 * (pxr_poll - pxr_image);
    p->ri_before = *ri;
    p->video = *vi;

    if (bytes > PXR_IMAGE_BYTES || p->video || !(p->ri_before & SIR_RI_ENABLE)) {
        p->flags = OWNER_SETUP;
        goto done;
    }
    accu_install_code((void *)(PWC_CODE - PXR_PREFIX), pxr_lead, bytes);
    volatile struct si_scratch *const work = uncached_scratch();
    for (unsigned i = 0; i < WORDS; ++i) {
        work->packet[i] = i == 2 ? SI_POSTED_GUARD : packet_word(i);
        work->left[i] = i == 1 ? SI_POSTED_TAG : work->packet[i];
    }
    for (unsigned i = 0; i < p->expected; ++i) {
        volatile struct pxr_row *const row = &p->row[p->count++];
        row->visit = (i >= cells) ^ (profile == PXV_REVERSE);
        const unsigned cell = row->visit ? cells - 1 - i % cells : i % cells;
        row->width = cell % PXR_WIDTHS;
        if (variable) {
            const unsigned entry = pxv_entry(cell);
            const unsigned k = PXV_FIRST + cell / PXR_WIDTHS % 3 + 1 - entry;
            row->age = (k + 9 - row->width) * SIR_PERIOD_COUNT;
            row->phase = SIR_PERIOD_COUNT + row->visit;
            row->trace.target = pxs_history[entry][0];
            row->trace.other = pxs_history[entry][1];
        } else if (steered) {
            /* k=3, 2, 1 across the direct/DMA pairs, then k=167. */
            const unsigned entry = pxs_entry(cell);
            if (cell >= PXS_NEAR) {
                row->age = PXR_SETTLED;
                row->width = PXR_DMA;
            } else if (cell >= 12) {
                row->age = row->width ? 144 : 384;
            } else {
                row->age = 576 - SIR_PERIOD_COUNT * (row->width + (cell >= 6));
            }
            row->phase = SIR_PERIOD_COUNT + row->visit;
            row->trace.target = pxs_history[entry][0];
            row->trace.other = pxs_history[entry][1];
        } else {
            const unsigned index = cell / (PXR_PHASES * PXR_WIDTHS);
            row->age = compact ? pxr_compact_ages[index] :
                       index < PXR_NEAR_AGES ? PXR_FIRST + SIR_PERIOD_COUNT * index : PXR_SETTLED;
            /* Reverse also shifts the opening by one CPU clock. */
            row->phase = (cell / PXR_WIDTHS % PXR_PHASES) * SIR_PERIOD_COUNT + row->visit;
            /* Count prompt intervals after the last inhibited word.
               A long uninterrupted run is independently sufficient. */
            const unsigned k = pxr_distance(row);
            /* The host path test checks every distance against both
               possible double blocks, including optional skips. */
            static const uint8_t near_target[] = {0, 0, 0, 2, 1, 0};
            row->trace.target = k >= 166 ? 169 - k : near_target[k];
            row->trace.other = k >= 166 ? 37 : 11;
            /* The early +480 Count WR64B needs a witnessed deferral.
               Eleven prompt replies alone can precede a two-period delay.
               A run as long as the search budget cannot lock the worker. */
            if (row->width == PXR_DMA && row->age == 480 && row->phase < SIR_PERIOD_COUNT)
                row->trace.other = PXR_LIMIT;
        }
        if ((steered || variable) && row->width == PXR_DMA) {
            const unsigned entry = variable ? pxv_entry(cell) : pxs_entry(cell);
            const unsigned alternate = pxs_alternate(entry);
            row->trace.recovery[1] = pxs_history[alternate][0];
            row->trace.recovery[2] = pxs_history[alternate][1];
            row->trace.recovery[3] = 2 * pxs_alternate_age(row, entry) + row->phase;
            row->trace.recovery[4] = alternate < entry ? 2 * 31 * SIR_PERIOD_COUNT : 0;
        }
        row->flags = pxr_observe(row, work);
        p->flags |= row->flags;
        if ((row->flags & (OWNER_SETUP | OWNER_DIRECT | OWNER_TAIL)) ||
            (row->flags && !row->trace.done_mi))
            break;
    }

    if (!wait_idle() || !accu_si_restore_idle_packet(work->saved)) {
        p->flags |= OWNER_WR64B;
    } else {
        for (unsigned i = 0; i < WORDS; ++i)
            if (pif_ram[i] != work->saved[i])
                p->flags |= OWNER_WR64B;
        if (!(p->flags & OWNER_WR64B))
            changed_packet = false;
    }
done:
    p->ri_after = *ri;
    if ((!p->flags && p->count != p->expected) || ((p->ri_after ^ p->ri_before) & ~SIR_RI_BANK))
        p->flags |= OWNER_SETUP;
    if (!p->flags)
        pxr_grade(p);
    p->elapsed = count_now() - start;
    if (!compact_count || p->flags)
        accu_probe_capture(SI_COMPLETION_OWNER, buffer, offsetof(struct pxr_packet, row) + p->count * p->stride);
    if (compact_count)
        *compact_count = p->count;
    return p->flags;
}

static PXR_TEXT void si_pif_write_crossover_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_si(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(release_si_and_restore_video);
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, OWNER_SETUP, 0);
        return;
    }
    accu_exact_scored(result, pxr_sweep(NULL), OWNER_TIMING);
}
