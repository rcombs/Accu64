#include "si_store_clock_layout.h"

#define PWC_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.3.si_posted_return")))
#define PWC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.si_posted_return")))

enum {
    PWC_MAGIC = 0x50574331, /* PWC1 */
    PWC_QUIET = 0, PWC_RECENT_READ, PWC_RECENT_UPLOAD, PWC_HISTORIES,
    PWC_PHASES = 2 * SIR_PERIOD, PWC_COMPARE_PHASES = SIR_PERIOD, PWC_READ_PHASES = 8, PWC_VISITS = 2,
    PWC_CLOSE_SKEW = 3, /* CPU clocks between the serial edge and its use witness. */
};
static const unsigned pwc_read_ages[] PWC_DATA = {1024, 1792, 1920, 2048, 2112, 4096};
static const unsigned pwc_offer_ages[] PWC_DATA = {PWC_QUIET_AGE, PWC_READ_AGE, PWC_UPLOAD_AGE};
enum {
    PWC_READS = sizeof pwc_read_ages / sizeof *pwc_read_ages,
    PWC_CELLS = PWC_PHASES + PWC_READ_PHASES * PWC_READS,
    PWC_ROWS = PWC_VISITS * PWC_HISTORIES * PWC_CELLS,
};

struct pwc_trace {
    uint32_t reference[3], offer[3], store_close[3], read_open[3], read_close[3];
    uint32_t reference_value, read_value, initial_status, initial_mi, upload_offer, upload_done;
    uint32_t idle_lo, idle_hi, irq_lo, irq_hi, first_status, done_status, done_mi;
};
struct pwc_row {
    uint32_t visit, history, phase, delay, flags, word, guard, ack_status, ack_mi;
    struct pwc_trace trace;
};
struct pwc_packet {
    uint32_t magic, version, stride, complete, expected, flags, elapsed;
    uint32_t code, store_pc, read_pc, initial_status, initial_mi, ri_before, ri_after;
    struct pwc_row row[PWC_ROWS];
};

extern const uint32_t pwc_image[], pwc_end[], pwc_store[], pwc_read[];
typedef unsigned pwc_runner(volatile struct pwc_trace *, unsigned, unsigned, unsigned);

_Static_assert(sizeof(struct pwc_trace) == PWC_TRACE_BYTES &&
               offsetof(struct pwc_trace, read_close) == PWC_READ_CLOSE &&
               offsetof(struct pwc_trace, idle_lo) == PWC_IDLE_LO &&
               offsetof(struct pwc_trace, done_mi) == PWC_DONE_MI &&
               sizeof(struct pwc_row) == 148 && offsetof(struct pwc_packet, row) == 56 &&
               sizeof(struct pwc_packet) <= ACCU_probe_packet_BYTES &&
               PWC_CODE_BYTES <= ACCU_si_stream_code_BYTES, "PWC1 trace and fixed runner layout");
_Static_assert(PWC_QUIET_AGE % SIR_PERIOD == 0 && PWC_READ_AGE % SIR_PERIOD == 0 &&
               PWC_UPLOAD_AGE % SIR_PERIOD == 0, "The history controls use the same phase");

static PWC_TEXT unsigned pwc_check(const volatile struct pwc_row *r)
{
    const volatile struct pwc_trace *const t = &r->trace;
    unsigned flags = 0;
    const uint32_t actual = (t->offer[0] - t->reference[0]) * 2u +
                            t->offer[1] - t->offer[0] - (t->reference[1] - t->reference[0]);
    for (unsigned i = 0; i < 3; ++i) {
        const volatile uint32_t *const stamp = i == 0 ? t->reference : i == 1 ? t->offer : t->store_close;
        if (stamp[1] - stamp[0] - 1 > 1 || stamp[2] - stamp[0] != 3)
            flags |= OWNER_TIMING;
    }
    if (actual != 2 * pwc_offer_ages[r->history] + r->phase ||
        t->store_close[0] - t->offer[2] - 1 > 128 ||
        t->idle_hi - t->idle_lo > 8192 || t->irq_hi - t->irq_lo > 8192)
        flags |= OWNER_TIMING;
    if (r->history == PWC_RECENT_UPLOAD &&
        (t->upload_offer - t->reference[0] != PWC_UPLOAD_AT ||
         t->upload_done - t->upload_offer > 3150 || t->offer[0] - t->upload_done > 1024))
        flags |= OWNER_TIMING;
    if ((t->initial_status | r->ack_status) & (SI_BUSY | SI_INTERRUPT) ||
        ((t->initial_mi | r->ack_mi) & MI_SI) ||
        (!r->delay && !(t->first_status & 2u)) ||
        !t->idle_hi || !t->irq_hi || (t->done_status & SI_BUSY) || !(t->done_mi & MI_SI))
        flags |= OWNER_DIRECT;

    if (r->delay) {
        if (t->read_open[0] - t->offer[0] != r->delay ||
            t->read_open[1] - t->read_open[0] != t->offer[1] - t->offer[0] ||
            t->read_open[2] - t->read_open[0] != 3 ||
            t->read_close[1] - t->read_close[0] - 1 > 1 || t->read_close[2] - t->read_close[0] != 3 ||
            t->read_close[0] - t->read_open[2] - 1 > 8192)
            flags |= OWNER_TIMING;
        if (t->read_value != SI_POSTED_TAG)
            flags |= OWNER_WORDS;
    }
    if (t->reference_value != SI_POSTED_GUARD || r->word != SI_POSTED_TAG || r->guard != SI_POSTED_GUARD)
        flags |= OWNER_WORDS;
    return flags;
}

static PWC_TEXT void pwc_collect(volatile struct pwc_packet *p)
{
    volatile struct si_scratch *const work = uncached_scratch();
    for (unsigned i = 0; i < WORDS; ++i)
        work->packet[i] = i == 2 ? SI_POSTED_GUARD : packet_word(i);
    for (unsigned visit = 0; visit < PWC_VISITS; ++visit)
        for (unsigned n = 0; n < PWC_HISTORIES * PWC_CELLS; ++n) {
            const unsigned cell = visit ? PWC_HISTORIES * PWC_CELLS - 1 - n : n;
            const unsigned sample = cell % PWC_CELLS;
            volatile struct pwc_row *const r = &p->row[p->complete++];
            r->visit = visit;
            r->history = cell / PWC_CELLS;
            if (sample < PWC_PHASES) {
                r->phase = sample;
            } else {
                const unsigned phase = (sample - PWC_PHASES) / PWC_READS;
                r->phase = 24 * (phase / 2) + phase % 2;
                r->delay = pwc_read_ages[(sample - PWC_PHASES) % PWC_READS];
            }
            if (!upload_packet()) {
                p->flags |= r->flags = OWNER_SETUP;
                return;
            }
            si[SI_DRAM] = physical(work->packet);
            fence();
            if (((pwc_runner *)PWC_CODE)(&r->trace, r->history, r->phase, r->delay) ||
                !r->trace.irq_hi || !r->trace.idle_hi) {
                p->flags |= r->flags = OWNER_DIRECT;
                return;
            }
            acknowledge();
            r->ack_status = si[SI_STATUS];
            r->ack_mi = *mi_irq;
            r->word = pif_ram[1];
            r->guard = pif_ram[2];
            r->flags = pwc_check(r);
            p->flags |= r->flags;
        }
}

static unsigned pwc_close_clocks(const volatile struct pwc_trace *t)
{
    return 2 * (t->read_close[0] - t->reference[0]) +
           (t->read_close[1] - t->read_close[0]) - (t->reference[1] - t->reference[0]);
}

static PWC_TEXT unsigned pwc_end_period(const volatile struct pwc_row *r)
{
    return (pwc_close_clocks(&r->trace) + PWC_CLOSE_SKEW) / PWC_PHASES -
           pwc_offer_ages[r->history] / SIR_PERIOD;
}

static PWC_TEXT void pwc_score(const volatile struct pwc_packet *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const volatile struct pwc_row *const r = &p->row[i];
        const volatile struct pwc_trace *const t = &r->trace;
        const bool recent_read = r->history == PWC_RECENT_READ;
        if (!r->delay) {
            /* Grade the first half of the issue period separately.
               Quiet completions near its end can take extra periods
               even with identical store timing and acceptance. */
            if (r->phase >= PWC_COMPARE_PHASES)
                continue;
            const unsigned low = recent_read ? 960 : 800;
            const unsigned high = recent_read ? 1200 : 1020;
            accu_timing_in_range(t->idle_lo - t->offer[0], low, high);
            accu_timing_in_range(t->idle_hi - t->offer[0], low, high);
            accu_timing_in_range(t->irq_lo - t->offer[0], low, high);
            accu_timing_in_range(t->irq_hi - t->offer[0], low, high);
        } else {
            /* Original hardware can delay either dependent-use stamp
               by three CPU clocks, including the guard reference.
               Score the serial period with that endpoint uncertainty.
               Both LW openings and their Count halves remain exact. */
            const int32_t phase = pwc_close_clocks(t) % PWC_PHASES;
            const int32_t residual = phase < PWC_PHASES / 2 ? phase : phase - PWC_PHASES;
            accu_timing_in_range(residual, -PWC_CLOSE_SKEW, PWC_CLOSE_SKEW);
            accu_timing_at_least(t->read_close[0] - t->read_open[2], SIR_MIN_READ);
            if (r->delay == 1024)
                accu_timing_in_range(pwc_end_period(r), recent_read ? 59 : 55,
                                     recent_read ? 62 : 59);
            if (r->delay == 4096)
                accu_timing_at_most(t->read_close[0] - t->read_open[2], 1125);
        }
    }

    /* Use independent quiet/recent-read visits with the same realized
       phase. Last-negative and first-positive bounds keep any poll
       ordering or aperture uncertainty out of the signed claim. */
    const unsigned cells = PWC_HISTORIES * PWC_CELLS;
    for (unsigned visit = 0; visit < PWC_VISITS; ++visit) {
        const int step = visit ? -1 : 1;
        const volatile struct pwc_row *const quiet = &p->row[visit ? 2 * cells - 1 : 0];
        const volatile struct pwc_row *const recent = quiet + step * PWC_CELLS;
        for (unsigned phase = 0; phase < PWC_COMPARE_PHASES; ++phase) {
            const int index = step * (int)phase;
            const volatile struct pwc_trace *const a = &(quiet + index)->trace;
            const volatile struct pwc_trace *const b = &(recent + index)->trace;
            const int32_t idle_excess = (int32_t)(b->idle_lo - b->offer[0]) -
                                        (int32_t)(a->idle_hi - a->offer[0]);
            const int32_t irq_excess = (int32_t)(b->irq_lo - b->offer[0]) -
                                       (int32_t)(a->irq_hi - a->offer[0]);
            accu_timing_at_least(idle_excess, 24);
            accu_timing_at_least(irq_excess, 24);
        }
        for (unsigned phase = 0; phase < PWC_READ_PHASES; ++phase) {
            const int index = step * (int)(PWC_PHASES + phase * PWC_READS);
            const int32_t excess = (int32_t)pwc_end_period(recent + index) -
                                   (int32_t)pwc_end_period(quiet + index);
            accu_timing_at_least(excess, 1);
        }
    }
}

static PWC_TEXT void si_store_clock_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_si(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    volatile struct pwc_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset((void *)p, 0, sizeof *p);
    const uint32_t start = count_now();
    p->magic = PWC_MAGIC;
    p->version = 1;
    p->stride = sizeof p->row[0];
    p->expected = PWC_ROWS;
    p->code = PWC_CODE;
    p->store_pc = PWC_CODE + 4 * (pwc_store - pwc_image);
    p->read_pc = PWC_CODE + 4 * (pwc_read - pwc_image);
    p->initial_status = si[SI_STATUS];
    p->initial_mi = *mi_irq;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    p->ri_before = *ri;
    const size_t bytes = 4 * (pwc_end - pwc_image);
    if (bytes > PWC_CODE_BYTES || !accu_probe_quiet_ntsc_video() ||
        !(p->ri_before & SIR_RI_ENABLE)) {
        p->flags |= OWNER_SETUP;
    } else {
        accu_install_code((void *)PWC_CODE, pwc_image, bytes);
        pwc_collect(p);
    }

    p->ri_after = *ri;
    if (p->complete != p->expected || ((p->ri_after ^ p->ri_before) & ~SIR_RI_BANK))
        p->flags |= OWNER_SETUP;
    if (!p->flags)
        pwc_score(p);
    volatile const uint32_t *const saved = uncached_scratch()->saved;
    if (!wait_idle() || !accu_si_restore_idle_packet(saved)) {
        p->flags |= OWNER_WR64B;
    } else {
        for (unsigned i = 0; i < WORDS; ++i)
            if (pif_ram[i] != saved[i])
                p->flags |= OWNER_WR64B;
        if (!(p->flags & OWNER_WR64B))
            changed_packet = false;
    }
    p->elapsed = count_now() - start;
    accu_probe_capture(SI_COMPLETION_OWNER, ACCU_SCRATCH(probe_packet),
                       offsetof(struct pwc_packet, row) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
}
