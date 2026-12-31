#include "ifetch_sp_slip_layout.h"

/* Locate a one-opportunity displacement using independently launched
   prefixes. Longer visits keep the same short/long trip pair and close
   after a fixed count, with no observation in either backedge. */
enum {
    SLP_FORWARD = 0x142, SLP_REVERSE, SLP_LONG_FORWARD, SLP_LONG_REVERSE,
    SLP_SHIFT_FORWARD, SLP_SHIFT_REVERSE,
    SLP_MAGIC = 0x534c5031, /* SLP1 */
    SLP_SHIFT_TOTAL = 3101,
    SLP_FETCH = 0, SLP_INDEPENDENT, SLP_DEPENDENT,
};
enum {
    SLP_FORMS = 3, SLP_DATA_WORDS = 8, SLP_QUIET = 2 * SCR_PHASES,
    SLP_SPOTS = 5, SLP_STEPS = 3, SLP_SWEEP = 2 * SLP_SPOTS * SLP_STEPS,
    SLP_PREFIX_CUTS = 8, SLP_CUTS = 2 * SLP_PREFIX_CUTS,
    SLP_PAIRS = 4, SLP_FOCUS = 8, SLP_SHIFTED = 4,
    SLP_PER_FORM = SLP_QUIET + SLP_SWEEP + SLP_CUTS + SLP_PAIRS,
    SLP_BASE_ROWS = SLP_FORMS * SLP_PER_FORM,
    SLP_SHORT_ROWS = SLP_BASE_ROWS + 2 * SLP_SHIFTED,
};
enum { SLP_PRE_LOAD = 1, SLP_POST_USE = 3, SLP_POST_STORE = 4, SLP_PRE_BRANCH = 10, SLP_REDIRECT = SLP_SHORT_WORDS };
enum { SLP_BAD_COUNT = 0x20000, SLP_BAD_POLARITY = 0x40000 };

static const uint16_t slp_spans[] = {1, 2, 4, 16, 64, 256};
static const unsigned slp_cuts[] = {
    SLP_PRE_LOAD, SLP_POST_USE, SLP_POST_STORE, SLP_PRE_BRANCH, SLP_REDIRECT,
    SLP_SHORT_WORDS + SLP_PRE_LOAD, SLP_SHORT_WORDS + SLP_POST_USE,
    SLP_SHORT_WORDS + SLP_POST_STORE,
};

struct slp_row {
    struct spa_visit run;
    uint32_t form, cut, trips, age, parity, edges, rises;
    uint32_t words[SLP_DATA_WORDS], sp[2][3];
    int32_t expected, reset_expected, edge_last[2], period[2];
};

struct slp_packet {
    struct spa_header header;
    uint32_t complete, expected, stride, restored, saved;
    uint32_t original_image[SLP_IMAGE_WORDS + 2], original_data[SLP_DATA_WORDS];
    struct spa_clock clock;
    struct slp_row rows[SLP_SHORT_ROWS];
};

#define SLP_PACKET (*(struct slp_packet *)ACCU_SCRATCH(probe_packet))
#define SLP_FIT (*(struct local_fit *)(&SLP_PACKET + 1))

extern const uint32_t slp_image[], slp_image_end[], slp_count_word[], slp_trip[],
                      slp_long_trip[], slp_tail[], slp_tail_end[], slp_ops[];

_Static_assert(sizeof SLP_PACKET <= 0x40000 &&
               sizeof SLP_PACKET + sizeof SLP_FIT <= ACCU_probe_packet_BYTES &&
               SCR_IMEM + 4 * SLP_IMAGE_WORDS + 4 < 0xa4002000 &&
               SLP_SOURCE > 4 && SLP_DEST + 12 < (SCR_DMEM & 0xffff),
               "SLP1 mailbox and guard-separated DMEM and IMEM");

static volatile uint32_t *const slp_imem = (void *)(SCR_IMEM - 4);
static volatile uint32_t *const slp_dmem = (void *)(0xa4000000u + SLP_SOURCE - 4);

static void slp_restore(void)
{
    struct slp_packet *const p = &SLP_PACKET;
    spa_resume();
    if (!p->saved) {
        spa_cleanup();
        return;
    }
    for (unsigned i = 0; i < SLP_IMAGE_WORDS + 2; ++i)
        slp_imem[i] = p->original_image[i];
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i)
        slp_dmem[i] = p->original_data[i];
    __asm__ volatile("sync" ::: "memory");
    p->restored = true;
    for (unsigned i = 0; i < SLP_IMAGE_WORDS + 2; ++i)
        p->restored &= slp_imem[i] == p->original_image[i];
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i)
        p->restored &= slp_dmem[i] == p->original_data[i];
    spa_cleanup();
}

static unsigned slp_pair_clocks(unsigned form)
{
    return 30 * (SLP_SHORT_WORDS + SLP_LONG_WORDS) + (form == SLP_FETCH ? 0 : 60);
}

static void slp_long_coordinates(struct slp_row *r, unsigned i, const struct spa_clock *clock)
{
    const unsigned spans = sizeof slp_spans / sizeof *slp_spans;
    r->parity = i & 1;
    if (i >= 4 * SLP_FORMS * spans) {
        /* Put the first edge in SPA1's narrow window at stock H_SYNC
           and its wide window at the alternate waveform. Carrying its
           timing shifts the second edge in opposite directions
           relative to the next exposed slot of the two waveforms. */
        const unsigned focus = i - 4 * SLP_FORMS * spans;
        r->form = SLP_FETCH;
        r->edges = 1 + focus / 4;
        r->run.phase = focus & 2 ? 4 : 1;
        r->age = clock->horizontal == REFRESH_NTSC_TOTAL ? 733 : 722;
    } else {
        r->form = i / (4 * spans);
        r->edges = slp_spans[i / 4 % spans];
        r->age = i & 2 ? 1960 : 680;
        r->run.phase = (i / 2 + r->edges) % SCR_PHASES;
    }
    /* Place the close near the middle of the final BANK interval,
       then check that interval from the independent clock markers. */
    const unsigned stop = r->age + (2 * r->edges - 1) * clock->period;
    r->trips = 2 * ((stop - 542) / slp_pair_clocks(r->form));
}

static void slp_coordinates(struct slp_row *r, unsigned i, const struct spa_clock *clock, bool long_visit)
{
    r->run.automatic = true;
    if (long_visit) {
        slp_long_coordinates(r, i, clock);
        return;
    }

    if (i >= SLP_BASE_ROWS) {
        /* Move the requested edge with the delayed store and branch
           in the mixed trip. The ordinary sweep holds absolute age. */
        static const unsigned translated[] = {451, 663};
        const unsigned cell = i - SLP_BASE_ROWS;
        r->form = SLP_INDEPENDENT + cell / SLP_SHIFTED;
        r->age = translated[cell / 2 % (SLP_SHIFTED / 2)];
        r->parity = cell & 1;
        r->run.phase = 1;
        r->trips = 2;
        r->edges = 1;
        return;
    }
    r->form = i / SLP_PER_FORM;
    i %= SLP_PER_FORM;
    r->trips = 2;
    r->run.phase = i % SCR_PHASES;
    r->parity = i & 1;
    if (i < SLP_QUIET) {
        r->trips = 1 + i / SCR_PHASES;
        r->age = 4580;
        return;
    }
    i -= SLP_QUIET;
    if (i < SLP_SWEEP) {
        /* Walk the edge around LW, consumer, SW, branch and the
           first long-trip entry. Adjacent offsets move one CPU clock. */
        static const uint16_t centers[] = {364, 394, 424, 634, 695};
        static const unsigned phases[] = {1, 4, 2};
        const unsigned step = i / 2 % SLP_STEPS;
        r->age = centers[i / (2 * SLP_STEPS)] - 1 + step;
        r->run.phase = phases[step];
        r->edges = 1;
        return;
    }
    i -= SLP_SWEEP;
    r->trips = 1;
    if (i < SLP_CUTS) {
        r->cut = slp_cuts[i / 2];
        if (r->cut > SLP_REDIRECT) {
            r->trips = 2;
            r->age = 694;
        } else {
            r->age = r->cut < SLP_PRE_BRANCH ? 364 : 633;
        }
        r->run.phase = 1;
        return;
    }
    i -= SLP_CUTS;
    /* Keep phase and edge parity fixed for a paused/enabled pair. */
    r->age = 633;
    r->parity = i / 2;
    r->run.phase = 1 + 3 * r->parity;
    r->run.automatic = !(i & 1);
    r->edges = 1;
}

static void slp_stage(const struct slp_row *r, uint32_t image[SLP_IMAGE_WORDS])
{
    memcpy(image, slp_image, (slp_image_end - slp_image) * sizeof *image);
    image[slp_count_word - slp_image] |= r->trips;
    if (r->form != SLP_FETCH) {
        uint32_t *const groups[] = {image + (slp_trip - slp_image), image + (slp_long_trip - slp_image)};
        for (unsigned g = 0; g < sizeof groups / sizeof *groups; ++g) {
            groups[g][1] = slp_ops[0];
            groups[g][3] = slp_ops[r->form == SLP_DEPENDENT ? 3 : 2];
            if (r->form == SLP_DEPENDENT)
                groups[g][2] = slp_ops[1];
        }
    }
    if (r->cut && r->cut != SLP_REDIRECT)
        memcpy(image + (slp_trip - slp_image) + r->cut, slp_tail,
               (slp_tail_end - slp_tail) * sizeof *image);

    slp_imem[0] = slp_imem[SLP_IMAGE_WORDS + 1] = scs_word(SLP_DATA_WORDS);
    for (unsigned i = 0; i < SLP_IMAGE_WORDS; ++i)
        slp_imem[i + 1] = image[i];
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i)
        slp_dmem[i] = scs_word(i);
    __asm__ volatile("sync" ::: "memory");
}

static void slp_verify(struct slp_row *r, const uint32_t image[SLP_IMAGE_WORDS])
{
    const struct scr_sample *const sample = &r->run.s;
    const bool stored = r->form != SLP_FETCH && (!r->cut || r->cut >= SLP_POST_STORE);
    const unsigned completed = !r->cut ? r->trips : r->cut >= SLP_PRE_BRANCH;
    const uint32_t operand = r->form == SLP_FETCH ? SCR_PRIME_WORD : scs_word(1);
    if (sample->edge[0] != r->trips || sample->edge[1] != completed * operand)
        r->run.flags |= SLP_BAD_COUNT;
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i) {
        r->words[i] = slp_dmem[i];
        if (r->words[i] != (stored && i == 5 ? operand : scs_word(i)))
            r->run.flags |= SCR_BAD_WORD;
    }
    for (unsigned i = 0; i < SLP_IMAGE_WORDS; ++i)
        if (slp_imem[i + 1] != image[i])
            r->run.flags |= SCR_BAD_CODE;
    if (slp_imem[0] != scs_word(SLP_DATA_WORDS) ||
        slp_imem[SLP_IMAGE_WORDS + 1] != scs_word(SLP_DATA_WORDS))
        r->run.flags |= SCR_BAD_CODE;
}

static bool slp_witness(struct local_bound *clock, const struct spa_clock *g,
                        struct dsr_clock_marker *m, unsigned cell, unsigned step, int64_t rate)
{
    if (g->horizontal == SLP_SHIFT_TOTAL) {
        /* Training at this cadence places the RI return transition
           later than SPA1's stock windows. Bracket it on both sides
           of the independently launched SP train. */
        static const int offsets[] = {2, 4, 1, 6};
        return spa_witness_at(clock, g, m, (cell + step) % SCR_PHASES, offsets[step], rate);
    }
    return spa_witness(clock, g, m, cell + step, rate);
}

static bool slp_visit_launch(struct slp_row *r, const struct spa_clock *g, const struct spa_launch *launch,
                              uint32_t guard_time, const struct spa_bank_choice *choice)
{
    r->sp[0][0] = TICKS_READ();
    r->sp[0][1] = *cbi_sp_status;
    r->sp[0][2] = TICKS_READ();
    spa_measure_at_guard(&r->run, g, launch, guard_time, SCR_IMEM, choice);
    r->sp[1][0] = TICKS_READ();
    r->sp[1][1] = *cbi_sp_status;
    r->sp[1][2] = TICKS_READ();
    return !r->run.flags;
}

static bool slp_visit_begin_half(struct slp_row *r, const struct spa_clock *g, const struct local_fit *fit,
                                 struct local_bound *clock, unsigned index, int64_t rate, bool adjacent_age,
                                 unsigned half_age)
{
    struct spa_visit *const v = &r->run;
    *clock = local_project(fit, spa_line(g, TICKS_READ(), rate));
    for (unsigned w = 0; w < SPA_WITNESSES / 2; ++w)
        if (!slp_witness(clock, g, &v->witness[w], index, w, rate)) {
            v->flags = LOCAL_BAD_MARKER;
            return false;
        }

    struct spa_launch launch;
    if (!spa_schedule_parity_half(&launch, g, v, clock, rate, half_age, r->parity) &&
        !(adjacent_age && spa_schedule_parity_half(&launch, g, v, clock, rate, half_age + 2, r->parity))) {
        v->flags = SCR_BAD_PHASE;
        return false;
    }
    return slp_visit_launch(r, g, &launch, launch.target - TICKS_FROM_US(500), NULL);
}

static bool slp_visit_begin(struct slp_row *r, const struct spa_clock *g, const struct local_fit *fit,
                            struct local_bound *clock, unsigned index, int64_t rate, bool adjacent_age)
{
    return slp_visit_begin_half(r, g, fit, clock, index, rate, adjacent_age, 2 * r->age);
}

static void slp_check_status(struct slp_row *r)
{
    struct spa_visit *const v = &r->run;
    if (!cbi_halted(r->sp[0][1]) || r->sp[0][1] != r->sp[1][1] ||
        (int32_t)(v->s.open[0] - r->sp[0][2]) <= 0 ||
        (int32_t)(r->sp[1][0] - v->s.close[2]) <= 0)
        v->flags |= SCR_BAD_SETUP;
}

static void slp_visit_end(struct slp_row *r, const struct spa_clock *g, struct local_bound *clock,
                          unsigned index, int64_t rate, bool allow_early_close)
{
    struct spa_visit *const v = &r->run;
    slp_check_status(r);

    /* The rising guard is independent of the SP run. Its full Count
       bracket fixes the parity of every projected subsequent edge. */
    const unsigned rising = spa_line(g, v->guard.upper, rate);
    r->rises = rising;
    struct local_bound guard = {.lo = INT32_MIN, .hi = INT32_MAX, .line = rising};
    local_intersect(&guard, clock, &g->rates, rising);
    const uint32_t nominal = g->base + rising * g->period;
    if (guard.lo > 4 * (int32_t)(v->guard.upper - nominal) + 8 ||
        guard.hi < 4 * (int32_t)(v->guard.lower - nominal) - 8 ||
        rising >= v->line) {
        v->flags |= SLP_BAD_POLARITY;
        return;
    }
    if (!v->automatic)
        while (TICKS_READ() - v->resume_hi < TICKS_FROM_MS(45)) {}
    for (unsigned w = SPA_WITNESSES / 2; w < SPA_WITNESSES; ++w)
        if (!slp_witness(clock, g, &v->witness[w], index, w, rate)) {
            v->flags |= LOCAL_BAD_MARKER;
            return;
        }

    const unsigned edges = r->edges ? r->edges : 1;
    if (!spa_enclose(v, g, clock, rate, edges))
        return;
    const unsigned last = v->line + edges - 1;
    struct local_bound edge = {.lo = INT32_MIN, .hi = INT32_MAX, .line = last};
    local_intersect(&edge, clock, &g->rates, last);
    const int32_t shift = 4 * (int32_t)(last * g->period - (v->s.open[2] - g->base)) - 2 * v->half;
    r->edge_last[0] = edge.lo + shift;
    r->edge_last[1] = edge.hi + shift;
    r->period[0] = 4 * g->period + local_delta(g->rates.low, 1, false);
    r->period[1] = 4 * g->period + local_delta(g->rates.high, 1, true);
    if (r->edges && (v->edge[0] <= 0 ||
                    (!allow_early_close && r->edge_last[1] + 8 >= 2 * (int)v->clocks)))
        v->flags |= LOCAL_BAD_FIT;
}

static void slp_attempt(struct slp_packet *p, struct slp_row *r, unsigned index, int64_t rate)
{
    uint32_t image[SLP_IMAGE_WORDS];
    struct local_bound clock;
    slp_stage(r, image);
    if (!slp_visit_begin(r, &p->clock, &SLP_FIT, &clock, index, rate, false))
        return;
    slp_verify(r, image);
    slp_visit_end(r, &p->clock, &clock, index, rate, false);
}

static int slp_quiet(const struct slp_row *r)
{
    const unsigned words = r->cut ? r->cut :
        (r->trips / 2) * (SLP_SHORT_WORDS + SLP_LONG_WORDS) + (r->trips & 1) * SLP_SHORT_WORDS;
    unsigned data = 0;
    if (r->form != SLP_FETCH) {
        const unsigned partial = r->cut > SLP_REDIRECT ? r->cut - SLP_SHORT_WORDS : r->cut;
        data = !r->cut ? 30 * r->trips :
               30 * (r->cut > SLP_REDIRECT) +
               (partial == SLP_PRE_LOAD ? 0 : partial == SLP_POST_USE ? 27 : 30);
    }
    return 542 + 30 * words + data + smt_launch_bias(r->run.phase);
}

static int slp_fetch_excess(const struct slp_row *r, const struct spa_clock *g, bool carry)
{
    /* At each event shift the aperture by the already accrued delay.
       Keep every feasible count of stalls. When the brackets permit
       multiple durations, leave the row observational. Each event
       is allowed its own position within the projected interval,
       so the set conservatively encloses a single physical clock. */
    bool live[257] = {true};
    const unsigned bias = smt_launch_bias(r->run.phase);
    for (unsigned n = 0; n < r->edges; ++n) {
        const unsigned back = r->edges - 1 - n;
        int lo = r->run.edge[0] + (int)(4 * g->period * n) + local_delta(g->rates.low, n, false);
        int hi = r->run.edge[1] + (int)(4 * g->period * n) + local_delta(g->rates.high, n, true);
        const int reverse_lo = r->edge_last[0] - (int)(4 * g->period * back) -
                               local_delta(g->rates.high, back, true);
        const int reverse_hi = r->edge_last[1] - (int)(4 * g->period * back) -
                               local_delta(g->rates.low, back, false);
        if (lo < reverse_lo)
            lo = reverse_lo;
        if (hi > reverse_hi)
            hi = reverse_hi;
        if (lo > hi)
            return -1;
        for (int stalls = (int)n; stalls >= 0; --stalls) {
            if (!live[stalls])
                continue;
            const int shift = carry ? 6 * stalls : 0;
            const int step = spa_crossing_excess(lo - shift, hi - shift, bias);
            if (step != 0)
                live[stalls + 1] = true;
            if (step == 3)
                live[stalls] = false;
        }
    }

    int exact = -1;
    for (unsigned i = 0; i <= r->edges; ++i) {
        if (!live[i])
            continue;
        if (exact >= 0)
            return -1;
        exact = 3 * i;
    }
    return exact;
}

static int slp_expected(struct slp_row *r, const struct spa_clock *g)
{
    const int quiet = slp_quiet(r);
    r->reset_expected = -1;
    if (r->run.edge[0] > 2 * quiet + 8)
        return quiet;
    if (!r->run.automatic || r->form != SLP_FETCH || r->cut || !r->edges ||
        r->edge_last[1] >= 2 * (quiet - 240))
        return -1;
    const int extra = slp_fetch_excess(r, g, true);
    const int reset = slp_fetch_excess(r, g, false);
    if (reset >= 0)
        r->reset_expected = quiet + reset;
    return extra < 0 ? -1 : quiet + extra;
}

static void slp_capture(struct accu_result *result)
{
    struct slp_packet *const p = &SLP_PACKET;
    if (!p->restored || p->complete != p->expected)
        p->header.flags |= SCR_BAD_RESTORE;
    spa_finish(&p->header, result);
    if (!p->header.flags && result->kind != ACCU_FAULT) {
        for (unsigned i = 0; i < p->complete; ++i) {
            struct slp_row *const r = &p->rows[i];
            r->expected = slp_expected(r, &p->clock);
            if (r->expected >= 0)
                accu_timing_check(result, r->run.clocks, r->expected, r->expected);
        }
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct slp_packet, rows) +
                       p->complete * sizeof p->rows[0]);
}

static void slp_run(struct accu_result *result, unsigned profile)
{
    const bool long_visit = profile >= SLP_LONG_FORWARD;
    if (!long_visit && !spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct slp_packet *const p = &SLP_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SLP_MAGIC, .version = 2, .profile = profile};
    p->expected = long_visit ? 4 * SLP_FORMS * (sizeof slp_spans / sizeof *slp_spans) + SLP_FOCUS : SLP_SHORT_ROWS;
    p->stride = sizeof p->rows[0];
    if (!spa_prepare(result, &p->header, slp_capture))
        return;
    accu_on_cleanup(slp_restore);
    for (unsigned i = 0; i < SLP_IMAGE_WORDS + 2; ++i)
        p->original_image[i] = slp_imem[i];
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i)
        p->original_data[i] = slp_dmem[i];
    p->saved = true;

    struct spa_clock *const g = &p->clock;
    struct refresh_vi_horizontal saved;
    const unsigned horizontal = profile >= SLP_SHIFT_FORWARD ? SLP_SHIFT_TOTAL : REFRESH_NTSC_TOTAL;
    if (!spa_train_waveform(g, &SLP_FIT, &saved, horizontal)) {
        p->header.flags |= LOCAL_BAD_MARKER;
        return;
    }

    const int64_t rate = spa_rate(g);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile & 1 ? p->expected - 1 - i : i;
        struct slp_row *const r = &p->rows[p->complete++];
        slp_coordinates(r, cell, g, long_visit);
        slp_attempt(p, r, cell, rate);
        p->header.flags |= r->run.flags;
    }
    refresh_vi_restore_horizontal(&saved);
}
