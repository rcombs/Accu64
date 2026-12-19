extern const uint32_t prp_image[], prp_end[], prp_body[], prp_offer[], prp_ack[];
#define PRP_PC(label) (PAR_CODE + 4 * ((label) - prp_image))

static const uint8_t prp_orders[PRP_ORDERS][2] = {
    {TARGET_PI_STATUS, TARGET_PI_STATUS}, {TARGET_PI_DRAM, TARGET_PI_CART},
    {TARGET_PI_CART, TARGET_PI_DRAM}, {TARGET_PI_STATUS, TARGET_MI_INTR},
    {TARGET_MI_INTR, TARGET_PI_STATUS},
};

struct prp_plan {
    uint8_t reg[3], slot;
};

static struct prp_plan prp_plan(unsigned cell)
{
    if (cell == PRP_DRY)
        return (struct prp_plan){0};
    if (cell == PRP_TRIPLE)
        return (struct prp_plan){{TARGET_PI_DRAM, TARGET_PI_CART, TARGET_PI_STATUS}, 1};
    if (cell < PRP_TAIL)
        return (struct prp_plan){{TARGET_PI_DRAM + cell - PRP_HEAD}};
    if (cell < PRP_PAIR)
        return (struct prp_plan){{0, TARGET_PI_DRAM + (cell - PRP_TAIL) / PRP_GAPS},
                                 1 + (cell - PRP_TAIL) % PRP_GAPS};
    const unsigned pair = (cell - PRP_PAIR) / PRP_GAPS;
    return (struct prp_plan){{prp_orders[pair][0], prp_orders[pair][1]},
                             1 + (cell - PRP_PAIR) % PRP_GAPS};
}

static uint32_t prp_load(unsigned reg, unsigned dest)
{
    const uint32_t addr = target_addr[reg];
    return load(reg == TARGET_MI_INTR ? 5 : 8, dest, addr & 0xffffu);
}

static void prp_install(const struct prp_plan *p)
{
    /* VR4300 §12.6.4 describes request and response flow control.
       Distinct destinations leave the two loads independent. Keep
       their first PC and final Count bracket fixed through the sweep. */
    const unsigned dest[] = {2, 3, 10};
    const unsigned slots[] = {0, p->slot, 2};
    uint32_t body[5] = {0};
    for (unsigned i = 0; i < 3; ++i)
        if (p->reg[i])
            body[slots[i]] = prp_load(p->reg[i], dest[i]);
    accu_install_code((void *)PRP_PC(prp_body), body, sizeof body);
}

static bool prp_echoes(const struct row *r, const struct prp_plan *p)
{
    const uint32_t expected[] = {
        PAR_SEED, PAR_DMA + PAR_BYTES, REPORT.source + PAR_BYTES, r->status_after,
    };
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned reg = p->reg[i];
        const uint32_t got = r->work.value[i];
        if (reg == TARGET_MI_INTR ? got & MI_PI : got != expected[reg])
            return false;
    }
    return r->work.used == PAR_XOR;
}

static void prp_measure(void)
{
    uint32_t expected[PAR_BYTES / 4];
    if (!pi_seed(expected))
        return;
    accu_install_code((void *)PAR_CODE, prp_image, 4 * (prp_end - prp_image));
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned i = 0; i < PRP_CASES; ++i) {
            const unsigned cell = pass & 1 ? PRP_CASES - i - 1 : i;
            const struct prp_plan p = prp_plan(cell);
            prp_install(&p);
            for (unsigned k = 0; k < PHASES; ++k) {
                const unsigned phase = pass & 1 ? PHASES - k - 1 : k;
                struct row *const r = &REPORT.rows[REPORT.done++];
                *r = (struct row){.pass = pass, .kind = cell, .use = p.slot, .phase = phase};
                sample(r, AGED, 0xa4300000, expected);
                if (!(r->flags & BAD_IRQ) && !prp_echoes(r, &p))
                    r->flags |= BAD_VALUE;
                REPORT.flags |= r->flags;
                if (r->flags & BAD_IRQ)
                    return;
            }
        }
}

static const struct row *prp_row(unsigned pass, unsigned cell, unsigned phase)
{
    const unsigned span = PRP_CASES * PHASES;
    const unsigned slot = cell * PHASES + phase;
    return &REPORT.rows[pass * span + (pass & 1 ? span - slot - 1 : slot)];
}

static bool prp_anchored(const struct row *r)
{
    const uint32_t age = r->work.stamp[2] - r->work.ack.hi;
    return refresh_aligned(r) && age >= AGED + 34 && age <= AGED + 39;
}

static int32_t prp_clocks(const struct prp_plan *p, unsigned phase)
{
    /* Qualified independent reads contribute 22/21/21 PI clocks or
       11/10/11 MI clocks by opening phase. Recompute the next issue
       phase using each charged delay and the intervening CPU slots. */
    unsigned delay = 0;
    const unsigned slots[] = {0, p->slot, 2};
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned reg = p->reg[i];
        if (reg) {
            const unsigned issue = (phase + slots[i] + delay) % 3;
            delay += reg == TARGET_MI_INTR ? 11 - (issue == 1) : 21 + (issue == 0);
        }
    }
    return 7 + delay;
}

static unsigned prp_bus_phase(const struct row *r, unsigned origin)
{
    /* COUNT wraps, while the three-cycle bus phase continues. The
       whole capture is short enough to cross at most one wrap. */
    const bool wrapped = r->work.stamp[2] < REPORT.rows[0].work.stamp[2];
    return (r->phase + origin + 2 * wrapped) % 3;
}

static unsigned prp_find_origin(void)
{
    /* Earlier writes to CP0 Count can change its alignment to the PI
       clock. Recover one origin using only the isolated STATUS reads. */
    const unsigned status = PRP_HEAD + TARGET_PI_STATUS - TARGET_PI_DRAM;
    const struct prp_plan single = prp_plan(status);
    for (unsigned origin = 0; origin < 3; ++origin) {
        unsigned phases = 0;
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            unsigned matches = 0;
            for (unsigned pass = 0; pass < PASSES; ++pass) {
                const struct row *const r = prp_row(pass, status, phase);
                if (prp_anchored(r) && (int32_t)r->cycles == prp_clocks(&single, prp_bus_phase(r, origin)))
                    ++matches;
            }
            phases += matches >= 3;
        }
        if (phases == PHASES)
            return origin;
    }
    return 3;
}

static bool prp_score(void)
{
    const unsigned origin = prp_find_origin();
    if (origin == 3)
        return false;
    bool matched = true;
    for (unsigned cell = 0; cell < PRP_CASES; ++cell)
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            struct accu_result absolute[PASSES], increment[PASSES];
            const struct prp_plan p = prp_plan(cell);
            const bool compare_head = cell >= PRP_PAIR || cell == PRP_TRIPLE;
            const unsigned lead_cell = PRP_HEAD + p.reg[0] - TARGET_PI_DRAM;
            const struct prp_plan lead = {{p.reg[0], 0, 0}, 0};
            unsigned n = 0, pairs = 0;
            for (unsigned pass = 0; pass < PASSES; ++pass) {
                const struct row *const r = prp_row(pass, cell, phase);
                if (!prp_anchored(r))
                    continue;
                const int32_t full = prp_clocks(&p, prp_bus_phase(r, origin));
                accu_timing(&absolute[n++], r->cycles, full, full);
                if (compare_head) {
                    const struct row *const first = prp_row(pass, lead_cell, phase);
                    if (prp_anchored(first)) {
                        const int32_t second = full - prp_clocks(&lead, prp_bus_phase(first, origin));
                        accu_timing(&increment[pairs++], (int32_t)r->cycles - (int32_t)first->cycles,
                                    second, second);
                    }
                }
            }
            if (n >= 3 && (!compare_head || pairs >= 3)) {
                accu_timing_require(absolute, n, 3);
                if (compare_head)
                    accu_timing_require(increment, pairs, 3);
            } else {
                matched = false;
            }
        }
    return matched;
}

static void pi_register_pairs(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    pi_report_begin(PRP_MAGIC, PRP_VISITS, PRP_PC(prp_offer), PRP_PC(prp_ack), PRP_PC(prp_body));
    if (prp_end - prp_image > PAR_CODE_MAX / 4 || !prepare())
        REPORT.flags |= BAD_SETUP;
    else
        prp_measure();
    if (pi_report_finish(PRP_ID, start, result) && !prp_score())
        accu_exact(result, BAD_STAMP, 0);
}

#undef PRP_PC
