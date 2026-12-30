enum {
    SCL_SHORT_FORWARD = 0x136, SCL_SHORT_LAST = 0x13b,
    SCL_LONG_FORWARD = 0x13c, SCL_LAST = 0x141,
    SCL_ARMS = 4, SCL_QUIET = SCL_ARMS * 2 * SCR_PHASES,
    SCL_AGES = sizeof sml_ages / sizeof *sml_ages,
    SCL_MAX_OPPORTUNITIES = 64,
};
struct scl_variant {
    uint8_t rotation, gap, guard_lead, reserved;
};

extern const uint32_t scl_body[], scl_slots[], scl_bank_probe[];

_Static_assert(SCL_STORE + 4 < SCL_SUM &&
               SCL_BANK_CODE + SCL_BANK_BYTES <= SCR_BODY &&
               (sizeof(struct sml_row) + sizeof(struct scl_variant)) * SML_ROWS +
               offsetof(struct sml_packet, rows) <= ACCU_probe_packet_BYTES,
               "SML1 cluster fixture and packet");

static struct scl_variant *scl_variants(struct sml_packet *p)
{
    return (void *)&p->rows[p->expected];
}

static const int8_t scl_offsets[] = {-3, -2, -1, 0, 1, 2, 8, 13, 14, 15};
static const int8_t scl_load_offsets[] = {-7, -6, -2, -1, 0, 1, 8, 19};
enum {
    SCL_NATIVE_SHORT = sizeof scl_offsets + sizeof scl_load_offsets,
    SCL_SHORT = SCL_NATIVE_SHORT + 4,
    SCL_LONG = 4 * SCL_AGES,
};

static unsigned scl_expected(unsigned profile)
{
    return SCL_QUIET + SCL_ARMS * (profile < SCL_LONG_FORWARD ? SCL_SHORT : SCL_LONG);
}

static unsigned scl_stride(unsigned arm)
{
    return SML_TRIP * 30 + ((arm & SMT_STORES) ? SMT_STORE_COST / 2 : 0) +
           ((arm & SMT_LOADS) ? SMT_LOAD_COST / 2 : 0);
}

static int scl_quiet(const struct scs_row *r)
{
    return 482 + smt_launch_bias(r->phase) + scl_stride(r->arm) * r->count;
}

static int scl_coordinates(const struct sml_packet *p, struct sml_row *row, unsigned cell,
                           struct scl_variant *variant)
{
    const bool short_visit = p->header.profile < SCL_LONG_FORWARD;
    const unsigned start = short_visit ? SCL_SHORT_FORWARD : SCL_LONG_FORWARD;
    *variant = (struct scl_variant){.gap = 1 + (p->header.profile - start) / 2};
    struct scs_row *const r = &row->run;
    r->pc = SCR_IMEM;
    r->source = SML_SOURCE;
    if (cell < SCL_QUIET) {
        row->age = short_visit ? 1000 : sml_ages[0];
        row->length = UINT32_MAX;
        r->phase = cell % SCR_PHASES;
        r->count = 1 + cell / SCR_PHASES % 2;
        r->arm = cell / (2 * SCR_PHASES);
        return 0;
    }

    cell -= SCL_QUIET;
    if (!short_visit) {
        const unsigned cut = cell % SCL_LONG;
        const unsigned age = cut / 2 % SCL_AGES;
        row->age = sml_ages[age];
        row->length = cut / (2 * SCL_AGES) ? 64 : 8;
        r->arm = cell / SCL_LONG;
        r->phase = (age + 3 * (cut & 1)) % SCR_PHASES;
        r->count = (2 * SML_LINE * row->length) / scl_stride(r->arm);
        return 0;
    }

    const unsigned cut = cell % SCL_SHORT;
    r->arm = cell / SCL_SHORT;
    r->phase = (cut & 1) ? 5 : 2;
    r->count = 1;
    row->length = 1;
    int slot = 20 * SCL_STORE;
    if (cut < sizeof scl_offsets) {
        slot += scl_offsets[cut];
    } else if (cut < SCL_NATIVE_SHORT) {
        slot += 20 * variant->gap + 6 + scl_load_offsets[cut - sizeof scl_offsets];
    } else {
        variant->rotation = 1;
        const int shifted[] = {0, 14, 20, 20 + 20 * variant->gap + 6};
        slot += shifted[cut - SCL_NATIVE_SHORT];
    }
    const int edge = 3 * (slot + 260) + 2 * smt_launch_bias(r->phase);
    row->age = SML_LINE - edge / 4;
    return slot;
}

static void scl_install_absolute(void)
{
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_ABSOLUTE_BYTES);
    accu_install_code((void *)SCL_BANK_CODE, scl_bank_probe, SCL_BANK_BYTES);
    const uint32_t limit = (*scr_warm_limit & 0xffff0000u) | SCR_ABSOLUTE_BYTES;
    accu_install_code((void *)(SCR_RUNNER + 4 * (scr_warm_limit - scr_runner)), &limit, sizeof limit);
    const uint32_t jump[] = {0x10000000u | (uint16_t)(scr_absolute_gate - scr_bank_poll - 1), 0};
    accu_install_code((void *)(SCR_RUNNER + 4 * (scr_bank_poll - scr_runner)), jump, sizeof jump);
    accu_install_code((void *)(SCR_RUNNER + 4 * (scr_ledger_capture - scr_runner)), sac_taps, 8);
}

static bool scl_plan(const struct sml_packet *p, const struct sml_row *row, int slot,
                     struct spa_launch *plan, uint32_t *phase)
{
    struct sml_fit fit;
    uint32_t prior;
    unsigned rank;
    if (!sml_before_clock(row, &fit, &prior, &rank) || !sml_fit_rates(&fit))
        return false;
    const bool quiet = row->length == UINT32_MAX;
    const unsigned first = (TICKS_READ() - fit.base) / SML_LINE + 13;
    const int wanted = quiet ? 4 * (SML_LINE - row->age) : 3 * (slot + 260) - 1;
    int best = INT32_MAX;
    for (rank = first; rank < first + 3; ++rank) {
        const struct local_bound edge = sml_project(fit.bounds, fit.used, &fit.rates, rank);
        const uint32_t anchor = fit.base + rank * SML_LINE;
        const int midpoint = edge.lo + (edge.hi - edge.lo) / 2;
        const uint32_t approximate = anchor + (midpoint - wanted) / 4;
        for (int offset = -2; offset <= 2; ++offset) {
            const uint32_t target = approximate + offset;
            for (unsigned half = 0; half < 2; ++half) {
                const unsigned candidate = 2 * ((target - p->origin) % 3) + half;
                if (quiet && candidate != row->run.phase)
                    continue;
                const int open = 4 * (int32_t)(target - anchor) + 2 * half;
                const int center = open + wanted + (quiet ? 0 : 2 * smt_launch_bias(candidate));
                const int left = center - edge.lo, right = edge.hi - center;
                const int radius = left > right ? left : right;
                if (radius < best) {
                    *plan = (struct spa_launch){target, rank, half, edge.lo, edge.hi};
                    *phase = candidate;
                    best = radius;
                }
            }
        }
        if (best <= 1)
            break;
    }
    return best != INT32_MAX && (int32_t)(plan->target - TICKS_READ()) > TICKS_FROM_US(350);
}

static bool scl_launch_short(struct sml_packet *p, struct sml_row *row, const uint32_t *code,
                             unsigned words, int slot, struct scl_variant *variant)
{
    struct scs_row *const r = &row->run;
    sml_stage_visit(code, words);
    if (!sml_mark(row->before, p, r->phase)) {
        r->flags |= LOCAL_BAD_MARKER;
        return false;
    }
    struct spa_launch plan;
    if (!scl_plan(p, row, slot, &plan, &r->phase)) {
        r->flags |= LOCAL_BAD_FIT;
        return false;
    }
    r->sp[0] = *cbi_sp_status;
    r->pi[0] = *PI_STATUS;
    if (!cbi_halted(r->sp[0]) || r->pi[0] & 15 || accu_refresh_devices_busy()) {
        r->flags |= SCR_BAD_SETUP;
        return false;
    }
    /* The absolute runner consumes seed as its Count deadline. The short
       image has its trip count in an immediate and preserves the Count taps.
       Take a BANK bracket with enough lead to warm both runways.
       Label its distance from the launch in whole horizontal lines.
       Refresh stays enabled throughout. */
    SCR_LIVE.sample = (struct scr_sample){.seed = plan.target};
    r->s.open[2] = plan.target;
    uint32_t bracket[3];
    if (!((bool (*)(uint32_t *))SCL_BANK_CODE)(bracket)) {
        r->flags |= SPA_BAD_GUARD;
        return false;
    }
    r->s.edge[0] = bracket[0];
    r->s.edge[1] = bracket[1];
    const unsigned age = plan.target - bracket[1];
    const unsigned lines = (age - row->age + SML_LINE / 2) / SML_LINE;
    const unsigned bracket_age = row->age + lines * SML_LINE;
    if ((int32_t)(plan.target - TICKS_READ()) < (int32_t)TICKS_FROM_US(100) ||
        lines > UINT8_MAX || bracket[1] - bracket[0] > 96 ||
        age < bracket_age - SML_LINE / 2 ||
        plan.target - bracket[0] > bracket_age + SML_LINE / 2) {
        r->flags |= SPA_BAD_GUARD;
        return false;
    }
    variant->guard_lead = lines;
    scs_launch(r->pc, p->origin, r->phase);
    SCR_LIVE.sample.edge[0] = bracket[0];
    SCR_LIVE.sample.edge[1] = bracket[1];
    SCR_LIVE.sample.ri[0] = bracket[2];
    if (!scs_collect_timing(r, p->origin, age))
        return false;
    if (r->s.open[2] != plan.target || r->s.open[1] - r->s.open[0] - 1 != plan.half)
        r->flags |= SCR_BAD_PHASE;
    if (!sml_mark(row->after, p, r->phase + 3))
        r->flags |= LOCAL_BAD_MARKER;
    return true;
}

static void scl_verify(struct sml_row *row, const uint32_t *code, unsigned words)
{
    struct scs_row *const r = &row->run;
    for (unsigned i = 0; i < words; ++i)
        if (((volatile const uint32_t *)SCR_IMEM)[i] != code[i])
            r->flags |= SCR_BAD_CODE;
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t stored = ((volatile const uint32_t *)(SML_DEST - 4))[i];
        const uint32_t loaded = ((volatile const uint32_t *)(SML_SOURCE - 4))[i];
        const uint32_t expected = (r->arm & SMT_STORES) && i == 1 ? SCR_PRIME_WORD : scs_word(i);
        row->words[i] = stored;
        row->words[4 + i] = loaded;
        if (stored != expected || loaded != scs_word(4 + i))
            r->flags |= SCR_BAD_WORD;
    }
    const uint32_t loaded = (r->arm & SMT_LOADS) ? scs_word(5) : SML_POISON1;
    if (r->terminal || r->s.marker != SCR_TAG ||
        r->s.gpr != loaded || r->s.late != loaded * r->count)
        r->flags |= SCR_BAD_WORD;
}

static void scl_run(struct sml_packet *p)
{
    struct scl_variant *const variants = scl_variants(p);
    const bool reverse = p->header.profile & 1;
    const bool short_visit = p->header.profile < SCL_LONG_FORWARD;
    if (short_visit)
        scl_install_absolute();
    for (unsigned i = 0; i < p->expected; ++i) {
        struct sml_row *const row = &p->rows[i];
        struct scl_variant *const variant = &variants[i];
        const int slot = scl_coordinates(p, row, reverse ? p->expected - 1 - i : i, variant);
        uint32_t code[SCR_BODY_BYTES / 4];
        memcpy(code, scl_body, sizeof code);
        const unsigned store = SML_PREFIX + SCL_STORE + variant->rotation;
        if (row->run.arm & SMT_STORES)
            code[store] = scl_slots[0];
        if (row->run.arm & SMT_LOADS)
            code[store + variant->gap] = scl_slots[1];
        if (short_visit)
            code[2] = (scl_slots[2] & 0xffff0000u) | row->run.count;
        ++p->complete;
        const unsigned words = sizeof code / sizeof *code;
        if (short_visit ? scl_launch_short(p, row, code, words, slot, variant) :
                          sml_launch_visit(p, row, code, words))
            scl_verify(row, code, sizeof code / sizeof *code);
        p->header.flags |= row->run.flags;
    }
}

/* Translate SMT1's first SW, individual LW and coupled adjacent windows
   by whole independent issue slots. The repeated visit tests transferring
   these one-opportunity windows across the same loop's backedges. */
static unsigned scl_cost(int slot, const struct scs_row *r, struct scl_variant variant)
{
    if (slot >= 0)
        slot %= 2 * scl_stride(r->arm) / 3;
    const unsigned shift = 20 * (variant.rotation +
                                  ((r->arm & SMT_LOADS) ? variant.gap - 1 : 0));
    return smt_tight_excess(slot - (int)shift, r->arm,
                            (r->arm & SMT_LOADS) ? variant.gap : 1) / 3;
}

struct scl_search {
    struct local_bound bounds[2 * SML_MARKERS + 3 + SCL_MAX_OPPORTUNITIES];
    struct sml_row *row;
    struct scl_variant variant;
    int origin, bias;
    unsigned used;
};

static bool scl_intersect(struct scl_search *search, struct ros_rates *rates,
                          const struct local_bound *edge)
{
    for (unsigned i = 0; i < search->used; ++i) {
        const struct local_bound *const b = &search->bounds[i];
        if ((b->lo != INT32_MIN && !ros_limit(rates, b->lo, b->line, edge->hi, edge->line, false)) ||
            (b->hi != INT32_MAX && !ros_limit(rates, edge->lo, edge->line, b->hi, b->line, false)))
            return false;
    }
    return true;
}

static void scl_trajectory(struct scl_search *search, struct ros_rates rates,
                           unsigned rank, unsigned edges, unsigned stalls)
{
    struct sml_row *const row = search->row;
    if (!edges) {
        row->stalls[stalls / 32] |= UINT32_C(1) << (stalls % 32);
        return;
    }

    const struct local_bound edge = sml_project(search->bounds, search->used, &rates, rank);
    const int position = search->origin + 4 * (int)rank * SML_LINE - search->bias - 6 * (int)stalls;
    const int first = smt_edge_slot(edge.lo + position), last = smt_edge_slot(edge.hi + position);
    const struct scs_row *const r = &row->run;
    for (int left = first, right; left <= last; left = right + 1) {
        const unsigned cost = scl_cost(left, r, search->variant);
        right = left;
        while (right < last && scl_cost(right + 1, r, search->variant) == cost)
            ++right;
        if (left == first && right == last) {
            scl_trajectory(search, rates, rank + 1, edges - 1, stalls + cost);
            continue;
        }
        const struct local_bound band = {
            .lo = 3 * (left + 259) - position,
            .hi = 3 * (right + 260) - position,
            .line = rank,
        };
        /* Closed slabs keep possible ties. A single epoch and rate
           must satisfy every previously chosen slot band. */
        struct ros_rates next = rates;
        if (scl_intersect(search, &next, &band)) {
            search->bounds[search->used++] = band;
            scl_trajectory(search, next, rank + 1, edges - 1, stalls + cost);
            --search->used;
        }
    }
}

static void scl_predict(struct sml_row *row, struct scl_variant variant, const struct sml_fit *fit)
{
    const struct scr_sample *const s = &row->run.s;
    struct scl_search search = {
        .row = row,
        .variant = variant,
        .origin = 4 * (int32_t)(fit->base - s->open[2]) -
                  2 * (int32_t)(s->open[1] - s->open[0] - 1),
        .bias = smt_launch_bias(row->run.phase) * 2,
        .used = fit->used,
    };
    memcpy(search.bounds, fit->bounds, fit->used * sizeof fit->bounds[0]);
    scl_trajectory(&search, fit->rates, row->rank + 1, row->length, 0);
}

static void scl_capture(struct accu_result *result)
{
    struct sml_packet *const p = &SML_PACKET;
    struct scl_variant *const variants = scl_variants(p);
    if (p->complete != p->expected)
        p->header.flags |= SCR_BAD_SETUP;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct sml_row *const row = &p->rows[i];
        const int quiet = 2 * scl_quiet(&row->run);
        const bool edge_free = row->length == UINT32_MAX;
        struct sml_fit fit;
        if (!row->run.flags && !sml_fit_clock(row, &fit, variants[i].guard_lead))
            row->run.flags |= LOCAL_BAD_FIT;
        if (!row->run.flags) {
            if (edge_free) {
                if (row->next_edge[0] <= quiet)
                    row->run.flags |= SPA_BAD_APERTURE;
            } else if (row->next_edge[1] + ((int)row->length - 1) * row->period_hi >= quiet ||
                       row->next_edge[0] + (int)row->length * row->period_lo <=
                       quiet + 12 * (int)row->length) {
                row->run.flags |= SPA_BAD_APERTURE;
            } else {
                scl_predict(row, variants[i], &fit);
                const int excess = (int)row->run.clocks - quiet / 2;
                const unsigned cost = (unsigned)excess / 3;
                if (excess < 0 || excess % 3 || cost > 2 * row->length ||
                    !(row->stalls[cost / 32] & (UINT32_C(1) << (cost % 32))))
                    row->run.flags |= SPA_BAD_APERTURE;
            }
        }
        p->header.flags |= row->run.flags;
    }
    spa_finish(&p->header, result);
    if (!p->header.flags && result->kind != ACCU_FAULT)
        for (unsigned i = 0; i < p->complete; ++i) {
            const struct sml_row *const row = &p->rows[i];
            if (row->length == UINT32_MAX)
                accu_timing_check(result, row->run.clocks, scl_quiet(&row->run), scl_quiet(&row->run));
        }
    memmove(&p->rows[p->complete], variants, p->complete * sizeof *variants);
    accu_probe_capture(PROBE_ID, p, offsetof(struct sml_packet, rows) +
                       p->complete * (sizeof p->rows[0] + sizeof *variants));
}
