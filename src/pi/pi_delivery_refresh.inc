#include "pi_delivery_refresh_layout.h"

enum {
    PDR_MAGIC = 0x50445231, /* PDR1 */
    PDR_BYTES = 4096, PDR_PREFIX = 3968, PDR_VISITS = 2,
    PDR_REVERSE = 0xc6, PDR_PARAMETER = 0xc5,
    PDR_FIRST = 320, PDR_STEP = 96, PDR_COARSE = 26,
    PDR_CENTER = 2160, PDR_HALF_WIDTH = 12, PDR_FINE = 4 * PDR_HALF_WIDTH + 1,
    PDR_QUIET_END = 2159, PDR_COLLISION_START = 2168,
    PDR_CELLS = PDR_COARSE + 2 * PDR_FINE,
    PDR_BANK = 0x10000, PDR_REFRESH = 0x20000,
    PDR_LADDER_ID = 2854, PDR_LADDER = 0xc7, PDR_LADDER_REVERSE = 0xc8,
    PDR_BUFFER_BYTES = 128, PDR_BUFFERS = PDR_BYTES / PDR_BUFFER_BYTES,
    PDR_AGES = 2, PDR_WINDOWS = 2, PDR_LADDER_CELLS = PDR_BUFFERS * PDR_AGES * PDR_WINDOWS,
    /* The earlier VI gate selects a different BANK interval. Keep
       the late offer centered between the neighboring passing ages. */
    PDR_LADDER_LINE = PIG_LINE - 6,
    PDR_QUIET_AGE = 2144, PDR_LATE_AGE = 2168, PDR_LADDER_SOURCE = 0x1006c980,
    PDR_FINAL_DELAY_MIN = 40, PDR_FINAL_DELAY_NOMINAL = 60,
};
struct pdr_clock {
    uint32_t delay, length, beam, ri_old, ri_new;
    struct bracket edge;
    uint32_t phase[3], close, clear, pending, cause;
};
struct pdr_row {
    uint32_t visit, bytes, flags;
    struct pdr_clock clock;
    uint32_t ri_after, beam_after, dram, cart, status, mi, ack, mismatches, guards, hash;
};
struct pdr_packet {
    uint32_t magic, version, stride, expected, complete, flags, order, elapsed;
    struct pdt_fixture fixture;
    struct pdr_row rows[PDR_VISITS * PDR_LADDER_CELLS];
};
#define PDR_PACKET (*(struct pdr_packet *)ACCU_SCRATCH(probe_packet))
#define PDR_WORK (*(struct pdr_clock *)PDT_LIVE)
#define PDR_PC(label) (PDT_RUNNER + ((uintptr_t)(label) - (uintptr_t)pdr_image))
extern const uint32_t pdr_image[], pdr_image_end[], pdr_offer[], pdr_cause[];

_Static_assert(sizeof PDR_WORK == PDR_CLOCK_BYTES &&
               offsetof(struct pdr_clock, edge) == PDR_EDGE_LO &&
               offsetof(struct pdr_clock, phase) == PDR_PHASE &&
               offsetof(struct pdr_clock, cause) == PDR_CAUSE &&
               (PDT_RUNNER & 31) == 0 && PDT_RUNNER + PDT_RUN_BYTES <= PDT_I_ALIAS &&
               sizeof(struct pdr_row) == 108 && offsetof(struct pdr_packet, rows) == 148 &&
               sizeof PDR_PACKET <= ACCU_probe_packet_BYTES, "PDR1 layout");
_Static_assert(PDR_LADDER_CELLS >= PDR_CELLS && PDR_PREFIX == (PDR_BUFFERS - 1) * PDR_BUFFER_BYTES,
               "PDR1 ladder spans every full buffer");

static PDT_CODE void pdr_witness(struct pdr_row *r, const struct pdt_fixture *f)
{
    volatile const uint16_t *const dest = (void *)(0xa0000000u | PDT_DEST);
    const unsigned index = (f->source - f->asset) / 2;
    r->hash = 2166136261u;
    for (int i = -PDT_GUARD / 2; i < (PDR_BYTES + PDT_GUARD) / 2; ++i) {
        const uint16_t word = dest[i];
        if (i >= 0 && i < (int)(r->bytes / 2)) {
            const unsigned at = index + i;
            const uint16_t expected = at * 0x9e37u ^ (at >> 3) ^ 0x4567u;
            r->mismatches += word != expected;
            r->hash = (r->hash ^ word) * 16777619u;
        } else {
            r->guards += word != SENTINEL;
        }
    }
    if (r->mismatches || r->guards)
        r->flags |= BAD_DATA;
}

static PDT_CODE bool pdr_ladder_rephase(uint32_t vertical, uint32_t window)
{
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    /* Finish an empty field before rearming the beam at a fixed BANK
       phase. A running VI with V_SYNC zero retains its horizontal phase. */
    if (!accu_probe_quiet_video())
        return false;
    vi[6] = vertical;
    vi[10] = window;
    sync_bus();
    if (!wait_line(0))
        return false;
    const uint32_t start = TICKS_READ();
    uint32_t previous = *ri;
    do {
        const uint32_t current = *ri;
        if (previous & ~current & PDR_BANK) {
            const uint32_t edge = TICKS_READ();
            if ((vi[4] & 0x3fe) || ((*ri ^ current) & PDR_BANK))
                return false;
            const uint32_t deadline = edge + 184;
            uint32_t elapsed, resume;
            /* The waiting loop warms the same line that restores the
               field. No register read or I-cache fill can slip between
               the successful Count gate and the VI CONTROL write. */
            __asm__ volatile(
                ".set push\n"
                ".set noreorder\n"
                ".balign 32\n"
                "1: mfc0 %[elapsed],$9\n"
                "subu %[elapsed],%[elapsed],%[deadline]\n"
                "bltz %[elapsed],1b\n"
                " nop\n"
                "mfc0 %[resume],$9\n"
                "sw %[control],0(%[vi])\n"
                "sync\n"
                ".set pop\n"
                : [elapsed] "=&r"(elapsed), [resume] "=&r"(resume)
                : [deadline] "r"(deadline), [control] "r"(VI_CONTROL), [vi] "r"(vi)
                : "memory");
            return resume - deadline < 6 && vi[6] == vertical && vi[10] == window;
        }
        previous = current;
    } while (TICKS_READ() - start < 12000);
    return false;
}

static PDT_CODE void pdr_visit(struct pdr_row *r, const struct pdt_fixture *f, uint32_t ladder_window)
{
    /* Match the held train's destination and guard setup. PI address
       writes, cache warming and the VI witness precede the final gate. */
    volatile uint16_t *const dest = (void *)(0xa0000000u | PDT_DEST);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u + PDT_DEST - PDT_GUARD), PDT_BYTES + 2 * PDT_GUARD);
    for (int i = -PDT_GUARD / 2; i < (PDT_BYTES + PDT_GUARD) / 2; ++i)
        dest[i] = SENTINEL;
    pdt_seed_frame(PDT_FRAME);
    pdt_seed_frame(PDT_D_SHAM);
    pdt_seed_frame(PDT_D_ALIAS);
    PDR_WORK = r->clock;
    const unsigned line = ladder_window ? PDR_LADDER_LINE : PIG_LINE - 2;
    if (!wait_pi_idle() || (pi[REG_STATUS] & 15) || (*mi & MI_PI) || (*sp_status & 0xd) != 1 ||
        (*dp_status & 0x742) || (*si_status & 3) || ai[1] || (ai[3] & 0xc0000000u) || vi[9] ||
        (ladder_window && !pdr_ladder_rephase(f->vi[6], ladder_window)) ||
        !wait_line(line)) {
        r->flags |= BAD_SETUP;
        return;
    }
    pi[REG_DRAM] = f->dest;
    pi[REG_CART] = f->source;
    sync_bus();
    set_cpu_status((pdt_saved.sr & ~0xff01u) | CAUSE_IP2);
    ((void (*)(struct pdr_clock *, uint32_t))PDT_RUNNER)(&PDR_WORK, PDT_RUNNER);
    r->clock = PDR_WORK;
    const struct pdr_clock *const c = &r->clock;
    r->beam_after = vi[4];
    r->ri_after = *(volatile const uint32_t *)0xa4700010u;
    r->dram = pi[REG_DRAM];
    r->cart = pi[REG_CART];
    r->status = pi[REG_STATUS];
    r->mi = *mi;
    if ((c->ri_old & PDR_BANK) || !(c->ri_new & PDR_BANK) ||
        !(c->ri_old & c->ri_new & r->ri_after & PDR_REFRESH) ||
        ((c->ri_old ^ c->ri_new) & ~PDR_BANK) || ((c->ri_new ^ r->ri_after) & ~PDR_BANK) ||
        c->edge.hi - c->edge.lo > 96 || (c->beam & 0x3fe) < line ||
        (c->beam & 0x3fe) > PIG_LINE + 20 || (ladder_window && c->edge.lo == c->edge.hi))
        r->flags |= BAD_BEAM;

    const uint32_t half = c->phase[1] - c->phase[0] - 1;
    const uint32_t opening = 2 * (c->phase[2] - c->edge.hi) + half;
    if (half > 1 || c->phase[2] - c->phase[0] != 4 || opening != c->delay ||
        c->close - c->phase[2] > 32 || c->clear - c->close > PDT_WAIT ||
        c->pending - c->clear > 16)
        r->flags |= BAD_ISSUE;
    if (!(c->cause & CAUSE_IP2) || !(r->mi & MI_PI) || (r->status & 15) != PI_IRQ ||
        r->dram != f->dest + r->bytes || r->cart != f->source + r->bytes)
        r->flags |= BAD_IRQ;
    pi[REG_STATUS] = PI_ACK;
    sync_bus();
    r->ack = *mi;
    if ((r->ack & MI_PI) || (pi[REG_STATUS] & 15))
        r->flags |= BAD_LATE_IRQ;
    if (!r->flags)
        pdr_witness(r, f);
}

static struct pdt_band pdr_arrival(const struct pdr_row *r)
{
    const struct pdr_clock *const c = &r->clock;
    return pdt_subtract((struct bracket){c->clear, c->pending}, (struct bracket){c->phase[2], c->close});
}

static PDT_CODE void pdr_score_sweep(const struct pdr_row *r)
{
    const struct pdr_clock *const c = &r->clock;
    /* Leave both outcomes valid around the variable refresh edge.
       The endpoints away from the crossover distinguish the delayed
       full transfer from the prefix on the same schedule. */
    struct pdt_band limits = {36500, 36650};
    if (r->bytes == PDR_PREFIX)
        limits = (struct pdt_band){35410, 35455};
    else if (c->delay >= 2 * (PDR_CENTER - PDR_HALF_WIDTH) && c->delay <= 2 * PDR_QUIET_END)
        limits = (struct pdt_band){36540, 36580};
    else if (c->delay >= 2 * PDR_COLLISION_START && c->delay <= 2 * (PDR_CENTER + PDR_HALF_WIDTH))
        limits = (struct pdt_band){36595, 36650};
    ACCU_TIMING_WINDOW(pdr_arrival(r), limits);
}

static PDT_CODE bool pdr_setup(struct pdt_fixture *f)
{
    const size_t bytes = (uintptr_t)pdr_image_end - (uintptr_t)pdr_image;
    if (bytes > PDT_RUN_BYTES || !pdt_setup(f))
        return false;
    accu_install_code((void *)PDT_RUNNER, pdr_image, bytes);
    f->offer = PDR_PC(pdr_offer);
    f->spin = PDR_PC(pdr_cause);
    f->spin_end = f->resume = 0;
    return true;
}

static PDT_CODE void pdr_result(struct accu_result *result, struct pdr_packet *p, unsigned id, uint32_t begin)
{
    p->flags |= pdt_finish();
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - begin;
    const size_t captured = offsetof(struct pdr_packet, rows) + p->complete * sizeof(struct pdr_row);
    data_cache_hit_writeback(p, captured);
    accu_probe_capture(id, p, captured);
}

static PDT_CODE void pdr_run(struct accu_result *result, bool reverse)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t begin = TICKS_READ();
    struct pdr_packet *const p = &PDR_PACKET;
    memset(p, 0, offsetof(struct pdr_packet, rows));
    p->magic = PDR_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct pdr_row);
    p->expected = PDR_VISITS * PDR_CELLS;
    p->order = reverse;

    if (!pdr_setup(&p->fixture)) {
        p->flags = BAD_SETUP;
    } else {
        for (unsigned i = 0; i < p->expected; ++i) {
            const unsigned visit = i / PDR_CELLS;
            const bool descending = (visit != 0) ^ reverse;
            const unsigned slot = descending ? PDR_CELLS - 1 - i % PDR_CELLS : i % PDR_CELLS;
            const unsigned fine = slot >= PDR_COARSE ? slot - PDR_COARSE : 0;
            const unsigned delay = slot < PDR_COARSE ? 2 * (PDR_FIRST + PDR_STEP * slot) :
                                   2 * (PDR_CENTER - PDR_HALF_WIDTH) + fine / 2;
            struct pdr_row *const r = &p->rows[p->complete++];
            *r = (struct pdr_row){.visit = visit, .bytes = fine & 1 ? PDR_PREFIX : PDR_BYTES};
            r->clock = (struct pdr_clock){.delay = delay, .length = r->bytes - 1};
            pdr_visit(r, &p->fixture, 0);
            if (!(r->flags & ~BAD_DATA))
                pdr_score_sweep(r);
            p->flags |= r->flags;
            if (r->flags & (BAD_SETUP | BAD_IRQ | BAD_LATE_IRQ))
                break;
        }
    }
    pdr_result(result, p, PROBE_ID, begin);
}

static PDT_CODE int32_t pdr_prefix_reference(unsigned bytes)
{
    /* Original-console configured-window quiet measurements. The source
       begins in the last 128 bytes of a 512-byte cartridge page. */
    const unsigned buffers = bytes / PDR_BUFFER_BYTES;
    const unsigned crossings = (buffers + 2) / 4;
    return 1194 + (buffers - 1) * 1124 + crossings * 64;
}

static PDT_CODE void pdr_score_ladder(struct pdr_packet *p, unsigned cells, unsigned lengths)
{
    for (unsigned base = 0; base < p->complete; base += cells) {
        const bool descending = p->rows[base].visit ^ p->order;
        struct pdt_band previous[PDR_AGES] = {{0, 0}, {0, 0}};
        int32_t previous_reference[PDR_AGES] = {0, 0};
        /* The configured cohorts all launch well inside the programmed
           vertical window, with H closed. Keep every valid beam sample.
           The decoder also reports exact-beam comparisons separately. */
        for (unsigned i = 0; i < lengths; ++i) {
            struct pdt_band measured[PDR_AGES];
            bool final = false;
            for (unsigned age = 0; age < PDR_AGES; ++age) {
                const unsigned slot = i * PDR_AGES + age;
                const struct pdr_row *const r = &p->rows[base + (descending ? cells - 1 - slot : slot)];
                final = r->bytes == PDR_BYTES;
                const int32_t prefix = pdr_prefix_reference(r->bytes);
                const bool collision = final && age;
                const int32_t reference = prefix + (collision ? PDR_FINAL_DELAY_NOMINAL : 0);
                /* The final refresh wait depends on where the PI reaches
                   the busy interval. Its fixed upper limit and the
                   witnessed quiet-to-late minimum are both scored. */
                const int32_t lower = collision ? prefix + PDR_FINAL_DELAY_MIN : reference - 4;
                measured[age] = pdr_arrival(r);
                ACCU_TIMING_WINDOW(measured[age], (struct pdt_band){lower, reference + 6});
                if (i) {
                    const int32_t step = reference - previous_reference[age];
                    const struct pdt_band increment = {
                        measured[age].lo - previous[age].hi, measured[age].hi - previous[age].lo,
                    };
                    const int32_t relief = collision ? PDR_FINAL_DELAY_NOMINAL - PDR_FINAL_DELAY_MIN : 0;
                    ACCU_TIMING_WINDOW(increment, (struct pdt_band){step - relief - 6, step + 6});
                }
                previous[age] = measured[age];
                previous_reference[age] = reference;
            }
            const struct pdt_band late_minus_quiet = {measured[1].lo - measured[0].hi,
                                                     measured[1].hi - measured[0].lo};
            if (final) {
                accu_timing_at_least(late_minus_quiet.lo, PDR_FINAL_DELAY_MIN);
                ACCU_TIMING_WINDOW(late_minus_quiet, (struct pdt_band){PDR_FINAL_DELAY_MIN, 70});
            } else {
                ACCU_TIMING_WINDOW(late_minus_quiet, (struct pdt_band){-3, 3});
            }
        }
    }
}

static PDT_CODE void pdr_ladder_run(struct accu_result *result, bool compact, bool reverse)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t begin = TICKS_READ();
    struct pdr_packet *const p = &PDR_PACKET;
    memset(p, 0, offsetof(struct pdr_packet, rows));
    const unsigned cells = compact ? PDR_AGES * 2 : PDR_LADDER_CELLS;
    const unsigned lengths = compact ? 2 : PDR_BUFFERS;
    p->magic = PDR_MAGIC;
    p->version = 6;
    p->stride = sizeof(struct pdr_row);
    p->expected = compact ? cells : PDR_VISITS * cells;
    p->order = reverse;
    if (!pdr_setup(&p->fixture) || p->fixture.source != PDR_LADDER_SOURCE) {
        p->flags = BAD_SETUP;
        goto done;
    }

    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned visit = i / cells;
        const bool descending = (visit != 0) ^ reverse;
        const unsigned slot = descending ? cells - 1 - i % cells : i % cells;
        const bool empty = slot >= PDR_BUFFERS * PDR_AGES;
        const uint32_t vstart = empty ? VI_BLANK_VERTICAL : VI_VISIBLE_VERTICAL;
        if (vi[10] != vstart) {
            vi[10] = vstart;
            sync_bus();
            if (!wait_line(2) || !wait_line(0)) {
                p->flags |= BAD_SETUP;
                break;
            }
        }
        const unsigned buffer = slot / PDR_AGES % lengths + (compact ? PDR_BUFFERS - 1 : 1);
        const unsigned age = slot & 1 ? PDR_LATE_AGE : PDR_QUIET_AGE;
        struct pdr_row *const r = &p->rows[p->complete++];
        *r = (struct pdr_row){.visit = visit, .bytes = buffer * PDR_BUFFER_BYTES};
        r->clock = (struct pdr_clock){.delay = 2 * age, .length = r->bytes - 1};
        pdr_visit(r, &p->fixture, vstart);
        if (vi[10] != vstart || vi[0] != VI_CONTROL)
            r->flags |= BAD_SETUP;
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_IRQ | BAD_LATE_IRQ))
            break;
    }
    if (!p->flags && p->complete == p->expected)
        pdr_score_ladder(p, cells, lengths);
done:
    pdr_result(result, p, compact ? PDR_LADDER_ID : PROBE_ID, begin);
}

static PDT_CODE void pdr_ladder_default(struct accu_result *result)
{
    pdr_ladder_run(result, true, false);
}
