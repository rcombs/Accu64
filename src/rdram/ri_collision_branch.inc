/* Keep one LW and one pair of selectable consumer instructions at fixed
   PCs. Select the register fields before the sampler warms its I-cache. */
static void run_branch(volatile struct demand_packet *p, unsigned kind, unsigned bank,
                       unsigned phase, unsigned variant, uint32_t prime)
{
    volatile struct branch_visit *const v = &p->branches[p->count++];
    volatile struct demand_visit *const d = &v->demand;
    const unsigned branch = (variant & RCD_BRANCH_LOAD) + ((variant & RCD_BEQ) ? 2 : 0);
    const unsigned slot = !!(variant & RCD_SLOT_LOAD);
    prepare_demand(&d->trace, p->origin, kind, bank, RCD_QUIET_OFFSET, phase, prime);
    v->variant = variant;

    volatile uint32_t *const code = UncachedAddr(CODE);
    const size_t index = rdb_branch - rdb_sampler;
    code[index] = rdb_branches[branch * RCD_BRANCH_TEMPLATE_WORDS];
    code[index + 1] = rdb_slots[slot];
    __asm__ volatile("sync" ::: "memory");
    const uintptr_t branch_pc = (uintptr_t)CODE + 4 * index;
    inst_cache_hit_invalidate((void *)(branch_pc & ~31u), 64);
    ((void (*)(volatile struct demand_trace *, void *, uint32_t))CODE)(&d->trace, CODE, DATA_WORD);

    d->errors = grade_demand(d, p->ri, RCS_DATA);
    if (v->slot_value != DATA_WORD)
        d->errors |= BAD_VALUE;
    if (!d->errors) {
        /* Keep the prime, request and closing triplet between the same
           two BANK opportunities, including the aperture uncertainty. */
        const int prime_lo = (int32_t)(d->trace.prime.lo - d->trace.edge) - d->edge_hi;
        const int close_hi = (int32_t)(d->trace.stamp[5] - d->trace.edge) - d->edge_lo;
        if (prime_lo <= -RCS_PERIOD + 2 || close_hi >= 0)
            d->errors |= BAD_TRACE;
    }
    p->errors |= d->errors;
}

static void run_branch_matrix(volatile struct demand_packet *p, uint32_t prime)
{
    for (unsigned reverse = 0; reverse < 2; ++reverse)
        for (unsigned i = 0; i < RCD_BRANCH_PHASES; ++i) {
            const unsigned phase = reverse ? RCD_BRANCH_PHASES - 1 - i : i;
            for (unsigned bank = 0; bank < 2; ++bank)
                for (unsigned j = 0; j < RCD_KINDS; ++j) {
                    const unsigned kind = reverse ? RCD_KINDS - 1 - j : j;
                    for (unsigned k = 0; k < RCD_BRANCH_CASES; ++k) {
                        const unsigned variant = reverse ? RCD_BRANCH_CASES - 1 - k : k;
                        run_branch(p, kind, bank ^ reverse, phase, variant, prime);
                    }
                }
        }
}

static void score_branch_matrix(struct accu_result *result, volatile struct demand_packet *p)
{
    /* A returning load and its next consumer occupy distinct slots.
       The adjacent dependent branch adds one CPU clock, as described
       for load interlocks in VR4300 UM §§4.3 and 4.6.5. The delay
       slot has an intervening instruction in every arm. See the RCD1
       qualification table for the quiet base at each DPC residue. */
    static const uint8_t independent[2][RCD_KINDS][3] = {
        {{36, 35, 36}, {38, 37, 37}, {4, 4, 4}},
        {{44, 43, 43}, {45, 44, 45}, {4, 4, 4}},
    };
    const bool displaced = p->profile == RCD_BRANCH_OTHER_PAGE;
    for (unsigned i = 0; i < p->count; ++i) {
        volatile struct branch_visit *const v = &p->branches[i];
        const volatile struct demand_trace *const s = &v->demand.trace;
        const unsigned expected = independent[displaced][s->kind][s->phase % 3] +
                                  !!(v->variant & RCD_BRANCH_LOAD);
        accu_timing_check(result, v->demand.clocks, expected, expected);
        if (v->demand.clocks != expected)
            v->demand.errors |= RCD_BAD_TIMING;
    }
    if (accu_outside(result))
        p->errors |= RCD_BAD_TIMING;
}
