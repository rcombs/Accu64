#include "rdram/ri_strobe_marker.h"

enum {
    LOCAL_MAGIC = 0x53434c31, /* SCL1 */
    LOCAL_FORWARD = 0x54, LOCAL_REVERSE = 0x58,
    LOCAL_GROUPS = 2, LOCAL_STEPS = 13, LOCAL_ARMS = 5,
    LOCAL_VISITS = LOCAL_STEPS * LOCAL_ARMS,
    LOCAL_MARK_STEPS = 61, LOCAL_MARKERS = 3 * LOCAL_MARK_STEPS,
    LOCAL_BLOCK = 18, LOCAL_LOAD_CLOCKS = 9,
    LOCAL_BAD_MARKER = 0x1000, LOCAL_BAD_FIT = 0x2000,
    LOOP_MAGIC = 0x534c4531, /* SLE1 */
    LOOP_FORWARD = 0x6c, LOOP_REVERSE = 0x70,
    LOOP_DWELLS = 10, LOOP_REPEATS = 10, LOOP_MIN_AGE = SCR_AGE - 12, LOOP_QUIET_AGE = 144,
    LOOP_SWEEP = 4 * LOOP_DWELLS * LOOP_REPEATS,
    LOOP_VISITS = LOOP_SWEEP + 6,
};
enum { LOCAL_PREFIX, LOCAL_ALU, LOCAL_LONG, LOCAL_DMEM, LOCAL_STORE };

struct local_visit {
    struct scs_row run;
    struct strobe_edge after;
    uint32_t lead, line;
    int32_t edge_lo, edge_hi;
};
struct local_group {
    uint32_t horizontal, period, origin, fit_base, ri, complete, markers, flags;
    struct local_visit visits[LOCAL_VISITS];
    struct dsr_clock_marker shot[LOCAL_MARKERS];
};
struct loop_group {
    uint32_t horizontal, period, origin, fit_base, ri, complete, markers, flags;
    struct local_visit visits[LOOP_VISITS];
    struct dsr_clock_marker shot[LOCAL_MARKERS];
};
struct local_packet {
    uint32_t magic, version, profile, flags, elapsed, groups;
    uint32_t status[2], compare[2], horizontal_before[2], horizontal_after[2], vi, v_start;
    union {
        struct local_group group[LOCAL_GROUPS];
        struct loop_group loop;
    };
};
struct local_fit {
    struct local_bound marker[LOCAL_MARKERS];
    struct ros_rates rates;
};

#define LOCAL_PACKET (*(struct local_packet *)ACCU_SCRATCH(probe_packet))
#define LOCAL_CODE ACCU_SCRATCH(grant_release_code)
enum { ACCU_local_marker_OFFSET = 0x11c00, ACCU_local_marker_BYTES = 0x100 };
#define LOCAL_MARK ((volatile struct dsr_clock_marker *)UncachedAddr(ACCU_SCRATCH(local_marker)))
extern const uint32_t scr_bank_age[];

_Static_assert(sizeof(struct local_packet) + sizeof(struct local_fit) <= ACCU_probe_packet_BYTES &&
               sizeof(struct local_visit) == 148 && sizeof(struct dsr_clock_marker) == 212 &&
               offsetof(struct local_packet, group) == 64 && offsetof(struct loop_group, visits) == 32 &&
               sizeof(struct dsr_clock_marker) <= ACCU_local_marker_BYTES &&
               offsetof(struct dsr_clock_marker, stamp) == RCD_STAMP &&
               offsetof(struct dsr_clock_marker, period) == RCD_SLOT_VALUE &&
               (LOCAL_BLOCK % SCR_STROBE_STEP) == 0 &&
               LOCAL_BLOCK <= (SCR_STROBE_STEPS - 1) * SCR_STROBE_STEP,
               "SCL1 wire layout and shared runway");

static void local_patch(unsigned lead, unsigned bank_age)
{
    /* Walk the original Count dwell by a multiple of its three-Count
       backedge, then take the original SCA1 runway for the remainder. */
    const unsigned age = bank_age + (lead / LOCAL_BLOCK) * (LOCAL_BLOCK / 2);
    const uint32_t word = (*scr_bank_age & 0xffff0000u) | age;
    void *const instruction = (void *)(SCR_RUNNER + 4 * (scr_bank_age - scr_runner));
    accu_install_code(instruction, &word, sizeof word);
    strobe_patch(lead % LOCAL_BLOCK);
}

static bool local_mark_at(struct dsr_clock_marker *m, unsigned requested_phase, int offset,
                         uint32_t origin, unsigned period, uint32_t ri)
{
    const uintptr_t code = (uintptr_t)LOCAL_CODE;
    *LOCAL_MARK = (struct dsr_clock_marker){
        .origin = origin, .phase = requested_phase,
        .port = 0xa4700010u, .bank = 0,
        .offset = offset,
        .kind = 2, .prime_port = RBH_PRIME, .period = period,
        .sampler = code, .load = code + 4 * (ros_load - ros_sampler),
    };
    ((void (*)(volatile struct dsr_clock_marker *, void *))code)(LOCAL_MARK, LOCAL_CODE);
    *m = *LOCAL_MARK;

    uint32_t clocks;
    if (!m->stage || !accu_count_phase_cycles(m->stamp, &clocks) || clocks > 192 ||
        ((m->value ^ ri) & ~RI_BANK) || m->prime.ri != SCR_PRIME_WORD ||
        (m->pre[0].ri & RI_BANK) || m->tag_after != m->tag_before ||
        (m->tag_before & 0x0fffffc0u) != (((RBH_DATA & 0x1ffff000u) >> 4) | 0xc0u))
        return false;
    const unsigned half = m->stamp[1] - m->stamp[0] - 1u;
    const unsigned phase = (2 * ((m->stamp[0] - origin) % 3) + half + LOCAL_LOAD_CLOCKS) % 6;
    const int32_t age = 2 * (int32_t)(m->stamp[0] - m->forecast) + (int32_t)half + LOCAL_LOAD_CLOCKS;
    if (phase != m->phase || (unsigned)(age - m->offset) > 5)
        return false;

    const struct dsr_clock_read *const traces[] = {m->pre, m->post, m->confirm};
    const unsigned counts[] = {RCS_PRE_COUNT, RCS_POST_COUNT, 2};
    for (unsigned i = 0; i < sizeof counts / sizeof *counts; ++i)
        for (unsigned j = 0; j < counts[i]; ++j) {
            const struct dsr_clock_read *const e = &traces[i][j];
            if (((e->ri ^ ri) & ~RI_BANK) || e->hi == e->lo || e->hi - e->lo >= 160 ||
                (i < 2 && j && !((e->ri ^ traces[i][j - 1].ri) & RI_BANK)))
                return false;
        }
    return true;
}

static bool local_mark(struct dsr_clock_marker *m, unsigned index,
                       uint32_t origin, unsigned period, uint32_t ri)
{
    const unsigned step = index / 3;
    return local_mark_at(m, index % 3 + 3 * (step & 1), -48 + (int)(17 * step % LOCAL_MARK_STEPS),
                         origin, period, ri);
}

static bool local_label(uint32_t count, uint32_t *prior, unsigned *line, unsigned nominal)
{
    const uint32_t elapsed = count - *prior;
    const unsigned steps = (elapsed + nominal / 2) / nominal;
    /* Relative adjacency limits drift and tolerates missing public
       toggles. No BANK parity goes into the opportunity ordinal. */
    if (elapsed - steps * nominal + 384 > 768 || *line + steps + 2 > UINT16_MAX)
        return false;
    *line += steps;
    *prior = count;
    return true;
}

static bool local_bound(struct local_bound *b, const struct dsr_clock_marker *m,
                        uint32_t zero, unsigned period, unsigned line, bool withheld)
{
    uint32_t clocks;
    if (!accu_count_phase_cycles(m->stamp, &clocks))
        return false;
    const unsigned residue = m->phase % 3;
    const uint32_t last = m->pre[RCS_PRE_COUNT - 1].ri;
    const bool changed = (m->value ^ last) & RI_BANK;
    const bool retained = !((m->confirm[0].ri ^ last) & RI_BANK);
    const int excess = (int)clocks - 25 - (residue == 1);
    struct ros_span span[2];
    if (ros_spans(span, residue, excess, true, changed, false) != 1 ||
        retained != (!changed && excess == 3))
        return false;
    const int half = m->stamp[1] - m->stamp[0] - 1;
    /* Subtract the nominal line while still on the Count axis. Only
       the small residual needs to fit in signed half-CPU clocks. */
    const int32_t stamp = 4 * (int32_t)(m->stamp[0] - zero - period * line) +
                          2 * (half + LOCAL_LOAD_CLOCKS) + (residue == 1) - (residue == 2);
    *b = (struct local_bound){
        .lo = span[0].hi == ROS_FUTURE ? INT32_MIN : stamp - span[0].hi,
        .hi = span[0].lo == ROS_PAST ? INT32_MAX : stamp - span[0].lo,
        .line = line, .withheld = withheld,
    };
    return true;
}

struct local_clock_cursor { uint32_t base, prior, period; unsigned line, marker; };

static bool local_label_markers(struct local_fit *fit, struct local_clock_cursor *c,
                                const struct dsr_clock_marker *shots, unsigned end)
{
    for (; c->marker < end; ++c->marker) {
        const struct dsr_clock_marker *const m = &shots[c->marker];
        for (unsigned j = 0; j < RCS_PRE_COUNT; ++j)
            if (!local_label(m->pre[j].hi, &c->prior, &c->line, c->period))
                return false;
        if (!local_bound(&fit->marker[c->marker], m, c->base, c->period, c->line + 1, c->marker % 5 == 4))
            return false;
        for (unsigned j = 0; j < RCS_POST_COUNT; ++j)
            if (!local_label(m->post[j].hi, &c->prior, &c->line, c->period))
                return false;
    }
    return true;
}

static int32_t local_delta(struct ros_fraction rate, int32_t steps, bool upper)
{
    const int64_t n = (int64_t)rate.numerator * steps;
    return n / rate.denominator + (n % rate.denominator > 0 && upper) -
           (n % rate.denominator < 0 && !upper);
}

static void local_intersect(struct local_bound *edge, const struct local_bound *marker,
                            const struct ros_rates *rates, unsigned line)
{
    const int steps = (int)line - marker->line;
    if (marker->lo != INT32_MIN) {
        const int32_t lo = marker->lo + local_delta(steps >= 0 ? rates->low : rates->high, steps, false);
        if (lo > edge->lo)
            edge->lo = lo;
    }
    if (marker->hi != INT32_MAX) {
        const int32_t hi = marker->hi + local_delta(steps >= 0 ? rates->high : rates->low, steps, true);
        if (hi < edge->hi)
            edge->hi = hi;
    }
}

static struct local_bound local_project(const struct local_fit *fit, unsigned line)
{
    struct local_bound edge = {.lo = INT32_MIN, .hi = INT32_MAX, .line = line};
    for (unsigned i = 0; i < LOCAL_MARKERS; ++i) {
        const struct local_bound *const m = &fit->marker[i];
        if (!m->withheld)
            local_intersect(&edge, m, &fit->rates, line);
    }
    return edge;
}

static bool local_fit_training(struct local_fit *fit)
{
    fit->rates = (struct ros_rates){0};
    for (unsigned i = 0; i < LOCAL_MARKERS; ++i) {
        const struct local_bound *const a = &fit->marker[i];
        if (a->withheld)
            continue;
        for (unsigned j = 0; j < i; ++j) {
            const struct local_bound *const b = &fit->marker[j];
            if (b->withheld)
                continue;
            if ((a->lo != INT32_MIN && b->hi != INT32_MAX &&
                 !ros_limit(&fit->rates, a->lo, a->line, b->hi, b->line, false)) ||
                (b->lo != INT32_MIN && a->hi != INT32_MAX &&
                 !ros_limit(&fit->rates, b->lo, b->line, a->hi, a->line, false)))
                return false;
        }
    }
    if (!fit->rates.low.denominator || !fit->rates.high.denominator)
        return false;
    for (unsigned i = 0; i < LOCAL_MARKERS; ++i) {
        const struct local_bound *const b = &fit->marker[i];
        if (b->withheld) {
            const struct local_bound projection = local_project(fit, b->line);
            if (projection.lo > b->hi || projection.hi < b->lo)
                return false;
        }
    }
    return true;
}

static bool local_fit_visits(struct local_visit *visits, unsigned count, const struct dsr_clock_marker *shots,
                             uint32_t base, unsigned period)
{
    struct local_fit *const fit = (void *)(&LOCAL_PACKET + 1);
    struct local_clock_cursor c = {.base = base, .prior = base, .period = period};
    for (unsigned i = 0; i < count; ++i) {
        struct local_visit *const v = &visits[i];
        if (!local_label(v->run.s.edge[1], &c.prior, &c.line, c.period))
            return false;
        v->line = c.line + 1;
        if (!local_label(v->after.hi, &c.prior, &c.line, c.period) ||
            !local_label_markers(fit, &c, shots, (i + 1) * LOCAL_MARKERS / count))
            return false;
    }
    if (!local_fit_training(fit))
        return false;

    for (unsigned i = 0; i < count; ++i) {
        struct local_visit *const v = &visits[i];
        const struct scr_sample *const s = &v->run.s;
        const struct local_bound edge = local_project(fit, v->line);
        const int32_t opening = 4 * (int32_t)(s->open[2] - base) +
                                2 * (int32_t)(s->open[1] - s->open[0] - 1u);
        const int32_t shift = (int32_t)(4 * v->line * period) - opening;
        if (edge.lo == INT32_MIN || edge.hi == INT32_MAX || edge.lo > edge.hi)
            return false;
        v->edge_lo = edge.lo + shift;
        v->edge_hi = edge.hi + shift;
    }
    return true;
}

static bool local_grade_visit(struct local_visit *v, unsigned horizontal, uint32_t base,
                              unsigned period, bool quiet)
{
    struct scs_row *const r = &v->run;
    const struct scr_sample *const s = &r->s;
    const int32_t end = 2 * (int32_t)r->clocks;
    if (v->edge_lo <= 0 || v->edge_lo + (int32_t)(4 * (period - 16)) <= end ||
        (quiet && v->edge_lo <= end))
        return false;

    const bool quiet_pad = scs_prefix_quiet(v->edge_lo, s->gpr - s->open[2]);
    struct scs_row check = *r;
    if (r->count != 16)
        check.count = SCS_WORDS;
    if (!scs_timing(&check, false, false, r->count == 16 ? 2 : 0, quiet_pad))
        r->flags |= CBI_BAD_TIMING;
    if (scs_prefix_quiet(v->edge_lo, r->terminal - s->open[2])) {
        /* SCS1's seven-instruction body advances by 210 clocks a
           trip. The independent SW adds three clocks per trip. */
        const unsigned store = r->arm == SCS_STORE ? 3 * r->count : 0;
        const unsigned high = r->phase == 0 || r->phase >= 4;
        if (r->terminal - s->late != 120 + 105 * r->count + (store + high) / 2)
            r->flags |= CBI_BAD_TIMING;
    }
    const int32_t slot_lo = SCS_LOOP_EDGE_SLOT * SCS_RCP_SLOT_HALF;
    const int32_t slot_hi = slot_lo + SCS_RCP_SLOT_HALF;
    if (horizontal == 4095 && r->pc == SCR_IMEM && r->arm == SCS_ALU && r->count == 32 &&
        (r->phase == 0 || r->phase == 3) && v->edge_lo < slot_hi && v->edge_hi >= slot_lo) {
        const struct local_fit *const fit = (void *)(&LOCAL_PACKET + 1);
        const int32_t q = 4 * ((int32_t)(s->open[2] - base) - (int32_t)(v->line * period)) +
                          2 * (int32_t)(s->open[1] - s->open[0] - 1u);
        if (scs_fit_inside_slot(fit->marker, LOCAL_MARKERS, fit->rates, v->line, slot_lo + q, slot_hi + q) &&
            !scs_slot_4678_timing(r->phase, r->clocks, s->late - s->open[2], r->terminal - s->late,
                                  s->gpr - r->terminal, s->close[0] - s->gpr))
            r->flags |= CBI_BAD_TIMING;
    }
    return true;
}

static void local_measure(struct local_visit *v, unsigned bank_age, uint32_t origin, uint32_t ri)
{
    struct scs_row *const r = &v->run;
    uint32_t code[SCR_BODY_BYTES / 4];
    local_patch(v->lead, bank_age);
    if (!scs_prepare(r, code))
        return;
    const uint32_t cause = C0_CAUSE(), mi = refresh_read(0xa4300008u);
    scs_launch(r->pc, origin, 0);
    const bool edge = strobe_edge(&v->after, false);
    scs_collect(r, origin, 0, code, bank_age);
    if (!edge || v->after.hi - v->after.lo > 112 || ((v->after.value ^ ri) & ~RI_BANK) ||
        ((C0_CAUSE() ^ cause) & ~0x400u) || ((refresh_read(0xa4300008u) ^ mi) & ~8u))
        r->flags |= STROBE_CONTEXT_BAD;
}

static void local_sweep(struct local_group *g, bool reverse)
{
    unsigned marker = 0;
    for (unsigned i = 0; i < LOCAL_VISITS; ++i) {
        const unsigned which = reverse ? LOCAL_VISITS - 1 - i : i;
        const unsigned arm = which % LOCAL_ARMS;
        const unsigned index = which / LOCAL_ARMS;
        const unsigned trips = g->horizontal == 4095 ? 31 : 24;
        struct local_visit *const v = &g->visits[g->complete++];
        const unsigned lead = SCR_STROBE_STEP * index;
        *v = (struct local_visit){
            .lead = lead,
            .run = {.pc = arm == LOCAL_DMEM ? SCR_DMEM : SCR_IMEM, .source = SCS_SOURCE,
                    .phase = lead % SCR_PHASES, .count = arm == LOCAL_PREFIX ? 16 : trips + (arm == LOCAL_LONG),
                    .arm = arm == LOCAL_STORE ? SCS_STORE : SCS_ALU},
        };
        local_measure(v, SCR_AGE, g->origin, g->ri);
        g->flags |= v->run.flags;
        if (g->flags)
            return;

        const unsigned end = (i + 1) * LOCAL_MARKERS / LOCAL_VISITS;
        for (; marker < end; ++marker)
            if (!local_mark(&g->shot[g->markers++], marker, g->origin, g->period, g->ri)) {
                g->flags |= LOCAL_BAD_MARKER;
                return;
            }
    }
    g->fit_base = g->visits[0].run.s.edge[1];
    if (!local_fit_visits(g->visits, LOCAL_VISITS, g->shot, g->fit_base, g->period)) {
        g->flags |= LOCAL_BAD_FIT;
        return;
    }
    for (unsigned i = 0; i < LOCAL_VISITS; ++i) {
        struct local_visit *const v = &g->visits[i];
        if (!local_grade_visit(v, g->horizontal, g->fit_base, g->period, v->run.count == 16))
            g->flags |= LOCAL_BAD_FIT;
        g->flags |= v->run.flags;
    }
}

static void loop_sweep(struct loop_group *g, bool reverse)
{
    for (unsigned i = 0; i < LOOP_VISITS; ++i) {
        const unsigned visit = reverse ? LOOP_VISITS - 1 - i : i;
        const unsigned lead = SCR_STROBE_STEP * (visit % 2);
        const bool quiet = visit >= LOOP_SWEEP;
        const unsigned control = quiet ? (visit - LOOP_SWEEP) / 2 : 0;
        const unsigned repeats = quiet ? (control == 0 ? 16 : 30 + control) : 31 + (visit / 2 % 2);
        const unsigned age = quiet ? (control == 0 ? SCR_AGE : LOOP_QUIET_AGE) :
                             LOOP_MIN_AGE + 3 * (visit / 4 % LOOP_DWELLS);
        struct local_visit *const v = &g->visits[g->complete++];
        *v = (struct local_visit){
            .lead = lead,
            .run = {.pc = SCR_IMEM, .source = SCS_SOURCE, .phase = lead, .count = repeats, .arm = SCS_ALU},
        };
        local_measure(v, age, g->origin, g->ri);
        g->flags |= v->run.flags;
        if (g->flags)
            return;

        const unsigned end = (i + 1) * LOCAL_MARKERS / LOOP_VISITS;
        while (g->markers < end) {
            const unsigned marker = g->markers++;
            if (!local_mark(&g->shot[marker], marker, g->origin, g->period, g->ri)) {
                g->flags |= LOCAL_BAD_MARKER;
                return;
            }
        }
    }

    g->fit_base = g->visits[0].run.s.edge[1];
    if (!local_fit_visits(g->visits, LOOP_VISITS, g->shot, g->fit_base, g->period)) {
        g->flags |= LOCAL_BAD_FIT;
        return;
    }
    for (unsigned i = 0; i < LOOP_VISITS; ++i) {
        const unsigned visit = reverse ? LOOP_VISITS - 1 - i : i;
        const bool quiet = visit >= LOOP_SWEEP;
        struct local_visit *const v = &g->visits[i];
        /* At early dwells a phase-dependent terminal sample can trade
           one Count with padding without moving the enclosing return. */
        if (!local_grade_visit(v, g->horizontal, g->fit_base, g->period, quiet))
            g->flags |= LOCAL_BAD_FIT;
        if (quiet && (v->run.clocks != 632 + 210 * v->run.count ||
                      v->run.s.close[0] - v->run.s.gpr != 1u + (v->run.phase == 0)))
            v->run.flags |= CBI_BAD_TIMING;
        const struct scr_sample *const s = &v->run.s;
        const uint32_t pad = 2 * (s->gpr - s->open[2]);
        const uint32_t return_age = v->run.clocks - 3;
        const uint32_t half = s->open[1] - s->open[0] - 1;
        if ((v->edge_hi + 8 < 2 * (int32_t)return_age || v->edge_lo > 2 * (int32_t)v->run.clocks + 8) &&
            return_age + half - pad > 1)
            v->run.flags |= CBI_BAD_TIMING;
        g->flags |= v->run.flags;
    }
}

static bool local_prepare_clock(unsigned horizontal, uint32_t *ri, uint32_t *origin)
{
    struct refresh_vi_horizontal saved;
    refresh_vi_match_ntsc(&saved, horizontal);
    const uint32_t changed = TICKS_READ();
    while (TICKS_READ() - changed < TICKS_FROM_US(400)) {}
    *ri = refresh_read(0xa4700010u);
    if (!(*ri & RI_ENABLE) || refresh_read(0xa440001cu) != horizontal ||
        refresh_read(0xa4400020u) != (horizontal << 16 | horizontal) || !accu_rdp_entry_phase(origin))
        return false;

    refresh_write(RBH_PRIME, SCR_PRIME_WORD);
    accu_install_code(LOCAL_CODE, ros_sampler, RCD_BYTES);
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    return true;
}

static void local_capture(struct accu_result *result)
{
    struct local_packet *const p = &LOCAL_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->status[1] = C0_STATUS();
    p->compare[1] = C0_COMPARE();
    p->horizontal_after[0] = refresh_read(0xa440001cu);
    p->horizontal_after[1] = refresh_read(0xa4400020u);
    if (p->status[0] != p->status[1] || p->compare[0] != p->compare[1] ||
        memcmp(p->horizontal_before, p->horizontal_after, sizeof p->horizontal_before))
        p->flags |= SCR_BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, CBI_BAD_TIMING);
    accu_probe_capture(PROBE_ID, p, offsetof(struct local_packet, group) +
                      (p->magic == LOOP_MAGIC ? sizeof p->loop : sizeof p->group));
}

static void local_strobe_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    struct local_packet *const p = &LOCAL_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    const bool loop = profile == LOOP_FORWARD || profile == LOOP_REVERSE;
    p->magic = loop ? LOOP_MAGIC : LOCAL_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->status[0] = C0_STATUS();
    p->compare[0] = C0_COMPARE();
    p->horizontal_before[0] = refresh_read(0xa440001cu);
    p->horizontal_before[1] = refresh_read(0xa4400020u);
    accu_after_cleanup(local_capture);
    if (!accu_probe_claim_rdp_sp_video(result)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SCR_BAD_SETUP;
        goto finished;
    }
    p->vi = refresh_read(0xa4400000u);
    p->v_start = refresh_read(0xa4400028u);
    if (p->vi || p->v_start != 0x03ff0000u || refresh_read(0xa4400024u)) {
        p->flags = SCR_BAD_SETUP;
        goto finished;
    }

    if (loop) {
        struct loop_group *const g = &p->loop;
        p->groups = 1;
        g->horizontal = 4095;
        g->period = ((g->horizontal + 1) * 963 + 500) / 1000;
        if (!local_prepare_clock(g->horizontal, &g->ri, &g->origin))
            p->flags |= SCR_BAD_SETUP;
        else {
            loop_sweep(g, profile == LOOP_REVERSE);
            p->flags |= g->flags;
        }
        if (accu_refresh_devices_busy())
            p->flags |= SCR_BAD_SETUP;
        goto finished;
    }
    const bool reverse = profile == LOCAL_REVERSE;
    for (unsigned index = 0; index < LOCAL_GROUPS; ++index) {
        struct local_group *const g = &p->group[p->groups++];
        g->horizontal = (index ^ reverse) ? REFRESH_NTSC_TOTAL : 4095;
        g->period = ((g->horizontal + 1) * 963 + 500) / 1000;
        if (!local_prepare_clock(g->horizontal, &g->ri, &g->origin)) {
            p->flags |= SCR_BAD_SETUP;
            break;
        }

        local_sweep(g, reverse);
        p->flags |= g->flags;
        if (p->flags)
            break;
    }
    if (accu_refresh_devices_busy())
        p->flags |= SCR_BAD_SETUP;

finished:
    accu_exact_scored(result, p->flags, CBI_BAD_TIMING);
}
