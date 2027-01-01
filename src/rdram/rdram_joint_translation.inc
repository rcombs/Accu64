/* Translate the two RTX1 contenders together. The DPC Count gate and
 * the RI BANK bracket are independent of the selected NOP runway.
 * VR4300 UM §§4.6.5, 6.3.3 describe Count and the counted CPU clocks. */
enum {
    JT_ID = 4128, JT_MAGIC = 0x52544a31, /* RTJ1 */
    JT_PAIR = 7, JT_SEPARATED, JT_SOLO,
    JT_STEPS = 16, JT_BANK_ALTERNATE = 64,
};

static void jt_add(struct tc_packet *p, unsigned cohort, unsigned swap, unsigned clients,
                   unsigned dp, int half, unsigned shift, unsigned observation,
                   unsigned slot, unsigned target)
{
    const unsigned prior = p->head.planned;
    tc_add(p, cohort, swap, clients, 0, dp, dp + 30, slot, observation, target);
    if (p->head.planned != prior) {
        struct tc_cell *const key = &p->rows[prior].key;
        key->dp_half = half;
        key->shift = shift;
        key->anchor = p->head.profile >= 5 ? JT_BANK_ALTERNATE : 0;
    }
}

static void jt_pages(struct tc_packet *p, unsigned cohort, unsigned swap, unsigned clients,
                     unsigned dp, int half, unsigned shift)
{
    for (unsigned page = SP_PAGE; page <= DP_PAGE; ++page)
        jt_add(p, cohort, swap, clients, dp, half, shift, TC_DRY, 4, page);
}

static void jt_cohort(struct tc_packet *p, unsigned swap, unsigned shift, bool informative)
{
    /* Both boundary schedules retain their half-clock gap.
       Widely separated controls identify each final open page. */
    jt_pages(p, JT_SEPARATED, swap, SP | DP, TC_DP_CENTER - 65, 0, shift);
    jt_pages(p, JT_SEPARATED, swap, SP | DP, TC_DP_CENTER + 65, 0, shift);
    jt_pages(p, JT_PAIR, swap, SP | DP, 1363, -1, shift);
    jt_pages(p, JT_PAIR, swap, SP | DP, 1364, 0, shift);
    jt_pages(p, JT_PAIR, swap, SP | DP, 1365, -1, shift);
    for (unsigned edge = 0; edge < 2; ++edge) {
        const unsigned dp = 1363 + edge;
        const int half = -(int)edge;
        jt_pages(p, JT_PAIR, swap, SP | DP, dp, half, shift);
        if (p->head.profile)
            for (unsigned slot = 9; slot <= 21; slot += 4) {
                jt_add(p, JT_PAIR, swap, SP | DP, dp, half, shift, TC_SP_WORD, slot, SP_PAGE);
                jt_add(p, JT_PAIR, swap, SP | DP, dp, half, shift, TC_DP_CURSOR, slot, DP_PAGE);
            }
        if (informative) {
            for (unsigned client = 0; client <= DP; client = client ? client * 2 : SP) {
                jt_pages(p, JT_SOLO, swap, client, dp, half, shift);
                if (p->head.profile && client == SP)
                    jt_add(p, JT_SOLO, swap, client, dp, half, shift, TC_SP_WORD, 13, SP_PAGE);
                if (p->head.profile && client == DP)
                    jt_add(p, JT_SOLO, swap, client, dp, half, shift, TC_DP_CURSOR, 13, DP_PAGE);
            }
        }
    }
}

static void jt_schedule(struct tc_packet *p)
{
    const bool compact = !p->head.profile;
    const unsigned residue = p->head.profile == 3 || p->head.profile == 4 || p->head.profile >= 7 ? 2 : 0;
    for (unsigned swap = 0; swap < 2; ++swap) {
        for (unsigned step = 0; step < JT_STEPS; ++step) {
            const bool informative = step == 0 || step == 1 || step == 7 || step == 15;
            if (!compact || informative)
                jt_cohort(p, swap, 3 * step + residue, informative);
            if (compact && (step == 0 || step == 15))
                jt_cohort(p, swap, 3 * step + 2, true);
        }
    }
}

/* BEGIN RTJ1 SCORE */
static unsigned jt_age(uint32_t stamp, uint32_t origin, unsigned half, unsigned origin_half)
{
    return 2 * (stamp - origin) + half - origin_half;
}

static unsigned jt_phase_flags(const struct tc_header *p, const struct tc_row *r)
{
    const struct tc_cell *const k = &r->key;
    const struct tc_trace *const t = &r->time;
    /* The inactive PI fields retain the independent reference triplet.
       The inactive CPU data word and PI-half slot bracket the primer.
       The row window has an extra Count read three clocks before it. */
    const unsigned half = t->open[1] - t->open[0] - 1;
    const unsigned sp_half = t->half_tap[1] - t->sp.lo - 1;
    const unsigned dp_half = t->half_tap[2] - t->dp.lo - 1;
    const unsigned tap_half = t->half_tap[3] - t->cpu.lo - 1;
    const unsigned probe_half = 2 - (t->row.lo - t->retire.hi);
    const unsigned dwell = t->pi.lo - t->bank[1];
    if (t->state[3] - t->pi.lo != 1 || t->pi.hi - t->pi.lo != 4 ||
        (t->pi.hi - p->origin) % 3 || t->open[2] - t->open[0] != 4 ||
        half > 1 || sp_half > 1 || dp_half > 1 || tap_half > 1 || probe_half > 1 ||
        jt_age(t->open[2], t->pi.hi, half, 0) != 2 * (JT_OPEN_DELAY + 4) + k->shift ||
        t->half_tap[0] - t->pi.hi != JT_PRIME_AGE + (unsigned)k->shift / 2 ||
        t->cpu_word - t->half_tap[0] != (k->shift % 6 ? 18u : 17u) || t->prime_word != PRIME_TAG ||
        jt_age(t->sp.lo, t->open[2], sp_half, half) != 2 * TC_SP_RELEASE + 1 ||
        jt_age(t->dp.lo, t->open[2], dp_half, half) != 2 * k->dp_age + 1u + k->dp_half ||
        jt_age(t->cpu.lo, t->open[2], tap_half, half) != 2 * k->tap_age + 1u ||
        t->retire.lo - t->open[2] != TC_RETIRE_AGE + half ||
        jt_age(t->row.lo, t->open[2], probe_half, half) != 2 * TC_PROBE_AGE + 1 ||
        t->bank[1] - t->bank[0] > 128 || dwell < TC_BANK_AGE + (unsigned)k->anchor ||
        dwell > TC_BANK_AGE + k->anchor + 128u ||
        (t->bank[2] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        t->ri_end != t->bank[2] || t->row.hi - t->bank[0] >= 2910)
        return BAD_PHASE;
    return 0;
}

static unsigned jt_pages_flags(const struct tc_row *sp_row, const struct tc_row *dp_row)
{
    const struct tc_cell *const k = &sp_row->key;
    /* Independent solo and forced-order visits calibrate both page
       signatures at the actual probe phase. The close pair crosses
       between 1364.0 and 1364.5 Count in this warmed fixture. */
    const unsigned cold = k->shift % 6 == 5 ? 21 : 22;
    const unsigned last = k->cohort == JT_SOLO ? k->mask :
        k->cohort == JT_SEPARATED ? (k->dp_age < TC_DP_CENTER ? SP : DP) :
        (k->dp_age < 1364 || (k->dp_age == 1364 && k->dp_half < 0) ? SP : DP);
    const unsigned sp = sp_row->time.row.hi - sp_row->time.row.lo;
    const unsigned dp = dp_row->time.row.hi - dp_row->time.row.lo;
    return sp == (last == SP ? 18u : cold) && dp == (last == DP ? 18u : cold) ? 0 : BAD_TIMING;
}
/* END RTJ1 SCORE */

static void jt_grade(struct tc_packet *p)
{
    for (unsigned i = 0; i < p->head.planned; ++i) {
        struct tc_row *const sp_row = &p->rows[i];
        if (sp_row->key.observer != TC_DRY || sp_row->key.target != SP_PAGE)
            continue;
        struct tc_row *const dp_row = &p->rows[i + 1];
        const unsigned flags = jt_pages_flags(sp_row, dp_row);
        sp_row->flags |= flags;
        dp_row->flags |= flags;
        p->head.flags |= flags;
    }
}
