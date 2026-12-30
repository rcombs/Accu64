enum { RSC_FORWARD = 0x12, RSC_REVERSE, RSC_MAGIC = 0x52534331 }; /* RSC1 */
enum { RSC_BEFORE_JUMP = 1, RSC_CACHED_TARGET = 2, RSC_ROUTES = 4, RSC_BAD_TIMING = 64 };

static const uint16_t rsc_histories[] = {SWE_SETTLED, 2688};
static const uint8_t rsc_slots[] = {86, 94, 96, 100, 102, 108, 114};
static const struct rsc_arm {
    uint16_t cut;
    uint8_t arm;
    bool post;
} rsc_arms[] = {
    {SWE_LATE_CUT, SWE_STORE_CUT_ARM, false},
    {SWE_EARLY, SWE_NO_STORE, false},
    {SWE_INTERIOR, SWE_STATUS, false}, {SWE_INTERIOR, SWE_MI, false},
    {SWE_INTERIOR, SWE_STATUS, true}, {SWE_INTERIOR, SWE_MI, true},
    {SWE_EARLY, SWE_REPLY, true},
    {1960, SWE_STATUS, true}, {1960, SWE_MI, true},
};
enum {
    RSC_ARMS = sizeof rsc_arms / sizeof rsc_arms[0],
    RSC_SLOTS = sizeof rsc_slots / sizeof rsc_slots[0],
    RSC_ROWS = (sizeof rsc_histories / sizeof rsc_histories[0]) * RSC_SLOTS * RSC_ROUTES * RSC_ARMS,
};

extern const uint32_t rsc_worker[], rsc_end[], rsc_store[], rsc_read[];
extern const uint32_t rsc_jump[], rsc_after_jump[], rsc_target[], rsc_cached_target[];

_Static_assert((unsigned)RSC_ROWS <= SWE_ROWS, "RSC1 visits fit below the warmed caller");

static void rsc_install(unsigned route, const struct rsc_arm *arm, unsigned bytes)
{
    uint32_t image[0x400 / sizeof(uint32_t)];
    memcpy(image, rsc_worker, bytes);
    if (route & RSC_BEFORE_JUMP) {
        image[rsc_jump - rsc_worker] = 0;
        image[rsc_after_jump - rsc_worker] = *rsc_jump;
    }
    if (route & RSC_CACHED_TARGET) {
        const uintptr_t target = SLR_CACHED + 4 * (rsc_cached_target - rsc_worker);
        uint32_t *const address = image + (rsc_target - rsc_worker);
        address[0] = (address[0] & 0xffff0000u) | (target >> 16);
        address[1] = (address[1] & 0xffff0000u) | (target & 0xffff);
    }
    if (!arm->post)
        image[rsc_store - rsc_worker] = arm->arm == SWE_STORE_CUT_ARM ? *swe_cut : 0;
    image[rsc_read - rsc_worker] = arm->arm == SWE_STATUS ? *swe_status : arm->arm == SWE_MI ? *swe_mi :
                                    arm->arm == SWE_STORE_CUT_ARM ? *swe_sham : *swe_read;
    accu_install_code((void *)SLR_CACHED, image, bytes);
}

static unsigned rsc_grade_visit(const struct swe_row *r, const struct swe_row *cut,
                                const struct rsc_arm *arm, unsigned route, uint32_t origin)
{
    const struct slr_trace *const t = &r->t;
    const unsigned phase = reference_phase(t, origin);
    const int half = phase & 1;
    const int before = 2 * (int32_t)(t->offer - t->reference[0]) - half;
    if (before != SWE_EPOCH + (int)r->slot + 2 - half)
        return BAD_PHASE;

    /* The two register-only slots through SW leave the architectural
       opportunity unchanged. The Count replacement can also wait for
       the IMEM target, so grade it separately from the SI observations. */
    const int delay = 2 * (int32_t)(cut->extra.store_cut - cut->t.offer);
    if (r->arm == SWE_STORE_CUT_ARM) {
        const int lower = route == 0 ? 56 : 2;
        const int upper = route == 0 ? 60 : 2;
        return accu_timing_in_range(delay, lower, upper) ? 0 : RSC_BAD_TIMING;
    }

    const int prior = 2 * (int32_t)(t->idle - t->reference[0]);
    const int cut_prior = 2 * (int32_t)(cut->t.idle - cut->t.reference[0]);
    const int nominal = SWE_PRIOR_RETURN + SWE_SETTLED - (int)r->history;
    /* Either recorded prior-read period admits the next gate. A full
       period of deferral keeps the same reference phase. */
    const bool matched = phase == reference_phase(&cut->t, origin) &&
                         t->offer - t->reference[0] == cut->t.offer - cut->t.reference[0] &&
                         (prior == nominal || prior == nominal + SWE_PERIOD) &&
                         (cut_prior == nominal || cut_prior == nominal + SWE_PERIOD);
    const int projected_cut = before + delay - SWE_EPOCH;
    /* Use the phase-2 settled interior and the later guard that lies
       beyond the transition even with the earlier Count half. */
    const bool late = matched && r->history == SWE_SETTLED && route == 0 && delay >= 56 && delay <= 60 &&
                      ((phase == 2 && projected_cut >= 161) || (r->slot == 114 && projected_cut >= 173));
    const bool recent = matched && r->history != SWE_SETTLED && phase == 2;
    const bool early_irq = matched && r->history == SWE_SETTLED && phase == 2 &&
                           (route & RSC_BEFORE_JUMP) && delay == 2 && r->slot >= 100;
    if (r->arm == SWE_REPLY || r->arm == SWE_NO_STORE) {
        const int close_half = (int32_t)(r->extra.close_middle - t->reply_close) - 1;
        const int close = 2 * (int32_t)(t->reply_close - t->reference[0]) + close_half - half - SWE_EPOCH;
        int floor = arm->post ? 5472 : 3744;
        if (recent && arm->post)
            floor = 5664;
        else if (late && arm->post)
            floor = 5568;
        return accu_timing_in_range(close, floor, SWE_EARLY + SWE_TAP_OFFSET + 10000) ? 0 : RSC_BAD_TIMING;
    }
    if (arm->post && ((late && r->cut == SWE_INTERIOR) || recent)) {
        if (r->arm == SWE_STATUS && !(t->value & IO_BUSY))
            return BAD_STATUS;
        if (r->arm == SWE_MI && (t->value & MI_SI))
            return BAD_IRQ;
    }
    if (arm->post && early_irq && r->cut == SWE_INTERIOR && r->arm == SWE_MI && !(t->value & MI_SI))
        return BAD_IRQ;
    return 0;
}

static void rsc_grade(struct swe_packet *p)
{
    const bool reverse = p->parameter == RSC_REVERSE;
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned visit = reverse ? RSC_ROWS - 1 - i : i;
        const unsigned route = visit / RSC_ARMS % RSC_ROUTES;
        const unsigned cut = i / RSC_ARMS * RSC_ARMS + (reverse ? RSC_ARMS - 1 : 0);
        struct swe_row *const r = &p->rows[i];
        r->flags |= rsc_grade_visit(r, &p->rows[cut], &rsc_arms[visit % RSC_ARMS], route, p->origin);
        p->flags |= r->flags;
    }
}

static void rsc_sweep(struct accu_result *result, unsigned parameter)
{
    struct swe_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct swe_packet){.magic = RSC_MAGIC, .version = 1, .parameter = parameter};
    const unsigned imem_bytes = slp_offset(slp_worker_end);
    const unsigned bytes = 4 * (rsc_end - rsc_worker);
    if (!swe_prepare(result, p, imem_bytes, bytes))
        return;
    p->sw_pc = SLR_CACHED + 4 * (rsc_store - rsc_worker);
    p->tap_pc = SLR_CACHED + 4 * (rsc_read - rsc_worker);
    p->tag = p->saved[1] ^ SI_POSTED_TAG;
    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < RSC_ROWS; ++i) {
        const unsigned visit = parameter == RSC_REVERSE ? RSC_ROWS - 1 - i : i;
        const unsigned cell = visit / RSC_ARMS;
        const struct rsc_arm *const arm = &rsc_arms[visit % RSC_ARMS];
        struct swe_row *const r = &p->rows[p->count++];
        const unsigned slot = cell / RSC_ROUTES;
        r->history = rsc_histories[slot / RSC_SLOTS];
        r->slot = rsc_slots[slot % RSC_SLOTS];
        r->cut = arm->cut;
        r->arm = arm->arm;
        rsc_install(cell % RSC_ROUTES, arm, bytes);
        r->flags = swe_sample(p, r, arm->post);
        if (!arm->post && arm->arm == SWE_STATUS && (r->t.value & (IO_BUSY | SI_IRQ)))
            r->flags |= BAD_STATUS;
        if (!arm->post && arm->arm == SWE_MI && (r->t.value & MI_SI))
            r->flags |= BAD_IRQ;
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_RESTORE))
            break;
    }
    p->flags |= slr_restore(p->saved, imem_bytes);
    p->elapsed = TICKS_READ() - start;
    if (!p->flags && p->count == RSC_ROWS)
        rsc_grade(p);
    accu_exact_scored(result, p->flags, RSC_BAD_TIMING);
    accu_probe_capture(SLR_ID, p, offsetof(struct swe_packet, rows) + p->count * sizeof p->rows[0]);
}
