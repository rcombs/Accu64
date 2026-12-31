#include "refresh_pause.h"

/* Compare the same IMEM fetch stream across a divider opportunity with
   row restoration enabled or disabled. Only independent RI register
   probes, taken with refresh enabled, predict the opportunity. */
enum {
    SPA_MAGIC = 0x53504131, /* SPA1 */
    SPA_FORWARD = 0x7c, SPA_REVERSE = 0x80,
    SPA_CADENCES = 2, SPA_SLOTS = 30, SPA_QUIET = 6,
    SPA_VISITS = 2 * (SPA_SLOTS + SPA_QUIET),
    SPA_WITNESSES = 4, SPA_FORECAST = 768,
    SPA_EDGE_CLOCK = 420, SPA_QUIET_SHIFT = 900,
    SPA_RATE_SHIFT = 16, SPA_MIN_LEAD = 480,
    SPA_BAD_GUARD = 0x4000, SPA_BAD_WITNESS = 0x8000, SPA_BAD_APERTURE = 0x10000,
};
enum { SPA_QUIET_CLASS = 1, SPA_CROSSING_CLASS };

struct spa_visit {
    struct scr_sample s;
    struct refresh_pause guard;
    uint32_t flags, slot, automatic, phase, half, clocks, terminal, target, line;
    uint32_t ri_before, ri_restored, resume_lo, resume_hi, guard_line;
    int32_t planned[2], edge[2];
    uint32_t classification;
    struct dsr_clock_marker witness[SPA_WITNESSES];
};

struct spa_clock {
    uint32_t horizontal, leap, period, ri, base, origin, trained, visits, flags;
    struct ros_rates rates;
    struct dsr_clock_marker training[LOCAL_MARKERS];
};

struct spa_group {
    struct spa_clock clock;
    struct spa_visit visits_data[SPA_VISITS];
};

struct spa_header {
    uint32_t magic, version, profile, flags, groups, elapsed;
    uint32_t status[2], compare[2], h_sync[2], leap[2], ri[2];
};

struct spa_packet {
    struct spa_header header;
    struct spa_group group[SPA_CADENCES];
};

#define SPA_PACKET (*(struct spa_packet *)ACCU_SCRATCH(probe_packet))
#define SPA_FIT (*(struct local_fit *)(&SPA_PACKET + 1))
extern const uint32_t spa_body[], scr_bank_poll[], scr_absolute_gate[], scr_warm_limit[];

_Static_assert(SCR_IMEM + 4 * SPA_WORDS <= 0xa4002000 &&
               SCR_RUNNER + SCR_ABSOLUTE_BYTES <= SCR_BODY &&
               sizeof SPA_PACKET + sizeof SPA_FIT <= ACCU_probe_packet_BYTES - 64 &&
               offsetof(struct spa_visit, witness) == 164 &&
               offsetof(struct spa_clock, training) == 52 && sizeof(struct spa_header) == 64,
               "SPA1 shared caller, short IMEM image and wire layout");

static volatile uint32_t spa_armed;
static uint32_t spa_last_resume;
static exception_handler_t spa_previous;

static void spa_resume(void)
{
    if (spa_armed) {
        const uint32_t now = refresh_read(0xa4700010u);
        if ((now ^ spa_armed) & ~RI_BANK)
            refresh_write(0xa4700010u, (spa_armed & ~RI_BANK) | (now & RI_BANK));
        spa_armed = 0;
        spa_last_resume = TICKS_READ();
    }
}

static void spa_fault(exception_t *exception)
{
    spa_resume();
    spa_previous(exception);
}

static void spa_cleanup(void)
{
    spa_resume();
    if (spa_last_resume)
        while (TICKS_READ() - spa_last_resume < TICKS_FROM_MS(45)) {}
    register_exception_handler(spa_previous);
    accu_probe_restore_rdp_sp_video();
}

/* The training slopes are residual half-PClocks per line. Keep a
   fixed-point central rate only for choosing the nearest line ordinal. */
static int64_t spa_rate(const struct spa_clock *g)
{
    const int64_t scale = INT64_C(1) << SPA_RATE_SHIFT;
    const struct ros_rates *const r = &g->rates;
    return 4 * g->period * scale +
           (r->low.numerator * scale / r->low.denominator +
            r->high.numerator * scale / r->high.denominator) / 2;
}

static unsigned spa_line(const struct spa_clock *g, uint32_t stamp, int64_t rate)
{
    return (((int64_t)(stamp - g->base) << (SPA_RATE_SHIFT + 2)) + rate / 2) / rate;
}

static bool spa_train(struct spa_clock *g, struct local_fit *fit)
{
    for (unsigned i = 0; i < LOCAL_MARKERS; ++i) {
        ++g->trained;
        if (!local_mark(&g->training[i], i, g->origin, g->period, g->ri))
            return false;
    }
    g->base = g->training[0].pre[0].hi;
    struct local_clock_cursor c = {.base = g->base, .prior = g->base, .period = g->period};
    if (!local_label_markers(fit, &c, g->training, LOCAL_MARKERS) || !local_fit_training(fit))
        return false;
    g->rates = fit->rates;
    return true;
}

static bool spa_witness_at(struct local_bound *clock, const struct spa_clock *g,
                           struct dsr_clock_marker *m, unsigned phase, int offset, int64_t rate)
{
    if (!local_mark_at(m, phase, offset, g->origin, g->period, g->ri))
        return false;
    const unsigned line = spa_line(g, m->pre[RCS_PRE_COUNT - 1].hi, rate) + 1;
    struct local_bound bound;
    /* Keep Count differences within a signed half-lap. The absolute
       half-CPU-clock coordinate can exceed 32 bits during recovery. */
    if (line > INT32_MAX / g->period - SPA_FORECAST || !local_bound(&bound, m, g->base, g->period, line, false))
        return false;
    struct local_bound projected = {.lo = INT32_MIN, .hi = INT32_MAX, .line = line};
    local_intersect(&projected, clock, &g->rates, line);
    local_intersect(&projected, &bound, &g->rates, line);
    if (projected.lo > projected.hi)
        return false;
    *clock = projected;
    return true;
}

static bool spa_witness(struct local_bound *clock, const struct spa_clock *g,
                        struct dsr_clock_marker *m, unsigned index, int64_t rate)
{
    /* Both waveforms' broad ROS1 training put the finite RI return
       cuts near these forecast offsets. Rotate the CPU phase as well. */
    const int offset = -10 + (int)(index % SPA_WITNESSES);
    return spa_witness_at(clock, g, m, index % SCR_PHASES, offset, rate);
}

struct spa_launch { uint32_t target, line, half; int32_t lower, upper; };

struct spa_bank_choice {
    const struct spa_launch *other;
    int64_t rate;
    unsigned first_falls;
};

static bool spa_schedule_parity_half(struct spa_launch *p, const struct spa_clock *g, const struct spa_visit *r,
                                     const struct local_bound *clock, int64_t rate, unsigned half_age, int parity)
{
    unsigned line = spa_line(g, TICKS_READ(), rate) + 1;
    for (unsigned i = 0; i < SPA_FORECAST; ++i, ++line) {
        struct local_bound e = {.lo = INT32_MIN, .hi = INT32_MAX, .line = line};
        local_intersect(&e, clock, &g->rates, line);
        if (e.lo == INT32_MIN || e.hi == INT32_MAX || e.lo > e.hi)
            return false;
        const int64_t base = INT64_C(4) * line * g->period;
        const uint32_t opening = (base + e.lo + (e.hi - e.lo + 2) / 2 - half_age) / 2;
        const uint32_t target = g->base + opening / 2;
        const unsigned half = opening & 1u;
        if ((int32_t)(target - TICKS_READ()) >= (int32_t)TICKS_FROM_US(500) &&
            2 * ((target - g->origin) % 3) + half == r->phase &&
            (parity < 0 || (line & 1u) == (unsigned)parity)) {
            *p = (struct spa_launch){target, line, half, e.lo, e.hi};
            return true;
        }
    }
    return false;
}

static bool spa_schedule_parity(struct spa_launch *p, const struct spa_clock *g, const struct spa_visit *r,
                                const struct local_bound *clock, int64_t rate, unsigned age, int parity)
{
    return spa_schedule_parity_half(p, g, r, clock, rate, 2 * age, parity);
}

static bool spa_schedule(struct spa_launch *p, const struct spa_clock *g, const struct spa_visit *r,
                         const struct local_bound *clock, int64_t rate, unsigned age)
{
    return spa_schedule_parity(p, g, r, clock, rate, age, -1);
}

static inline void spa_launch_guarded(struct spa_visit *r, const struct spa_clock *g,
                                      const struct spa_launch *selected, uint32_t argument)
{
    const unsigned automatic = r->automatic;
    const uint32_t ri = g->ri & ~(RI_BANK | (automatic ? 0 : RI_ENABLE));
    const uint32_t origin = g->origin;
    const uint32_t target = selected->target;
    if (target - TICKS_READ() - SPA_MIN_LEAD > TICKS_FROM_MS(2) - SPA_MIN_LEAD) {
        spa_resume();
        r->flags |= SCR_BAD_PHASE;
        return;
    }
    SCR_LIVE.sample.seed = target;
    scs_launch(argument, origin, r->phase);
    r->resume_lo = TICKS_READ();
    spa_resume();
    r->resume_hi = TICKS_READ();
    r->ri_restored = refresh_read(0xa4700010u);

    r->s = SCR_LIVE.sample;
    r->terminal = SCR_LIVE.early_copy;
    r->target = selected->target;
    r->line = selected->line;
    r->planned[0] = selected->lower;
    r->planned[1] = selected->upper;
    const struct scr_sample *const s = &r->s;
    if ((r->ri_restored ^ g->ri) & ~RI_BANK || (s->ri[1] & ~RI_BANK) != ri ||
        (!automatic && r->resume_hi - r->guard.opened > TICKS_FROM_MS(3)))
        r->flags |= SPA_BAD_GUARD;
    if (!s->done || s->open[2] != r->target) {
        r->flags |= SCR_BAD_PHASE;
        return;
    }
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    r->half = s->open[1] - s->open[0] - 1;
    if (!accu_count_phase_cycles(stamps, &r->clocks) || r->half != selected->half ||
        2 * ((s->open[2] - origin) % 3) + r->half != r->phase)
        r->flags |= SCR_BAD_PHASE;
    if (s->marker != SCR_TAG || s->prime != SCR_PRIME_WORD || s->vi ||
        s->seed - s->late == 0 || s->early - s->seed == 0 ||
        r->terminal - s->early == 0 || s->gpr - r->terminal == 0 ||
        s->gpr - s->late >= s->close[2] - s->open[2])
        r->flags |= SCR_BAD_WORD;
}

static void spa_measure_at_guard(struct spa_visit *r, const struct spa_clock *g,
                                 const struct spa_launch *selected, uint32_t guard_time, uint32_t argument,
                                 const struct spa_bank_choice *choice)
{
    const uint32_t ri = g->ri & ~(RI_BANK | (r->automatic ? 0 : RI_ENABLE));
    /* Wait enabled for the same fresh guard and bounded pause. */
    while ((int32_t)(TICKS_READ() - guard_time) < 0) {}

    SCR_LIVE.sample.done = 0;
    const uint32_t cause = C0_CAUSE(), mi = refresh_read(0xa4300008u);
    const uint32_t sp = *cbi_sp_status, pi = *PI_STATUS;
    if (!cbi_halted(sp) || (pi & 15) || accu_refresh_devices_busy() ||
        !refresh_pause_guard(&spa_armed, &r->guard, true, r->automatic)) {
        r->flags |= SPA_BAD_GUARD;
        return;
    }
    r->ri_before = refresh_read(0xa4700010u);
    if (r->guard.upper - r->guard.lower > 160 || r->guard.written - r->guard.lower > 600 ||
        r->ri_before != (ri | RI_BANK)) {
        spa_resume();
        r->flags |= SPA_BAD_GUARD;
        return;
    }
    if (choice) {
        const unsigned rising = spa_line(g, r->guard.upper, choice->rate);
        if (((selected->line - rising) & 1u) != choice->first_falls)
            selected = choice->other;
    }
    spa_launch_guarded(r, g, selected, argument);
    if (r->s.done && r->s.open[2] == r->target &&
        (sp != *cbi_sp_status || pi != *PI_STATUS || ((C0_CAUSE() ^ cause) & ~0x400u) ||
        ((refresh_read(0xa4300008u) ^ mi) & ~8u) || accu_refresh_devices_busy()))
        r->flags |= STROBE_CONTEXT_BAD;
}

static void spa_measure_at(struct spa_visit *r, const struct spa_clock *g,
                           const struct spa_launch *selected, uint32_t argument)
{
    spa_measure_at_guard(r, g, selected, selected->target - TICKS_FROM_US(500), argument, NULL);
}

static void spa_measure(struct spa_visit *r, const struct spa_clock *g, const struct spa_launch *selected)
{
    spa_measure_at(r, g, selected, SCR_IMEM);
}

/* The independent projection encloses the edge in half PClocks. Align
   to the quiet launch, then translate the periodic windows (-3, 3]
   and (21, 24] to (0, 6] and (24, 27]. A closed bound that touches
   both outcomes leaves the crossing ungraded. */
static int spa_crossing_excess(int32_t lo, int32_t hi, unsigned bias)
{
    int32_t first = (lo - 2 * (int32_t)bias + 3) % 60;
    if (first < 0)
        first += 60;
    const int32_t last = first + (hi - lo);
    if ((first > 0 && last <= 6) || (first > 24 && last <= 27))
        return 3;
    if (!last || (first > 6 && last <= 24) || (first > 27 && last <= 60))
        return 0;
    return -1;
}

static bool spa_enclose(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *clock,
                        int64_t rate, unsigned opportunities)
{
    struct local_bound e = {.lo = r->planned[0], .hi = r->planned[1], .line = r->line};
    local_intersect(&e, clock, &g->rates, r->line);
    if (e.lo > e.hi) {
        r->flags |= SPA_BAD_WITNESS;
        return false;
    }
    const struct scr_sample *const s = &r->s;
    const int32_t shift = 4 * (int32_t)(r->line * g->period - (s->open[2] - g->base)) - 2 * r->half;
    r->edge[0] = e.lo + shift;
    r->edge[1] = e.hi + shift;
    r->guard_line = spa_line(g, r->guard.upper, rate);
    struct local_bound guard = {.lo = INT32_MIN, .hi = INT32_MAX, .line = r->guard_line};
    local_intersect(&guard, clock, &g->rates, r->guard_line);
    const uint32_t guard_base = g->base + r->guard_line * g->period;
    if (guard.lo > 4 * (int32_t)(r->guard.upper - guard_base) + 8 ||
        guard.hi < 4 * (int32_t)(r->guard.lower - guard_base) - 8 || r->guard_line >= r->line) {
        r->flags |= SPA_BAD_GUARD;
        return false;
    }
    const int32_t period_lo = 4 * g->period + local_delta(g->rates.low, 1, false);
    if (r->edge[1] + 8 >= period_lo || r->edge[0] + (int32_t)opportunities * period_lo <= 2 * (int32_t)r->clocks + 8) {
        r->flags |= LOCAL_BAD_FIT;
        return false;
    }
    return true;
}

static void spa_grade(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *clock,
                      int64_t rate)
{
    if (!spa_enclose(r, g, clock, rate, 1))
        return;
    const struct scr_sample *const s = &r->s;
    /* With the first interior tap clear of the edge, landing and the
       first eight slots use the qualified SAC1/SFI1 entry schedule. */
    static const uint8_t entry[] = {44, 46, 45, 45, 45, 45};
    if (s->late - s->open[2] != entry[r->phase] || s->seed - s->late != 15 * SPA_TAP_FIRST ||
        s->gpr - r->terminal != 150)
        r->flags |= CBI_BAD_TIMING;

    /* SFI1's register-only stream uses 30 PClocks per instruction. */
    static const uint8_t bias[] = {0, 2, 1};
    const unsigned launch_bias = bias[r->phase % 3];
    const unsigned quiet = 392 + 30 * SPA_TERMINAL_SLOT + launch_bias;
    if (r->slot < SPA_SLOTS) {
        const int32_t before = 4 * (int32_t)(s->seed - s->open[2]);
        const int32_t after = 4 * (int32_t)(s->early - s->open[2]);
        if (r->edge[0] <= before + 8 || r->edge[1] >= after - 8) {
            r->flags |= LOCAL_BAD_FIT;
            return;
        }
        r->classification = SPA_CROSSING_CLASS;
        const int excess = spa_crossing_excess(r->edge[0], r->edge[1], launch_bias);
        if (excess >= 0) {
            /* Quantize the delayed cuts using the measured opening half.
               Entry, tap 8 and the terminal-to-drain interval are checked above. */
            const unsigned start = 89 + launch_bias + r->half + (unsigned)excess;
            if (r->clocks != quiet + (unsigned)excess ||
                s->early - s->open[2] != (start + 30 * SPA_TAP_SECOND) / 2 ||
                r->terminal - s->open[2] != (start + 30 * SPA_TERMINAL_SLOT) / 2)
                r->flags |= SPA_BAD_APERTURE;
        }
        return;
    }
    if (r->edge[0] <= 2 * (int32_t)r->clocks + 8) {
        r->flags |= LOCAL_BAD_FIT;
        return;
    }
    r->classification = SPA_QUIET_CLASS;

    if (r->clocks != quiet || s->early - s->seed != 15 * (SPA_TAP_SECOND - SPA_TAP_FIRST) ||
        r->terminal - s->early != 15 * (SPA_TERMINAL_SLOT - SPA_TAP_SECOND))
        r->flags |= CBI_BAD_TIMING;
}

static bool spa_train_waveform(struct spa_clock *g, struct local_fit *fit,
                               struct refresh_vi_horizontal *saved, unsigned total)
{
    refresh_vi_match_ntsc(saved, total);
    const uint32_t changed = TICKS_READ();
    while (TICKS_READ() - changed < TICKS_FROM_US(400)) {}
    g->horizontal = refresh_read(0xa440001cu);
    g->leap = refresh_read(0xa4400020u);
    g->period = ((total + 1) * 963 + 500) / 1000;
    g->ri = refresh_read(0xa4700010u);
    if (!(g->ri & RI_ENABLE) || g->horizontal != total || g->leap != (total << 16 | total) ||
        !accu_rdp_entry_phase(&g->origin)) {
        g->flags = SCR_BAD_SETUP;
        return false;
    }
    if (!spa_train(g, fit)) {
        g->flags = LOCAL_BAD_MARKER;
        return false;
    }
    return true;
}

static bool spa_waveform(struct spa_group *group, bool reverse, unsigned total)
{
    struct spa_clock *const g = &group->clock;
    struct refresh_vi_horizontal saved;
    if (!spa_train_waveform(g, &SPA_FIT, &saved, total))
        return false;

    const int64_t rate = spa_rate(g);
    struct local_bound clock = local_project(&SPA_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < SPA_VISITS; ++i) {
        const unsigned order = reverse ? SPA_VISITS - 1 - i : i;
        struct spa_visit *const r = &group->visits_data[g->visits++];
        r->slot = order / 2;
        r->phase = r->slot % SCR_PHASES;
        r->automatic = !(order & 1);
        for (unsigned j = 0; j < 2; ++j)
            if (!spa_witness(&clock, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                r->flags |= SPA_BAD_WITNESS;
        if (!r->flags) {
            struct spa_launch plan;
            const unsigned age = SPA_EDGE_CLOCK + (r->slot < SPA_SLOTS ? r->slot : SPA_QUIET_SHIFT + r->slot - SPA_SLOTS);
            /* At 2047 the near-integer Count period can hold one
               half throughout the forecast. The adjacent age realizes
               the other half. The grader checks the witnessed edge. */
            if (spa_schedule(&plan, g, r, &clock, rate, age) ||
                spa_schedule(&plan, g, r, &clock, rate, age + 1))
                spa_measure(r, g, &plan);
            else
                r->flags |= SCR_BAD_PHASE;
        }

        /* Recovery runs before the after markers or any packet work. */
        const uint32_t recovery_start = r->resume_hi;
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&clock, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
            if (!r->flags)
                spa_grade(r, g, &clock, rate);
        }
        if (!r->automatic && recovery_start)
            while (TICKS_READ() - recovery_start < TICKS_FROM_MS(45)) {}
        g->flags |= r->flags;
        if (r->flags & ~SPA_BAD_APERTURE)
            return false;
    }

    volatile const uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        if (imem[i] != spa_body[i])
            g->flags |= SCR_BAD_CODE;
    refresh_vi_restore_horizontal(&saved);
    return !(g->flags & ~SPA_BAD_APERTURE);
}

static void spa_snapshot(struct spa_header *p, unsigned index)
{
    p->status[index] = C0_STATUS();
    p->compare[index] = C0_COMPARE();
    p->h_sync[index] = refresh_read(0xa440001cu);
    p->leap[index] = refresh_read(0xa4400020u);
    p->ri[index] = refresh_read(0xa4700010u);
}

static void spa_finish(struct spa_header *p, struct accu_result *result)
{
    p->elapsed = TICKS_READ() - p->elapsed;
    spa_snapshot(p, 1);
    if (p->status[0] != p->status[1] || p->compare[0] != p->compare[1] ||
        p->h_sync[0] != p->h_sync[1] || p->leap[0] != p->leap[1] || ((p->ri[0] ^ p->ri[1]) & ~RI_BANK))
        p->flags |= SCR_BAD_RESTORE;
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, CBI_BAD_TIMING | SPA_BAD_APERTURE);
}

static void spa_capture(struct accu_result *result)
{
    struct spa_packet *const p = &SPA_PACKET;
    spa_finish(&p->header, result);
    accu_probe_capture(PROBE_ID, p, offsetof(struct spa_packet, group) + p->header.groups * sizeof(struct spa_group));
}

static bool spa_selected(unsigned profile)
{
    struct accu_scope_selection selection;
    return accu_scope_read_selection(&selection) && selection.version == ACCU_SCOPE_CONFIG_VERSION &&
        selection.id == PROBE_ID && selection.parameter == profile && sys_reset_type() == RESET_COLD;
}

static bool spa_prepare(struct accu_result *result, struct spa_header *p, void (*capture)(struct accu_result *))
{
    p->elapsed = TICKS_READ();
    spa_snapshot(p, 0);
    if (!accu_probe_claim_rdp_sp_video(result))
        return false;
    accu_after_cleanup(capture);
    spa_armed = 0;
    spa_last_resume = 0;
    spa_previous = register_exception_handler(spa_fault);
    accu_on_cleanup(spa_cleanup);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() || refresh_read(0xa4400024u) ||
        refresh_read(0xa4400028u) != 0x03ff0000u) {
        p->flags = SCR_BAD_SETUP;
        return false;
    }

    refresh_write(RBH_PRIME, SCR_PRIME_WORD);
    refresh_write(SCR_PRIME | 0x20000000u, SCR_PRIME_WORD);
    accu_install_code(LOCAL_CODE, ros_sampler, RCD_BYTES);
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_ABSOLUTE_BYTES);
    const uint32_t limit = (*scr_warm_limit & 0xffff0000u) | SCR_ABSOLUTE_BYTES;
    accu_install_code((void *)(SCR_RUNNER + 4 * (scr_warm_limit - scr_runner)), &limit, sizeof limit);
    const uint32_t jump[] = {0x10000000u | (uint16_t)(scr_absolute_gate - scr_bank_poll - 1), 0};
    accu_install_code((void *)(SCR_RUNNER + 4 * (scr_bank_poll - scr_runner)), jump, sizeof jump);
    accu_install_code((void *)(SCR_RUNNER + 4 * (scr_ledger_capture - scr_runner)), sac_taps, 8);
    return true;
}

static void spa_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct spa_packet *const p = &SPA_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SPA_MAGIC, .version = 2, .profile = profile};
    if (!spa_prepare(result, &p->header, spa_capture))
        return;

    volatile uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        imem[i] = spa_body[i];

    for (unsigned i = 0; i < SPA_CADENCES; ++i) {
        struct spa_group *const g = &p->group[p->header.groups++];
        const bool ok = spa_waveform(g, profile == SPA_REVERSE, i ? 0x7ff : REFRESH_NTSC_TOTAL);
        p->header.flags |= g->clock.flags;
        if (!ok)
            break;
    }
}
