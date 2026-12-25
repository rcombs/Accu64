#include "si_read_recovery_layout.h"

#define SIR_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.147.si_read_recovery")))
#define SIR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.147.si_read_recovery")))

enum {
    SIR_MAGIC = 0x53495231, /* SIR1 */
    SIR_PERIOD = SIR_PERIOD_COUNT, SIR_VISITS = 2, SIR_NEAR = 486,
    SIR_MIN_READ = SIR_MIN_READ_COUNT, SIR_RECOVERY = 31 * SIR_PERIOD,
    SIR_RI_ENABLE = 0x20000, SIR_RI_BANK = 0x10000,
    SIR_BAD_REFRESH = 64,
};
static const struct sir_arm {
    uint32_t prior, target, base;
} sir_arms[] SIR_DATA = {
    {SIL_FINAL, SIL_FINAL, SIL_EARLY},
    {SIL_FINAL, SIL_FINAL, SIR_NEAR},
    {SIL_HISTORY, SIL_FIRST, SIR_NEAR},
    {SIL_HISTORY, SIL_FINAL, SIR_NEAR},
};
enum {
    SIR_ARMS = sizeof sir_arms / sizeof *sir_arms,
    SIR_CELLS = SIR_ARMS * SIR_PERIOD, SIR_ROWS = SIR_VISITS * SIR_CELLS,
};

struct sir_trace {
    uint32_t pre_status, pre_mi, post_status, post_mi, ri_before, ri_after, quiet;
    uint32_t prior_open[3], prior_close[3], target_open[3], target_close[3];
    uint32_t prior_value, target_value;
};
struct sir_row {
    uint32_t visit, arm, gap, flags;
    struct accu_refresh_edge edge;
    struct sir_trace trace;
};
struct sir_packet {
    uint32_t magic, version, flags, complete, expected, stride, automatic, elapsed;
    uint32_t code, prior_pc, target_pc, initial_status, initial_mi, final_status, final_mi;
    uint32_t before[WORDS], after[WORDS];
    struct sir_row row[SIR_ROWS];
};

#define SIR_LIVE (*(struct sir_trace *)ACCU_SCRATCH(cop1_zero_live))
#define SIR_PACKET (*(struct sir_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(si_stream_code, SIR_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(cop1_zero_live, si_stream_code);
_Static_assert(sizeof(struct sir_trace) == SIR_TRACE_BYTES && sizeof SIR_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct sir_trace, prior_open) == SIR_PRIOR_OPEN &&
               offsetof(struct sir_trace, target_close) == SIR_TARGET_CLOSE &&
               offsetof(struct sir_trace, prior_value) == SIR_PRIOR_VALUE &&
               sizeof(struct sir_row) == 108 && offsetof(struct sir_packet, row) == 188 &&
               sizeof SIR_PACKET <= ACCU_probe_packet_BYTES, "SIR1 worker and packet layout");
extern const uint32_t sir_image[], sir_end[], sir_prior_load[], sir_target_load[];
typedef void sir_runner(struct sir_trace *, uint32_t, uint32_t, unsigned);

static bool sir_taps(const uint32_t t[3])
{
    return sic_half(t) < 2 && t[2] - t[0] == 3;
}

static int sir_clocks(const uint32_t a[3], unsigned i, const uint32_t b[3], unsigned j)
{
    return (int)(2u * (b[j] - a[i])) + (int)sic_half(b) - (int)sic_half(a);
}

static inline int sir_first_edge(unsigned gap)
{
    unsigned ready = gap + SIR_MIN_READ;
    if (ready < SIR_RECOVERY)
        ready = SIR_RECOVERY;
    return 2 * SIR_PERIOD * ((ready + SIR_PERIOD - 1) / SIR_PERIOD);
}

static unsigned sir_check(const struct sir_packet *p, const struct sir_row *r)
{
    const struct sir_trace *const t = &r->trace;
    const struct sir_arm a = sir_arms[r->arm];
    if (!sil_idle(t->pre_status, t->pre_mi))
        return SIL_SETUP;
    unsigned flags = 0;
    if (!sil_idle(t->post_status, t->post_mi) ||
        ((t->pre_status ^ p->initial_status) & SI_ERROR) ||
        ((t->post_status ^ p->initial_status) & SI_ERROR) ||
        t->pre_mi != p->initial_mi || t->post_mi != p->initial_mi)
        flags |= SIL_STATE;

    const unsigned enable = p->automatic ? SIR_RI_ENABLE : 0;
    if ((t->ri_before & SIR_RI_ENABLE) != enable ||
        ((t->ri_before ^ t->ri_after) & ~SIR_RI_BANK) ||
        r->edge.upper - r->edge.lower > 128)
        flags |= SIR_BAD_REFRESH;

    if (t->prior_open[2] - t->quiet < SIR_QUIET_COUNT ||
        t->prior_open[2] - t->quiet > SIR_QUIET_COUNT + 12 ||
        !sir_taps(t->prior_open) || !sir_taps(t->prior_close) ||
        !sir_taps(t->target_open) || !sir_taps(t->target_close) ||
        t->prior_close[0] - t->prior_open[2] > 4096 ||
        t->target_close[0] - t->target_open[2] > 4096 ||
        sir_clocks(t->prior_close, 0, t->target_open, 2) != 2 * (int)r->gap)
        flags |= SIL_TIMEBASE;
    if (t->prior_value != p->before[(a.prior - SIL_FIRST) / 4] ||
        t->target_value != p->before[(a.target - SIL_FIRST) / 4])
        flags |= SIL_VALUE;
    return flags;
}

SIR_TEXT static void sir_score(struct accu_result *result, const struct sir_packet *p)
{
    const uint32_t *const origin = p->row[0].trace.prior_close;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct sir_trace *const t = &p->row[i].trace;
        const int predecessor = sir_clocks(origin, 0, t->prior_close, 0);
        const int clocks = sir_clocks(t->prior_close, 0, t->target_close, 0);
        /* Both reads close on the same observed PIF cadence. The
           predecessor's actual return selects the phase for the target. */
        accu_timing_check(result, predecessor % (2 * SIR_PERIOD), 0, 0);
        accu_timing_check(result, clocks % (2 * SIR_PERIOD), 0, 0);

        /* The next service edge must allow both the minimum LW latency
           and the recovery after the previous close. Matching visits can
           still wait an additional period, so only an early return fails
           this part of the grade. Keep the extra periods in the trace. */
        const unsigned gap = t->target_open[2] - t->prior_close[0];
        const int margin = clocks - sir_first_edge(gap);
        accu_timing_check(result, margin < 0 ? margin : 0, 0, 0);
    }
}

SIR_TEXT static void sir_capture(struct accu_result *result)
{
    struct sir_packet *const p = &SIR_PACKET;
    if (result->kind == ACCU_FAULT)
        p->flags |= SIL_SETUP;
    p->elapsed = count_now() - p->elapsed;
    accu_probe_capture(SI_COMPLETION_OWNER, p,
                       offsetof(struct sir_packet, row) + p->complete * sizeof p->row[0]);
}

/* Sweep the crossover and a settled period at identical LW and use PCs.
   Repeat the crossover at two address transitions and reverse the visit
   order. Each pair supplies its own direct PIF return reference. */
SIR_TEXT static void si_read_recovery_scope(struct accu_result *result, bool automatic)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct sir_packet *const p = &SIR_PACKET;
    *p = (struct sir_packet){
        .magic = SIR_MAGIC, .version = 1, .expected = SIR_ROWS, .stride = sizeof p->row[0],
        .automatic = automatic, .elapsed = count_now(), .code = SIL_RUNNER,
        .prior_pc = SIL_RUNNER + 4 * (sir_prior_load - sir_image),
        .target_pc = SIL_RUNNER + 4 * (sir_target_load - sir_image),
    };
    accu_after_cleanup(sir_capture);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    const size_t bytes = 4 * (sir_end - sir_image);
    if (!sil_idle(si[SI_STATUS], *mi_irq) || bytes > SIR_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() || !accu_refresh_begin(result)) {
        p->flags |= SIL_SETUP;
        goto finish;
    }
    p->initial_status = si[SI_STATUS];
    p->initial_mi = *mi_irq;
    if (!sil_idle(p->initial_status, p->initial_mi)) {
        p->flags |= SIL_SETUP;
        goto finish;
    }
    for (unsigned i = 0; i < WORDS; ++i)
        p->before[i] = pif_ram[i];
    accu_install_code(ACCU_SCRATCH(si_stream_code), sir_image, bytes);

    for (unsigned v = 0; v < SIR_VISITS; ++v)
        for (unsigned i = 0; i < SIR_CELLS; ++i) {
            const unsigned cell = v ? SIR_CELLS - 1 - i : i;
            const unsigned arm = cell / SIR_PERIOD;
            const struct sir_arm a = sir_arms[arm];
            const unsigned gap = a.base + cell % SIR_PERIOD;
            struct sir_row *const r = &p->row[p->complete++];
            *r = (struct sir_row){.visit = v, .arm = arm, .gap = gap};

            /* Resolve addresses and arguments before the refresh window.
               Opening and closing RI samples stay outside the timed LW pair. */
            SIR_LIVE = (struct sir_trace){0};
            if (!accu_refresh_rising_window(result, automatic, &r->edge)) {
                p->flags |= SIR_BAD_REFRESH;
                goto finish;
            }
            ((sir_runner *)ACCU_SCRATCH(si_stream_code))(&SIR_LIVE, a.target, a.prior, gap - SIR_LOOP_OVERHEAD);
            if (!accu_refresh_resume(result)) {
                p->flags |= SIR_BAD_REFRESH;
                goto finish;
            }
            r->trace = SIR_LIVE;
            r->flags = sir_check(p, r);
            p->flags |= r->flags;
            if (r->flags & (SIL_SETUP | SIL_STATE | SIR_BAD_REFRESH))
                goto finish;
        }

    p->final_status = si[SI_STATUS];
    p->final_mi = *mi_irq;
    if (!sil_idle(p->final_status, p->final_mi)) {
        p->flags |= SIL_STATE;
        goto finish;
    }
    for (unsigned i = 0; i < WORDS; ++i) {
        p->after[i] = pif_ram[i];
        if (p->before[i] != p->after[i])
            p->flags |= SIL_CHANGED;
    }
    p->final_status = si[SI_STATUS];
    p->final_mi = *mi_irq;
    if (!sil_idle(p->final_status, p->final_mi) ||
        ((p->final_status ^ p->initial_status) & SI_ERROR) ||
        p->final_mi != p->initial_mi)
        p->flags |= SIL_STATE;
finish:
    accu_refresh_cleanup(result);
    if (!p->flags && p->complete != p->expected)
        p->flags |= SIL_SETUP;
    if (result->kind == ACCU_DIFFERENT)
        p->flags |= SIR_BAD_REFRESH;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        sir_score(result, p);
        if (accu_outside(result))
            p->flags |= SIL_TIMING;
    }
}

#undef SIR_TEXT
#undef SIR_DATA
