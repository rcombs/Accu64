#include "si_write_window_layout.h"

#define SWW_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.15.si_write_window")))

enum {
    SWW_ID = 2523, SWW_MAGIC = 0x53575731, /* SWW1 */
    SWW_GUARDS = 4, SWW_TAGS = 2,
    SWW_FORWARD = 1, SWW_REVERSE = 2,
    SWW_SETUP_BAD = 1, SWW_TIMING_BAD = 2, SWW_SI_BAD = 4,
    SWW_SOURCE_BAD = 8, SWW_PIF_BAD = 16, SWW_CONTROL_BAD = 32, SWW_WINDOW_BAD = 64,
};

struct sww_step { int32_t offset; bool store; };
static const struct sww_step sww_scope[] = {
    {-128, true}, {-24, true}, {-16, true}, {-8, true}, {-4, true},
    {-1, true}, {0, true}, {16, true}, {32, true}, {64, true},
    {128, true}, {256, true}, {384, true}, {512, true}, {768, true},
    {1024, true}, {1280, true}, {1536, true}, {1792, true},
    {1824, true}, {1856, true}, {1888, true}, {1920, true}, {1952, true},
    {1984, true}, {2016, true}, {2048, true}, {2176, true}, {2304, true}, {2560, true},
    {512, false}, {SWW_AFTER, true},
};
static const struct sww_step sww_compact[] = {
    {-128, true}, {512, true}, {512, false}, {SWW_AFTER, true},
};
static const unsigned sww_words[SWW_TAGS] = {1, 14};

struct sww_timing {
    uint32_t address, value;
    int32_t offset;
    uint32_t launch_lo, launch_hi, mark_lo, mark_hi, mark_sync, irq_lo, irq_hi;
};
struct sww_row {
    uint32_t order, step, word, store, flags, old, received;
    struct sww_timing t;
    struct si_bus_sample armed, done, ack;
};
struct sww_report {
    uint32_t magic, version, profile, complete, expected, flags, stride;
    uint32_t source, code, launch_pc, marker_pc, initial_status, video, ri;
    struct sww_row row[2 * SWW_TAGS * (sizeof sww_scope / sizeof *sww_scope)];
};

_Static_assert(sizeof(struct sww_timing) == SWW_TIMING_BYTES &&
               offsetof(struct sww_timing, irq_hi) == SWW_IRQ_HI &&
               sizeof(struct sww_row) == 128 && offsetof(struct sww_report, row) == 56 &&
               sizeof(struct sww_report) <= ACCU_probe_packet_BYTES, "SWW1 packet layout");
_Static_assert(SWW_CODE_BYTES <= SBA_CODE_BYTES &&
               WORDS + 2 * SWW_GUARDS <= ZONE_WORDS, "SWW1 runner and guarded source");

extern const uint32_t accu_sww_code[], accu_sww_launch[], accu_sww_marker[], accu_sww_nop[];
typedef unsigned (*sww_runner)(volatile struct sww_timing *);

static uint32_t sww_word(unsigned visit, unsigned word)
{
    if (word == 0)
        return 0xfe000000u;
    const uint32_t data = 0x34569acdu ^ (0x01050703u * word) ^ (0x00060133u * visit);
    return word == WORDS - 1 ? data & ~0xffu : data;
}

/* Race a CPU store against SI reading the source. Receiving the old word means SI
 * had already sampled it. Receiving the marker means the CPU reached it first. */
static SWW_CODE void sww_score(volatile struct sww_row *r)
{
    if (!r->store)
        return;
    const volatile struct sww_timing *t = &r->t;

    /* Both launch and store are bracketed. Use the earliest possible store
     * relative to the latest launch and vice versa. The first word must already
     * be old by 128 ticks, while later words should still accept the marker
     * through 1600. */
    const int32_t begin = t->mark_lo - t->launch_hi;
    const int32_t end = t->mark_hi - t->launch_lo;
    /* Grade disjoint phases away from the first observed tag transitions.
       A store in a transition interval retains its measured outcome. */
    if (r->word == sww_words[0]) {
        if (begin >= 128 && r->received != r->old)
            r->flags |= SWW_WINDOW_BAD;
    } else {
        if (begin >= 128 && end <= 1600 && r->received != t->value)
            r->flags |= SWW_WINDOW_BAD;
        if (begin >= 2176 && r->received != r->old)
            r->flags |= SWW_WINDOW_BAD;
    }
}

/* Check that the observed timing actually exercised the requested side of the
 * race. Negative offsets put the store before launch. SWW_AFTER puts it after the
 * interrupt. */
static SWW_CODE void sww_timing_guard(volatile struct sww_row *r)
{
    const volatile struct sww_timing *t = &r->t;
    const int32_t mark_from_offer = t->mark_lo - t->launch_hi;
    if (t->launch_hi - t->launch_lo > 32 || t->mark_hi - t->mark_lo > 32 ||
        t->mark_sync - t->mark_hi > 512 || t->irq_hi - t->irq_lo > 512 ||
        t->irq_hi - t->launch_lo >= SWW_IRQ_BUDGET)
        r->flags |= SWW_TIMING_BAD;
    if (t->offset < 0) {
        const uint32_t gap = t->launch_lo - t->mark_sync;

        if (gap < (uint32_t)-t->offset || gap > (uint32_t)-t->offset + 32)
            r->flags |= SWW_TIMING_BAD;
    } else if (t->offset == SWW_AFTER) {
        const uint32_t gap = t->mark_lo - t->irq_hi;
        if (gap < SWW_POST_IRQ || gap > SWW_POST_IRQ + 32)
            r->flags |= SWW_TIMING_BAD;
    } else if (mark_from_offer < t->offset || mark_from_offer > t->offset + 128) {
        r->flags |= SWW_TIMING_BAD;
    }
}

static SWW_CODE void sww_visit(volatile struct sww_row *r, volatile uint32_t *source, unsigned visit)
{
    const uint32_t source_phys = physical(source);
    const uint32_t keep_error = si[SI_STATUS] & SI_ERROR;
    const uint32_t *const insn = r->store ? accu_sww_marker : accu_sww_nop;
    void *const slot = (uint8_t *)SBA_CODE_ADDR +
                       ((uintptr_t)accu_sww_marker - (uintptr_t)accu_sww_code);
    accu_install_code(slot, insn, sizeof *insn);
    for (unsigned i = 0; i < WORDS + 2 * SWW_GUARDS; ++i)
        (source - SWW_GUARDS)[i] = burst_sentinel(i);

    for (unsigned i = 0; i < WORDS; ++i)
        source[i] = sww_word(visit, i);
    r->old = sww_word(visit, r->word);
    r->t.address = (uintptr_t)(source + r->word);
    r->t.value = r->old ^ 0x11aa22bbu;
    si[SI_DRAM] = source_phys;
    fence();
    r->armed = sample_si_bus(0);
    if ((r->armed.status & (SI_BUSY | SI_INTERRUPT | SI_ERROR)) != keep_error ||
        (r->armed.mi & MI_SI) || r->armed.cursor != source_phys) {
        r->flags |= SWW_SETUP_BAD;
        return;
    }

    if (((sww_runner)SBA_CODE_ADDR)(&r->t) || !wait_idle()) {
        r->flags |= SWW_SI_BAD;
        return;
    }
    sww_timing_guard(r);
    r->done = sample_si_bus(r->t.launch_lo);
    if ((r->done.status & (SI_BUSY | SI_INTERRUPT | SI_ERROR)) != (SI_INTERRUPT | keep_error) ||
        !(r->done.mi & MI_SI) || r->done.cursor != source_phys + 56) {
        r->flags |= SWW_SI_BAD;
        return;
    }
    acknowledge();
    r->ack = sample_si_bus(r->t.launch_lo);

    if ((r->ack.status & (SI_BUSY | SI_INTERRUPT | SI_ERROR)) != keep_error ||
        (r->ack.mi & MI_SI) || r->ack.cursor != r->done.cursor)
        r->flags |= SWW_SI_BAD;
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t expected = sww_word(visit, i);
        const uint32_t seen = pif_ram[i];
        const bool tag = i == r->word && r->store;
        if (source[i] != (tag ? r->t.value : expected))
            r->flags |= SWW_SOURCE_BAD;

        if (seen != expected && (!tag || seen != r->t.value))
            r->flags |= SWW_PIF_BAD;
        if (i == r->word)
            r->received = seen;
    }
    for (unsigned i = 0; i < SWW_GUARDS; ++i)
        if ((source - SWW_GUARDS)[i] != burst_sentinel(i) ||
            source[WORDS + i] != burst_sentinel(WORDS + SWW_GUARDS + i))
            r->flags |= SWW_SOURCE_BAD;

    if ((r->t.offset == -128 && r->received != r->t.value) ||
        (r->t.offset == SWW_AFTER && r->received != r->old))
        r->flags |= SWW_CONTROL_BAD;
}

static SWW_CODE void sww_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    accu_probe_save_video();
    volatile struct si_scratch *const work = uncached_scratch();
    if (!claim_si_at(result, work, release_si_and_restore_video))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile struct sww_report *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    memset((void *)p, 0, sizeof *p);
    p->magic = SWW_MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    const bool full = p->profile == SWW_FORWARD || p->profile == SWW_REVERSE;
    const struct sww_step *const steps = full ? sww_scope : sww_compact;
    const unsigned slots = full ? sizeof sww_scope / sizeof *sww_scope
                                : sizeof sww_compact / sizeof *sww_compact;

    const unsigned passes = full ? 2 : 1;
    p->expected = slots * passes * SWW_TAGS;
    p->stride = sizeof(struct sww_row);
    volatile uint32_t *const source = work->left + SWW_GUARDS;
    p->source = physical(source);
    p->code = SBA_CODE_ADDR;
    p->launch_pc = p->code + (uintptr_t)accu_sww_launch - (uintptr_t)accu_sww_code;
    p->marker_pc = p->code + (uintptr_t)accu_sww_marker - (uintptr_t)accu_sww_code;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags |= SWW_SETUP_BAD;
        goto finish;
    }
    p->video = *(volatile const uint32_t *)0xa4400000u;
    p->ri = *(volatile const uint32_t *)0xa4700010u;
    p->initial_status = si[SI_STATUS];

    if ((p->video & 3) || !(p->ri & SBA_REFRESH) ||
        (*(volatile const uint32_t *)0xa4040010u & 0xd) != 1 ||
        (*(volatile const uint32_t *)0xa410000cu & 0x740) ||
        (*(volatile const uint32_t *)0xa450000cu & 0xc0000000u) ||
        (*(volatile const uint32_t *)0xa4600010u & 3)) {
        p->flags |= SWW_SETUP_BAD;
        goto finish;
    }
    data_cache_hit_writeback_invalidate(CachedAddr(work->left), sizeof work->left);
    accu_install_code((void *)SBA_CODE_ADDR, accu_sww_code, SWW_CODE_BYTES);
    changed_packet = true;

    for (unsigned pass = 0; pass < passes; ++pass) {
        const unsigned order = pass ^ (p->profile == SWW_REVERSE);
        for (unsigned i = 0; i < slots; ++i) {
            const unsigned step = order ? slots - 1 - i : i;
            for (unsigned k = 0; k < SWW_TAGS; ++k) {
                const unsigned visit = p->complete++;
                volatile struct sww_row *const r = &p->row[visit];
                r->order = order;
                r->step = step;
                r->word = sww_words[k ^ order];
                r->store = steps[step].store;
                r->t.offset = steps[step].offset;
                sww_visit(r, source, visit);
                p->flags |= r->flags;
                if (r->flags & (SWW_SETUP_BAD | SWW_SI_BAD))
                    goto finish;
            }
        }
    }
finish:
    if (!p->flags)
        for (unsigned i = 0; i < p->complete; ++i) {
            sww_score(&p->row[i]);
            p->flags |= p->row[i].flags;
        }

    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->complete; ++i) {
            const volatile struct sww_timing *t = &p->row[i].t;
            accu_timing_check(result, t->irq_lo - t->launch_hi, 2240, 2496);
            accu_timing_check(result, t->irq_hi - t->launch_lo, 2240, 2496);
        }
    accu_probe_capture(SWW_ID, (const void *)p,
                       offsetof(struct sww_report, row) + p->complete * sizeof(struct sww_row));
}

static const struct accu_parameter_range sww_ranges[] = {
    {SWW_FORWARD, SWW_FORWARD, 1, "WR64B source sweep"},
    {SWW_REVERSE, SWW_REVERSE, 1, "WR64B source sweep, reverse first"},
};
static const struct accu_parameters sww_parameters = {
    .ranges = sww_ranges, .range_count = sizeof sww_ranges / sizeof *sww_ranges,
};
const struct accu_test_meta accu_meta_2523 = {.parameters = &sww_parameters};

#undef SWW_CODE
