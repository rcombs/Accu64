/* Reuse the SPC1 IMEM body and the two same-PC cached references.
   The CLOCK reads write distinct GPRs with no immediate use, excluding
   the register dependency in VR4300 UM §4.6.5. */
enum { CLOCK_PAIR_NOP_GAP = 9, CLOCK_PAIR_COUNT_SHAM, CLOCK_PAIR_COUNT_FIRST,
       CLOCK_PAIR_COUNT_SECOND, CLOCK_PAIR_COUNT_GAP, CLOCK_PAIR_CASES,
       CLOCK_PAIR_CELLS = PHASES * 2 * CLOCK_PAIR_CASES,
       CLOCK_PAIR_ROWS = VISITS * CLOCK_PAIR_CELLS };

static const uint8_t clock_pair_slots[CLOCK_PAIR_CASES][2] = {
    {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {1, 2}, {1, 3}, {2, 3}, {3, 4},
    [CLOCK_PAIR_NOP_GAP] = {2, 4},
    [CLOCK_PAIR_COUNT_SHAM] = {0, 0},
    [CLOCK_PAIR_COUNT_FIRST] = {2, 0},
    [CLOCK_PAIR_COUNT_SECOND] = {4, 0},
    [CLOCK_PAIR_COUNT_GAP] = {2, 4},
};

extern const uint32_t dfs_gap_count[];

_Static_assert(CLOCK_PAIR_ROWS <= (unsigned)PROGRESS_ROWS && COMPACT_ROWS + CLOCK_PAIR_CELLS <= PROGRESS_ROWS,
               "Paired CLOCK visits fit the existing SPC1 mailbox");

static unsigned check_clock_pair(struct row *r, const struct packet *p, const uint8_t slots[2])
{
    const bool store = r->arm >= CLOCK_PAIR_CASES;
    struct dce_sample *const s = &r->trace;
    const unsigned errors = check_bracket(r, p) | clock_references(s, p->origin);
    if (errors)
        return errors;
    if (s->count[0] != 0 || r->guard != GUARD_WORD || r->stored != (store ? p->data : p->seed))
        return BAD_DATA;
    for (unsigned i = 1; i < 4; ++i)
        s->count[i] = 0;

    const struct dce_ref *const ref = &s->ref[0];
    const int ref_window = 2 * clocks_between(ref->open, 2, ref->close, 0);
    for (unsigned i = 0; i < 2; ++i) {
        if (!slots[i]) {
            s->value[i] = 0;
            continue;
        }
        const int sample = projection(r, i);
        if (s->value[i] > CLOCK_MASK || sample < -ref_window - 2 || sample > 2 * (int)r->clocks + 2)
            return BAD_CLOCK;
    }
    if (slots[1] && (pair_ticks(r) <= 0 || pair_ticks(r) > 2 * (int)r->clocks / 3 + 1))
        return BAD_CLOCK;
    return 0;
}

static void collect_clock_pairs(struct packet *p, unsigned visits)
{
    for (unsigned visit = 0; visit < visits; ++visit) {
        const bool reverse = (visit != 0) != (p->argument == PAIR_REVERSE);
        for (unsigned i = 0; i < CLOCK_PAIR_CELLS; ++i) {
            const unsigned cell = reverse ? CLOCK_PAIR_CELLS - 1 - i : i;
            const unsigned arm = cell % (2 * CLOCK_PAIR_CASES);
            const unsigned probe = arm % CLOCK_PAIR_CASES;
            const uint8_t *const slots = clock_pair_slots[probe];
            const bool store = arm >= CLOCK_PAIR_CASES;
            struct row *const r = &p->rows[p->complete++];
            *r = (struct row){.visit = visit, .path = IMEM, .phase = cell / (2 * CLOCK_PAIR_CASES), .arm = arm};
            uint32_t body[BODY_WORDS];
            progression_body(body, store * PROGRESS_PROBES + slots[0]);
            if (probe >= CLOCK_PAIR_COUNT_SHAM)
                body[1 + 3] = *dfs_gap_count;
            if (slots[1])
                body[1 + slots[1]] = *dce_clock1;
            measure(r, p, body);
            r->flags |= check_clock_pair(r, p, slots);
            p->flags |= r->flags;
        }
    }
}

static int clock_pair_single_cost(bool store, unsigned slot)
{
    return slot ? 21 + (store && slot == 1 ? 3 : 0) : 0;
}

static int clock_pair_single_projection(bool store, unsigned phase, unsigned slot)
{
    return progression_first_projection[phase % 3] + 60 * ((int)slot - 1) +
           (store ? progression_clock_shift[slot - 1] : 0);
}

static bool clock_pair_bank_matched(const struct row *a, const struct row *b)
{
    const struct dce_sample *const x = &a->trace, *const y = &b->trace;
    return x->ri[0] == y->ri[0] &&
           x->open[2] - x->edge[1] <= y->open[2] - y->edge[0] &&
           y->open[2] - y->edge[1] <= x->open[2] - x->edge[0];
}

static void score_clock_pairs(struct accu_result *result, struct packet *p, unsigned first)
{
    for (unsigned i = first; i < p->complete; ++i) {
        struct row *const r = &p->rows[i];
        const bool store = r->arm >= CLOCK_PAIR_CASES;
        const unsigned arm = r->arm % CLOCK_PAIR_CASES;
        const uint8_t *const slots = clock_pair_slots[arm];
        const int base = progression_sham_clocks[r->phase % 3] + 3 * store;
        const int first_cost = clock_pair_single_cost(store, slots[0]);
        const int second_cost = clock_pair_single_cost(store, slots[1]);
        exact_time(result, r, 2 * (int)r->clocks, 2 * (base + first_cost + second_cost));
        if (slots[0])
            exact_time(result, r, projection(r, 0), clock_pair_single_projection(store, r->phase, slots[0]));
        if (slots[1]) {
            /* The (2,4) second edge has the slot-four single's store
               shift with either intervening word. The earlier pairs
               carry their first slot's shift into the second load. */
            const bool gap = arm == CLOCK_PAIR_NOP_GAP || arm == CLOCK_PAIR_COUNT_GAP;
            const unsigned shift_slot = gap ? slots[1] : slots[0];
            const int shift = store ? progression_clock_shift[shift_slot - 1] : 0;
            const int later_projection = clock_pair_single_projection(false, r->phase, slots[1]) + 42 + shift;
            exact_time(result, r, projection(r, 1), later_projection);
            const int first_projection = clock_pair_single_projection(store, r->phase, slots[0]);
            exact_time(result, r, 3 * pair_ticks(r), later_projection - first_projection);

            const bool reverse = (r->visit != 0) != (p->argument == PAIR_REVERSE);
            const int step = reverse ? -1 : 1;
            const bool count = arm == CLOCK_PAIR_COUNT_GAP;
            const int sham_arm = count ? CLOCK_PAIR_COUNT_SHAM : 0;
            const int first_arm = count ? CLOCK_PAIR_COUNT_FIRST : slots[0];
            const int second_arm = count ? CLOCK_PAIR_COUNT_SECOND : slots[1];
            const struct row *const start = r - step * (int)arm;
            const struct row *const sham = start + step * sham_arm;
            const struct row *const one = start + step * first_arm;
            const struct row *const two = start + step * second_arm;
            if (!clock_pair_bank_matched(r, sham) || !clock_pair_bank_matched(r, one) ||
                !clock_pair_bank_matched(r, two)) {
                r->flags |= BAD_BANK;
                accu_exact(result, r->flags, 0);
            }
            const int later_single = clock_pair_single_projection(store, r->phase, slots[1]);
            exact_time(result, r, projection(r, 0) - projection(one, 0), 0);
            exact_time(result, r, projection(r, 1) - projection(two, 0), later_projection - later_single);
            outer(result, one, r, second_cost);
        }
        p->flags |= r->flags;
    }
}
