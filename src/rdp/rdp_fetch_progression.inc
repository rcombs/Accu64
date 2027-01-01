/* Follow a DMEM store's effect on one later CPU operation while the
   surrounding fetches still come from halted SP memory. */
extern const uint32_t dfs_clear_lead[], dfs_tap_count[], dfs_copy_early[];

static const uint16_t progression_sham_clocks[] = {332, 331, 333};
static const uint16_t progression_first_projection[] = {237, 235, 239};
static const uint8_t progression_clock_shift[POSITIONS] = {12, 9, 6, 6, 6};

static void progression_body(uint32_t body[BODY_WORDS], unsigned arm)
{
    const unsigned probe = arm % PROGRESS_PROBES;
    const bool store = (arm / PROGRESS_PROBES) & 1;
    const bool lead = arm >= 2 * PROGRESS_PROBES;

    /* Preserve the eleven words, SP entry and JR position. The CLOCK
       arm swaps one independent LW with a NOP. The Count arm moves
       its immediate consumer along with MFC0. Both delay slots are NOP. */
    memset(body, 0, BODY_WORDS * sizeof *body);
    body[0] = lead ? dce_body[0] : *dfs_clear_lead;
    body[1] = store ? *dfs_store_independent : *dfs_copy_independent;
    if (probe && probe <= POSITIONS) {
        body[1 + probe] = *dce_clock0;
    } else if (probe) {
        const unsigned position = probe - POSITIONS;
        body[1 + position] = *dfs_tap_count;
        body[2 + position] = *dfs_copy_early;
    }
    body[BODY_WORDS - 3] = dce_body[DCE_OPERATIONS + 1];
    body[BODY_WORDS - 2] = dce_body[DCE_OPERATIONS];
}

static unsigned check_progression(struct row *r, const struct packet *p)
{
    const unsigned probe = r->arm % PROGRESS_PROBES;
    const bool store = (r->arm / PROGRESS_PROBES) & 1;
    const bool lead = r->arm >= 2 * PROGRESS_PROBES;
    struct dce_sample *const s = &r->trace;
    const unsigned errors = check_bracket(r, p) | clock_references(s, p->origin);
    if (errors)
        return errors;
    if (r->guard != GUARD_WORD || r->stored != (store ? p->data : p->seed))
        return BAD_DATA;

    /* Only t0 and t2/t4 can carry body observations in this scope.
       The original caller records the remaining registers for DFS1. */
    for (unsigned i = 1; i < 4; ++i)
        s->count[i] = 0;
    if (!probe)
        s->value[0] = 0;
    if (probe <= POSITIONS)
        s->value[1] = 0;

    const uint32_t open = s->open[2], span = s->close[0] - open;
    if (lead ? s->count[0] - open > span : s->count[0] != 0)
        return BAD_TAPS;
    if (probe > POSITIONS && (s->value[0] - open > span || s->value[1] - open > span))
        return BAD_TAPS;
    if (probe && probe <= POSITIONS) {
        const int ref_window = 2 * clocks_between(s->ref[0].open, 2, s->ref[0].close, 0);
        const int sample = projection(r, 0);
        if (s->value[0] > CLOCK_MASK || sample < -ref_window - 2 || sample > 2 * (int)r->clocks + 2)
            return BAD_CLOCK;
    }
    return 0;
}

static void collect_progression(struct packet *p)
{
    /* Positions 3 through 5 share the settled offset. Default keeps
       position 5 and both distinct early positions in each probe family. */
    static const uint8_t compact_probes[COMPACT_PROBES] = {0, 1, 2, 5, 6, 7, 10};
    const bool compact = p->argument == 0;
    const unsigned probes = compact ? COMPACT_PROBES : PROGRESS_PROBES;
    const unsigned arms = 4 * probes, cells = 2 * PHASES * arms;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        const bool reverse = (visit != 0) != (p->argument == PROGRESS_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - 1 - i : i;
            const unsigned arm = cell % arms;
            const unsigned probe = compact ? compact_probes[arm % probes] : arm % probes;
            struct row *const r = &p->rows[p->complete++];
            *r = (struct row){.visit = visit, .path = DMEM + cell / (PHASES * arms),
                              .phase = cell / arms % PHASES, .arm = arm / probes * PROGRESS_PROBES + probe};
            uint32_t body[BODY_WORDS];
            progression_body(body, r->arm);
            measure(r, p, body);
            r->flags |= check_progression(r, p);
            p->flags |= r->flags;
        }
    }
}

static void score_progression(struct accu_result *result, struct packet *p, unsigned count)
{
    /* The cold reciprocal runs agree in DMEM and IMEM, with or without
       the leading Count. A spare SP fetch slot advances the sampled DPC
       projection by 60 half clocks and a Count tap by 15 Count. */
    static const uint8_t leading_count[PHASES] = {44, 44, 45, 45, 44, 45};
    static const uint8_t first_early[PHASES] = {60, 60, 60, 60, 59, 61};
    static const uint8_t first_late[PHASES] = {74, 74, 75, 75, 74, 75};
    static const uint8_t settled_early_shift[PHASES] = {1, 1, 2, 2, 2, 1};
    static const uint8_t settled_late_shift[PHASES] = {2, 2, 1, 1, 1, 2};

    const unsigned probes = p->argument ? PROGRESS_PROBES : COMPACT_PROBES;
    for (unsigned i = 0; i < count; ++i) {
        struct row *const r = &p->rows[i];
        const unsigned probe = r->arm % PROGRESS_PROBES;
        const bool store = (r->arm / PROGRESS_PROBES) & 1;
        const bool lead = r->arm >= 2 * PROGRESS_PROBES;
        const unsigned phase = r->phase, residue = phase % 3;
        const bool reverse = (r->visit != 0) != (p->argument == PROGRESS_REVERSE);
        const unsigned control_distance = reverse ? probes - 1 - i % probes : i % probes;
        const int step = reverse ? -1 : 1;
        const bool clock = probe && probe <= POSITIONS;
        const int add = clock ? 21 + (store && probe == 1 ? 3 : 0) : 0;
        const int elapsed = progression_sham_clocks[residue] + (store ? 3 : 0) + add;
        const struct dce_sample *const s = &r->trace;
        exact_time(result, r, 2 * (int)r->clocks, 2 * elapsed);
        if (lead)
            exact_time(result, r, 4 * (int)(s->count[0] - s->open[2]), 4 * leading_count[phase]);
        if (!probe) {
            p->flags |= r->flags;
            continue;
        }

        outer(result, r - step * (int)control_distance, r, add);
        if (clock) {
            const int shift = store ? progression_clock_shift[probe - 1] : 0;
            const int sample = projection(r, 0);
            exact_time(result, r, sample, progression_first_projection[residue] + 60 * ((int)probe - 1) + shift);
            if (store) {
                const struct row *const alu = r - step * (int)probes;
                exact_time(result, r, sample - projection(alu, 0), shift);
            }
        } else {
            const unsigned position = probe - POSITIONS;
            const int offset = 15 * ((int)position - 1);
            const int early = store ? (position <= 2 ? 2 * ((int)position - 1) : settled_early_shift[phase]) : 0;
            const int late = store ? (position <= 2 ? 2 : settled_late_shift[phase]) : 0;
            exact_time(result, r, 4 * (int)(s->value[1] - s->open[2]), 4 * (first_early[phase] + offset + early));
            exact_time(result, r, 4 * (int)(s->value[0] - s->open[2]), 4 * (first_late[phase] + offset + late));
        }
        p->flags |= r->flags;
    }
}
