/* Compare one horizontal BANK opportunity against the cartridge-to-DMEM
   loop. Each layout uses the same IMEM PCs for its four treatments. */
enum {
    CWH_MAGIC = 0x43574831, /* CWH1 */
    CWH_QUIET_FORWARD = 0xd4, CWH_ACTIVE_FORWARD = 0xd6, CWH_SWEEP_LAST = 0xe1,
    CWH_HANDOFF_FORWARD = 0xe2, CWH_GAP_FORWARD = 0xe6,
    CWH_DENSE_FORWARD = 0xea, CWH_TWO_GAPS_FORWARD = 0xec, CWH_LAST = 0xed,
    CWH_ARMS = 4, CWH_LOAD = 1, CWH_STORE = 2, CWH_TRIPS = 6,
    CWH_AGES = 59, CWH_STEP = 84, CWH_FIRST_AGE = 720, CWH_QUIET_AGE = 3680,
    CWH_QUIET_CASES = 5, CWH_CELL = 2 * CWH_ARMS,
    CWH_ROWS = (CWH_AGES + 2 * SCR_PHASES) * CWH_CELL,
    CWH_RETURN_AGES = 44,
};

struct cwh_packet {
    struct spa_header header;
    struct scs_cart_timing pi;
    struct accu_cart_identity identity;
    struct spa_clock clock;
    struct spp_row rows[CWH_ROWS];
};

#define CWH_PACKET (*(struct cwh_packet *)ACCU_SCRATCH(probe_packet))
#define CWH_FIT (*(struct local_fit *)(&CWH_PACKET + 1))
#define CWH_WORK (*(struct spa_visit *)(&CWH_FIT + 1))
extern const uint32_t cwh_body[], cwh_ops[];
static const uint16_t cwh_trip[][CWH_ARMS] = {
    {180, 393, 183, 399},
    {210, 423, 213, 426},
    {240, 453, 243, 456},
};
static const uint8_t cwh_bias[] = {0, 2, 1};

_Static_assert(offsetof(struct cwh_packet, clock) == 148 &&
               sizeof CWH_PACKET + sizeof CWH_FIT + sizeof CWH_WORK <= ACCU_probe_packet_BYTES - 64 &&
               CWH_STORE_SLOT + 2 < SCR_BODY_BYTES / 4 && CWH_QUIET_CASES * SCR_PHASES * CWH_CELL <= CWH_ROWS,
               "CWH1 shares the complete SPA1/SPP1 witness format");

static void cwh_stage(uint32_t code[], unsigned arm, unsigned trips, uint32_t cart, unsigned gap)
{
    memcpy(code, cwh_body, SCR_BODY_BYTES);
    scs_source_address(code, cart);
    code[CWH_COUNT_SLOT] |= trips;
    if (gap) {
        /* The back edge enters the added independent ALUs. The SW stays
           in its delay slot and each pointer still advances once per trip.
           The register operations preserve the LW-to-SW dependency
           (VR4300 User's Manual, §4.6.5). */
        memmove(code + CWH_LOAD_SLOT + gap, code + CWH_LOAD_SLOT,
                SCR_BODY_BYTES - (CWH_LOAD_SLOT + gap) * sizeof *code);
        for (unsigned i = 0; i < gap; ++i)
            code[CWH_LOAD_SLOT + i] = cwh_body[CWH_STORE_SLOT];
        code[CWH_STORE_SLOT + gap - 1] -= gap; /* Moved branch displacement. */
    }
    if (arm & CWH_LOAD)
        code[CWH_LOAD_SLOT + gap] = cwh_ops[0];
    if (arm & CWH_STORE)
        code[CWH_STORE_SLOT + gap] = cwh_ops[1];
    volatile uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SCR_BODY_BYTES / 4; ++i)
        imem[i] = code[i];
    for (int i = -1; i <= CWH_TRIPS; ++i)
        scs_dest[i] = ~scs_word(i + 1);
    __asm__ volatile("sync" ::: "memory");
}

static void cwh_verify(struct spp_row *out, struct spa_visit *r, const struct scs_cart_timing *pi,
                       const uint32_t code[], unsigned arm, unsigned trips, uint32_t cart)
{
    const unsigned first = pi->first + (cart - pi->cart) / 4;
    out->words[0] = cart;
    out->words[1] = trips;
    out->words[2] = scs_dest[0];
    out->words[3] = scs_dest[trips - 1];
    const uint32_t last = arm & CWH_LOAD ? SCS_CART_FIRST + (first + trips - 1) * SCS_CART_STEP : SCR_PRIME_WORD;
    if (r->s.edge[0] != last || r->s.edge[1] != cart + 4 * trips)
        r->flags |= SCR_BAD_WORD;
    for (int i = -1; i <= CWH_TRIPS; ++i) {
        uint32_t expected = ~scs_word(i + 1);
        if ((arm & CWH_STORE) && i >= 0 && i < (int)trips)
            expected = arm & CWH_LOAD ? SCS_CART_FIRST + (first + i) * SCS_CART_STEP : SCR_PRIME_WORD;
        if (scs_dest[i] != expected)
            r->flags |= SCR_BAD_WORD;
    }
    volatile const uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SCR_BODY_BYTES / 4; ++i)
        if (imem[i] != code[i])
            r->flags |= SCR_BAD_CODE;
}

static bool cwh_timing(const struct spa_visit *r, unsigned arm, unsigned trips, unsigned extra, unsigned gap)
{
    const unsigned phase_bias = cwh_bias[r->phase % 3];
    const unsigned start = 89 + phase_bias + r->half;
    /* A fall-through after the last SW has no adjacent PI LW.
       The gap also removes this cost on the taken trips. */
    const unsigned tail = !gap && arm == (CWH_LOAD | CWH_STORE) ? 3 : 0;
    const unsigned trip = cwh_trip[gap][arm];
    const unsigned after = start + 210 + trips * trip + extra - tail;
    const uint32_t open = r->s.open[2];
    return r->clocks == 602 + phase_bias + trips * trip + extra - tail &&
           r->s.late - open == start / 2 && r->s.seed - open == (start + 180) / 2 &&
           r->s.early - open == (after + !!(arm & CWH_STORE)) / 2 &&
           r->terminal - open == (after + 120) / 2 && r->s.gpr - open == (after + 300) / 2 &&
           r->s.close[0] - open == (after + 303) / 2;
}

static int cwh_slot(int half_clocks)
{
    return half_clocks / 3 + (half_clocks % 3 > 0);
}

static int cwh_store_handoff(int turn, int period)
{
    if (turn == period - 2 || turn == 2)
        return 6;
    if (turn >= period - 4 || turn <= 1 || turn == 8 || turn == 9)
        return 3;
    return -1;
}

static int cwh_pi_cost(int turn, unsigned arm, unsigned gap)
{
    /* One more ALU shifts both PI cuts by 20 RCP slots. The one-gap
       copy alone has additional launch and return costs. See the
       reciprocal console fits in docs/qualification/memory-map.md. */
    turn -= 20 * ((int)gap - 1);
    const bool one_gap_copy = gap == 1 && (arm & CWH_STORE);
    if (turn >= 18 && turn <= (gap == 1 ? 23 : 21)) {
        if (one_gap_copy && turn == 21)
            return 6;
        return turn == 19 || turn == 20 ? 3 : 0;
    }
    if (turn < 148 || turn > 175)
        return -1;
    if (one_gap_copy && turn == 164)
        return 6;
    if (one_gap_copy && (turn == 152 || turn == 171))
        return 3;
    return turn == 151 || turn == 162 || turn == 163 || turn == 170 ? 3 : 0;
}

static int cwh_expected(unsigned arm, int slot, unsigned gap, bool dense)
{
    const int period = 2 * cwh_trip[gap][arm] / 3;
    int turn = (slot - 180) % period;
    /* The dense cuts score the measured PI slots. The older gap
       selectors retain their original observation-only PI cuts. */
    if (dense && (arm & CWH_LOAD)) {
        const int expected = cwh_pi_cost(turn, arm, gap);
        if (expected >= 0)
            return expected;
    }
    if (gap && arm)
        return arm & CWH_STORE ? cwh_store_handoff(turn, period) : -1;
    if (arm & CWH_LOAD) {
        /* Keep the handoff, PI return, and ordinary successor fetch
           windows separate. The gap between the early cart slots
           and the return sweep remains observational. */
        if (turn == 0 || turn >= 261)
            return 3;
        if (turn <= (arm & CWH_STORE ? 12 : 1) || (!(arm & CWH_STORE) && turn == 260))
            return 0;
        if (turn >= 120 && turn <= 131)
            return turn == 131 ? 3 : 0;
        if (turn >= 138 && turn < 162)
            return turn == 142 || turn == 143 || turn == 150 ? 3 : 0;
        if (turn == 242 || turn == 243 || turn == 250)
            return 3;
        if (turn < 162 || turn >= 242)
            return -1;
        turn -= 142;
    } else if (arm & CWH_STORE) {
        if (turn < 20 || turn >= 100)
            return cwh_store_handoff(turn, period);
    }
    if (turn < 0 || (!gap && turn >= 120))
        return 0;
    const int position = turn % 20;
    return position == 0 || position == 1 || position == 8 ? 3 : 0;
}

static void cwh_grade(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *edge,
                      int64_t rate, bool crossing, unsigned arm, unsigned trips, bool qualified_cart,
                      unsigned gap, bool dense)
{
    if (!spa_enclose(r, g, edge, rate, 1))
        return;
    if (crossing) {
        const int32_t first = 4 * (int32_t)(r->s.seed - r->s.open[2]);
        const int32_t last = 4 * (int32_t)(r->s.early - r->s.open[2]);
        if (r->edge[0] <= first + 8 || r->edge[1] >= last - 8)
            r->flags |= LOCAL_BAD_FIT;
        r->classification = SPA_CROSSING_CLASS;
        if (r->flags || (!qualified_cart && (arm & CWH_LOAD)))
            return;
        const int bias = 2 * cwh_bias[r->phase % 3];
        const int lo = cwh_slot(r->edge[0] - bias), hi = cwh_slot(r->edge[1] - bias);
        for (int slot = lo; slot <= hi; ++slot) {
            const int extra = cwh_expected(arm, slot, gap, dense);
            if (extra < 0 || cwh_timing(r, arm, trips, (unsigned)extra, gap))
                return;
        }
        r->flags |= SPA_BAD_APERTURE;
    } else {
        if (r->edge[0] <= 2 * (int32_t)r->clocks + 8)
            r->flags |= LOCAL_BAD_FIT;
        r->classification = SPA_QUIET_CLASS;
        if ((qualified_cart || !(arm & CWH_LOAD)) && !cwh_timing(r, arm, trips, 0, gap))
            r->flags |= CBI_BAD_TIMING;
    }
}

static unsigned cwh_focus_age(unsigned arm, unsigned slot, unsigned phase, bool returns, unsigned gap)
{
    const uint16_t *const trip = cwh_trip[gap];
    /* Sweep a CPU clock at a time. The first handoff cut covers the
       last ordinary fetch and the second crosses the back edge.
       Return visits keep the non-cartridge controls at the LW-only
       opening ages. The BANK witnesses provide the actual edge. */
    int target;
    if (returns) {
        const unsigned cart_arm = arm & CWH_LOAD ? arm : CWH_LOAD;
        target = 180 + 2 * trip[cart_arm] / 3 + 116 + 20 * gap;
    } else {
        target = 180 + 4 * trip[arm] / 3 - (slot < 28 ? 27 : 8);
        if (slot >= 28)
            slot -= 28;
    }
    return (3 * target + 1) / 2 + slot + cwh_bias[phase % 3];
}

static unsigned cwh_dense_age(unsigned arm, unsigned slot, unsigned phase, unsigned gap)
{
    /* Both cuts use the second trip of their own arm. Translate the
       cart launch and return by one 20-slot fetch period per extra ALU.
       The independent BANK bracket locates the realized slot. */
    const bool launch = slot >= CWH_RETURN_AGES;
    const unsigned target = 180 + 2 * cwh_trip[gap][arm] / 3 +
                            (launch ? 15 : 147) + 20 * (gap - 1);
    const unsigned offset = launch ? slot - CWH_RETURN_AGES : slot;
    return 3 * target / 2 + offset + cwh_bias[phase % 3];
}

static void cwh_cleanup(void)
{
    spa_resume();
    scs_restore_pi(&CWH_PACKET.pi);
    spa_cleanup();
}

static void cwh_capture(struct accu_result *result)
{
    struct cwh_packet *const p = &CWH_PACKET;
    if (!scs_check_pi_restore(&p->pi))
        p->header.flags |= SCR_BAD_RESTORE;
    spa_finish(&p->header, result);
    accu_probe_capture(PROBE_ID, p, offsetof(struct cwh_packet, rows) + p->clock.visits * sizeof p->rows[0]);
}

static void cwh_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct cwh_packet *const p = &CWH_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = CWH_MAGIC, .version = 9, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, cwh_capture))
        return;
    accu_on_cleanup(cwh_cleanup);
    p->pi.page = SCS_PI_PAGE;
    p->identity = *accu_boot_cart_identity();
    const bool qualified_cart = scs_known_cart(p->identity);
    if (!scs_prepare_cart(&p->pi) ||
        !accu_overlay_rom_span(scs_cart_words, SCS_CART_SWEEP_WORDS * sizeof *scs_cart_words)) {
        p->header.flags |= SCR_BAD_SETUP;
        return;
    }

    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &CWH_FIT, &saved, 0x7ff)) {
        p->header.flags |= g->flags;
        refresh_vi_restore_horizontal(&saved);
        return;
    }
    const bool sweep = profile >= CWH_ACTIVE_FORWARD;
    const bool focused = profile >= CWH_HANDOFF_FORWARD;
    const bool dense = profile >= CWH_DENSE_FORWARD;
    const unsigned gap = (profile >= CWH_GAP_FORWARD) + (profile >= CWH_TWO_GAPS_FORWARD);
    const bool reverse = (profile - CWH_QUIET_FORWARD) & 1;
    const unsigned rows = sweep ? CWH_ROWS : CWH_QUIET_CASES * SCR_PHASES * CWH_CELL;
    const unsigned panel = sweep ? (profile - CWH_ACTIVE_FORWARD) / 2 : 0;
    /* The last reciprocal pair extends the sweep earlier through the
       instruction fetch that leads into the second cartridge LW. */
    const int window = profile >= CWH_SWEEP_LAST - 1 ? -1 : (int)panel;
    const unsigned first_age = CWH_FIRST_AGE + window * CWH_STEP;
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&CWH_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < rows; ++i) {
        const unsigned order = reverse ? rows - 1 - i : i;
        const unsigned arm = order / 2 % CWH_ARMS, slot = order / CWH_CELL;
        const bool crossing = sweep && slot < CWH_AGES;
        const unsigned quiet = crossing ? 0 : slot - (sweep ? CWH_AGES : 0);
        const unsigned geometry = quiet / SCR_PHASES;
        const unsigned quiet_trips = sweep ? 2 + 4 * geometry : 2 + 2 * (geometry < 2 ? geometry : 2);
        const unsigned trips = crossing ? CWH_TRIPS : quiet_trips;
        unsigned cart = p->pi.cart;
        if (geometry >= 3)
            cart += SCS_PI_PAGE - (geometry == 3 ? 44 : 12);
        struct spa_visit *const r = &CWH_WORK;
        *r = (struct spa_visit){.slot = slot, .automatic = !(order & 1)};
        r->phase = (crossing ? slot + panel : quiet) % SCR_PHASES;
        unsigned age = CWH_QUIET_AGE;
        if (crossing) {
            if (dense)
                age = cwh_dense_age(arm, slot, r->phase, gap);
            else if (focused)
                age = cwh_focus_age(arm, slot, r->phase, panel & 1, gap);
            else
                age = first_age + (3 * slot + 1) / 2;
        }
        struct spp_row *const out = &p->rows[g->visits++];
        uint32_t code[SCR_BODY_BYTES / 4];
        cwh_stage(code, arm, trips, cart, gap);
        for (unsigned j = 0; j < 2; ++j)
            if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                r->flags |= SPA_BAD_WITNESS;
        if (!r->flags) {
            struct spa_launch plan;
            /* If the projected edge holds one Count half throughout the
               search, move the age by one CPU clock and keep the requested
               phase. No timed visit or refresh pause has started yet. */
            if (spa_schedule(&plan, g, r, &edge, rate, age) ||
                spa_schedule(&plan, g, r, &edge, rate, age + 1))
                spa_measure(r, g, &plan);
            else
                r->flags |= SCR_BAD_PHASE;
        }
        if (r->s.done)
            cwh_verify(out, r, &p->pi, code, arm, trips, cart);
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
            if (!r->flags)
                cwh_grade(r, g, &edge, rate, crossing, arm, trips, qualified_cart, gap, dense);
        }
        spp_record(out, r);
        if (!r->automatic && r->resume_hi)
            while (TICKS_READ() - r->resume_hi < TICKS_FROM_MS(45)) {}
        g->flags |= r->flags;
        if (r->flags & ~(CBI_BAD_TIMING | SPA_BAD_APERTURE))
            break;
    }
    p->header.flags |= g->flags;
    refresh_vi_restore_horizontal(&saved);
}
