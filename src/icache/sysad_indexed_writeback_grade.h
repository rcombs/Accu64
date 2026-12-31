static int ivw_clocks(const struct ivw_row *r)
{
    const uint32_t *const stamp = r->trace.stamps;
    return 2 * (stamp[3] - stamp[0]) + half(stamp + 3) - half(stamp);
}

static unsigned ivw_functional(const struct ivw_packet *p, const struct ivw_row *r)
{
    unsigned flags = 0;
    const uint32_t tag = ((SRV_VICTIM & 0x1ffff000u) >> 4) | 0xc0u;
    if ((r->trace.tags[0] & 0x0fffffc0u) != tag ||
        (r->op == IVW_INDEX ? (r->trace.tags[1] & 0xc0u) != 0 :
         (r->trace.tags[1] & 0x0fffffc0u) != tag) || r->trace.i_errors)
        flags |= BAD_CACHE;
    const uint32_t value = r->tail == IVW_MI ? VERSION_WORD : 0;
    if ((r->tail != IVW_ISSUE && r->trace.value != value) ||
        r->trace.primed != (r->own ? ivw_guard(8) : IVW_PEER_SEED) ||
        (p->post_test && r->sp_word != (r->post ? SRW_PATTERN : ivw_sp_guard(2))))
        flags |= BAD_WORD;

    /* A clean line still holds the seed when the CACHE executes. Both
       clean operations leave the distinguishable backing marker intact. */
    const uint32_t backing = r->dirty && r->op ? IVW_DIRTY_WORD : IVW_MARKER;
    for (unsigned i = 0; i < IVW_LINE_WORDS; ++i)
        if (r->words[i] != backing + i)
            flags |= BAD_WORD;
    return flags;
}

static int ivw_issue_delay(const struct ivw_row *r)
{
    static const int clean[] = {0, 6, 4};
    return r->dirty ? 10 : clean[r->op];
}

static int ivw_expected(const struct ivw_row *r)
{
    const int delay = ivw_issue_delay(r);
    int span = IVW_ISSUE_SLOT + 1 + delay;
    if (r->tail == IVW_ISSUE)
        return span;
    span += r->gap + 2;
    if (r->tail == IVW_ALU)
        return span;

    /* After the early plateau, each opening sees the ordinary local
       register cost at its projected issue phase. Score the CPU close
       without assigning a separate timestamp to any SysAD pin. */
    span += 1 + mi_penalty((r->phase + IVW_ISSUE_SLOT + 1 + r->gap + delay) % 3);
    static const int dirty_close[2][2][3] = {
        {{128, 127, 127}, {120, 119, 120}},
        {{131, 131, 130}, {123, 124, 123}},
    };
    static const int store_close[] = {102, 103, 102};
    const unsigned phase = r->phase % 3;
    const int plateau = r->dirty ? dirty_close[r->post][r->own][phase] :
                        r->post ? store_close[phase] : 0;
    return span < plateau ? plateau : span;
}

static bool ivw_match(const struct ivw_row *const *rows, const int *shift, unsigned count)
{
    int low = 0, high = 2 * LAST_QUIET_AGE;
    for (unsigned i = 0; i < count; ++i) {
        const struct ivw_live *t = &rows[i]->trace;
        if (t->bank[2] != rows[0]->trace.bank[2])
            return false;
        const int phase = (int)half(t->stamps) + shift[i];
        const int lo = (int)(2 * (t->stamps[0] - t->bank[1])) + phase - 1;
        const int hi = (int)(2 * (t->stamps[0] - t->bank[0])) + phase;
        if (lo > low)
            low = lo;
        if (hi < high)
            high = hi;
    }
    return low <= high;
}

static void ivw_check_clock(struct accu_result *result, int observed, int expected)
{
    accu_timing_check(result, observed, expected, expected);
}

static const struct ivw_row *ivw_cell(const struct ivw_packet *p, unsigned history,
                                     unsigned group, unsigned phase, unsigned groups, bool reverse)
{
    return &p->rows[(history * groups + ordered(group, groups, reverse)) * PHASES +
                    ordered(phase, PHASES, reverse)];
}

static void ivw_score(struct accu_result *result, struct ivw_packet *p)
{
    const unsigned histories = p->profile ? 1 : 2;
    const unsigned groups = p->expected / (PHASES * histories);
    const unsigned arms = p->post_test ? 6 : 5;
    const bool reverse = p->profile == 2 || p->profile == 4;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct ivw_row *const r = &p->rows[i];
        const unsigned history = i / PHASES / groups;
        const unsigned group = ordered(i / PHASES % groups, groups, reverse);
        const int expected = ivw_expected(r);
        ivw_check_clock(result, ivw_clocks(r), expected);

        if (r->tail == IVW_MI) {
            const struct ivw_row *const alu = ivw_cell(p, history, group - arms, r->phase, groups, reverse);
            const struct ivw_row *const issue = ivw_cell(p, history, group % arms, r->phase, groups, reverse);
            const int nominal = IVW_ISSUE_SLOT + 1 + r->gap;
            const int delay = ivw_clocks(alu) - nominal - 2;
            const unsigned phase = ((int)r->phase + delay % PHASES + PHASES) % PHASES;
            const unsigned sham_group = group - group % arms;
            const struct ivw_row *const sham = ivw_cell(p, history, sham_group, phase, groups, reverse);
            const struct ivw_row *const empty = ivw_cell(p, history, sham_group - arms, phase, groups, reverse);
            const struct ivw_row *const same[] = {r, alu, issue, sham, empty};
            const int shifts[] = {nominal + delay, nominal + delay, nominal + delay, nominal, nominal};
            if (!ivw_match(same, shifts, 5)) {
                p->flags |= BAD_MATCH;
                continue;
            }
            const int residual = ivw_clocks(r) - ivw_clocks(alu) - (ivw_clocks(sham) - ivw_clocks(empty));
            ivw_check_clock(result, residual, expected - ivw_expected(alu) -
                                             (ivw_expected(sham) - ivw_expected(empty)));
            ivw_check_clock(result, delay, ivw_clocks(issue) - IVW_ISSUE_SLOT - 1);
        }

        if (r->post) {
            const struct ivw_row *const alone = ivw_cell(p, history, group - 3, r->phase, groups, reverse);
            const struct ivw_row *const pair[] = {r, alone};
            const int shifts[] = {0, 0};
            if (!ivw_match(pair, shifts, 2)) {
                p->flags |= BAD_MATCH;
                continue;
            }
            ivw_check_clock(result, ivw_clocks(r) - ivw_clocks(alone), expected - ivw_expected(alone));
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}
