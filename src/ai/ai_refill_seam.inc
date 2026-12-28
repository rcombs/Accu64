/* Move one of the first two qwords to the next 2 KiB row. Compare
   separate word reads after a calibrated CPU or SP page touch with
   the identical AI schedule. The retained row measures a completed
   external access, while AI_LEN and MI.AI use separate visits. */
enum { ARS_ID = 4044, ARS_MAGIC = 0x41525331 }; /* ARS1 */
enum { ARS_LOWER, ARS_SEAM, ARS_UPPER };

extern const uint32_t accu_afr_warm_end[], accu_afr_dac_gate[];
extern const uint32_t accu_ars_dac_gate[], accu_ars_warm_end[], accu_ars_end[];

struct ars_shot {
    uint16_t age;
    int16_t sp_lead;
    uint8_t state, mode, geometry, probe;
};

static void ars_visit(struct packet *p, struct ars_shot shot, unsigned pair)
{
    if (p->count == ROWS) {
        p->flags |= BAD_SETUP;
        return;
    }
    if (p->flags & (BAD_SETUP | BAD_AI | BAD_SP))
        return;
    struct row *const r = &p->rows[p->count++];
    memset(r, 0, sizeof *r);
    if (p->count > 1)
        while (TICKS_READ() - r[-1].drained < TICKS_FROM_MS(1)) {}

    const bool pure_sp = shot.mode == SP_HISTORY;
    const bool history = pure_sp || shot.mode == CPU_HISTORY;
    const unsigned lower = PAGE + PAGE_BYTES * pair, upper = lower + PAGE_BYTES;
    /* Keep all candidate starts eight bytes past a 16-byte boundary.
       Only the seam has its second prefill qword on the upper row. */
    const uint32_t primary[] = {upper - 40, upper - 8, upper + 24};
    const uint32_t successor[] = {upper - 24, upper - 8, upper + 8};
    const int32_t sp_age = shot.sp_lead < 0 ? AFR_SP_OFF : (int)shot.age - shot.sp_lead;
    r->key = (struct schedule){.state = shot.state, .pair = pair, .mode = shot.mode,
                               .probe = shot.probe, .last = shot.geometry,
                               .age = shot.age, .sp_age = sp_age};
    r->pcm = shot.state == PROMOTE || history ? lower + PRIMARY : primary[shot.geometry];
    r->next = shot.state == PROMOTE ? successor[shot.geometry] : upper + SUCCESSOR;
    r->probe = (shot.probe ? upper : lower) + CPU_OFFSET;
    r->sp = ((history && shot.geometry == ARS_UPPER) ? upper : lower) + SP_OFFSET;
    r->prime = history ? ((shot.geometry == ARS_UPPER) != pure_sp ? upper : lower) + CPU_OFFSET :
                          lower + CPU_OFFSET;
    /* The common scorer expects the prime cookie of an ordinary visit.
       Use an independent marked word on the lower page for those. */
    if (!history) {
        r->prime = lower + CPU_OFFSET + 4;
        REG(KSEG1(r->prime)) = PRIME_TAG;
    }
    const unsigned target = pair ? 0x80380 : 0x002a0;
    r->flags = collect(p, r, lower, upper, target, 420);
    /* One DAC poll brackets the target. The poll exits on the first
       reading at or below the upper edge of the admitted phase. */
    const int offset = (int)(r->clock.dac & 0xffff) - (int)(target & 0xffff);
    if (((r->clock.dac ^ target) & 0x80000) || offset < -ARS_DAC_MARGIN || offset > ARS_DAC_MARGIN)
        r->flags |= BAD_CLOCK;
    p->flags |= r->flags;
}

enum { ARS_BAD_WITNESS = 32, ARS_MAX_SHOTS = 384 };
enum ars_expect { ARS_OBSERVE, ARS_LOWER_FASTER, ARS_UPPER_FASTER, ARS_EXACT };

struct ars_job {
    struct ars_shot shot;
    unsigned pair;
    enum ars_expect expect;
    uint32_t value;
};

struct ars_plan {
    struct ars_job jobs[ARS_MAX_SHOTS];
    unsigned count;
};

static void ars_add(struct ars_plan *plan, struct ars_shot shot, unsigned pair,
                    enum ars_expect expect, uint32_t value)
{
    if (plan->count < COUNT(plan->jobs))
        plan->jobs[plan->count] = (struct ars_job){shot, pair, expect, value};
    ++plan->count;
}

static void ars_add_pair(struct ars_plan *plan, unsigned pair, struct ars_shot shot, enum ars_expect expect)
{
    shot.probe = 0;
    ars_add(plan, shot, pair, expect, 0);
    shot.probe = 1;
    ars_add(plan, shot, pair, ARS_OBSERVE, 0);
}

static bool ars_row_history(const struct row *lower, const struct row *upper, enum ars_expect expect)
{
    const struct clock *const a = &lower->clock, *const b = &upper->clock;
    const unsigned a_time = a->tap_hi - a->tap_lo, b_time = b->tap_hi - b->tap_lo;
    const unsigned faster = expect == ARS_LOWER_FASTER ? a_time : b_time;
    const unsigned slower = expect == ARS_LOWER_FASTER ? b_time : a_time;
    const unsigned a_open = a->tap_lo - a->offer_hi, b_open = b->tap_lo - b->offer_hi;
    return a_open <= b_open + b_time && b_open <= a_open + a_time &&
           slower >= faster + 3 && slower <= faster + 4;
}

static void ars_grade(struct packet *p, const struct ars_plan *plan, bool reverse)
{
    if (p->count != plan->count) {
        p->flags |= BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < plan->count; ++i) {
        const struct ars_job *const job = &plan->jobs[i];
        struct row *const r = &p->rows[order(i, plan->count, reverse)];
        if (job->expect == ARS_EXACT) {
            uint32_t value = r->clock.value ^ AFR_XOR;
            if (job->shot.mode == IRQ)
                value &= MI_AI;
            if (value != job->value)
                r->flags |= ARS_BAD_WITNESS;
        } else if (job->expect != ARS_OBSERVE) {
            const struct row *const upper = &p->rows[order(i + 1, plan->count, reverse)];
            if (!ars_row_history(r, upper, job->expect))
                r->flags |= ARS_BAD_WITNESS;
        }
        p->flags |= r->flags;
    }
}

enum ars_default { ARS_FULL_ONLY, ARS_COMPACT_SEAM, ARS_COMPACT_ALL };

struct ars_cut {
    uint16_t age[2];
    uint8_t state, remaining[2], pending[2];
    enum ars_expect seam[2], upper[2], contested[2];
    uint8_t lead;
    enum ars_default compact;
};

static const struct ars_cut ars_cuts[] = {
    {{0, 0}, PREFILL, {32, 32}, {4, 4}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER},
     {ARS_UPPER_FASTER, ARS_UPPER_FASTER}, {ARS_OBSERVE, ARS_OBSERVE}, 0, ARS_COMPACT_ALL},
    /* Keep the two closest prefill cuts as observations. The row
       contrast still includes service overlapped by the probe. */
    {{12, 12}, PREFILL, {24, 24}, {4, 4}, {ARS_OBSERVE, ARS_OBSERVE},
     {ARS_OBSERVE, ARS_OBSERVE}, {ARS_OBSERVE, ARS_OBSERVE}, 0, ARS_FULL_ONLY},
    {{17, 17}, PREFILL, {24, 24}, {4, 4}, {ARS_OBSERVE, ARS_OBSERVE},
     {ARS_OBSERVE, ARS_OBSERVE}, {ARS_OBSERVE, ARS_OBSERVE}, 0, ARS_FULL_ONLY},
    {{21, 21}, PREFILL, {24, 24}, {4, 4}, {ARS_UPPER_FASTER, ARS_UPPER_FASTER},
     {ARS_UPPER_FASTER, ARS_UPPER_FASTER}, {ARS_OBSERVE, ARS_OBSERVE}, 0, ARS_COMPACT_SEAM},
    {{36, 36}, PREFILL, {16, 16}, {4, 4}, {ARS_UPPER_FASTER, ARS_UPPER_FASTER},
     {ARS_UPPER_FASTER, ARS_UPPER_FASTER}, {ARS_UPPER_FASTER, ARS_UPPER_FASTER}, 32, ARS_FULL_ONLY},
    {{48, 48}, PREFILL, {16, 16}, {4, 4}, {ARS_UPPER_FASTER, ARS_UPPER_FASTER},
     {ARS_UPPER_FASTER, ARS_UPPER_FASTER}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER}, 32, ARS_COMPACT_ALL},
    {{4250, 4250}, PROMOTE, {8, 8}, {0, 0}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER},
     {ARS_LOWER_FASTER, ARS_LOWER_FASTER}, {ARS_OBSERVE, ARS_OBSERVE}, 0, ARS_FULL_ONLY},
    {{4750, 4750}, PROMOTE, {16, 8}, {4, 0}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER},
     {ARS_LOWER_FASTER, ARS_LOWER_FASTER}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER}, 64, ARS_FULL_ONLY},
    {{5300, 5300}, PROMOTE, {16, 16}, {4, 4}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER},
     {ARS_LOWER_FASTER, ARS_LOWER_FASTER}, {ARS_OBSERVE, ARS_OBSERVE}, 0, ARS_COMPACT_SEAM},
    {{7230, 7600}, PROMOTE, {16, 16}, {4, 4}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER},
     {ARS_LOWER_FASTER, ARS_LOWER_FASTER}, {ARS_OBSERVE, ARS_OBSERVE}, 0, ARS_FULL_ONLY},
    {{7600, 9000}, PROMOTE, {8, 8}, {4, 4}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER},
     {ARS_UPPER_FASTER, ARS_UPPER_FASTER}, {ARS_OBSERVE, ARS_OBSERVE}, 0, ARS_FULL_ONLY},
    {{10100, 10100}, PROMOTE, {8, 8}, {4, 4}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER},
     {ARS_UPPER_FASTER, ARS_UPPER_FASTER}, {ARS_OBSERVE, ARS_OBSERVE}, 0, ARS_FULL_ONLY},
    {{10600, 10600}, PROMOTE, {0, 8}, {4, 4}, {ARS_UPPER_FASTER, ARS_LOWER_FASTER},
     {ARS_UPPER_FASTER, ARS_UPPER_FASTER}, {ARS_LOWER_FASTER, ARS_LOWER_FASTER}, 64, ARS_COMPACT_ALL},
};

static void ars_observe(struct ars_plan *plan, struct ars_shot shot, unsigned pair,
                        unsigned mode, enum ars_expect expect, uint32_t value)
{
    shot.mode = mode;
    ars_add(plan, shot, pair, expect, value);
}

static void ars_contender(struct ars_plan *plan, const struct ars_cut *cut, unsigned pair, bool compact)
{
    struct ars_shot shot = {cut->age[pair], cut->lead, cut->state, ROW, ARS_SEAM, 0};
    ars_add_pair(plan, pair, shot, cut->contested[pair]);
    ars_observe(plan, shot, pair, DONOR, ARS_EXACT, 0);
    ars_observe(plan, shot, pair, LOCAL, ARS_EXACT, SP_TAG);
    ars_observe(plan, shot, pair, SP_BUSY, ARS_EXACT, 0);
    if (!compact) {
        ars_observe(plan, shot, pair, LEN, ARS_OBSERVE, 0);
        ars_observe(plan, shot, pair, IRQ, ARS_OBSERVE, 0);
    }
    shot.age -= shot.sp_lead;
    shot.sp_lead = 0;
    ars_observe(plan, shot, pair, SP_BUSY, ARS_EXACT, 1);
    ars_observe(plan, shot, pair, LOCAL, ARS_OBSERVE, 0);

    /* The tagged SP-only transfer trains a chosen page at the same
       time as the active transfer. The prime deliberately opens the
       other page. */
    shot = (struct ars_shot){cut->age[pair], cut->lead, EMPTY, SP_HISTORY, ARS_LOWER, 0};
    ars_add_pair(plan, pair, shot, ARS_LOWER_FASTER);
    if (!compact) {
        shot.geometry = ARS_UPPER;
        ars_add_pair(plan, pair, shot, ARS_UPPER_FASTER);
    }
}

static void ars_matrix(struct packet *p, bool compact)
{
    struct ars_plan plan;
    plan.count = 0;
    for (unsigned pair = 0; pair < (compact ? 1u : 2u); ++pair) {
        for (unsigned row = ARS_LOWER; row <= ARS_UPPER; row += ARS_UPPER - ARS_LOWER) {
            struct ars_shot control = {112, -1, EMPTY, CPU_HISTORY, row, 0};
            const enum ars_expect expected = row == ARS_LOWER ? ARS_LOWER_FASTER : ARS_UPPER_FASTER;
            ars_add_pair(&plan, pair, control, expected);
            control.mode = SP_HISTORY;
            control.sp_lead = 64;
            ars_add_pair(&plan, pair, control, expected);
        }

        struct ars_shot sham = {112, -1, EMPTY, ROW, ARS_SEAM, 0};
        ars_add_pair(&plan, pair, sham, ARS_LOWER_FASTER);
        ars_observe(&plan, sham, pair, LEN, ARS_EXACT, 0);
        ars_observe(&plan, sham, pair, IRQ, ARS_EXACT, 0);
        sham.state = DELAY;
        ars_add_pair(&plan, pair, sham, ARS_LOWER_FASTER);

        for (unsigned i = 0; i < COUNT(ars_cuts); ++i) {
            const struct ars_cut *const cut = &ars_cuts[i];
            if (compact && cut->compact == ARS_FULL_ONLY)
                continue;
            struct ars_shot shot = {cut->age[pair], -1, cut->state, ROW, ARS_LOWER, 0};
            const enum ars_expect history[] = {ARS_LOWER_FASTER, cut->seam[pair], cut->upper[pair]};
            /* Compact Default keeps the seam witness at these
               intermediate cuts. The flanks test all three addresses. */
            const bool seam_only = compact && cut->compact == ARS_COMPACT_SEAM;
            const unsigned first = seam_only ? ARS_SEAM : ARS_LOWER;
            const unsigned last = seam_only ? ARS_SEAM : ARS_UPPER;
            for (unsigned placement = first; placement <= last; ++placement) {
                shot.geometry = placement;
                ars_add_pair(&plan, pair, shot, history[placement]);
            }
            shot.geometry = ARS_SEAM;
            ars_observe(&plan, shot, pair, LEN, ARS_EXACT, cut->remaining[pair]);
            ars_observe(&plan, shot, pair, IRQ, ARS_EXACT, cut->pending[pair]);
            if (cut->lead)
                ars_contender(&plan, cut, pair, compact);
        }
    }
    if (plan.count > COUNT(plan.jobs)) {
        p->flags |= BAD_SETUP;
        return;
    }
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned i = 0; i < plan.count; ++i) {
        const struct ars_job *const job = &plan.jobs[order(i, plan.count, reverse)];
        ars_visit(p, job->shot, job->pair);
    }
    ars_grade(p, &plan, reverse);
}

static void ai_refill_seam(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_overlap_ai_claim(result) || !accu_probe_claim_sp_video(result))
        return;
    accu_on_cleanup(cleanup);
    const uint32_t saved = C0_STATUS(), start = TICKS_READ();
    C0_WRITE_STATUS(saved & ~1u);
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = ARS_MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->rows;
    p->rate = RATE;
    p->precision = PRECISION;
    p->entry = (uintptr_t)CODE;
    p->open_pc = (uintptr_t)(CODE + (accu_afr_open - accu_afr_image));
    p->offer_pc = (uintptr_t)(CODE + (accu_afr_offer - accu_afr_image));
    p->sp_early_pc = (uintptr_t)(CODE + (accu_afr_sp_early - accu_afr_image));
    p->sp_late_pc = (uintptr_t)(CODE + (accu_afr_sp_late - accu_afr_image));
    p->tap_pc = (uintptr_t)(CODE + (accu_afr_tap - accu_afr_image));
    const size_t bytes = (accu_ars_end - accu_afr_image) * 4;
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() ||
        bytes > ACCU_grant_inc_code_BYTES || (*mi & (MI_AI | 1 | 0x20)) ||
        (sp[4] & 0xd) != 1 || (REG(0xa410000cu) & 0x740) ||
        (REG(0xa4600010u) | REG(0xa4800018u)) & 3 || !(REG(RI) & REFRESH)) {
        p->flags = BAD_SETUP;
    } else {
        p->h = vi[9];
        p->v = vi[10];
        p->vi_status = vi[0];
        ai[4] = RATE;
        ai[5] = PRECISION;
        ai[2] = 1;
        fence();
        accu_install_code(CODE, accu_afr_image, bytes);
        const uint32_t gate = 0x10000000u | (accu_ars_dac_gate - accu_afr_dac_gate - 1); /* B */
        accu_install_code(CODE + (accu_afr_warm_end - accu_afr_image), accu_ars_warm_end, 4);
        accu_install_code(CODE + (accu_afr_dac_gate - accu_afr_image), &gate, 4);
        ars_matrix(p, p->profile != 1 && p->profile != 2);
    }
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(saved);
    accu_exact(result, p->flags, 0);
    if (p->profile || p->flags) {
        const size_t size = offsetof(struct packet, rows) + p->count * sizeof *p->rows;
        data_cache_hit_writeback(p, size);
        accu_probe_capture(ARS_ID, p, size);
    }
}

ACCU_TEST_TABLE(accu_ai_refill_seam_tests) = {
    ACCU_EXPANSION_TEST(ARS_ID, "ai.refill-page-transition", ai_refill_seam,
                       .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI,
                       .meta = &accu_meta_reciprocal_scope),
    {0},
};
