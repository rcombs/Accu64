/* The planner records a VI slot mask in split. Bit zero owns the first
 * active slot of the right-aligned sequence. Other active slots write MI.
 * For five stores each order retains exactly two VI and three MI words. */
enum { MIV_HOM_MI, MIV_HOM_VI, MIV_MI_FIRST, MIV_VI_FIRST, MIV_ALT_MI, MIV_ALT_VI, MIV_PATTERNS };
static const uint8_t miv_lengths[] = {4, 5, 8, 16};
static const uint16_t miv_patterns[][MIV_PATTERNS] = {
    {0, 0x000f, 0x000c, 0x0003, 0x000a, 0x0005},
    {0, 0x001f, 0x0018, 0x0003, 0x000a, 0x0005},
    {0, 0x00ff, 0x00f0, 0x000f, 0x00aa, 0x0055},
    {0, 0xffff, 0xff00, 0x00ff, 0xaaaa, 0x5555},
};
enum { MIV_DRAINS = 2, MIV_CAUSE_FIRST = 2 + 4 * MIV_PATTERNS * MIV_DRAINS };
static const struct {
    uint8_t words, bits;
} miv_cause[] = {
    {1, 0}, {8, 0x0f}, {8, 0x78}, {8, 0x55},
};
enum {
    MIV_CAUSE_PER_CUT = 2 * (sizeof miv_cause / sizeof *miv_cause),
    MIV_CELLS = MIV_CAUSE_FIRST + MIV_CAUSE_PER_CUT * (sizeof mpt_cause_delay / sizeof *mpt_cause_delay),
    MIV_EIGHT = MIV_DRAINS + 2 * MIV_PATTERNS * MIV_DRAINS,
    MIV_COMPACT_READS = MIV_DRAINS + MIV_PATTERNS * MIV_DRAINS,
};
/* Lone-mask +10, then the two blocked prefixes at +20. Keep
 * both the zero-action and real final command for each. */
static const uint8_t miv_compact_causes[] = {
    MIV_CAUSE_FIRST + 2 * MIV_CAUSE_PER_CUT,
    MIV_CAUSE_FIRST + 3 * MIV_CAUSE_PER_CUT + 2,
    MIV_CAUSE_FIRST + 3 * MIV_CAUSE_PER_CUT + 4,
};
enum { MIV_COMPACT_CELLS = MIV_COMPACT_READS + 2 * sizeof miv_compact_causes };
_Static_assert(sizeof MPT_REPORT + PASSES * MPT_PHASES * MIV_CELLS * sizeof(struct mpt_row) <=
                   ACCU_probe_packet_BYTES &&
               PASSES * MPT_DEFAULT_PHASES * (MPT_ARMS + MIV_COMPACT_CELLS) <= MPT_ROWS,
               "MI/VI visits fit the existing scratch packet");

static struct mpt_row miv_plan(unsigned cell)
{
    const unsigned selected = cell - MIV_DRAINS;
    struct mpt_row r = {.cell = MPT_ARMS + cell, .first = MPT_MI, .second = MPT_VI,
                        .drain = cell % MIV_DRAINS ? MPT_VI : MPT_MI};
    if (cell < MIV_DRAINS) {
        r.first = r.second = r.drain;
    } else if (cell >= MIV_CAUSE_FIRST) {
        const unsigned observer = cell - MIV_CAUSE_FIRST;
        const unsigned pattern = observer % MIV_CAUSE_PER_CUT / 2;
        r.words = miv_cause[pattern].words;
        r.split = miv_cause[pattern].bits;
        r.drain = MPT_CAUSE_SHAM + 2 * (observer / MIV_CAUSE_PER_CUT) + observer % 2;
        if (!r.split)
            r.second = MPT_MI;
    } else {
        const unsigned len = selected / (MIV_PATTERNS * MIV_DRAINS);
        const unsigned route = selected / MIV_DRAINS % MIV_PATTERNS;
        r.words = miv_lengths[len];
        r.split = miv_patterns[len][route];
        if (route == MIV_HOM_MI)
            r.second = MPT_MI;
        if (route == MIV_HOM_VI)
            r.first = MPT_VI;
    }
    return r;
}

static void MPT_TEXT miv_visits(struct mpt_packet *p, unsigned bytes, unsigned phases)
{
    const unsigned cells = p->full ? MIV_CELLS : MIV_COMPACT_CELLS;
    for (unsigned visit = 0; visit < PASSES; ++visit) {
        const bool reverse = !!visit != (p->full == MPT_MI_VI_REVERSE);
        for (unsigned i = 0; i < cells; ++i) {
            unsigned cell = reverse ? cells - 1 - i : i;
            if (!p->full && cell >= MIV_DRAINS) {
                if (cell < MIV_COMPACT_READS) {
                    cell = MIV_EIGHT + cell - MIV_DRAINS;
                } else {
                    const unsigned cause = cell - MIV_COMPACT_READS;
                    cell = miv_compact_causes[cause / 2] + cause % 2;
                }
            }
            const struct mpt_row plan = miv_plan(cell);
            mpt_install(&plan, bytes, true);
            for (unsigned j = 0; j < phases; ++j) {
                struct mpt_row *const r = &p->rows[p->complete++];
                *r = plan;
                r->visit = visit;
                r->phase = (reverse ? phases - 1 - j : j) * (MPT_PHASES / phases);
                mpt_visit(r, true);
                p->flags |= r->flags;
            }
        }
    }
}

/* Each row gives the measured issue lower bound followed by the two
 * ordered-read bands, first MASK and then WIDTH, relative to its own
 * read-only control. Only four stores have a single issue value. */
struct miv_band { uint8_t issue; int8_t read[2][2]; };
#define MIV_BAND(issue, mi_lo, mi_hi, vi_lo, vi_hi) {issue, {{mi_lo, mi_hi}, {vi_lo, vi_hi}}}
static const struct miv_band miv_bands[][MIV_PATTERNS] = {
    {
        MIV_BAND(0, 0, 0, 0, 0), MIV_BAND(0, 30, 30, 27, 27),
        MIV_BAND(0, 15, 15, 12, 12), MIV_BAND(0, 15, 15, 15, 15),
        MIV_BAND(0, 15, 15, 12, 12), MIV_BAND(0, 15, 15, 15, 15),
    }, {
        MIV_BAND(1, 0, 1, -1, 1), MIV_BAND(1, 37, 39, 34, 35),
        MIV_BAND(1, 15, 16, 11, 13), MIV_BAND(1, 15, 16, 14, 16),
        MIV_BAND(1, 15, 16, 14, 16), MIV_BAND(1, 15, 16, 14, 16),
    }, {
        MIV_BAND(7, 0, 1, -1, 1), MIV_BAND(30, 37, 38, 34, 35),
        MIV_BAND(7, 30, 31, 26, 28), MIV_BAND(30, 7, 8, 7, 8),
        MIV_BAND(15, 22, 23, 19, 20), MIV_BAND(22, 15, 16, 14, 16),
    }, {
        MIV_BAND(23, 0, 1, 0, 1), MIV_BAND(106, 37, 38, 34, 35),
        MIV_BAND(46, 37, 38, 34, 35), MIV_BAND(83, 0, 1, 0, 1),
        MIV_BAND(61, 22, 23, 19, 20), MIV_BAND(68, 15, 16, 15, 16),
    },
};
#undef MIV_BAND

static bool miv_score_order(struct accu_result *result, const struct mpt_row *const *phase,
                            unsigned cell, unsigned length, unsigned route)
{
    static const int8_t issue_lo[][2] = {{0, 0}, {0, 0}, {-23, -8}, {-38, -8}};
    const struct mpt_row *const pair[] = {phase[cell], phase[cell + MIV_DRAINS]};
    if (!pair[1] || !mpt_match(pair, 2))
        return false;
    const bool alternating = route == MIV_ALT_MI;
    const int lo = issue_lo[length][alternating];
    const int hi = lo + (length >= 2);
    /* MASK totals coincide. WIDTH sees three fewer clocks when the
     * final store also targets WIDTH (except the adjusted fifth slot). */
    const int total = pair[0]->drain == MPT_VI && !(length == 1 && alternating) ? -3 : 0;
    const int32_t issue = mpt_issuing(pair[0]) - mpt_issuing(pair[1]);
    const int32_t read = mpt_reading(pair[0]) - mpt_reading(pair[1]);
    accu_timing_check(result, issue, lo, hi);
    accu_timing_check(result, read, total - hi, total - lo);
    accu_timing_check(result, issue + read, total, total);
    return true;
}

static void MPT_TEXT miv_score(struct accu_result *result, struct mpt_packet *p)
{
    const struct mpt_row *cells[PASSES][MPT_PHASES][MIV_CELLS] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct mpt_row *const r = &p->rows[i];
        if (r->cell < MPT_ARMS)
            continue;
        cells[r->visit][r->phase][r->cell - MPT_ARMS] = r;
        accu_timing_check(result, r->work.stamp[9] - r->work.stamp[8], 1, 1);
        if (!r->words) {
            const unsigned idle = r->drain == MPT_MI ? 14 : 25;
            accu_timing_check(result, mpt_issuing(r), 17, 17);
            accu_timing_check(result, mpt_reading(r), idle, idle + 1);
        }
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct mpt_row *const r = &p->rows[i];
        if (r->cell < MPT_ARMS || !r->words)
            continue;
        const struct mpt_row *const *const phase = cells[r->visit][r->phase];
        const unsigned cell = r->cell - MPT_ARMS;
        const unsigned control = r->drain >= MPT_CAUSE_SHAM ? cell ^ 1 : (r->drain == MPT_MI ? 0 : 1);
        const struct mpt_row *const arms[] = {r, phase[control]};
        if (!arms[1] || !mpt_match(arms, 2)) {
            p->flags |= BAD_FIT;
            continue;
        }
        if (r->drain >= MPT_CAUSE_SHAM) {
            if (mpt_sets_mask(r)) {
                const unsigned cut = (cell - MIV_CAUSE_FIRST) / MIV_CAUSE_PER_CUT;
                const unsigned pattern = (cell - MIV_CAUSE_FIRST) % MIV_CAUSE_PER_CUT / 2;
                /* Grade the independently witnessed IP2 samples. At
                   +4 the lone command straddles a CPU/RCP phase edge. */
                const bool present = pattern == 0 ? cut >= 2 || (cut == 1 && r->phase % 3 != 1) :
                                     pattern == 1 && cut == 3;
                if (!!(r->work.readback & IP2) != present)
                    p->flags |= BAD_IRQ;
                accu_timing_check(result, mpt_issuing(r) - mpt_issuing(arms[1]), 0, 0);
                accu_timing_check(result, mpt_reading(r) - mpt_reading(arms[1]), 0, 0);
            }
            continue;
        }

        const unsigned selected = (cell - MIV_DRAINS) / MIV_DRAINS;
        const unsigned length = selected / MIV_PATTERNS, route = selected % MIV_PATTERNS;
        const struct miv_band *const band = &miv_bands[length][route];
        const int8_t *const read = band->read[r->drain == MPT_VI];
        accu_timing_check(result, mpt_issuing(r) - mpt_issuing(arms[1]), band->issue, band->issue + !!band->issue);
        accu_timing_check(result, mpt_reading(r) - mpt_reading(arms[1]), read[0], read[1]);
        if ((route == MIV_MI_FIRST || route == MIV_ALT_MI) && !miv_score_order(result, phase, cell, length, route))
            p->flags |= BAD_FIT;
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}
